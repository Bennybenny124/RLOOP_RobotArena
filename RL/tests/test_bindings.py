import copy
import os

import numpy as np
import pytest

try:
    import rloop_native as rn
except ImportError as exc:  # pragma: no cover
    raise ImportError(
        "rloop_native is not importable. Build it (cmake -DRLOOP_BUILD_PYTHON=ON) and set "
        "RLOOP_NATIVE_DIR to the build's python directory; see RL/README.md."
    ) from exc

GOLDEN_DIR = os.path.join(os.path.dirname(__file__), "golden")
ROLES = {"tank": rn.RobotType.Tank, "scout": rn.RobotType.Scout, "ranged": rn.RobotType.Ranged}


def load_episode(path):
    config = rn.ArenaConfig()
    config.map.random_box_count = 0
    config.map.obstacles.clear()
    episode = {"config": config, "actions": [], "repeat": 1, "seed": 0, "checkpoint_every": 1}
    for line in open(path):
        parts = line.split()
        if not parts or parts[0].startswith("#"):
            continue
        key, args = parts[0], parts[1:]
        if key == "seed":
            episode["seed"] = int(args[0])
        elif key == "repeat":
            episode["repeat"] = int(args[0])
        elif key == "checkpoint_every":
            episode["checkpoint_every"] = int(args[0])
        elif key == "tick_rate":
            config.tick_rate_hz = int(args[0])
        elif key == "max_ticks":
            config.max_ticks = int(args[0])
        elif key == "map":
            config.map.width, config.map.height = float(args[0]), float(args[1])
        elif key == "role":
            role, hp, damage, cooldown, reach, speed, regen, extent = args
            index = {"tank": 0, "scout": 1, "ranged": 2}[role]
            r = config.robot_types[index]
            r.max_hp = int(hp) * rn.HP_SCALE
            r.attack_damage = int(damage) * rn.HP_SCALE
            r.cooldown_ms = int(cooldown)
            r.attack_range = float(reach)
            r.move_speed = float(speed)
            r.regen_per_second = int(regen) * rn.HP_SCALE
            r.half_extent = float(extent)
        elif key == "robot":
            config.map.robots[int(args[0])] = rn.RobotConfig(rn.Vec2(float(args[2]), float(args[3])), ROLES[args[1]])
        elif key == "obstacle":
            kind = rn.ObstacleType.Movable if args[1] == "movable" else rn.ObstacleType.Fixed
            c = [float(v) for v in args[2:6]]
            config.map.obstacles.append(rn.Obstacle(int(args[0]), kind, rn.Vec2(c[0], c[1]), rn.Vec2(c[2], c[3])))
        elif key == "a":
            episode["actions"].append([int(args[0]), int(args[1])])
        else:
            raise AssertionError("unknown episode key " + key)
    return episode


def load_golden(path):
    """Returns one dict per checkpoint: head (tokens) and lines (dealt, counts0/1, 'p0 probe', 'p0 vec', ...)."""
    blocks = []
    for line in open(path):
        line = line.rstrip("\n")
        if line.startswith("#") or not line:
            continue
        if line.startswith("checkpoint "):
            blocks.append({"head": line.split(), "lines": {}})
            continue
        words = line.split(" ")
        if words[0] in ("dealt",) or words[0].startswith("counts"):
            blocks[-1]["lines"][words[0]] = " ".join(words[1:])
        else:  # "p0 probe <index ranges>" / "p0 vec <hex words>"
            blocks[-1]["lines"][words[0] + " " + words[1]] = " ".join(words[2:])
    return blocks


def unpack_probe(ranges):
    probe = np.zeros(1250, dtype=bool)
    for item in ranges.split():
        first, _, last = item.partition("-")
        probe[int(first):int(last or first) + 1] = True
    return probe.reshape(2, 25, 25)


def unpack_vec(words):
    return np.array([int(w, 16) for w in words.split()], dtype=np.uint32).view(np.float32)


