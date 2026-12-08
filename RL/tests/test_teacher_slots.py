"""Native teacher controller slots of VecArena: equality with a tick-by-tick rn.Arena + rn.Teacher
replay, mixed batches, thread independence, controller replacement and atomic rejection.
Only the Tank and Ranged teachers are exercised here."""
import numpy as np
import pytest
import rloop_native as rn

from rl_replay import empty_map_config, historical_balance_config
from rloop_rl import ChaseFireOpponent

ATTACK = int(rn.EventKind.Attack)
HEALED = int(rn.EventKind.Healed)


def config(p0, p1, dx=0.0, dy=0.0, empty=False, max_ticks=None):
    c = empty_map_config(max_ticks) if empty else rn.ArenaConfig()
    if max_ticks is not None:
        c.max_ticks = max_ticks
    robots = c.map.robots
    robots[0].type, robots[1].type = p0, p1
    s0, s1 = robots[0].spawn, robots[1].spawn
    robots[0].spawn = rn.Vec2(s0.x + dx, s0.y + dy)
    robots[1].spawn = rn.Vec2(s1.x - dx, s1.y + dy)
    return c


def chase_fire(vec_row):
    """Deterministic external action from a player's own observation: ChaseFire."""
    return int(ChaseFireOpponent().act(np.zeros((1, 2, 25, 25), bool), vec_row[None])[0])


def run_vec(configs, controllers, repeat=6, num_threads=1, external=chase_fire, seeds=None):
    """Steps every env until all are done (env i is reset with seed i unless `seeds` is given).
    External players act with `external` on their own observation; teacher players get -1.
    Returns per-env lists of per-call snapshots."""
    n = len(configs)
    vec = rn.VecArena(n, num_threads)
    seeds = list(range(n)) if seeds is None else seeds
    out = vec.reset_envs(list(range(n)), seeds, configs, controllers)
    history = [[] for _ in range(n)]
    finished = np.zeros(n, dtype=bool)
    while not finished.all():
        actions = np.full((n, 2), -1, dtype=np.int64)
        for i in range(n):
            for p in range(2):
                if controllers is None or controllers[i][p] is None:
                    actions[i, p] = external(out.vec[i, p])
        out = vec.step(actions, repeat=repeat)
        for i in np.flatnonzero(~finished):
            history[i].append({
                "actions": actions[i].copy(), "probe": out.probe[i].copy(), "vec": out.vec[i].copy(),
                "ticks": int(out.ticks[i]), "result": int(out.result[i]), "status": int(out.status[i]),
                "damage_dealt": out.damage_dealt[i].copy(), "damage_taken": out.damage_taken[i].copy(),
                "healed": out.healed[i].copy(), "attack_counts": out.attack_counts[i].copy(),
            })
        finished |= np.asarray(out.done, dtype=bool)
    return history


def replay(cfg, kinds, history, seed, repeat=6):
    """Replays one env on rn.Arena: teachers decide from the pre-tick state every tick, the
    external player holds its recorded action. Compares every call with the VecArena record."""
    arena = rn.Arena()
    arena.reset(seed, cfg)
    teachers = [rn.Teacher(cfg, p) if kinds[p] == "teacher" else None for p in range(2)]
    for call in history:
        dealt, taken, healed = np.zeros(2, np.int64), np.zeros(2, np.int64), np.zeros(2, np.int64)
        counts = np.zeros((2, 6), np.int64)
        for _ in range(repeat):
            if arena.is_terminal():
                break
            state = arena.state()
            a = [teachers[p].action(state) if teachers[p] else int(call["actions"][p]) for p in range(2)]
            for e in arena.step(*a).events:
                if int(e.kind) == ATTACK and e.player < 2:
                    counts[e.player, int(e.result_code)] += 1
                    dealt[e.player] += e.actual_damage
                    taken[1 - e.player] += e.actual_damage
                elif int(e.kind) == HEALED and e.player < 2:
                    healed[e.player] += e.healed
        state = arena.state()
        assert call["ticks"] == state.tick and call["result"] == int(state.result)
        for p in range(2):
            probe, vec = arena.observe(p)
            np.testing.assert_array_equal(call["probe"][p], probe)
            np.testing.assert_array_equal(call["vec"][p], vec)
        np.testing.assert_array_equal(call["damage_dealt"], dealt)
        np.testing.assert_array_equal(call["damage_taken"], taken)
        np.testing.assert_array_equal(call["healed"], healed)
        np.testing.assert_array_equal(call["attack_counts"], counts)
    assert arena.is_terminal()
    return arena.state()


T, R = rn.RobotType.Tank, rn.RobotType.Ranged
OFFSETS = [(0.0, 0.0), (25.0, -10.0), (-30.0, 30.0)]


