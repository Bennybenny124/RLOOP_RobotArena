"""Opponent pool: largest-remainder slot counts, interleaving, phase switches at the next reset,
mixed Python/teacher envs against an rn.Arena replay, thread independence and opponent names."""
import numpy as np
import pytest
import rloop_native as rn

from rl_replay import replay, run_recorded
from rloop_rl import (ChaseFireOpponent, ConstantOpponent, NativeTeacher, OpponentPool, RandomOpponent,
                      RewardWeights, ScenarioSampler, TrainEnv)
from rloop_rl.opponent_pool import interleave, largest_remainder

NAMES = ("teacher", "chase_fire", "random", "idle")
PHASE1 = {"teacher": 0.25, "chase_fire": 0.25, "random": 0.25, "idle": 0.25}
PHASE2 = {"teacher": 0.5, "chase_fire": 0.2, "random": 0.15, "idle": 0.15}


def default_pool(switch_at=1_000_000, random_seed=3):
    opponents = {"teacher": NativeTeacher(), "chase_fire": ChaseFireOpponent(),
                 "random": RandomOpponent(random_seed), "idle": ConstantOpponent(0)}
    return OpponentPool(opponents, [(0, PHASE1), (switch_at, PHASE2)])


def sampler(max_ticks=240):
    base = rn.ArenaConfig()
    base.max_ticks = max_ticks
    return ScenarioSampler("ranged_vs_tank", jitter_cm=30.0, base_config=base)


def test_largest_remainder_counts():
    np.testing.assert_array_equal(largest_remainder([0.25] * 4, 64), [16, 16, 16, 16])
    # 32, 12.8, 9.6, 9.6: the two left-over slots go to 0.8, then to the earlier of the 0.6 ties.
    np.testing.assert_array_equal(largest_remainder([0.5, 0.2, 0.15, 0.15], 64), [32, 13, 10, 9])
    np.testing.assert_array_equal(largest_remainder([0.25] * 4, 3), [1, 1, 1, 0])
    np.testing.assert_array_equal(largest_remainder([1, 3], 4), [1, 3])  # weights need not sum to 1
    np.testing.assert_array_equal(largest_remainder([0, 1, 0], 5), [0, 5, 0])
    pool = default_pool()
    np.testing.assert_array_equal(pool.counts(1, 64), [32, 13, 10, 9])
    np.testing.assert_array_equal(pool.counts(0, 7), [2, 2, 2, 1])


@pytest.mark.parametrize("counts", [[16, 16, 16, 16], [32, 13, 10, 9], [4, 2, 1, 1], [0, 5, 0, 2], [1, 1, 1, 0]])
def test_interleave_keeps_every_prefix_proportional(counts):
    slots = interleave(counts)
    total = sum(counts)
    np.testing.assert_array_equal(np.bincount(slots, minlength=len(counts)), counts)
    seen = np.zeros(len(counts), dtype=np.int64)
    for i, k in enumerate(slots):
        seen[k] += 1
        # |assigned - counts * (i + 1) / total| < 1 for every opponent and every prefix.
        assert np.all(np.abs(seen * total - np.asarray(counts) * (i + 1)) < total)


def test_interleaved_slots_of_the_default_schedule():
    pool = default_pool()
    np.testing.assert_array_equal(pool.slots(0, 64), np.tile([0, 1, 2, 3], 16))
    phase2 = pool.slots(1, 64)
    assert phase2[:8].tolist() == [0, 1, 0, 2, 3, 0, 0, 1]  # hand-computed deficits
    # The teacher envs spread evenly over contiguous thread blocks.
    for block in np.array_split(phase2, 4):
        assert (block == 0).sum() == 8
    assert pool.slots(1, 64) is phase2  # cached
    with pytest.raises(ValueError):
        phase2[0] = 1


def test_phase_lookup():
    pool = OpponentPool({"a": ConstantOpponent(0), "b": ConstantOpponent(1)},
                        [(0, {"a": 1}), (100, {"b": 1}), (250, {"a": 1, "b": 1})])
    assert [pool.phase_at(d) for d in (0, 99, 100, 249, 250, 10**9)] == [0, 0, 1, 1, 2, 2]
    assert not pool.has_teacher and default_pool().has_teacher
    assert pool.describe()["schedule"][2] == [250, {"a": 0.5, "b": 0.5}]


@pytest.mark.parametrize("opponents,schedule", [
    ({}, [(0, {})]),
    ({"a": ConstantOpponent(0)}, []),
    ({"a": ConstantOpponent(0)}, [(1, {"a": 1})]),                       # does not start at 0
    ({"a": ConstantOpponent(0)}, [(0, {"a": 1}), (0, {"a": 1})]),         # not increasing
    ({"a": ConstantOpponent(0)}, [(0, {"b": 1})]),                       # unknown name
    ({"a": ConstantOpponent(0)}, [(0, {"a": -1})]),
    ({"a": ConstantOpponent(0)}, [(0, {"a": 0})]),
    ({"a": ConstantOpponent(0)}, [(0, {"a": float("nan")})]),
    ({"a": ConstantOpponent(0)}, [(0.5, {"a": 1})]),
    ({"": ConstantOpponent(0)}, [(0, {"": 1})]),
])
def test_invalid_pools_are_rejected(opponents, schedule):
    with pytest.raises(ValueError):
        OpponentPool(opponents, schedule)