def test_specs_match_buffers():
    spec = rn.observation_spec()
    vec = rn.VecArena(3)
    out = vec.reset_envs([0, 1, 2], [1, 2, 3], [rn.ArenaConfig()] * 3)
    assert spec["schema_version"] == 1 and spec["fingerprint"] == 0x99FE5F23592883B4
    assert out.probe.shape == (3, 2) + tuple(spec["probe_shape"]) and out.probe.dtype == np.dtype(spec["probe_dtype"])
    assert out.vec.shape == (3, 2) + tuple(spec["vec_shape"]) and out.vec.dtype == np.dtype(spec["vec_dtype"])
    assert len(spec["vec_names"]) == spec["vec_shape"][0] == 16
    assert out.attack_counts.shape == (3, 2, 6) and out.damage_dealt.shape == (3, 2) and out.ticks.dtype == np.int64
    action = rn.action_spec()
    assert action["num_actions"] == rn.NUM_ACTIONS == 18 and action["schema_version"] == 2


def test_invalid_config_is_rejected_with_message():
    bad = rn.ArenaConfig()
    bad.map.width = -5.0
    arena = rn.Arena()
    with pytest.raises(ValueError, match="invalid config"):
        arena.reset(1, bad)
    assert arena.last_error
    vec = rn.VecArena(2)
    with pytest.raises(ValueError, match="env 1"):
        vec.reset_envs([0, 1], [1, 2], [rn.ArenaConfig(), bad])
    with pytest.raises(ValueError, match="more than once"):
        vec.reset_envs([0, 0], [1, 2], [rn.ArenaConfig()] * 2)
    with pytest.raises(ValueError, match="out of range"):
        vec.reset_envs([2], [1], [rn.ArenaConfig()])
    with pytest.raises(ValueError, match="same length"):
        vec.reset_envs([0], [1, 2], [rn.ArenaConfig()])


def test_reset_envs_is_atomic():
    vec = rn.VecArena(2)
    bad = rn.ArenaConfig()
    bad.map.height = 0.0
    with pytest.raises(ValueError):
        vec.reset_envs([0, 1], [1, 2], [rn.ArenaConfig(), bad])
    with pytest.raises(RuntimeError, match="env 0 has not been reset"):
        vec.step(np.zeros((2, 2), dtype=np.int64))  # env 0 must not have been reset either


@pytest.mark.parametrize("bad", [18, -1])
def test_invalid_actions_do_not_partially_step(bad):
    vec = rn.VecArena(4, 2)
    vec.reset_envs(range(4), [1, 2, 3, 4], [rn.ArenaConfig()] * 4)
    actions = np.full((4, 2), 6, dtype=np.int64)
    actions[3, 1] = bad  # last env, so a partial step would already have advanced the first ones
    before = (vec.outputs.ticks.copy(), vec.outputs.vec.copy(), vec.outputs.probe.copy())
    with pytest.raises(ValueError, match="env 3 player 1"):
        vec.step(actions, repeat=6)
    assert (vec.outputs.ticks == 0).all()
    for old, new in zip(before, (vec.outputs.ticks, vec.outputs.vec, vec.outputs.probe)):
        assert np.array_equal(old, new)


def test_bad_action_arrays_and_repeat():
    vec = rn.VecArena(2)
    vec.reset_envs([0, 1], [1, 2], [rn.ArenaConfig()] * 2)
    with pytest.raises(ValueError, match="shape"):
        vec.step(np.zeros((3, 2), dtype=np.int64))
    with pytest.raises(ValueError, match="integer"):
        vec.step(np.zeros((2, 2), dtype=np.float64))
    with pytest.raises(ValueError, match="repeat"):
        vec.step(np.zeros((2, 2), dtype=np.int64), repeat=0)
    vec.step(np.zeros((2, 2), dtype=np.int32))  # other integer dtypes are accepted
    assert (vec.outputs.ticks == 1).all()


