"""DQN training CLI: a short CPU smoke run writes its outputs and evaluates, the checkpoint
plays through match.py as dqn:<path>, and option parsing."""
import importlib.util
import json
import os
import subprocess
import sys

import numpy as np
import pytest

torch = pytest.importorskip("torch")
from rloop_rl import make_policy  # noqa: E402
from rloop_rl.dqn import QPolicy, load_checkpoint  # noqa: E402

RL_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TRAIN = os.path.join(RL_DIR, "tools", "train_dqn.py")
MATCH = os.path.join(RL_DIR, "tools", "match.py")


def load_train_module():
    spec = importlib.util.spec_from_file_location("train_dqn", TRAIN)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_cpu_smoke_run_writes_outputs_and_the_checkpoint_plays(tmp_path):
    subprocess.run(
        [sys.executable, TRAIN, "--name", "smoke", "--runs-root", str(tmp_path), "--device", "cpu",
         "--decisions", "1024", "--envs", "8", "--max-ticks", "600", "--buffer-size", "2000",
         "--learning-starts", "256", "--batch-size", "32", "--target-update", "10", "--eval-interval", "512",
         "--eval-target-games", "2", "--eval-games", "1", "--log-interval", "256", "--seed", "3",
         "--random-box-count", "2", "--w-draw", "0.25"],
        capture_output=True, text=True, env=os.environ.copy(), check=True)
    run = tmp_path / "smoke"
    config = json.loads((run / "config.json").read_text())
    assert config["decisions"] == 1024 and config["resolved"]["network"]["dueling"] is False
    assert [phase[0] for phase in config["resolved"]["opponent_pool"]["schedule"]] == [0, 1_000_000]
    arena = config["resolved"]["arena"]
    assert arena["max_ticks"] == 600 and arena["map"]["random_box_count"] == 2
    records = [json.loads(line) for line in (run / "metrics.jsonl").read_text().splitlines()]
    train = [r for r in records if r["kind"] == "train"]
    evals = [r for r in records if r["kind"] == "eval"]
    assert [r["decisions"] for r in train] == [256, 512, 768, 1024]
    assert train[-1]["updates"] > 0 and train[-1]["loss_mean"] is not None
    assert [r["decisions"] for r in evals] == [512, 1024]
    assert set(evals[0]["opponents"]) == {"teacher", "random", "idle"}
    assert evals[0]["opponents"]["teacher"]["matches"] == 4 and evals[0]["opponents"]["idle"]["matches"] == 2
    assert len(evals[0]["opponents"]["teacher"]["canonical"]) == 2
    assert evals[0]["best"] is True
    for name in ("last.pt", "best.pt"):
        network, meta = load_checkpoint(str(run / name), repeat=6)
        assert meta["matchup"] == "ranged_vs_tank" and meta["n_step"] == 3 and meta["gamma"] == 0.99
        assert meta["arena"] == arena
        assert meta["reward_weights"] == {"hp": 0.5, "terminal": 1.0, "wasted_shot": 0.0, "time": 0.0, "draw": 0.25}
    assert config["w_draw"] == 0.25
    assert load_checkpoint(str(run / "last.pt"))[1]["decisions"] == 1024
    assert isinstance(make_policy(f"dqn:{run / 'best.pt'}", repeat=6), QPolicy)
    with pytest.raises(ValueError):
        make_policy(f"dqn:{run / 'best.pt'}", repeat=4)

    out = tmp_path / "match.json"
    result = subprocess.run(
        [sys.executable, MATCH, "--matchup", "ranged_vs_tank", "--a", f"dqn:{run / 'best.pt'}", "--b", "teacher",
         "--games", "1", "--json", str(out)],
        capture_output=True, text=True, env=os.environ.copy(), check=True)
    assert "evaluation: 2 matches" in result.stdout
    assert json.loads(out.read_text())["summary"]["matches"] == 2
    # The run directory is not overwritten without --force.
    again = subprocess.run([sys.executable, TRAIN, "--name", "smoke", "--runs-root", str(tmp_path)],
                           capture_output=True, text=True, env=os.environ.copy())
    assert again.returncode != 0 and "exists" in again.stderr