def test_opponent_without_act_is_rejected():
    with pytest.raises(TypeError):
        OpponentPool({"a": object()}, [(0, {"a": 1})])


def test_phase_switch_takes_effect_at_the_next_reset():
    # 60 ticks / repeat 6 = 10 decisions per episode; 2 envs = 2 decisions per step. The switch
    # at decision 10 falls inside episode 0, which keeps opponent "a" until it ends.
    pool = OpponentPool({"a": ConstantOpponent(0), "b": ConstantOpponent(4)}, [(0, {"a": 1}), (10, {"b": 1})])
    env = TrainEnv(2, sampler(max_ticks=60), pool, repeat=6, seed=1)
    probe, vec = env.reset()
    for step in range(1, 31):
        assert env.phase == (0 if env.decisions < 10 else 1)
        probe, vec, reward, done, info = env.step(np.zeros(2, dtype=np.int64))
        expected = "a" if step <= 10 else "b"
        assert info["opponent"].tolist() == [expected] * 2
        opp = info["joint_actions"][[0, 1], 1 - info["learner_side"]]
        np.testing.assert_array_equal(opp, 0 if expected == "a" else 4)
        assert [e["opponent"] for e in info["episodes"]] == ([expected] * 2 if step % 10 == 0 else [])
    assert env.decisions == 60
    env.reset()  # restarts the decision count, back to phase 0
    assert env.decisions == 0 and env.phase == 0
    assert env.step(np.zeros(2, dtype=np.int64))[4]["opponent"].tolist() == ["a", "a"]


def test_mixed_pool_matches_an_arena_replay():
    n_envs, switch_at = 8, 8 * 25
    pool = default_pool(switch_at=switch_at)
    env = TrainEnv(n_envs, sampler(), pool, RewardWeights(), repeat=6, seed=17)
    episodes = run_recorded(env, RandomOpponent(5), n_episodes=40)
    seen, crossed, sides = set(), 0, set()
    for episode in episodes:
        record = episode["record"]
        name = record["opponent"]
        phase = pool.phase_at(episode["start_decisions"])
        assert name == NAMES[pool.slots(phase, n_envs)[record["env"]]]
        assert set(episode["opponent"]) == {name}
        crossed += phase == 0 and episode["start_decisions"] + n_envs * len(episode["rewards"]) > switch_at
        seen.add((phase, name))
        teacher = name == "teacher"
        side, initial, steps, final = replay(episode, env.sampler, env.repeat, native_opponent=teacher)
        sides.add(side)
        assert all((int(j[1 - side]) == -1) == teacher for j in episode["joint_actions"])
        np.testing.assert_array_equal(episode["initial_probe"], initial[0])
        np.testing.assert_array_equal(episode["initial_vec"], initial[1])
        assert len(steps) == len(episode["terminal_vec"])
        for (probe, vec, _), got_probe, got_vec in zip(steps, episode["terminal_probe"], episode["terminal_vec"]):
            np.testing.assert_array_equal(got_probe, probe)
            np.testing.assert_array_equal(got_vec, vec)
        assert record["ticks"] == final.tick
    assert {name for _, name in seen} == set(NAMES) and {p for p, _ in seen} == {0, 1}
    assert crossed > 0 and sides == {0, 1}


def run_trace(num_threads, steps=90):
    env = TrainEnv(8, sampler(), default_pool(switch_at=8 * 30), RewardWeights(time=0.001),
                   repeat=6, num_threads=num_threads, seed=9)
    probe, vec = env.reset()
    learner = RandomOpponent(4)
    trace = [probe.copy(), vec.copy()]
    episodes = []
    for _ in range(steps):
        probe, vec, reward, done, info = env.step(learner.act(probe, vec))
        trace += [probe.copy(), vec.copy(), reward.copy(), done.copy(), info["joint_actions"].copy(),
                  info["opponent"].copy()]
        episodes += [{k: v for k, v in e.items() if k != "shots"} for e in info["episodes"]]
    return trace, episodes


def test_pool_results_are_independent_of_threads():
    a_trace, a_eps = run_trace(1)
    b_trace, b_eps = run_trace(3)
    assert a_eps == b_eps and {e["opponent"] for e in a_eps} == set(NAMES)
    for x, y in zip(a_trace, b_trace):
        np.testing.assert_array_equal(x, y)


def test_single_opponent_is_a_one_entry_pool():
    def trace(opponent):
        env = TrainEnv(4, sampler(max_ticks=120), opponent, repeat=6, seed=2)
        probe, vec = env.reset()
        out = []
        for _ in range(30):
            probe, vec, reward, done, info = env.step(np.full(4, 3, dtype=np.int64))
            out += [vec.copy(), reward.copy(), info["joint_actions"].copy(), info["opponent"].copy()]
        return out
    plain = trace(RandomOpponent(6))
    pooled = trace(OpponentPool.single(RandomOpponent(6)))
    for x, y in zip(plain, pooled):
        np.testing.assert_array_equal(x, y)
    assert plain[3].tolist() == ["opponent"] * 4
