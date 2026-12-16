import numpy as np
import pytest
import rloop_native as rn

from rloop_rl import ChaseFireOpponent, NativeTeacher, RandomOpponent, RewardWeights, ScenarioSampler, TrainEnv
from rl_replay import empty_map_config, replay, run_recorded


def short_sampler(matchup="ranged_vs_tank", max_ticks=240, empty=False):
    base = empty_map_config(max_ticks) if empty else rn.ArenaConfig()
    if not empty:
        base.max_ticks = max_ticks
    return ScenarioSampler(matchup, jitter_cm=30.0, base_config=base)


@pytest.mark.parametrize("empty", [False, True])
def test_observations_and_terminal_observations_match_an_independent_arena(empty):
    sampler = short_sampler(empty=empty)
    env = TrainEnv(3, sampler, ChaseFireOpponent(), RewardWeights(), repeat=6, seed=5)
    episodes = run_recorded(env, RandomOpponent(9), n_episodes=9)
    sides = set()
    for episode in episodes:
        side, initial, steps, final = replay(episode, sampler, env.repeat)
        sides.add(side)
        assert set(episode["learner_side"]) == {side} == {episode["record"]["learner_side"]}
        np.testing.assert_array_equal(episode["initial_probe"], initial[0])
        np.testing.assert_array_equal(episode["initial_vec"], initial[1])
        assert len(steps) == len(episode["terminal_vec"])
        for (probe, vec, _), got_probe, got_vec in zip(steps, episode["terminal_probe"], episode["terminal_vec"]):
            np.testing.assert_array_equal(got_probe, probe)
            np.testing.assert_array_equal(got_vec, vec)
        assert final.result not in (rn.MatchResult.Running, rn.MatchResult.NotStarted)
        assert episode["record"]["ticks"] == final.tick
    assert sides == {0, 1}


def test_finished_envs_are_reset_and_continue():
    env = TrainEnv(2, short_sampler(max_ticks=60), RandomOpponent(1), repeat=6, seed=3)
    probe, vec = env.reset()
    learner = RandomOpponent(2)
    time_index = rn.observation_spec()["vec_names"].index("time_remaining")
    for step in range(25):
        probe, vec, reward, done, info = env.step(learner.act(probe, vec))
        assert done.all() == ((step + 1) % 10 == 0)  # 60 ticks / repeat 6 = 10 decisions per episode
        if done.any():
            # Terminal observation is the end of the old episode; the returned one starts the next.
            np.testing.assert_array_equal(info["terminal_vec"][done, time_index], 0.0)
            np.testing.assert_array_equal(vec[done, time_index], 1.0)
            assert [r["env"] for r in info["episodes"]] == [0, 1]
    np.testing.assert_array_equal(env.episode_counts, [2, 2])


def run_trace(n_envs, num_threads, seed, steps=120):
    env = TrainEnv(n_envs, short_sampler(empty=True), ChaseFireOpponent(), RewardWeights(time=0.001),
                   repeat=6, num_threads=num_threads, seed=seed)
    probe, vec = env.reset()
    learner = RandomOpponent(seed)
    trace = [probe.copy(), vec.copy()]
    episodes = []
    for _ in range(steps):
        probe, vec, reward, done, info = env.step(learner.act(probe, vec))
        trace += [probe.copy(), vec.copy(), reward.copy(), done.copy(), info["joint_actions"].copy()]
        episodes += [{k: v for k, v in e.items() if k != "shots"} for e in info["episodes"]]
    return trace, episodes


def test_same_seed_same_trajectory_independent_of_threads():
    a_trace, a_eps = run_trace(6, 1, seed=7)
    b_trace, b_eps = run_trace(6, 3, seed=7)
    assert a_eps == b_eps and len(a_eps) > 0
    for x, y in zip(a_trace, b_trace):
        np.testing.assert_array_equal(x, y)
    c_trace, _ = run_trace(6, 1, seed=8)
    assert any(not np.array_equal(x, y) for x, y in zip(a_trace, c_trace))