def test_step_before_reset_is_an_error():
    vec = rn.VecArena(1)
    with pytest.raises(RuntimeError, match="not been reset"):
        vec.step(np.zeros((1, 2), dtype=np.int64))


def test_observation_matches_golden_values():
    episode = load_episode(os.path.join(GOLDEN_DIR, "episode_v1.txt"))
    golden = load_golden(os.path.join(GOLDEN_DIR, "observation_v1.golden"))
    vec = rn.VecArena(1)
    out = vec.reset_envs([0], [episode["seed"]], [episode["config"]])
    totals = dict(dealt=np.zeros(2, np.int64), taken=np.zeros(2, np.int64), healed=np.zeros(2, np.int64), counts=np.zeros((2, 6), np.int64))

    def check(block):
        head = block["head"]
        assert int(out.ticks[0]) == int(head[3]) and int(out.result[0]) == int(head[5])
        lines = block["lines"]
        assert " ".join(str(v) for v in totals["dealt"]) + " taken " + " ".join(str(v) for v in totals["taken"]) + " healed " + " ".join(str(v) for v in totals["healed"]) == lines["dealt"]
        for p in range(2):
            assert " ".join(str(v) for v in totals["counts"][p]) == lines["counts%d" % p]
            assert np.array_equal(out.probe[0, p], unpack_probe(lines["p%d probe" % p]))
            np.testing.assert_allclose(out.vec[0, p], unpack_vec(lines["p%d vec" % p]), rtol=1e-6, atol=1e-6)

    check(golden[0])
    index = 1
    for step, action in enumerate(episode["actions"], start=1):
        out = vec.step(np.array([action]), repeat=episode["repeat"])
        totals["dealt"] += out.damage_dealt[0]
        totals["taken"] += out.damage_taken[0]
        totals["healed"] += out.healed[0]
        totals["counts"] += out.attack_counts[0]
        if step % episode["checkpoint_every"] == 0 or step == len(episode["actions"]):
            check(golden[index])
            index += 1
    assert index == len(golden)


def random_configs(n, rng):
    configs = []
    roles = [rn.RobotType.Tank, rn.RobotType.Scout, rn.RobotType.Ranged]
    for _ in range(n):
        c = rn.ArenaConfig()
        c.map.obstacles.clear()
        c.max_ticks = int(rng.integers(30, 120))
        c.map.robots = [rn.RobotConfig(rn.Vec2(-300, -50), roles[rng.integers(3)]), rn.RobotConfig(rn.Vec2(300, 60), roles[rng.integers(3)])]
        slots = [(-150, -250), (150, -250), (-150, 250), (150, 250)]  # jitter stays inside each slot: no overlaps
        for i, (x, y) in enumerate(slots):
            kind = rn.ObstacleType.Movable if i % 2 else rn.ObstacleType.Fixed
            c.map.obstacles.append(rn.Obstacle(i + 1, kind, rn.Vec2(x + float(rng.integers(-40, 40)), y + float(rng.integers(-40, 40))), rn.Vec2(30, 40)))
        configs.append(c)
    return configs


def run_trajectory(n_envs, threads, configs, actions, repeat, seeds=None):
    vec = rn.VecArena(n_envs, threads)
    seeds = list(range(100, 100 + n_envs)) if seeds is None else seeds
    out = vec.reset_envs(range(n_envs), seeds, configs)
    frames = [snapshot(out)]
    for step_actions in actions:
        frames.append(snapshot(vec.step(step_actions, repeat=repeat)))
    return frames


def snapshot(out):
    return {name: getattr(out, name).copy() for name in
            ("probe", "vec", "done", "result", "status", "ticks", "damage_dealt", "damage_taken", "healed", "attack_counts")}


def same_frames(a, b):
    return all(np.array_equal(x[k], y[k]) for x, y in zip(a, b) for k in x)


