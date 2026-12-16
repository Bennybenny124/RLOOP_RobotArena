import json

import pytest
import rloop_native as rn

from rloop_rl import ScenarioSampler, config_to_dict, parse_matchup


def test_parse_matchup():
    assert parse_matchup("ranged_vs_tank") == (rn.RobotType.Ranged, rn.RobotType.Tank)
    assert parse_matchup("scout_vs_ranged") == (rn.RobotType.Scout, rn.RobotType.Ranged)
    for bad in ("tank_vs_tank", "ranged-tank", "ranged_vs_mage", "ranged_vs_tank_vs_scout"):
        with pytest.raises(ValueError):
            parse_matchup(bad)


def test_jittered_configs_pass_core_validation_and_are_mirrored():
    sampler = ScenarioSampler("ranged_vs_tank", jitter_cm=30.0)
    default = rn.ArenaConfig()
    d0, d1 = (r.spawn for r in default.map.robots)
    arena = rn.Arena()
    sides = set()
    for seed in range(1000):
        scenario = sampler.sample(seed)
        arena.reset(seed, scenario.config)  # raises ValueError on an invalid config
        robots = scenario.config.map.robots
        side = scenario.learner_side
        sides.add(side)
        assert robots[side].type == rn.RobotType.Ranged and robots[1 - side].type == rn.RobotType.Tank
        dx, dy = robots[0].spawn.x - d0.x, robots[0].spawn.y - d0.y
        assert abs(dx) <= 30 and abs(dy) <= 30
        assert robots[1].spawn.x == pytest.approx(d1.x - dx) and robots[1].spawn.y == pytest.approx(d1.y + dy)
        assert len(scenario.config.map.obstacles) == len(default.map.obstacles)
    assert sides == {0, 1}


def test_zero_jitter_keeps_default_spawns_and_does_not_touch_the_base():
    sampler = ScenarioSampler("ranged_vs_tank", jitter_cm=0.0, learner_side=1)
    default = rn.ArenaConfig()
    for seed in range(20):
        scenario = sampler.sample(seed)
        assert scenario.learner_side == 1
        for got, want in zip(scenario.config.map.robots, default.map.robots):
            assert (got.spawn.x, got.spawn.y) == (want.spawn.x, want.spawn.y)
    base = sampler.base_config.map.robots
    assert (base[0].type, base[1].type) == (default.map.robots[0].type, default.map.robots[1].type)


def test_sampling_is_deterministic_per_seed():
    a, b = ScenarioSampler("ranged_vs_tank"), ScenarioSampler("ranged_vs_tank")
    for seed in (0, 1, 2**63 + 5):
        x, y = a.sample(seed), b.sample(seed)
        assert x.learner_side == y.learner_side
        assert [(r.spawn.x, r.spawn.y) for r in x.config.map.robots] == [(r.spawn.x, r.spawn.y) for r in y.config.map.robots]


def test_jitter_needs_mirrored_spawns():
    config = rn.ArenaConfig()
    config.map.robots[1].spawn = rn.Vec2(300, 0)
    with pytest.raises(ValueError):
        ScenarioSampler("ranged_vs_tank", jitter_cm=10, base_config=config)
    ScenarioSampler("ranged_vs_tank", jitter_cm=0, base_config=config)
    with pytest.raises(ValueError):
        ScenarioSampler("ranged_vs_tank", learner_side=2)


def test_config_to_dict_records_every_setting():
    config = rn.ArenaConfig()
    d = config_to_dict(config)
    json.dumps(d)  # JSON-serializable
    assert d["max_ticks"] == config.max_ticks and d["tick_rate_hz"] == config.tick_rate_hz
    assert d["map"]["random_box_count"] == config.map.random_box_count
    assert len(d["map"]["obstacles"]) == len(config.map.obstacles)
    assert [t["cooldown_ms"] for t in d["robot_types"]] == [t.cooldown_ms for t in config.robot_types]
    assert [t["max_hp"] for t in d["robot_types"]] == [t.max_hp for t in config.robot_types]
    assert d["map"]["robots"][0]["spawn"] == [config.map.robots[0].spawn.x, config.map.robots[0].spawn.y]
    config.map.random_box_count = 0
    config.robot_types[2].cooldown_ms = 999
    changed = config_to_dict(config)
    assert changed["map"]["random_box_count"] == 0 and changed["robot_types"][2]["cooldown_ms"] == 999
    assert changed != d