def frozen_checkpoint(path, matchup="ranged_vs_tank", arena=None):
    """A small untrained checkpoint to use as a frozen opponent."""
    from rloop_rl.dqn import NetworkConfig, QNetwork, build_metadata, save_checkpoint
    torch.manual_seed(5)
    extra = {} if arena is None else {"arena": arena}
    save_checkpoint(str(path), QNetwork(NetworkConfig()),
                    build_metadata(NetworkConfig(), matchup=matchup, repeat=6, reward_weights={"hp": 0.5}, gamma=0.99,
                                   n_step=3, decisions=777, commit="c" * 40, **extra))
    return str(path)


SMALL_RUN = ["--device", "cpu", "--decisions", "256", "--envs", "4", "--max-ticks", "300", "--buffer-size", "500",
             "--learning-starts", "64", "--batch-size", "16", "--eval-interval", "256", "--eval-target-games", "1",
             "--eval-games", "1", "--log-interval", "128"]


def test_a_frozen_dqn_opponent_is_recorded_with_its_provenance(tmp_path):
    from rloop_rl import config_to_dict
    from rloop_rl.model_registry import sha256_file
    import rloop_native as rn
    base = rn.ArenaConfig()
    base.max_ticks = 300
    frozen = frozen_checkpoint(tmp_path / "frozen.pt", arena=config_to_dict(base))
    result = subprocess.run(
        [sys.executable, TRAIN, "--name", "vs_frozen", "--runs-root", str(tmp_path), "--matchup", "tank_vs_ranged",
         "--opponents", f"frozen=dqn:{frozen},idle=constant:0", "--schedule", "0:frozen=1,idle=1",
         "--eval-target", "frozen", "--eval-select", "frozen=3,idle=1"] + SMALL_RUN,
        capture_output=True, text=True, env=os.environ.copy(), check=True)
    assert "warning" not in result.stderr  # same arena, opponent plays the role it was trained for
    run = tmp_path / "vs_frozen"
    config = json.loads((run / "config.json").read_text())
    expected = {"frozen": {"spec": f"dqn:{frozen}", "sha256": sha256_file(frozen), "matchup": "ranged_vs_tank",
                           "decisions": 777, "git_commit": "c" * 40, "path": frozen}}
    assert config["resolved"]["opponent_checkpoints"] == expected
    meta = load_checkpoint(str(run / "best.pt"))[1]
    assert meta["matchup"] == "tank_vs_ranged" and meta["opponent_checkpoints"] == expected
    evals = [json.loads(line) for line in (run / "metrics.jsonl").read_text().splitlines() if '"eval"' in line]
    assert evals[-1]["opponents"]["frozen"]["matches"] == 2
    # best.pt selected by the weighted score rate over frozen (3) and idle (1).
    assert config["eval_select"] == "frozen=3,idle=1" and "selection" not in config
    for e in evals:
        r = e["opponents"]
        score = sum(w * (r[n]["win"] + 0.5 * r[n]["draw"]) / r[n]["matches"] for n, w in (("frozen", 3), ("idle", 1)))
        assert e["selection"]["score"] == pytest.approx(score / 4)


def test_checkpoint_warnings_for_role_and_arena(tmp_path):
    from rloop_rl import config_to_dict
    from rloop_rl.policy_specs import checkpoint_info, checkpoint_warnings
    import rloop_native as rn
    default = config_to_dict(rn.ArenaConfig())
    short = rn.ArenaConfig()
    short.max_ticks = 300
    same = checkpoint_info(f"dqn:{frozen_checkpoint(tmp_path / 'same.pt', arena=default)}")
    assert checkpoint_warnings(same, "ranged", default) == []
    assert checkpoint_warnings(same, "tank", default) == [
        f"{same['spec']} was trained as ranged (ranged_vs_tank) but plays tank"]
    assert checkpoint_warnings(same, "ranged", config_to_dict(short)) == [
        f"{same['spec']} was trained in another arena (checkpoint != now): max_ticks: 3600 != 300"]
    bare = checkpoint_info(f"dqn:{frozen_checkpoint(tmp_path / 'bare.pt')}")
    assert checkpoint_warnings(bare, "ranged", default) == [
        f"{bare['spec']} records no arena config; it may have been trained with other role stats or map"]


