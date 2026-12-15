"""Teacher demonstrations for DQN training (DQfD-style), NumPy only.

``collect_demos`` plays the learner role with its native rule-based teacher against the
opponents of a pool and records what the learner would have seen and done. The teacher decides
only every ``repeat`` ticks and holds its action in between, exactly like a learner whose
decisions are repeated ``repeat`` times, so every recorded action is one the network can take.
The opponent plays as in ``TrainEnv``: a native teacher decides every tick, a Python policy every
``repeat`` ticks from its own observation. Observations come from the C++ ``buildObservation``
through ``Arena.observe``.

The reward is not fixed at collection time: each decision stores the unweighted reward terms of
``compute_reward`` (``TERMS``), so a training run turns them into rewards with its own weights.

``DemoBuffer`` holds the n-step transitions of a demonstration set (same n-step returns as
``ReplayBuffer``: windows never cross an episode end, every episode end is terminal), optionally
with their mirror images, and samples them with a mask of the transitions taken from episodes
the teacher won.
"""
import json
import os
from dataclasses import dataclass, field
from typing import Any, Callable, Dict, List, Mapping, Optional, Sequence

import numpy as np
import rloop_native as rn

from .env import episode_seed
from .match_runner import ATTACK_RESULTS
from .mirror import mirror_actions, mirror_probe, mirror_vec
from .opponent_pool import largest_remainder
from .opponents import NativeTeacher
from .policy_specs import make_policy
from .reward import RewardWeights, compute_reward, outcome
from .scenarios import ScenarioSampler, apply_role_stats, config_to_dict, parse_matchup

FORMAT = "rloop_demos"
FORMAT_VERSION = 1
TERMS = ("hp", "terminal", "wasted_shot", "time", "draw")
_UNIT_WEIGHTS = RewardWeights(hp=1.0, terminal=1.0, wasted_shot=1.0, time=1.0, draw=1.0)
_ADVANCED = int(rn.StepStatus.Advanced)
_RUNNING = int(rn.MatchResult.Running)
_ATTACK = rn.EventKind.Attack
_HEALED = rn.EventKind.Healed
_RESULT_NAMES = {1: "win", -1: "loss", 0: "draw"}


def term_weights(weights: RewardWeights) -> np.ndarray:
    """float64 [len(TERMS)]: reward = terms @ term_weights(weights)."""
    return np.array([getattr(weights, t) for t in TERMS], dtype=np.float64)


def pack(probe: np.ndarray) -> np.ndarray:
    """bool [B, ...] -> uint8 [B, ceil(cells / 8)] (same layout as the replay buffer)."""
    probe = np.asarray(probe, dtype=bool)
    return np.packbits(probe.reshape(len(probe), -1), axis=1)


def unpack(packed: np.ndarray, shape) -> np.ndarray:
    cells = int(np.prod(shape))
    return np.unpackbits(packed, axis=1, count=cells).astype(bool).reshape((len(packed),) + tuple(shape))


class _CallStats:
    """The VecOutputs fields compute_reward reads, for one env and one decision."""

    def __init__(self):
        self.damage_taken = np.zeros((1, 2), dtype=np.int64)
        self.healed = np.zeros((1, 2), dtype=np.int64)
        self.attack_counts = np.zeros((1, 2, len(ATTACK_RESULTS)), dtype=np.int64)
        self.result = np.full(1, _RUNNING, dtype=np.int64)
        self.done = np.zeros(1, dtype=bool)