def test_arena_differences():
    from rloop_rl import arena_differences
    base = rn.ArenaConfig()
    current = config_to_dict(base)
    assert arena_differences(current, config_to_dict(rn.ArenaConfig())) == []
    other = rn.ArenaConfig()
    other.max_ticks = 600
    other.map.random_box_count = 0
    types = other.robot_types
    types[2].move_speed = types[2].move_speed + 10
    other.robot_types = types
    recorded = config_to_dict(other)
    speed = current["robot_types"][2]["move_speed"]
    assert arena_differences(recorded, current) == [
        "max_ticks: 600 != 3600",
        f"robot_types[2].move_speed: {speed + 10!r} != {speed!r}",
        "map.random_box_count: 0 != 3",
    ]
    recorded = config_to_dict(base)
    recorded["map"]["obstacles"] = recorded["map"]["obstacles"][:1]
    del recorded["box_speed_cap"]
    recorded["old_field"] = 1
    assert arena_differences(recorded, current) == [
        f"box_speed_cap: missing != {current['box_speed_cap']!r}",
        f"map.obstacles: 1 entries != {len(current['map']['obstacles'])} entries",
        "old_field: 1 != missing",
    ]


def test_random_spawns_are_valid_far_apart_and_vary():
    sampler = ScenarioSampler("tank_vs_ranged", spawn="random", min_spawn_distance_cm=300.0)
    default = rn.ArenaConfig()
    m = default.map
    half = default.robot_types[int(rn.RobotType.Tank)].half_extent
    arena = rn.Arena()
    sides, spawns = set(), set()
    for seed in range(500):
        scenario = sampler.sample(seed)
        arena.reset(seed, scenario.config)  # raises ValueError on an invalid config
        robots = scenario.config.map.robots
        side = scenario.learner_side
        sides.add(side)
        assert robots[side].type == rn.RobotType.Tank and robots[1 - side].type == rn.RobotType.Ranged
        (x0, y0), (x1, y1) = ((r.spawn.x, r.spawn.y) for r in robots)
        assert ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5 >= 300.0
        for x, y in ((x0, y0), (x1, y1)):
            assert abs(x) <= m.width / 2 - half and abs(y) <= m.height / 2 - half
            for o in m.obstacles:  # clear of every authored obstacle
                assert (abs(x - o.center.x) >= half + o.half_extent.x + 1.0
                        or abs(y - o.center.y) >= half + o.half_extent.y + 1.0)
        spawns.add((round(x0), round(y0)))
        state = arena.state()  # the Core starts the robots at the sampled spawns
        assert (state.robots[0].position.x, state.robots[0].position.y) == (x0, y0)
    assert sides == {0, 1} and len(spawns) > 450
    again = ScenarioSampler("tank_vs_ranged", spawn="random").sample(7)
    first = sampler.sample(7)
    assert [(r.spawn.x, r.spawn.y) for r in again.config.map.robots] == [
        (r.spawn.x, r.spawn.y) for r in first.config.map.robots]
    assert (sampler.base_config.map.robots[0].spawn.x, sampler.base_config.map.robots[0].spawn.y) == (
        default.map.robots[0].spawn.x, default.map.robots[0].spawn.y)


def test_fixed_spawns_are_unchanged_and_random_spawn_options_are_checked():
    explicit, implicit = ScenarioSampler("ranged_vs_tank", spawn="fixed"), ScenarioSampler("ranged_vs_tank")
    for seed in range(50):
        a, b = explicit.sample(seed), implicit.sample(seed)
        assert a.learner_side == b.learner_side
        assert [(r.spawn.x, r.spawn.y) for r in a.config.map.robots] == [
            (r.spawn.x, r.spawn.y) for r in b.config.map.robots]
    config = rn.ArenaConfig()
    config.map.robots[1].spawn = rn.Vec2(300, 0)  # not mirrored: fine for random spawns
    ScenarioSampler("ranged_vs_tank", jitter_cm=10, base_config=config, spawn="random")
    with pytest.raises(ValueError):
        ScenarioSampler("ranged_vs_tank", spawn="anywhere")
    with pytest.raises(ValueError):
        ScenarioSampler("ranged_vs_tank", spawn="random", min_spawn_distance_cm=-1)
    with pytest.raises(ValueError, match="no valid random spawns"):
        ScenarioSampler("ranged_vs_tank", spawn="random", min_spawn_distance_cm=5000).sample(0)