def test_match_cli_warns_about_checkpoint_arena_and_role(tmp_path):
    from rloop_rl import config_to_dict
    import rloop_native as rn
    short = rn.ArenaConfig()
    short.max_ticks = 300
    frozen = frozen_checkpoint(tmp_path / "frozen.pt", arena=config_to_dict(short))

    def run(matchup, a, b):
        return subprocess.run([sys.executable, MATCH, "--matchup", matchup, "--a", a, "--b", b, "--games", "1"],
                              capture_output=True, text=True, env=os.environ.copy(), check=True)
    err = run("ranged_vs_tank", f"dqn:{frozen}", "constant:0").stderr
    assert err.splitlines() == [f"warning: --a dqn:{frozen} was trained in another arena (checkpoint != now): "
                                "max_ticks: 300 != 3600"]
    err = run("tank_vs_ranged", "constant:0", f"dqn:{frozen}").stderr
    assert "warning: --b" in err and "max_ticks" in err
    err = run("tank_vs_ranged", f"dqn:{frozen}", "constant:0").stderr
    assert f"warning: --a dqn:{frozen} was trained as ranged (ranged_vs_tank) but plays tank" in err
    assert "warning" not in run("ranged_vs_tank", "chase_fire", "constant:0").stderr


def init_source(path, arena, dueling=False):
    """A random checkpoint with recognizable weights, recorded as a ranged_vs_tank agent."""
    from rloop_rl.dqn import NetworkConfig, QNetwork, build_metadata, save_checkpoint
    torch.manual_seed(11)
    config = NetworkConfig(dueling=dueling)
    save_checkpoint(str(path), QNetwork(config),
                    build_metadata(config, matchup="ranged_vs_tank", repeat=6, reward_weights={"hp": 0.5}, gamma=0.99,
                                   n_step=3, decisions=4321, commit="d" * 40, arena=arena))
    return str(path)


def short_arena():
    from rloop_rl import config_to_dict
    import rloop_native as rn
    base = rn.ArenaConfig()
    base.max_ticks = 300
    return config_to_dict(base)


def test_init_from_starts_at_the_checkpoint_weights_and_records_it(tmp_path):
    from rloop_rl.model_registry import sha256_file
    source = init_source(tmp_path / "source.pt", short_arena())
    no_updates = ["--learning-starts", "100000"]  # never reached: the weights stay the loaded ones
    result = subprocess.run(
        [sys.executable, TRAIN, "--name", "init", "--runs-root", str(tmp_path), "--matchup", "tank_vs_ranged",
         "--init-from", f"dqn:{source}", "--opponents", "idle=constant:0", "--schedule", "0:idle=1",
         "--eval-target", "idle"] + SMALL_RUN + no_updates,
        capture_output=True, text=True, env=os.environ.copy(), check=True)
    # Trained as ranged, now learns as tank: only a warning; the arena is the same.
    assert result.stderr.splitlines() == [
        f"warning: --init-from dqn:{source} was trained as ranged (ranged_vs_tank) but plays tank"]
    run = tmp_path / "init"
    expected = {"spec": f"dqn:{source}", "sha256": sha256_file(source), "matchup": "ranged_vs_tank",
                "decisions": 4321, "git_commit": "d" * 40, "path": source}
    config = json.loads((run / "config.json").read_text())
    assert config["init_from"] == f"dqn:{source}" and config["resolved"]["init_from"] == expected
    want = load_checkpoint(source)[0].state_dict()
    for name in ("best.pt", "last.pt"):
        network, meta = load_checkpoint(str(run / name))
        assert meta["init_from"] == expected and meta["matchup"] == "tank_vs_ranged"
        got = network.state_dict()
        assert got.keys() == want.keys() and all(torch.equal(got[k], want[k]) for k in want)
    evals = [json.loads(line) for line in (run / "metrics.jsonl").read_text().splitlines() if '"eval"' in line]
    assert [(r["decisions"], r["updates"]) for r in evals] == [(0, 0), (256, 0)]
    assert evals[0]["best"] is True and evals[0]["opponents"]["idle"]["matches"] == 2
    assert load_checkpoint(str(run / "last.pt"))[1]["decisions"] == 256