def play_episode(config: "rn.ArenaConfig", seed: int, learner_side: int, opponent, repeat: int) -> Dict[str, Any]:
    """One match of the learner role's native teacher (deciding every ``repeat`` ticks) against
    ``opponent`` (``NativeTeacher`` or a Policy). Returns the learner's observations (T + 1),
    actions (T), unweighted reward terms (T x len(TERMS)) and the result (+1 / -1 / 0)."""
    side, other = int(learner_side), 1 - int(learner_side)
    arena = rn.Arena()
    arena.reset(seed, config)
    teacher = rn.Teacher(config, side)
    opponent_teacher = rn.Teacher(config, other) if isinstance(opponent, NativeTeacher) else None
    max_hp = np.array([[config.robot_types[int(r.type)].max_hp for r in config.map.robots]], dtype=np.int64)
    hp = max_hp.copy()
    sides = np.array([side])
    probe, vec = arena.observe(side)
    probes, vecs, actions, terms = [probe], [vec], [], []
    joint = [0, 0]
    while not arena.is_terminal():
        joint[side] = int(teacher.action(arena.state()))
        if opponent_teacher is None:
            op, ov = arena.observe(other)
            joint[other] = int(np.asarray(opponent.act(op[None], ov[None]))[0])
        stats = _CallStats()
        for _ in range(repeat):
            if opponent_teacher is not None:
                joint[other] = int(opponent_teacher.action(arena.state()))
            step = arena.step(joint[0], joint[1])
            if int(step.status) != _ADVANCED:
                break
            for e in step.events:
                if e.player > 1:
                    continue
                if e.kind == _ATTACK:
                    stats.attack_counts[0, e.player, int(e.result_code)] += 1
                    stats.damage_taken[0, 1 - e.player] += e.actual_damage
                elif e.kind == _HEALED:
                    stats.healed[0, e.player] += e.healed
            if int(step.state.result) != _RUNNING:
                break
        stats.result[0] = int(arena.state().result)
        stats.done[0] = stats.result[0] != _RUNNING
        reward = compute_reward(stats, sides, hp, max_hp, _UNIT_WEIGHTS)
        hp = reward.hp_after
        actions.append(joint[side])
        terms.append([float(reward.terms[t][0]) for t in TERMS])
        probe, vec = arena.observe(side)
        probes.append(probe)
        vecs.append(vec)
    result = int(outcome(np.array([int(arena.state().result)]), np.ones(1, dtype=bool), sides)[0])
    return {"probe": np.stack(probes), "vec": np.stack(vecs).astype(np.float32),
            "action": np.array(actions, dtype=np.int64), "terms": np.array(terms, dtype=np.float64).reshape(-1, len(TERMS)),
            "result": result, "ticks": int(arena.state().tick)}


@dataclass
class Demos:
    """A demonstration set. Observations are stored per episode as T + 1 rows (the last one is
    the final observation); ``ep_obs_start`` / ``ep_step_start`` index the first observation row
    and the first decision of each episode."""
    obs_probe: np.ndarray       # uint8 [S, packed]
    obs_vec: np.ndarray         # float32 [S, vec]
    action: np.ndarray          # int64 [M]
    terms: np.ndarray           # float64 [M, len(TERMS)]
    ep_obs_start: np.ndarray    # int64 [E]
    ep_step_start: np.ndarray   # int64 [E]
    ep_len: np.ndarray          # int64 [E] decisions
    ep_opponent: np.ndarray     # int64 [E] index into meta["opponents"]
    ep_result: np.ndarray       # int64 [E] +1 teacher win, -1 loss, 0 draw
    ep_seed: np.ndarray         # uint64 [E]
    ep_side: np.ndarray         # int64 [E] learner side
    meta: Dict[str, Any] = field(default_factory=dict)

    @property
    def decisions(self) -> int:
        return int(len(self.action))

    @property
    def episodes(self) -> int:
        return int(len(self.ep_len))


