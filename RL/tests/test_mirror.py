"""Mirror augmentation: the observation/action mapping by hand, and a world stepped next to its
mirror image (mirrored spawns, cover and boxes, mirrored actions) gives mirrored observations
and the same results at every tick."""
import numpy as np
import pytest
import rloop_native as rn

from rloop_rl import ChaseFireOpponent, ScenarioSampler
from rloop_rl.mirror import ACTION_MIRROR, X_FIELDS, mirror_actions, mirror_probe, mirror_vec

NAMES = rn.observation_spec()["vec_names"]
MOVES = rn.action_spec()["move_names"]


def test_vec_and_probe_mapping():
    assert [NAMES[i] for i in X_FIELDS] == ["self_vx", "opp_vx", "rel_x"]
    vec = np.arange(1, 17, dtype=np.float32)[None]
    got = mirror_vec(vec)
    assert got.dtype == np.float32
    for i, name in enumerate(NAMES):
        assert got[0, i] == (-vec[0, i] if name in ("self_vx", "opp_vx", "rel_x") else vec[0, i]), name
    probe = np.zeros((1, 2, 25, 25), dtype=bool)
    probe[0, 1, 3, 0] = True        # fixed cover 600 cm west, 450 cm south of the robot
    probe[0, 0, 12, 12] = True      # the robot's own cell stays
    m = mirror_probe(probe)
    assert m[0, 1, 3, 24] and m[0, 0, 12, 12] and m.sum() == 2 and m.flags["C_CONTIGUOUS"]


def test_action_mapping():
    def name(a):
        return MOVES[a // 2], a % 2
    swap = {"NE": "NW", "E": "W", "SE": "SW"}
    swap.update({v: k for k, v in swap.items()})
    for a in range(rn.NUM_ACTIONS):
        move, attack = name(int(ACTION_MIRROR[a]))
        assert attack == a % 2 and move == swap.get(MOVES[a // 2], MOVES[a // 2])
    np.testing.assert_array_equal(mirror_actions(mirror_actions(np.arange(18))), np.arange(18))


def test_mirror_twice_is_identity():
    rng = np.random.default_rng(0)
    probe = rng.random((5, 2, 25, 25)) < 0.3
    vec = rng.standard_normal((5, 16)).astype(np.float32)
    np.testing.assert_array_equal(mirror_probe(mirror_probe(probe)), probe)
    np.testing.assert_array_equal(mirror_vec(mirror_vec(vec)), vec)


def mirrored_config(config, state):
    """The mirror image of a reset world: spawns and every obstacle (including the random boxes
    the Core placed, now explicit) mirrored about x = 0, no random boxes."""
    m = rn.ArenaConfig(config)
    robots = m.map.robots
    for r in robots:
        r.spawn = rn.Vec2(-r.spawn.x, r.spawn.y)
    m.map.robots = robots
    m.map.obstacles = [rn.Obstacle(o.id, o.type, rn.Vec2(-o.center.x, o.center.y), o.half_extent)
                       for o in state.obstacles]
    m.map.random_box_count = 0
    return m


@pytest.mark.parametrize("matchup,seed,chase", [("tank_vs_ranged", 1000, False), ("tank_vs_ranged", 1003, False),
                                                ("ranged_vs_tank", 7, False), ("scout_vs_tank", 11, False),
                                                ("tank_vs_ranged", 1000, True), ("ranged_vs_tank", 4, True)])
def test_a_mirrored_world_gives_mirrored_observations(matchup, seed, chase):
    """Random moves held for 6 ticks (robots slide along cover and push boxes) or ChaseFire on
    both sides on a map without fixed cover (hits, damage, KO); the mirror world gets the
    mirrored actions."""
    base = rn.ArenaConfig()
    if chase:  # no fixed cover (ChaseFire gets stuck behind it), two random boxes in the way
        base.map.obstacles = []
        base.map.random_box_count = 2
    config = ScenarioSampler(matchup, jitter_cm=30.0, learner_side=0, base_config=base).sample(seed).config
    config.max_ticks = 1800
    world = rn.Arena()
    world.reset(seed, config)
    mirror = rn.Arena()
    mirror.reset(seed + 1, mirrored_config(config, world.state()))
    rng = np.random.default_rng(seed)
    chaser = ChaseFireOpponent()
    damaged = False
    checked = 0
    while not world.is_terminal():
        for p in (0, 1):
            probe, vec = world.observe(p)
            m_probe, m_vec = mirror.observe(p)
            np.testing.assert_array_equal(m_probe, mirror_probe(probe))
            np.testing.assert_array_equal(m_vec, mirror_vec(vec))
        for a, b in zip(world.state().obstacles, mirror.state().obstacles):
            assert (b.id, b.center.x, b.center.y) == (a.id, -a.center.x, a.center.y)
        if chase:
            actions = [int(chaser.act(*(x[None] for x in world.observe(p)))[0]) for p in (0, 1)]
        elif checked % 6 == 0:
            actions = rng.integers(0, rn.NUM_ACTIONS, 2)
        world.step(int(actions[0]), int(actions[1]))
        mirror.step(int(ACTION_MIRROR[actions[0]]), int(ACTION_MIRROR[actions[1]]))
        damaged |= any(r.hp < r.max_hp for r in world.state().robots)
        checked += 1
    assert mirror.is_terminal() and mirror.state().tick == world.state().tick
    assert int(mirror.state().result) == int(world.state().result)
    assert [r.hp for r in mirror.state().robots] == [r.hp for r in world.state().robots]
    assert checked > 100 and damaged == chase