def test_init_from_rejects_a_checkpoint_that_does_not_fit(tmp_path):
    source = init_source(tmp_path / "source.pt", short_arena())
    dueling = init_source(tmp_path / "dueling.pt", short_arena(), dueling=True)

    def run(name, *extra):
        return subprocess.run([sys.executable, TRAIN, "--name", name, "--runs-root", str(tmp_path / "runs"),
                               "--opponents", "idle=constant:0", "--schedule", "0:idle=1", "--eval-target", "idle"]
                              + SMALL_RUN + list(extra), capture_output=True, text=True, env=os.environ.copy())
    for name, extra, message in (("dueling", ["--init-from", f"dqn:{dueling}"], "checkpoint network"),
                                 ("not_dueling", ["--init-from", f"dqn:{source}", "--dueling"], "checkpoint network"),
                                 ("repeat", ["--init-from", f"dqn:{source}", "--repeat", "4"], "repeat 6 != 4"),
                                 ("missing", ["--init-from", f"dqn:{tmp_path / 'none.pt'}"], "cannot read")):
        result = run(name, *extra)
        assert result.returncode != 0 and "--init-from" in result.stderr and message in result.stderr, name
    assert not (tmp_path / "runs").exists()  # rejected before any run directory is created
    # Without --init-from nothing is recorded.
    run("plain")
    run_dir = tmp_path / "runs" / "plain"
    assert json.loads((run_dir / "config.json").read_text())["resolved"]["init_from"] is None
    assert "init_from" not in load_checkpoint(str(run_dir / "best.pt"))[1]
    evals = [json.loads(line) for line in (run_dir / "metrics.jsonl").read_text().splitlines() if '"eval"' in line]
    assert [r["decisions"] for r in evals] == [256]


def test_mirrored_streams_hold_the_mirror_images_of_the_transitions():
    from rloop_rl.dqn import ReplayBuffer
    from rloop_rl.mirror import mirror_actions, mirror_probe, mirror_vec
    train = load_train_module()
    rng = np.random.default_rng(1)
    n, steps = 3, 40
    both = ReplayBuffer(1000, 2 * n, n_step=3, gamma=0.9)
    real = ReplayBuffer(1000, n, n_step=3, gamma=0.9)
    label = 0.0
    for _ in range(steps):
        probe = rng.random((n, 2, 25, 25)) < 0.3
        vec = rng.standard_normal((n, 16)).astype(np.float32)
        vec[:, 0] = np.arange(label, label + n)  # self_hp is not mirrored: a label
        label += n
        actions = rng.integers(0, 18, n)
        reward = rng.standard_normal(n)
        done = rng.random(n) < 0.15
        next_probe = rng.random((n, 2, 25, 25)) < 0.3
        next_vec = rng.standard_normal((n, 16)).astype(np.float32)
        assert train.stored(False, probe, vec, actions, reward, done, next_probe, next_vec)[0] is probe
        both.add(*train.stored(True, probe, vec, actions, reward, done, next_probe, next_vec))
        real.add(probe, vec, actions, reward, done, next_probe, next_vec)
    assert both.size == 2 * real.size > 0
    got = both.get(np.arange(both.size))
    ref = real.get(np.arange(real.size))
    by_label = {}
    for k in range(both.size):
        by_label.setdefault(float(got["vec"][k, 0]), []).append(k)
    for k in range(real.size):
        a, b = by_label[float(ref["vec"][k, 0])]
        # One of the pair is the real transition, the other its mirror image.
        if not np.array_equal(got["probe"][a], ref["probe"][k]):
            a, b = b, a
        for key in ("probe", "vec", "action", "reward", "discount", "next_probe", "next_vec"):
            np.testing.assert_array_equal(got[key][a], ref[key][k])
        np.testing.assert_array_equal(got["probe"][b], mirror_probe(ref["probe"][k]))
        np.testing.assert_array_equal(got["next_probe"][b], mirror_probe(ref["next_probe"][k]))
        np.testing.assert_array_equal(got["vec"][b], mirror_vec(ref["vec"][k]))
        np.testing.assert_array_equal(got["next_vec"][b], mirror_vec(ref["next_vec"][k]))
        assert got["action"][b] == mirror_actions(ref["action"][k])
        assert got["reward"][b] == ref["reward"][k] and got["discount"][b] == ref["discount"][k]