def test_mixed_spawns_are_random_or_jittered_per_seed():
    sampler = ScenarioSampler("tank_vs_ranged", spawn="mixed", random_spawn_prob=0.5)
    base = [(r.spawn.x, r.spawn.y) for r in rn.ArenaConfig().map.robots]
    arena = rn.Arena()
    kinds = []
    for seed in range(1000):
        scenario = sampler.sample(seed)
        arena.reset(seed, scenario.config)  # raises ValueError on an invalid config
        (x0, y0), (x1, y1) = ((r.spawn.x, r.spawn.y) for r in scenario.config.map.robots)
        fixed = x1 == -x0 and y1 == y0 and abs(x0 - base[0][0]) <= 30 and abs(y0 - base[0][1]) <= 30
        if not fixed:
            assert ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5 >= 300.0
        kinds.append(fixed)
    assert 0.45 <= sum(kinds) / len(kinds) <= 0.55
    again = ScenarioSampler("tank_vs_ranged", spawn="mixed").sample(11)
    first = sampler.sample(11)
    assert again.learner_side == first.learner_side
    assert [(r.spawn.x, r.spawn.y) for r in again.config.map.robots] == [
        (r.spawn.x, r.spawn.y) for r in first.config.map.robots]
    # The extremes: every episode jittered, or every episode random.
    never = ScenarioSampler("tank_vs_ranged", spawn="mixed", random_spawn_prob=0.0)
    always = ScenarioSampler("tank_vs_ranged", spawn="mixed", random_spawn_prob=1.0)
    for seed in range(50):
        (x0, y0), (x1, y1) = ((r.spawn.x, r.spawn.y) for r in never.sample(seed).config.map.robots)
        assert x1 == -x0 and y1 == y0
        (x0, y0), (x1, y1) = ((r.spawn.x, r.spawn.y) for r in always.sample(seed).config.map.robots)
        assert not (x1 == -x0 and y1 == y0)
    for prob in (-0.1, 1.5):
        with pytest.raises(ValueError):
            ScenarioSampler("ranged_vs_tank", spawn="mixed", random_spawn_prob=prob)
    config = rn.ArenaConfig()
    config.map.robots[1].spawn = rn.Vec2(300, 0)  # the jittered half needs mirrored spawns
    with pytest.raises(ValueError):
        ScenarioSampler("ranged_vs_tank", base_config=config, spawn="mixed")


def test_role_stats_are_parsed_and_override_only_that_role():
    from rloop_rl import apply_role_stats, parse_role_stats
    assert parse_role_stats("attack_damage=1,cooldown_ms=2400") == {"attack_damage": 1, "cooldown_ms": 2400}
    for bad in ("", "cooldown_ms", "cooldown_ms=0", "cooldown_ms=-5", "cooldown_ms=1.5", "max_hp=10",
                "cooldown_ms=1,cooldown_ms=2"):
        with pytest.raises(ValueError):
            parse_role_stats(bad)
    config = ScenarioSampler("scout_vs_tank", jitter_cm=0.0).sample(0).config
    before = config_to_dict(config)
    apply_role_stats(config, rn.RobotType.Tank, {"attack_damage": 1, "cooldown_ms": 2400})
    after = config_to_dict(config)
    tank, scout = int(rn.RobotType.Tank), int(rn.RobotType.Scout)
    assert config.robot_types[tank].attack_damage == 1 and config.robot_types[tank].cooldown_ms == 2400
    assert after["robot_types"][scout] == before["robot_types"][scout]
    assert {k: v for k, v in after.items() if k != "robot_types"} == {k: v for k, v in before.items() if k != "robot_types"}
    rn.Arena().reset(0, config)  # still a valid config
    with pytest.raises(ValueError):
        apply_role_stats(config, rn.RobotType.Tank, {"max_hp": 1})