def test_determinism_across_batch_size_and_threads():
    rng = np.random.default_rng(5)
    config = random_configs(1, rng)[0]
    actions1 = [rng.integers(0, 18, size=(1, 2)) for _ in range(25)]
    # Equal seeds: the seed also sets the Core's random box layout.
    solo = run_trajectory(1, 1, [config], actions1, 6, seeds=[100])
    batch = run_trajectory(8, 1, [config] * 8, [np.repeat(a, 8, axis=0) for a in actions1], 6, seeds=[100] * 8)
    for env in range(8):
        for s, b in zip(solo, batch):
            for key in s:
                assert np.array_equal(s[key][0], b[key][env]), key

    configs = random_configs(8, rng)
    actions = [rng.integers(0, 18, size=(8, 2)) for _ in range(25)]
    one = run_trajectory(8, 1, configs, actions, 6)
    assert same_frames(one, run_trajectory(8, 4, configs, actions, 6))
    assert same_frames(one, run_trajectory(8, 3, configs, actions, 6))
    assert any(f["done"].any() for f in one)  # the comparison also covered finished envs


def test_vec_arena_matches_single_arena_and_observe():
    rng = np.random.default_rng(9)
    configs = random_configs(3, rng)
    vec = rn.VecArena(3, 2)
    out = vec.reset_envs(range(3), [11, 12, 13], configs)
    arenas = []
    for i, c in enumerate(configs):
        a = rn.Arena()
        a.reset(11 + i, c)
        arenas.append(a)
    repeat = 6
    for _ in range(8):
        actions = rng.integers(0, 18, size=(3, 2))
        out = vec.step(actions, repeat=repeat)
        for i, a in enumerate(arenas):
            dealt = [0, 0]
            for _ in range(repeat):
                r = a.step(int(actions[i, 0]), int(actions[i, 1]))
                if r.status != rn.StepStatus.Advanced:
                    break
                dealt = [dealt[p] + sum(e.actual_damage for e in r.events if e.kind == rn.EventKind.Attack and e.player == p) for p in range(2)]
                if r.state.result != rn.MatchResult.Running:
                    break
            assert int(out.ticks[i]) == a.state().tick and int(out.result[i]) == int(a.state().result)
            assert list(out.damage_dealt[i]) == dealt
            for p in range(2):
                probe, vecobs = a.observe(p)
                assert np.array_equal(out.probe[i, p], probe) and np.array_equal(out.vec[i, p], vecobs)  # bit-identical


def test_terminal_step_stops_early_and_no_auto_reset():
    config = rn.ArenaConfig()
    config.max_ticks = 10
    vec = rn.VecArena(1)
    vec.reset_envs([0], [1], [config])
    out = vec.step(np.zeros((1, 2), dtype=np.int64), repeat=6)
    assert out.ticks[0] == 6 and not out.done[0]
    out = vec.step(np.zeros((1, 2), dtype=np.int64), repeat=6)
    assert out.ticks[0] == 10 and out.done[0] and out.result[0] == int(rn.MatchResult.Draw)  # stopped after 4 of 6 ticks
    final_probe = out.probe.copy()
    out = vec.step(np.full((1, 2), 6, dtype=np.int64), repeat=6)
    assert out.status[0] == int(rn.StepStatus.Terminal) and out.ticks[0] == 10 and out.done[0]
    assert np.array_equal(out.probe, final_probe) and out.damage_dealt.sum() == 0


def test_outputs_are_stable_read_only_views():
    vec = rn.VecArena(2)
    out = vec.reset_envs([0, 1], [1, 2], [rn.ArenaConfig()] * 2)
    again = vec.step(np.zeros((2, 2), dtype=np.int64))
    assert again is out and again.vec is out.vec
    for name in ("probe", "vec", "done", "result", "status", "ticks", "damage_dealt", "attack_counts"):
        arr = getattr(out, name)
        assert not arr.flags.writeable and arr.flags.c_contiguous
    kept = out.ticks
    del vec, out, again
    assert kept.tolist() == [1, 1]  # the view keeps the native buffer alive