def test_mirror_and_move_exploration_smoke_run_records_the_options(tmp_path):
    subprocess.run([sys.executable, TRAIN, "--name", "mirror", "--runs-root", str(tmp_path), "--mirror", "--explore", "move",
                    "--opponents", "idle=constant:0", "--schedule", "0:idle=1", "--eval-target", "idle"] + SMALL_RUN,
                   capture_output=True, text=True, env=os.environ.copy(), check=True)
    run = tmp_path / "mirror"
    config = json.loads((run / "config.json").read_text())
    assert config["mirror"] is True and config["explore"] == "move"
    assert load_checkpoint(str(run / "best.pt"))[1]["mirror"] is True
    train = [json.loads(line) for line in (run / "metrics.jsonl").read_text().splitlines() if '"train"' in line]
    # Every decision stores two transitions (minus the ones still waiting for their n-step window).
    assert train[-1]["buffer_size"] > 256 + 64


@pytest.mark.parametrize("mode", ["random", "mixed"])
def test_random_spawn_smoke_run_records_the_option(tmp_path, mode):
    subprocess.run([sys.executable, TRAIN, "--name", "spawn", "--runs-root", str(tmp_path), "--spawn", mode,
                    "--spawn-min-distance", "400", "--spawn-random-prob", "0.25", "--opponents", "idle=constant:0",
                    "--schedule", "0:idle=1", "--eval-target", "idle"] + SMALL_RUN,
                   capture_output=True, text=True, env=os.environ.copy(), check=True)
    config = json.loads((tmp_path / "spawn" / "config.json").read_text())
    assert config["spawn"] == mode and config["spawn_min_distance"] == 400.0
    assert config["spawn_random_prob"] == 0.25
    assert (tmp_path / "spawn" / "best.pt").exists()


def test_option_parsing():
    train = load_train_module()
    assert train.parse_opponents("a=teacher,b=random:3") == {"a": "teacher", "b": "random:3"}
    assert train.parse_schedule("0:a=1,b=0.5;100:a=2") == [(0, {"a": 1.0, "b": 0.5}), (100, {"a": 2.0})]
    args = train.parse_args(["--name", "x"])
    assert args.double and not args.dueling and args.decisions == 5_000_000 and args.envs == 64
    assert list(args.opponent_specs) == ["teacher", "random", "idle"]
    assert args.phases == [(0, {"teacher": 1.0, "random": 1.0, "idle": 1.0}),
                           (1_000_000, {"teacher": 2.0, "random": 1.0, "idle": 1.0})]
    assert not train.parse_args(["--name", "x", "--no-double"]).double
    assert not args.mirror and train.parse_args(["--name", "x", "--mirror"]).mirror
    assert args.explore == "uniform" and train.parse_args(["--name", "x", "--explore", "move"]).explore == "move"
    assert args.init_from is None and args.w_draw == 0.0
    assert args.spawn == "fixed" and args.spawn_min_distance == 300.0
    spawn = train.parse_args(["--name", "x", "--spawn", "random", "--spawn-min-distance", "250"])
    assert spawn.spawn == "random" and spawn.spawn_min_distance == 250.0 and spawn.spawn_random_prob == 0.5
    mixed = train.parse_args(["--name", "x", "--spawn", "mixed", "--spawn-random-prob", "0.3"])
    assert mixed.spawn == "mixed" and mixed.spawn_random_prob == 0.3
    # A repeated option takes its last value (league.py --role-train-args relies on it).
    repeated = train.parse_args(["--name", "x", "--w-wasted-shot", "0.002", "--w-wasted-shot", "0.01"])
    assert repeated.w_wasted_shot == 0.01
    assert train.parse_args(["--name", "x", "--w-draw", "0.25"]).w_draw == 0.25
    assert train.parse_args(["--name", "x", "--w-terminal", "0"]).w_draw == 0.0
    init = train.parse_args(["--name", "x", "--init-from", "model:ranged_vs_tank_v1"]).init_from
    assert init == "model:ranged_vs_tank_v1"
    for bad in (["--name", "x", "--opponents", "a"], ["--name", "x", "--schedule", "0"],
                ["--name", "x", "--eval-target", "nobody"], ["--name", "x", "--envs", "0"],
                ["--name", "x", "--random-box-count", "-1"], ["--name", "x", "--init-from", "teacher"],
                ["--name", "x", "--init-from", "dqn:"], ["--name", "x", "--init-from", "model:"],
                ["--name", "x", "--spawn", "anywhere"], ["--name", "x", "--spawn-min-distance", "-1"],
                ["--name", "x", "--spawn-random-prob", "-0.1"], ["--name", "x", "--spawn-random-prob", "1.5"],
                ["--name", "x", "--w-draw", "-0.1"], ["--name", "x", "--w-draw", "1"],
                ["--name", "x", "--explore", "attack"],
                ["--name", "x", "--w-terminal", "0.2", "--w-draw", "0.25"]):
        with pytest.raises(SystemExit):
            train.parse_args(bad)
    with pytest.raises(ValueError):
        make_policy("dqn:")
    # --eval-select: weighted score rate (draw = half), ties broken by the weighted phi_end.
    sel = train.parse_args(["--name", "x", "--eval-target", "random", "--eval-select", "teacher=1,random=3"])
    assert sel.selection == {"teacher": 1.0, "random": 3.0} and args.eval_select is None
    results = {"teacher": {"win": 2, "loss": 1, "draw": 1, "matches": 4, "win_rate": 0.5, "phi_end_mean": 0.2},
               "random": {"win": 1, "loss": 0, "draw": 3, "matches": 4, "win_rate": 0.25, "phi_end_mean": 0.4},
               "idle": {"win": 4, "loss": 0, "draw": 0, "matches": 4, "win_rate": 1.0, "phi_end_mean": 1.0}}
    assert train.selection_key(results, sel) == pytest.approx(((0.625 + 3 * 0.625) / 4, (0.2 + 3 * 0.4) / 4))
    assert train.selection_key(results, args) == (0.5, 0.2)  # default: win rate against the target (teacher)
    for bad in ("nobody=1", "teacher=0", "teacher=-1", "teacher", "teacher=x", "teacher=1,teacher=2"):
        with pytest.raises(SystemExit):
            train.parse_args(["--name", "x", "--eval-select", bad])


