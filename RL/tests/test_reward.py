from types import SimpleNamespace

import numpy as np
import pytest
import rloop_native as rn

from rloop_rl import ChaseFireOpponent, ConstantOpponent, RewardWeights, ScenarioSampler, TrainEnv, compute_reward
from rl_replay import empty_map_config, replay, run_recorded

M = rn.HP_SCALE
P0_WIN, P1_WIN, DRAW, RUNNING = (int(rn.MatchResult.Player0Win), int(rn.MatchResult.Player1Win),
                                 int(rn.MatchResult.Draw), int(rn.MatchResult.Running))
OOR, BLOCKED, HIT, ON_COOLDOWN = (int(rn.AttackResult.OutOfRange), int(rn.AttackResult.Blocked),
                                  int(rn.AttackResult.Hit), int(rn.AttackResult.OnCooldown))


def outputs(done, result, taken, healed, counts):
    taken = np.asarray(taken, dtype=np.int64)
    return SimpleNamespace(done=np.asarray(done, dtype=bool), result=np.asarray(result, dtype=np.int32),
                           damage_taken=taken, damage_dealt=taken[:, ::-1].copy(),
                           healed=np.asarray(healed, dtype=np.int64), attack_counts=np.asarray(counts, dtype=np.int64))


def test_every_term_on_hand_built_outputs():
    max_hp = np.array([[120 * M, 200 * M]] * 4)
    hp_before = np.array([[120 * M, 200 * M], [60 * M, 100 * M], [10 * M, 50 * M], [100 * M, 30 * M]])
    counts = np.zeros((4, 2, 6), dtype=np.int64)
    counts[0, 0, OOR] = 2
    counts[0, 0, BLOCKED] = 1
    counts[0, 0, ON_COOLDOWN] = 5  # not a wasted shot
    counts[0, 1, OOR] = 7          # opponent's shots never count
    counts[1, 1, BLOCKED] = 1      # learner is player 1 in env 1
    out = outputs(done=[False, False, True, True], result=[RUNNING, RUNNING, P1_WIN, P0_WIN],
                  taken=[[0, 20 * M], [25 * M, 0], [25 * M, 0], [0, 40 * M]],
                  healed=[[0, 0], [0, 10 * M], [0, 0], [0, 0]], counts=counts)
    side = np.array([0, 1, 0, 1])
    weights = RewardWeights(hp=0.5, terminal=1.0, wasted_shot=0.1, time=0.01)
    r = compute_reward(out, side, hp_before, max_hp, weights)

    # env 0: learner p0 deals 20 of 200; env 1: learner p1 heals 10/200, takes nothing, deals 25/120
    # env 2: learner p0 dies and loses; env 3: learner p1 dies. Damage above the remaining HP is
    # clamped by the max(0, .) guard (the Core itself never reports it).
    np.testing.assert_allclose(r.terms["hp"], [0.5 * 0.1, 0.5 * (0.05 + 25 / 120), 0.5 * (-10 / 120), 0.5 * (-30 / 200)])
    np.testing.assert_array_equal(r.terms["terminal"], [0, 0, -1, -1])
    np.testing.assert_allclose(r.terms["wasted_shot"], [-0.3, -0.1, 0, 0])
    np.testing.assert_allclose(r.terms["time"], [-0.01] * 4)
    np.testing.assert_array_equal(r.terms["draw"], [0, 0, 0, 0])
    np.testing.assert_allclose(r.reward, sum(r.terms.values()))
    np.testing.assert_array_equal(r.hp_after, [[120 * M, 180 * M], [35 * M, 110 * M], [0, 50 * M], [100 * M, 0]])


def test_default_weights():
    w = RewardWeights()
    assert (w.hp, w.terminal, w.wasted_shot, w.time, w.draw) == (0.5, 1.0, 0.0, 0.0, 0.0)


def test_draw_and_timeout_terminal_values():
    max_hp = np.array([[120 * M, 200 * M]] * 2)
    hp = np.array([[60 * M, 100 * M], [60 * M, 100 * M]])
    out = outputs(done=[True, True], result=[DRAW, P0_WIN], taken=[[0, 0], [0, 0]], healed=[[0, 0], [0, 0]],
                  counts=np.zeros((2, 2, 6)))
    r = compute_reward(out, np.array([1, 1]), hp, max_hp, RewardWeights())
    np.testing.assert_array_equal(r.terms["terminal"], [0, -1])
    np.testing.assert_array_equal(r.terms["draw"], [0, 0])