def test_partial_reset_leaves_other_envs_untouched():
    vec = rn.VecArena(2)
    vec.reset_envs([0, 1], [1, 2], [rn.ArenaConfig()] * 2)
    vec.step(np.full((2, 2), 6, dtype=np.int64), repeat=6)
    before = vec.outputs.vec[1].copy()
    vec.reset_envs([0], [3], [rn.ArenaConfig()])
    assert vec.outputs.ticks.tolist() == [0, 6] and np.array_equal(vec.outputs.vec[1], before)
    assert vec.outputs.damage_dealt.sum() == 0


def test_config_containers_have_reference_semantics():
    config = rn.ArenaConfig()
    config.map.robots[1].type = rn.RobotType.Ranged
    config.robot_types[0].max_hp = 150 * rn.HP_SCALE
    assert config.map.robots[1].type == rn.RobotType.Ranged and config.robot_types[0].max_hp == 150 * rn.HP_SCALE
    clone = copy.deepcopy(config)
    clone.map.robots[1].type = rn.RobotType.Tank
    clone.map.obstacles.append(rn.Obstacle(6, rn.ObstacleType.Fixed, rn.Vec2(0, 100), rn.Vec2(10, 10)))
    assert config.map.robots[1].type == rn.RobotType.Ranged and len(config.map.obstacles) == 5 and len(clone.map.obstacles) == 6
    with pytest.raises(ValueError, match="exactly 2"):
        config.map.robots = [rn.RobotConfig()]
    defaults = rn.ArenaConfig()
    assert defaults.map.random_box_count == 3
    assert (defaults.tick_rate_hz, defaults.max_ticks, defaults.map.width) == (60, 3600, 1300.0)
    # Verify that Python sees all shared Core role defaults.
    expected = [(180, 25, 600, 300, 240, 10, 25),
                (150, 40, 3000, 200, 360, 30, 25),
                (120, 10, 320, 650, 200, 5, 25)]
    for role, (hp, damage, cooldown, reach, speed, regen, extent) in zip(defaults.robot_types, expected):
        assert (role.max_hp, role.attack_damage, role.cooldown_ms, role.attack_range,
                role.move_speed, role.regen_per_second, role.half_extent) == (
                    hp * rn.HP_SCALE, damage * rn.HP_SCALE, cooldown, reach, speed,
                    regen * rn.HP_SCALE, extent)
    assert defaults.map.robots[0].spawn.x == -400.0
    assert defaults.map.robots[0].type == rn.RobotType.Ranged
    assert defaults.map.robots[1].spawn.x == 400.0
    assert defaults.map.robots[1].type == rn.RobotType.Scout
    assert [(o.id, o.type, o.center.x, o.center.y, o.half_extent.x, o.half_extent.y)
            for o in defaults.map.obstacles] == [
        (1, rn.ObstacleType.Fixed, 0, 400, 450, 50),
        (2, rn.ObstacleType.Movable, 0, 200, 40, 40),
        (3, rn.ObstacleType.Fixed, 0, -200, 50, 250),
        (4, rn.ObstacleType.Movable, -300, 0, 40, 40),
        (5, rn.ObstacleType.Movable, 300, 0, 40, 40),
    ]


def test_random_boxes_are_additive_and_seeded():
    config = rn.ArenaConfig()
    config.map.random_box_count = 3
    a, b = rn.Arena(), rn.Arena()
    a.reset(123, config)
    b.reset(123, config)
    def layout(arena):
        return [(o.id, o.center.x, o.center.y) for o in arena.state().obstacles]
    assert len(layout(a)) == len(config.map.obstacles) + 3
    assert layout(a) == layout(b)
    b.reset(124, config)
    assert layout(a) != layout(b)
    config.map.random_box_count = 0
    b.reset(123, config)
    assert len(layout(b)) == len(config.map.obstacles)