def test_opponent_stats_are_parsed_and_used_by_the_evaluation(monkeypatch):
    import rloop_native as rn
    train = load_train_module()
    args = train.parse_args(["--name", "x", "--matchup", "scout_vs_tank", "--opponents", "teacher=teacher,slow=teacher",
                             "--opponent-stats", "slow:cooldown_ms=2400,attack_damage=1"])
    assert args.role_stats == {"slow": {"cooldown_ms": 2400, "attack_damage": 1}}
    assert train.parse_args(["--name", "x"]).role_stats == {}
    for bad in ("nobody:cooldown_ms=1", "teacher", "teacher:max_hp=1", "teacher:cooldown_ms=0", "teacher:"):
        with pytest.raises(SystemExit):
            train.parse_args(["--name", "x", "--opponent-stats", bad])
    with pytest.raises(SystemExit):  # once per opponent
        train.parse_args(["--name", "x", "--opponent-stats", "teacher:cooldown_ms=1", "--opponent-stats",
                          "teacher:cooldown_ms=2"])
    seen = []

    def fake_run_matches(a, b, **kwargs):
        tank = kwargs["base_config"].robot_types[int(rn.RobotType.Tank)]
        seen.append((len(kwargs["seeds"]), kwargs["jitter_cm"], tank.cooldown_ms, tank.attack_damage))
        record = {"a_side": 0, "result": "draw", "end": "timeout", "ticks": 1, "phi_end": 0.0}
        summary = {"matches": 1, "win": 0, "loss": 0, "draw": 1, "win_rate": 0.0, "win_rate_ci95": [0, 1],
                   "phi_end": {"mean": 0.0}, "end": {}, "mean_ticks": 1, "by_a_side": {}}
        return type("Report", (), {"summary": summary, "records": [record]})()

    monkeypatch.setattr(train, "run_matches", fake_run_matches)
    monkeypatch.setattr(train, "make_policy", lambda spec, repeat, device: spec)
    base = rn.ArenaConfig()
    default = base.robot_types[int(rn.RobotType.Tank)]
    plain = (default.cooldown_ms, default.attack_damage)
    for target, canonical in (("teacher", plain), ("slow", (2400, 1))):
        seen.clear()
        args.eval_target = target
        train.evaluate(None, args, base, "cpu")
        games = {"teacher": args.eval_target_games if target == "teacher" else args.eval_games,
                 "slow": args.eval_target_games if target == "slow" else args.eval_games}
        assert seen == [(games["teacher"], 30.0, *plain), (games["slow"], 30.0, 2400, 1), (1, 0.0, *canonical)]
    assert base.robot_types[int(rn.RobotType.Tank)].cooldown_ms == plain[0]  # the base config is untouched