def test_invalid_use_is_rejected():
    env = TrainEnv(2, short_sampler(), RandomOpponent(0))
    with pytest.raises(RuntimeError):
        env.step(np.zeros(2, dtype=np.int64))
    env.reset()
    with pytest.raises(ValueError):
        env.step(np.zeros(3, dtype=np.int64))
    with pytest.raises(ValueError):
        env.step(np.zeros(2, dtype=np.float32))
    with pytest.raises(ValueError):
        env.step(np.array([0, 18]))
    with pytest.raises(ValueError):
        TrainEnv(0, short_sampler(), RandomOpponent(0))


@pytest.mark.parametrize("empty", [False, True])
def test_native_teacher_opponent_matches_an_arena_replay(empty):
    sampler = short_sampler(max_ticks=600, empty=empty)
    env = TrainEnv(3, sampler, NativeTeacher(), RewardWeights(), repeat=6, seed=11)
    episodes = run_recorded(env, RandomOpponent(4), n_episodes=9)
    sides, results, later = set(), set(), 0
    for episode in episodes:
        side, initial, steps, final = replay(episode, sampler, env.repeat, native_opponent=True)
        sides.add(side)
        results.add(episode["record"]["result"])
        later += episode["record"]["episode"] > 0  # started by an auto-reset
        assert all(int(joint[1 - side]) == -1 for joint in episode["joint_actions"])
        np.testing.assert_array_equal(episode["initial_vec"], initial[1])
        for (probe, vec, _), got_probe, got_vec in zip(steps, episode["terminal_probe"], episode["terminal_vec"]):
            np.testing.assert_array_equal(got_probe, probe)
            np.testing.assert_array_equal(got_vec, vec)
        assert episode["record"]["ticks"] == final.tick
    assert sides == {0, 1} and later >= 3 and "loss" in results


class _ResetSpy:
    """Forwards to a VecArena and records the configs of every reset_envs call by env index."""

    def __init__(self, vec):
        self._vec, self.configs = vec, {}

    def reset_envs(self, indices, seeds, configs, controllers=None):
        self.configs.update({int(i): c for i, c in zip(indices, configs)})
        return self._vec.reset_envs(indices, seeds, configs, controllers)

    def __getattr__(self, name):
        return getattr(self._vec, name)


def test_opponent_stats_override_the_opponent_role_in_its_envs_only():
    from rloop_rl import ConstantOpponent, OpponentPool
    pool = OpponentPool({"plain": NativeTeacher(), "slow": NativeTeacher(), "idle": ConstantOpponent(0)},
                        [(0, {"plain": 1, "slow": 1, "idle": 1})])
    sampler = short_sampler("scout_vs_tank", max_ticks=60)
    env = TrainEnv(6, sampler, pool, RewardWeights(), repeat=6, seed=3,
                   opponent_stats={"slow": {"cooldown_ms": 2400, "attack_damage": 1}})
    spy = env._vec = _ResetSpy(env._vec)
    env.reset()
    default = rn.ArenaConfig().robot_types
    tank, scout = int(rn.RobotType.Tank), int(rn.RobotType.Scout)
    names = [str(env.opponent_names[k]) for k in env.opponent_index]
    assert sorted(set(names)) == ["idle", "plain", "slow"]
    for i, name in enumerate(names):
        types = spy.configs[i].robot_types
        expect = (2400, 1) if name == "slow" else (default[tank].cooldown_ms, default[tank].attack_damage)
        assert (types[tank].cooldown_ms, types[tank].attack_damage) == expect
        assert types[scout].cooldown_ms == default[scout].cooldown_ms
    for _ in range(12):  # auto-resets keep applying the override
        env.step(np.zeros(6, dtype=np.int64))
    assert all(spy.configs[i].robot_types[tank].cooldown_ms == (2400 if names[i] == "slow" else default[tank].cooldown_ms)
               for i in range(6))
    with pytest.raises(ValueError):
        TrainEnv(2, sampler, pool, opponent_stats={"nobody": {"cooldown_ms": 1}})