def collect_demos(matchup: str, opponents: Mapping[str, str], shares: Mapping[str, float], decisions: int, *,
                  role_stats: Optional[Mapping[str, Mapping[str, int]]] = None, seed: int = 100_000, repeat: int = 6,
                  jitter_cm: float = 30.0, spawn: str = "fixed", min_spawn_distance_cm: float = 300.0,
                  random_spawn_prob: float = 0.5, base_config: Optional["rn.ArenaConfig"] = None,
                  progress: Optional[Callable[[str, int, int], None]] = None) -> Demos:
    """Demonstrations of the native teacher of ``matchup``'s first role against ``opponents``
    ({name: policy spec}). ``shares`` ({name: positive weight}, one per opponent) splits
    ``decisions`` between the opponents (largest remainder); each opponent's episodes are played
    until its share is reached, so an opponent gets at most one episode more than its share.
    Episode k of opponent i uses seed ``episode_seed(seed, i, k)`` and the sampler's side and
    spawn for it; ``role_stats`` overrides the opponent role's stats per opponent name."""
    if decisions < 1 or repeat < 1:
        raise ValueError("decisions and repeat must be at least 1")
    names = list(opponents)
    if not names or set(shares) != set(names) or not all(float(shares[n]) > 0 for n in names):
        raise ValueError(f"shares must give a positive weight to each opponent {names}, got {dict(shares)}")
    unknown = sorted(set(role_stats or {}) - set(names))
    if unknown:
        raise ValueError(f"role_stats names {unknown} are not opponents {names}")
    _, opponent_role = parse_matchup(matchup)
    targets = largest_remainder([float(shares[n]) for n in names], int(decisions))
    sampler = ScenarioSampler(matchup, jitter_cm, base_config=base_config, spawn=spawn,
                              min_spawn_distance_cm=min_spawn_distance_cm, random_spawn_prob=random_spawn_prob)
    episodes: List[Dict[str, Any]] = []
    per_opponent = {}
    for i, name in enumerate(names):
        opponent = make_policy(opponents[name], repeat)
        stats = dict((role_stats or {}).get(name, {}))
        collected, k, counts = 0, 0, {"win": 0, "loss": 0, "draw": 0}
        while collected < targets[i]:
            s = episode_seed(seed, i, k)
            scenario = sampler.sample(s)
            if stats:
                apply_role_stats(scenario.config, opponent_role, stats)
            ep = play_episode(scenario.config, s, scenario.learner_side, opponent, repeat)
            ep.update(opponent=i, seed=s, side=int(scenario.learner_side))
            episodes.append(ep)
            collected += len(ep["action"])
            counts[_RESULT_NAMES[ep["result"]]] += 1
            k += 1
            if progress is not None:
                progress(name, collected, int(targets[i]))
        per_opponent[name] = {"spec": opponents[name], "stats": stats, "share": float(shares[name]),
                              "target_decisions": int(targets[i]), "decisions": collected, "episodes": k, **counts}

    lens = np.array([len(e["action"]) for e in episodes], dtype=np.int64)
    meta = {
        "format": FORMAT, "format_version": FORMAT_VERSION, "matchup": matchup, "repeat": int(repeat),
        "teacher": "native teacher of the learner role, one decision every repeat ticks (held)",
        "opponents": names, "per_opponent": per_opponent, "decisions": int(lens.sum()), "episodes": len(episodes),
        "seed": int(seed), "spawn": {"spawn": spawn, "jitter_cm": float(jitter_cm),
                                     "min_spawn_distance_cm": float(min_spawn_distance_cm),
                                     "random_spawn_prob": float(random_spawn_prob)},
        "terms": list(TERMS), "arena": config_to_dict(sampler.base_config),
        "observation": {k: int(v) for k, v in rn.observation_spec().items() if k in ("schema_version", "fingerprint")},
        "action": {k: int(v) for k, v in rn.action_spec().items() if k in ("schema_version", "num_actions")},
    }
    return Demos(
        obs_probe=pack(np.concatenate([e["probe"] for e in episodes])),
        obs_vec=np.concatenate([e["vec"] for e in episodes]),
        action=np.concatenate([e["action"] for e in episodes]),
        terms=np.concatenate([e["terms"] for e in episodes]),
        ep_obs_start=np.concatenate([[0], np.cumsum(lens + 1)[:-1]]).astype(np.int64),
        ep_step_start=np.concatenate([[0], np.cumsum(lens)[:-1]]).astype(np.int64),
        ep_len=lens,
        ep_opponent=np.array([e["opponent"] for e in episodes], dtype=np.int64),
        ep_result=np.array([e["result"] for e in episodes], dtype=np.int64),
        ep_seed=np.array([e["seed"] for e in episodes], dtype=np.uint64),
        ep_side=np.array([e["side"] for e in episodes], dtype=np.int64),
        meta=meta)


_ARRAYS = ("obs_probe", "obs_vec", "action", "terms", "ep_obs_start", "ep_step_start", "ep_len", "ep_opponent",
           "ep_result", "ep_seed", "ep_side")


def save_demos(demos: Demos, directory: str) -> None:
    """Writes ``demos.npz`` (arrays) and ``meta.json`` into ``directory`` (created)."""
    os.makedirs(directory, exist_ok=True)
    np.savez_compressed(os.path.join(directory, "demos.npz"), **{k: getattr(demos, k) for k in _ARRAYS})
    with open(os.path.join(directory, "meta.json"), "w", encoding="utf-8") as f:
        json.dump(demos.meta, f, indent=1)


def load_demos(directory: str) -> Demos:
    with open(os.path.join(directory, "meta.json"), encoding="utf-8") as f:
        meta = json.load(f)
    if meta.get("format") != FORMAT or meta.get("format_version") != FORMAT_VERSION:
        raise ValueError(f"{directory} is not a {FORMAT} v{FORMAT_VERSION} demonstration set")
    with np.load(os.path.join(directory, "demos.npz")) as data:
        return Demos(**{k: data[k] for k in _ARRAYS}, meta=meta)


def check_demos(demos: Demos, matchup: str, repeat: int) -> None:
    """Refuses demonstrations of another matchup, repeat, observation or action schema."""
    obs, act = rn.observation_spec(), rn.action_spec()
    problems = []
    if demos.meta.get("matchup") != matchup:
        problems.append(f"matchup {demos.meta.get('matchup')!r} (training {matchup!r})")
    if demos.meta.get("repeat") != repeat:
        problems.append(f"repeat {demos.meta.get('repeat')} (training {repeat})")
    if demos.meta.get("observation") != {"schema_version": int(obs["schema_version"]),
                                         "fingerprint": int(obs["fingerprint"])}:
        problems.append("observation schema")
    if demos.meta.get("action") != {"schema_version": int(act["schema_version"]),
                                    "num_actions": int(act["num_actions"])}:
        problems.append("action schema")
    if problems:
        raise ValueError("demonstrations do not match this training: " + ", ".join(problems))