def test_opponent_stats_smoke_run_records_them(tmp_path):
    subprocess.run([sys.executable, TRAIN, "--name", "stats", "--runs-root", str(tmp_path), "--matchup", "scout_vs_tank",
                    "--opponents", "idle=constant:0,turret=constant:1", "--schedule", "0:idle=1,turret=1",
                    "--opponent-stats", "turret:cooldown_ms=1800", "--eval-target", "idle"] + SMALL_RUN,
                   capture_output=True, text=True, env=os.environ.copy(), check=True)
    run = tmp_path / "stats"
    config = json.loads((run / "config.json").read_text())
    assert config["opponent_stats"] == ["turret:cooldown_ms=1800"]
    assert config["resolved"]["opponent_role_stats"] == {"turret": {"cooldown_ms": 1800}}
    assert load_checkpoint(str(run / "best.pt"))[1]["opponent_role_stats"] == {"turret": {"cooldown_ms": 1800}}


COLLECT = os.path.join(RL_DIR, "tools", "collect_demos.py")


def test_demo_options_are_checked():
    train = load_train_module()
    args = train.parse_args(["--name", "x"])
    assert args.demos is None and args.demo_ratio == 0.25 and args.demo_margin == 0.1 and args.demo_pretrain == 0
    for bad in (["--demo-ratio", "0"], ["--demo-ratio", "1"], ["--demo-margin", "-1"], ["--demo-margin-weight", "-1"],
                ["--demos", "d", "--demo-pretrain", "-1"], ["--demo-pretrain", "5"]):
        with pytest.raises(SystemExit):
            train.parse_args(["--name", "x"] + bad)


def test_demonstrations_are_collected_and_used_by_a_smoke_run(tmp_path):
    collected = subprocess.run(
        [sys.executable, COLLECT, "--name", "d", "--runs-root", str(tmp_path), "--matchup", "scout_vs_tank",
         "--decisions", "200", "--opponents", "idle=constant:0,slow=teacher", "--shares", "idle=1,slow=1",
         "--opponent-stats", "slow:cooldown_ms=2100", "--max-ticks", "300", "--spawn", "mixed",
         "--spawn-min-distance", "100"], capture_output=True, text=True, env=os.environ.copy(), check=True)
    assert "slow:" in collected.stdout
    demos = tmp_path / "demos" / "d"
    meta = json.loads((demos / "meta.json").read_text())
    assert meta["per_opponent"]["slow"]["stats"] == {"cooldown_ms": 2100} and meta["decisions"] >= 200
    run_args = [sys.executable, TRAIN, "--runs-root", str(tmp_path), "--matchup", "scout_vs_tank",
                "--opponents", "idle=constant:0", "--schedule", "0:idle=1", "--eval-target", "idle"] + SMALL_RUN
    subprocess.run(run_args + ["--name", "with_demos", "--demos", str(demos), "--demo-pretrain", "5", "--mirror"],
                   capture_output=True, text=True, env=os.environ.copy(), check=True)
    run = tmp_path / "with_demos"
    config = json.loads((run / "config.json").read_text())
    info = config["resolved"]["demos"]
    assert info["decisions"] == meta["decisions"] and info["pretrain"] == 5 and info["margin"] == 0.1
    assert config["resolved"]["learner"]["demo_margin_weight"] == 1.0
    assert load_checkpoint(str(run / "last.pt"))[1]["demos"]["sha256"] == info["sha256"]
    records = [json.loads(line) for line in (run / "metrics.jsonl").read_text().splitlines()]
    assert records[0]["kind"] == "pretrain" and records[0]["updates"] == 5
    assert records[1]["kind"] == "eval" and records[1]["decisions"] == 0
    trained = [r for r in records if r["kind"] == "train" and r["updates"] > 5]
    assert trained and all(r["margin_loss_mean"] is not None for r in trained)
    refused = subprocess.run(run_args[:4] + ["--matchup", "tank_vs_scout"] + run_args[6:] +
                             ["--name", "other_matchup", "--demos", str(demos)],
                             capture_output=True, text=True, env=os.environ.copy())
    assert refused.returncode != 0 and "matchup" in refused.stderr and not (tmp_path / "other_matchup").exists()
