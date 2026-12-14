import numpy as np
import pytest
import rloop_native as rn

from rloop_rl import ChaseFireOpponent, ConstantOpponent, GuardOpponent, RandomOpponent, make_policy

NAMES = rn.observation_spec()["vec_names"]
MOVES = ("stop", "N", "NE", "E", "SE", "S", "SW", "W", "NW")


def observation(rel_x, rel_y, dist_over_own_range, los=1.0):
    vec = np.zeros((1, 16), dtype=np.float32)
    vec[0, NAMES.index("rel_x")] = rel_x
    vec[0, NAMES.index("rel_y")] = rel_y
    vec[0, NAMES.index("dist_over_own_range")] = dist_over_own_range
    vec[0, NAMES.index("los_multiplier")] = los
    return np.zeros((1, 2, 25, 25), dtype=bool), vec


@pytest.mark.parametrize("rel,move", [
    ((1, 0), "E"), ((1, 1), "NE"), ((0, 1), "N"), ((-1, 1), "NW"), ((-1, 0), "W"),
    ((-1, -1), "SW"), ((0, -1), "S"), ((1, -1), "SE"), ((1, 0.3), "E"), ((0.3, 1), "N"), ((0, 0), "stop"),
])
def test_chase_fire_moves_toward_the_opponent(rel, move):
    action = int(ChaseFireOpponent().act(*observation(rel[0], rel[1], 2.0))[0])
    assert MOVES[action // 2] == move and action % 2 == 0


def test_chase_fire_fires_only_within_range():
    opponent = ChaseFireOpponent()
    assert opponent.act(*observation(0.5, 0, 1.0))[0] % 2 == 1
    assert opponent.act(*observation(0.5, 0, 0.5))[0] % 2 == 1
    assert opponent.act(*observation(0.5, 0, 1.01))[0] % 2 == 0


def test_baseline_actions_are_valid():
    probe = np.zeros((64, 2, 25, 25), dtype=bool)
    vec = np.random.default_rng(0).uniform(-3, 3, size=(64, 16)).astype(np.float32)
    for opponent in (RandomOpponent(1), ConstantOpponent(0), ConstantOpponent(17), ChaseFireOpponent(), GuardOpponent()):
        actions = opponent.act(probe, vec)
        assert actions.shape == (64,) and actions.dtype == np.int64
        assert actions.min() >= 0 and actions.max() < rn.NUM_ACTIONS
    assert len(set(RandomOpponent(1).act(probe, vec).tolist())) > 5
    np.testing.assert_array_equal(RandomOpponent(4).act(probe, vec), RandomOpponent(4).act(probe, vec))
    with pytest.raises(ValueError):
        ConstantOpponent(18)


@pytest.mark.parametrize("dist,los,fires", [
    (0.5, 1.0, True), (1.0, 1.0, True), (1.0, 0.25, True), (1.01, 1.0, False), (0.5, 0.0, False), (3.0, 0.0, False),
])
def test_guard_stays_and_fires_only_in_range_with_line_of_sight(dist, los, fires):
    action = int(GuardOpponent().act(*observation(0.5, 0.2, dist, los))[0])
    assert action // 2 == 0 and bool(action % 2) == fires
    assert isinstance(make_policy("guard"), GuardOpponent)
    with pytest.raises(ValueError):
        make_policy("guard:1")


def test_guard_rarely_wastes_a_shot_and_regenerates_unlike_constant_fire():
    """Against the Scout teacher (which closes in and retreats) the guard almost never fires
    out of range or into cover and heals between engagements; constant:1 wastes most shots and,
    since every shot resets its out-of-combat timer, never heals."""
    from rloop_rl import NativeTeacher, run_matches
    guard = run_matches(NativeTeacher(), GuardOpponent(), "scout_vs_tank", range(8))
    assert guard.summary["b"]["fired"] > 50 and guard.summary["b"]["wasted_rate"] < 0.05
    assert sum(r["b"]["healed"] for r in guard.records) > 0
    turret = run_matches(NativeTeacher(), ConstantOpponent(1), "scout_vs_tank", range(8))
    assert turret.summary["b"]["wasted_rate"] > 0.5
    assert sum(r["b"]["healed"] for r in turret.records) == 0
    idle = run_matches(ConstantOpponent(0), GuardOpponent(), "scout_vs_tank", range(2))
    assert idle.summary["b"]["fired"] == 0  # a target that never comes close draws no shot