def test_draw_penalty_only_on_finished_draws_for_both_sides():
    max_hp = np.array([[120 * M, 200 * M]] * 5)
    hp = np.array([[60 * M, 100 * M]] * 5)
    # A Draw result counts only when the env is done; a running env with any result gets nothing.
    out = outputs(done=[True, True, True, True, False], result=[DRAW, DRAW, P0_WIN, P1_WIN, DRAW],
                  taken=[[0, 0]] * 5, healed=[[0, 0]] * 5, counts=np.zeros((5, 2, 6)))
    weights = RewardWeights(draw=0.25)
    r = compute_reward(out, np.array([0, 1, 0, 0, 0]), hp, max_hp, weights)
    np.testing.assert_allclose(r.terms["draw"], [-0.25, -0.25, 0, 0, 0])
    np.testing.assert_array_equal(r.terms["terminal"], [0, 0, 1, -1, 0])
    np.testing.assert_allclose(r.reward, [-0.25, -0.25, 1, -1, 0])
    # A double KO is a Draw too: both HP terms and the draw penalty apply.
    ko = outputs(done=[True], result=[DRAW], taken=[[60 * M, 100 * M]], healed=[[0, 0]], counts=np.zeros((1, 2, 6)))
    r = compute_reward(ko, np.array([0]), hp[:1], max_hp[:1], weights)
    np.testing.assert_allclose(r.reward, [0.5 * (-0.5 + 0.5) - 0.25])


def test_swapping_sides_gives_the_same_reward():
    rng = np.random.default_rng(3)
    n = 50
    max_hp = rng.integers(50, 300, size=(n, 2)) * M
    hp = (rng.uniform(0.2, 1.0, size=(n, 2)) * max_hp).astype(np.int64)
    taken = rng.integers(0, 30, size=(n, 2)) * M
    healed = rng.integers(0, 5, size=(n, 2)) * M
    counts = rng.integers(0, 4, size=(n, 2, 6))
    done = rng.integers(0, 2, size=n).astype(bool)
    result = rng.choice([P0_WIN, P1_WIN, DRAW], size=n)
    weights = RewardWeights(hp=0.5, terminal=1.0, wasted_shot=0.2, time=0.01, draw=0.3)
    a = compute_reward(outputs(done, result, taken, healed, counts), np.zeros(n, dtype=np.int64), hp, max_hp, weights)
    swapped_result = np.where(result == P0_WIN, P1_WIN, np.where(result == P1_WIN, P0_WIN, result))
    b = compute_reward(outputs(done, swapped_result, taken[:, ::-1], healed[:, ::-1], counts[:, ::-1]),
                       np.ones(n, dtype=np.int64), hp[:, ::-1], max_hp[:, ::-1], weights)
    np.testing.assert_allclose(a.reward, b.reward)


@pytest.mark.parametrize("matchup,learner,opponent,max_ticks,expected", [
    ("tank_vs_ranged", ChaseFireOpponent(), ConstantOpponent(0), None, "win"),   # learner KOs the opponent
    ("ranged_vs_tank", ConstantOpponent(0), ChaseFireOpponent(), None, "loss"),  # learner is KO'd
    ("ranged_vs_tank", ChaseFireOpponent(), ConstantOpponent(0), 300, "win"),    # timeout on HP fraction
])
def test_episode_total_matches_phi_end_and_core_hp(matchup, learner, opponent, max_ticks, expected):
    weights = RewardWeights()
    sampler = ScenarioSampler(matchup, jitter_cm=0, base_config=empty_map_config(max_ticks))
    env = TrainEnv(2, sampler, opponent, weights, repeat=6, seed=11)
    for episode in run_recorded(env, learner, n_episodes=4):
        record = episode["record"]
        assert record["result"] == expected
        side, _, steps, final = replay(episode, sampler, env.repeat)
        robots = final.robots
        phi = robots[side].hp / robots[side].max_hp - robots[1 - side].hp / robots[1 - side].max_hp
        assert record["phi_end"] == pytest.approx(phi, abs=1e-12)
        total = float(np.sum(episode["rewards"]))
        assert total == pytest.approx(np.sign(phi) * weights.terminal + weights.hp * phi, abs=1e-9)
        assert record["return"] == pytest.approx(total, abs=1e-9)
        # Per-step HP term from the Core's own HP.
        max_hp = np.array([robots[0].max_hp, robots[1].max_hp])
        prev = max_hp.copy()
        for (_, _, hp), reward in zip(steps[:-1], episode["rewards"][:-1]):
            frac = (hp - prev) / max_hp
            assert reward == pytest.approx(weights.hp * (frac[side] - frac[1 - side]), abs=1e-12)
            prev = hp