@pytest.mark.parametrize("empty", [False, True])
@pytest.mark.parametrize("roles,kinds", [
    ((R, T), ("teacher", "teacher")),
    ((T, R), ("teacher", "teacher")),
    ((R, T), (None, "teacher")),   # external Ranged, Tank teacher on player 1
    ((T, R), ("teacher", None)),   # Tank teacher on player 0, external Ranged
])
def test_teacher_matches_equal_an_arena_replay(roles, kinds, empty):
    configs = [config(*roles, dx, dy, empty=empty, max_ticks=1200) for dx, dy in OFFSETS]
    controllers = [list(kinds)] * len(configs)
    history = run_vec(configs, controllers)
    ends = set()
    for i, cfg in enumerate(configs):
        ends.add(int(replay(cfg, kinds, history[i], seed=i).result))
    assert ends <= {int(rn.MatchResult.Player0Win), int(rn.MatchResult.Player1Win), int(rn.MatchResult.Draw)}


def test_ranged_teacher_loses_to_tank_teacher_on_historical_balance():
    # Preserve the measured baseline from the Issue without assuming the new balance has the same winner.
    configs = [historical_balance_config(config(R, T)), historical_balance_config(config(T, R))]
    history = run_vec(configs, [["teacher", "teacher"]] * 2)
    assert history[0][-1]["result"] == int(rn.MatchResult.Player1Win)
    assert history[1][-1]["result"] == int(rn.MatchResult.Player0Win)


MIXED = [["teacher", "teacher"], [None, "teacher"], [None, None], ["teacher", None], [None, "teacher"]]


def mixed_configs():
    return [config(R, T, 6.0 * i, -4.0 * i) if i % 2 == 0 else config(T, R, -7.0 * i, 6.0 * i) for i in range(len(MIXED))]


def test_mixed_batch_is_independent_of_threads_and_external_envs_are_unchanged():
    one = run_vec(mixed_configs(), MIXED, num_threads=1)
    three = run_vec(mixed_configs(), MIXED, num_threads=3)
    for a, b in zip(one, three):
        assert len(a) == len(b)
        for x, y in zip(a, b):
            for key in x:
                np.testing.assert_array_equal(x[key], y[key])
    for i, cfg in enumerate(mixed_configs()):
        replay(cfg, MIXED[i], one[i], seed=i)
    # An all-External env behaves exactly as without the controllers argument (same seed as
    # env 2, since the seed also sets the Core's random box layout).
    plain = run_vec([mixed_configs()[2]], None, seeds=[2])
    for x, y in zip(plain[0], one[2]):
        np.testing.assert_array_equal(x["vec"], y["vec"])
        assert x["ticks"] == y["ticks"]


def test_reset_replaces_controllers():
    vec = rn.VecArena(2)
    cfgs = [config(R, T), config(R, T)]
    vec.reset_envs([0, 1], [0, 0], cfgs, [[None, "teacher"], [None, None]])
    bad = np.array([[0, -1], [0, 0]], dtype=np.int64)
    vec.step(bad)  # player 1 of env 0 is a teacher: its entry is ignored
    vec.reset_envs([0], [0], [cfgs[0]])  # controllers=None: back to External
    with pytest.raises(ValueError):
        vec.step(bad)
    vec.reset_envs([1], [0], [cfgs[1]], [["teacher", None]])
    with pytest.raises(ValueError):
        vec.step(np.array([[0, 0], [-1, -1]], dtype=np.int64))  # env 1 player 1 is External
    vec.step(np.array([[0, 0], [-1, 0]], dtype=np.int64))


@pytest.mark.parametrize("controllers", [
    [["teacher", "tank"]],
    [[None, "teacher"], [None, None]],
    [["teacher"]],
    [["teacher", None, None]],
    ["teacher"],
    "teacher",
    [[None, 1]],
])
def test_invalid_controllers_are_rejected_without_changes(controllers):
    vec = rn.VecArena(1)
    cfg = config(R, T)
    vec.reset_envs([0], [0], [cfg], [[None, "teacher"]])
    vec.step(np.array([[3, -1]], dtype=np.int64))
    before = (vec.outputs.vec.copy(), int(vec.outputs.ticks[0]))
    with pytest.raises(ValueError):
        vec.reset_envs([0], [7], [config(T, R)], controllers)
    np.testing.assert_array_equal(vec.outputs.vec, before[0])
    assert int(vec.outputs.ticks[0]) == before[1]
    vec.step(np.array([[3, -1]], dtype=np.int64))  # still the same env with its teacher
    assert int(vec.outputs.ticks[0]) == before[1] + 1


def test_teacher_rejects_invalid_player():
    with pytest.raises(ValueError):
        rn.Teacher(rn.ArenaConfig(), 2)
    assert rn.Teacher(rn.ArenaConfig(), 1).player == 1
