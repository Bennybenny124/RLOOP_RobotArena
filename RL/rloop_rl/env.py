"""Batched training environment: one learner and one opponent policy per env, over VecArena."""
from typing import Any, Dict, Tuple, Union

import numpy as np
import rloop_native as rn

from .opponents import NativeTeacher
from .policy import Policy
from .reward import RewardWeights, compute_reward, outcome
from .scenarios import ScenarioSampler

_RESULT_NAMES = {1: "win", -1: "loss", 0: "draw"}
_ADVANCED = int(rn.StepStatus.Advanced)
_TERMINAL = int(rn.StepStatus.Terminal)


def episode_seed(seed: int, env: int, episode: int) -> int:
    """Deterministic 64-bit seed of episode ``episode`` of env ``env``."""
    words = np.random.SeedSequence([seed, env, episode]).generate_state(2, np.uint32)
    return int(words[0]) | (int(words[1]) << 32)


class TrainEnv:
    """``n_envs`` matches stepped together. The learner controls one player per env (side
    chosen by the sampler), ``opponent`` controls the other one from its own observation, or,
    if it is a ``NativeTeacher``, the native teacher of the opponent's role does, every tick
    inside VecArena.

    Finished envs are reset automatically in Python after every step, with the next episode
    seed of that env. Observations returned by ``reset``/``step`` are copies (bool probe
    [N,2,25,25], float32 vec [N,16]) of the learner's Observation v1.

    ``step`` returns ``(probe, vec, reward, done, info)``; for envs with ``done`` the returned
    observation is already the first one of the next episode. ``info`` holds:

    - ``terminal_probe`` / ``terminal_vec``: the learner's observation at the end of this step,
      before any reset, for every env (for done envs it is the final observation; otherwise it
      equals the returned observation). Use it as the next state of the transition.
    - ``reward_terms``: dict of float64 [N] per reward term.
    - ``joint_actions``: int64 [N,2] actions sent to VecArena (player 0, player 1). With a
      ``NativeTeacher`` opponent its entries are the placeholder -1; the teacher's own per-tick
      actions are not reported.
    - ``learner_side``: int64 [N] learner player index during this step.
    - ``episodes``: one dict per episode finished in this step (see ``_episode_record``).
    """

    def __init__(self, n_envs: int, sampler: ScenarioSampler, opponent: Union[Policy, NativeTeacher],
                 weights: RewardWeights = RewardWeights(), repeat: int = 6, num_threads: int = 1,
                 seed: int = 0):
        if n_envs < 1:
            raise ValueError("n_envs must be at least 1")
        if repeat < 1:
            raise ValueError("repeat must be at least 1")
        self.n_envs = int(n_envs)
        self.sampler = sampler
        self.opponent = opponent
        self._native_opponent = isinstance(opponent, NativeTeacher)
        self.weights = weights
        self.repeat = int(repeat)
        self.seed = int(seed)
        self._vec = rn.VecArena(self.n_envs, num_threads)
        self._rows = np.arange(self.n_envs)
        n = self.n_envs
        self.learner_side = np.zeros(n, dtype=np.int64)
        self.episode_seeds = np.zeros(n, dtype=np.uint64)
        self.episode_counts = np.zeros(n, dtype=np.int64)
        self._max_hp = np.zeros((n, 2), dtype=np.int64)
        self._hp = np.zeros((n, 2), dtype=np.int64)
        self._return = np.zeros(n, dtype=np.float64)
        self._dealt = np.zeros(n, dtype=np.int64)
        self._taken = np.zeros(n, dtype=np.int64)
        self._shots = np.zeros((n, 6), dtype=np.int64)
        self._started = False

    @property
    def num_threads(self) -> int:
        return self._vec.num_threads

    def reset(self) -> Tuple[np.ndarray, np.ndarray]:
        """Starts episode 0 of every env."""
        self.episode_counts[:] = 0
        self._reset_envs(self._rows)
        self._started = True
        return self._learner_obs()

    def step(self, actions) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, Dict[str, Any]]:
        if not self._started:
            raise RuntimeError("call reset() before step()")
        learner = np.asarray(actions)
        if learner.shape != (self.n_envs,) or learner.dtype.kind not in "iu":
            raise ValueError(f"actions must be an integer array of shape [{self.n_envs}]")
        rows, side = self._rows, self.learner_side.copy()
        out = self._vec.outputs
        if self._native_opponent:
            opp_actions = np.full(self.n_envs, -1, dtype=np.int64)  # ignored by VecArena
        else:
            opp_actions = np.asarray(self.opponent.act(out.probe[rows, 1 - side], out.vec[rows, 1 - side]))
        joint = np.empty((self.n_envs, 2), dtype=np.int64)
        joint[rows, side] = learner
        joint[rows, 1 - side] = opp_actions

        out = self._vec.step(joint, repeat=self.repeat)
        status = np.asarray(out.status)
        if not np.all((status == _ADVANCED) | (status == _TERMINAL)):
            raise RuntimeError(f"unexpected step status {status.tolist()}")
        rew = compute_reward(out, side, self._hp, self._max_hp, self.weights)
        self._hp = rew.hp_after
        done = np.asarray(out.done, dtype=bool).copy()
        terminal_probe, terminal_vec = self._learner_obs()

        self._return += rew.reward
        self._dealt += np.asarray(out.damage_dealt)[rows, side]
        self._taken += np.asarray(out.damage_taken)[rows, side]
        self._shots += np.asarray(out.attack_counts)[rows, side]
        finished = np.flatnonzero(done)
        episodes = [self._episode_record(int(i), out) for i in finished]
        info = {
            "terminal_probe": terminal_probe,
            "terminal_vec": terminal_vec,
            "reward_terms": rew.terms,
            "joint_actions": joint,
            "learner_side": side,
            "episodes": episodes,
        }
        if finished.size:
            self.episode_counts[finished] += 1
            self._reset_envs(finished)
            probe, vec = terminal_probe.copy(), terminal_vec.copy()
            probe[finished] = self._vec.outputs.probe[finished, self.learner_side[finished]]
            vec[finished] = self._vec.outputs.vec[finished, self.learner_side[finished]]
        else:
            probe, vec = terminal_probe, terminal_vec
        return probe, vec, rew.reward, done, info

    def _learner_obs(self) -> Tuple[np.ndarray, np.ndarray]:
        out = self._vec.outputs
        return out.probe[self._rows, self.learner_side], out.vec[self._rows, self.learner_side]

    def _reset_envs(self, indices: np.ndarray) -> None:
        seeds, configs = [], []
        for i in indices:
            s = episode_seed(self.seed, int(i), int(self.episode_counts[i]))
            scenario = self.sampler.sample(s)
            seeds.append(s)
            configs.append(scenario.config)
            self.learner_side[i] = scenario.learner_side
            types = scenario.config.robot_types
            for p, robot in enumerate(scenario.config.map.robots):
                self._max_hp[i, p] = types[int(robot.type)].max_hp
        controllers = None
        if self._native_opponent:
            controllers = [["teacher" if p != self.learner_side[i] else None for p in range(2)] for i in indices]
        self._vec.reset_envs([int(i) for i in indices], seeds, configs, controllers)
        self.episode_seeds[indices] = np.array(seeds, dtype=np.uint64)
        self._hp[indices] = self._max_hp[indices]
        self._return[indices] = 0.0
        self._dealt[indices] = 0
        self._taken[indices] = 0
        self._shots[indices] = 0

    def _episode_record(self, i: int, out) -> Dict[str, Any]:
        side = int(self.learner_side[i])
        self_frac = self._hp[i, side] / self._max_hp[i, side]
        opp_frac = self._hp[i, 1 - side] / self._max_hp[i, 1 - side]
        result = int(outcome(np.asarray(out.result)[i:i + 1], np.ones(1, dtype=bool), np.array([side]))[0])
        return {
            "env": i,
            "episode": int(self.episode_counts[i]),
            "seed": int(self.episode_seeds[i]),
            "learner_side": side,
            "result": _RESULT_NAMES[result],
            "return": float(self._return[i]),
            "ticks": int(np.asarray(out.ticks)[i]),
            "learner_hp_frac": float(self_frac),
            "opponent_hp_frac": float(opp_frac),
            "phi_end": float(self_frac - opp_frac),
            "damage_dealt": int(self._dealt[i]),
            "damage_taken": int(self._taken[i]),
            "shots": self._shots[i].copy(),
        }