def nstep_indices(ep_len: int, n_step: int, gamma: float, rewards: np.ndarray):
    """n-step transitions of one finished episode of ``ep_len`` decisions, as ReplayBuffer stores
    them: (return, discount, offset of the next observation) per decision t. A window of n steps
    that ends before the last decision bootstraps from observation t + n with gamma^n; the
    others are cut at the episode end, with discount 0 and the final observation."""
    t = np.arange(ep_len)
    powers = gamma ** np.arange(n_step, dtype=np.float64)
    padded = np.concatenate([rewards, np.zeros(n_step)])
    ret = np.stack([padded[t + j] for j in range(n_step)], axis=1) @ powers
    full = t + n_step < ep_len
    discount = np.where(full, gamma ** n_step, 0.0)
    nxt = np.where(full, t + n_step, ep_len)
    return ret, discount, nxt


class DemoBuffer:
    """Fixed n-step transitions of a demonstration set. With ``mirror`` it also holds their
    mirror images about x = 0 (as --mirror stores learner transitions). ``sample`` returns the
    ReplayBuffer batch keys plus ``margin_mask`` (1.0 for transitions of episodes the teacher won)."""

    def __init__(self, demos: Demos, weights: RewardWeights, n_step: int, gamma: float, mirror: bool,
                 probe_shape: Sequence[int] = (2, 25, 25)):
        self.probe_shape = tuple(probe_shape)
        w = term_weights(weights)
        obs, nxt, ret, disc, won = [], [], [], [], []
        for e in range(demos.episodes):
            T, s0, o0 = int(demos.ep_len[e]), int(demos.ep_step_start[e]), int(demos.ep_obs_start[e])
            rewards = demos.terms[s0:s0 + T] @ w
            r, d, n = nstep_indices(T, n_step, gamma, rewards)
            obs.append(o0 + np.arange(T))
            nxt.append(o0 + n)
            ret.append(r)
            disc.append(d)
            won.append(np.full(T, 1.0 if demos.ep_result[e] > 0 else 0.0))
        self.obs_index = np.concatenate(obs)
        self.next_index = np.concatenate(nxt)
        self.reward = np.concatenate(ret).astype(np.float32)
        self.discount = np.concatenate(disc).astype(np.float32)
        self.margin_mask = np.concatenate(won).astype(np.float32)
        self.probes = [demos.obs_probe]
        self.vecs = [demos.obs_vec]
        self.actions = [demos.action]
        if mirror:
            chunks = [pack(mirror_probe(unpack(demos.obs_probe[i:i + 65536], self.probe_shape)))
                      for i in range(0, len(demos.obs_probe), 65536)]
            self.probes.append(np.concatenate(chunks))
            self.vecs.append(mirror_vec(demos.obs_vec))
            self.actions.append(mirror_actions(demos.action))
        self.base = len(self.obs_index)
        self.size = self.base * len(self.probes)

    def sample(self, batch_size: int, rng: np.random.Generator) -> Dict[str, np.ndarray]:
        """Uniform sample with replacement over all transitions (and mirror images)."""
        idx = rng.integers(0, self.size, size=batch_size)
        view, i = idx // self.base, idx % self.base
        probe = np.empty((batch_size, self.probes[0].shape[1]), dtype=np.uint8)
        next_probe = np.empty_like(probe)
        vec = np.empty((batch_size, self.vecs[0].shape[1]), dtype=np.float32)
        next_vec = np.empty_like(vec)
        action = np.empty(batch_size, dtype=np.int64)
        for v in range(len(self.probes)):
            sel = view == v
            o, n = self.obs_index[i[sel]], self.next_index[i[sel]]
            probe[sel], vec[sel] = self.probes[v][o], self.vecs[v][o]
            next_probe[sel], next_vec[sel] = self.probes[v][n], self.vecs[v][n]
            action[sel] = self.actions[v][i[sel]]
        return {
            "probe": unpack(probe, self.probe_shape),
            "vec": vec,
            "action": action,
            "reward": self.reward[i],
            "discount": self.discount[i],
            "next_probe": unpack(next_probe, self.probe_shape),
            "next_vec": next_vec,
            "margin_mask": self.margin_mask[i],
        }
