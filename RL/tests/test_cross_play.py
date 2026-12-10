"""Cross-play matrix and Bradley–Terry ratings: the rating fit on synthetic results, entry
selection and default exclusions, cache keys, and a CLI run with built-in policies that is
served from the cache the second time. No torch needed."""
import hashlib
import importlib.util
import json
import os

import numpy as np
import pytest

from rloop_rl import run_matches
from rloop_rl.rating import ELO_MEAN, ELO_PER_UNIT, bootstrap_intervals, fit_bradley_terry, to_elo

RL_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(RL_DIR, "tools", "cross_play.py")


def load_tool():
    spec = importlib.util.spec_from_file_location("cross_play", TOOL)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def sigmoid(x):
    return 1.0 / (1.0 + np.exp(-x))


def test_fit_recovers_known_ratings_from_expected_scores():
    rows, cols = np.array([1.0, 0.0, -1.2]), np.array([0.7, -0.5])  # sum 0: the prior's anchor
    games = np.full((3, 2), 1e7)
    scores = games * sigmoid(rows[:, None] - cols[None, :])
    r, c = fit_bradley_terry(scores, games)
    np.testing.assert_allclose(r, rows, atol=1e-4)
    np.testing.assert_allclose(c, cols, atol=1e-4)


def test_ratings_sum_to_zero_and_draws_count_as_half_wins():
    games = np.array([[10.0, 4.0], [6.0, 8.0]])
    r, c = fit_bradley_terry(np.array([[7.0, 1.0], [3.5, 2.0]]), games)
    assert abs(r.sum() + c.sum()) < 1e-9
    # All draws and an even split of wins and losses are the same evidence: equal ratings.
    r, c = fit_bradley_terry(0.5 * games, games)
    np.testing.assert_allclose(np.concatenate([r, c]), 0.0, atol=1e-12)


def test_perfect_records_stay_finite_and_order_does_not_matter():
    games = np.full((3, 3), 200.0)
    scores = np.array([[200.0, 180.0, 120.0], [150.0, 100.0, 60.0], [200.0, 200.0, 200.0]])  # row 2 never loses
    r, c = fit_bradley_terry(scores, games)
    assert np.all(np.isfinite(r)) and np.all(np.isfinite(c))
    assert r[2] == r.max() and r[2] - r[0] > 1.0
    pr, pc = [2, 0, 1], [1, 2, 0]
    r2, c2 = fit_bradley_terry(scores[np.ix_(pr, pc)], games[np.ix_(pr, pc)])
    np.testing.assert_allclose(r2, r[pr], atol=1e-9)
    np.testing.assert_allclose(c2, c[pc], atol=1e-9)
    with pytest.raises(ValueError):
        fit_bradley_terry(games + 1, games)


def test_bootstrap_intervals_contain_the_estimate():
    rng = np.random.default_rng(3)
    truth_r, truth_c = np.array([0.8, -0.3]), np.array([0.4, -0.9])
    p = sigmoid(truth_r[:, None] - truth_c[None, :])
    seed_games = np.full((2, 2, 50), 2.0)
    seed_scores = rng.binomial(2, np.repeat(p[:, :, None], 50, axis=2)).astype(float)
    r, c = fit_bradley_terry(seed_scores.sum(axis=2), seed_games.sum(axis=2))
    lo, hi = bootstrap_intervals(seed_scores, seed_games, reps=200)
    est = np.concatenate([r, c])
    assert np.all(lo <= est) and np.all(est <= hi) and np.all(hi - lo > 0)
    np.testing.assert_allclose(to_elo([0.0, 1.0]), [ELO_MEAN, ELO_MEAN + ELO_PER_UNIT])


def write_registry(path, names):
    models = {}
    for name in names:
        matchup = name.rsplit("_v", 1)[0]
        payload = name.encode()
        models[name] = {"repo": "owner/agents", "revision": "a" * 40, "path": f"{matchup}/{name}/best.pt",
                        "sha256": hashlib.sha256(payload).hexdigest(), "matchup": matchup, "decisions": 1,
                        "git_commit": "b" * 40}
    path.write_text(json.dumps({"schema_version": 1, "models": models}), encoding="utf-8")
    return str(path)


def fake_downloader(root):
    def download(repo, filename, revision):
        name = filename.split("/")[1]
        path = root / f"{name}.pt"
        path.write_bytes(name.encode())
        return str(path)
    return download


def test_entries_default_exclusion_include_and_exclude(tmp_path):
    tool = load_tool()
    registry = write_registry(tmp_path / "models.json", ["tank_vs_ranged_v1", "tank_vs_ranged_v2",
                                                         "ranged_vs_tank_v1", "scout_vs_tank_v1"])
    models = tool.load_registry(registry)
    download = fake_downloader(tmp_path)

    def entries(*extra):
        args = tool.parse_args(["--out", str(tmp_path / "out"), *extra])
        rows, cols, excluded = tool.build_entries(args, models, download)
        return [e["spec"] for e in rows], [e["spec"] for e in cols], excluded

    args = tool.parse_args(["--out", str(tmp_path / "out")])
    first = tool.build_entries(args, models, download)[0][0]
    # A checkpoint's cache identity is its sha256 alone, not its name or download path.
    assert first["identity"] == {"sha256": hashlib.sha256(b"tank_vs_ranged_v2").hexdigest()}
    assert first["path"] == str(tmp_path / "tank_vs_ranged_v2.pt")
    rows, cols, excluded = entries()
    assert rows == ["model:tank_vs_ranged_v2", "teacher", "random:1"]
    assert cols == ["model:ranged_vs_tank_v1", "teacher", "random:1"]  # no scout model
    assert [x["spec"] for x in excluded] == ["model:tank_vs_ranged_v1", "chase_fire"]
    assert "superseded by tank_vs_ranged_v2" in excluded[0]["reason"]
    assert "not mirror-symmetric" in excluded[1]["reason"]
    rows, cols, excluded = entries("--include", "model:tank_vs_ranged_v1", "--include", "chase_fire",
                                   "--exclude", "random:1")
    assert rows == ["model:tank_vs_ranged_v1", "model:tank_vs_ranged_v2", "teacher", "chase_fire"]
    assert cols == ["model:ranged_vs_tank_v1", "teacher", "chase_fire"] and excluded == []
    # An explicit --exclude of a default-excluded entry is not listed as a default exclusion.
    assert [x["spec"] for x in entries("--exclude", "chase_fire")[2]] == ["model:tank_vs_ranged_v1"]
    rows, cols, _ = entries("--include", "constant:0")
    assert rows[-1] == cols[-1] == "constant:0"
    for bad in ("model:scout_vs_tank_v1", "model:nobody_vs_tank_v1", "dqn:x.pt"):
        with pytest.raises(SystemExit):
            entries("--include", bad)


def test_cache_key_changes_with_every_input():
    tool = load_tool()
    row, col = {"identity": {"sha256": "1" * 64}}, {"identity": {"spec": "teacher"}}
    settings = {"matchup": "tank_vs_ranged", "seeds": [1, 2], "jitter_cm": 30.0, "repeat": 6,
                "arena": {"max_ticks": 3600}}
    code = {"Source/RLOOP_RobotArena": "c" * 40}
    base = tool.cache_key(row, col, settings, code)
    assert base == tool.cache_key(row, col, dict(settings), dict(code))
    variants = [({"identity": {"sha256": "2" * 64}}, col, settings, code),
                (row, {"identity": {"spec": "chase_fire"}}, settings, code),
                (col, row, settings, code)]
    for k, v in (("matchup", "ranged_vs_tank"), ("seeds", [1, 3]), ("jitter_cm", 0.0), ("repeat", 4),
                 ("arena", {"max_ticks": 300}), ("inference", {"device": "cpu", "torch": "9.9"})):
        variants.append((row, col, {**settings, k: v}, code))
    variants.append((row, col, settings, {"Source/RLOOP_RobotArena": "d" * 40}))
    keys = {tool.cache_key(*v) for v in variants}
    assert base not in keys and len(keys) == len(variants)


def test_cli_writes_the_matrix_and_ratings_and_reuses_the_cache(tmp_path, monkeypatch, capsys):
    tool = load_tool()
    monkeypatch.setattr(tool, "code_version", lambda root: {"Source/RLOOP_RobotArena": "c" * 40})
    registry = write_registry(tmp_path / "models.json", [])
    calls = []

    def runner(a, b, **kwargs):
        calls.append(kwargs["seeds"])
        return run_matches(a, b, **kwargs)
    argv = ["--seeds", "5,7", "--registry", registry, "--cache", str(tmp_path / "cache"),
            "--out", str(tmp_path / "out"), "--bootstrap", "20"]
    assert tool.main(argv, runner=runner) == 0
    assert calls == [[5, 7]] * 4 and len(os.listdir(tmp_path / "cache")) == 4
    out = tmp_path / "out"
    matrix = json.loads((out / "matrix.json").read_text())
    assert [e["spec"] for e in matrix["rows"]] == ["teacher", "random:1"] == [e["spec"] for e in matrix["cols"]]
    pair = {(p["row"], p["col"]): p for p in matrix["pairs"]}[("teacher", "random:1")]
    assert pair["matches"] == 4 and pair["win"] + pair["loss"] + pair["draw"] == 4 and not pair["cached"]
    assert sum(pair["seed_scores"]) == pair["win"] + 0.5 * pair["draw"] and len(pair["seed_scores"]) == 2
    ratings = json.loads((out / "ratings.json").read_text())["ratings"]
    assert set(ratings) == {"tank", "ranged"} and all(len(v) == 2 for v in ratings.values())
    everything = [x["rating"] for v in ratings.values() for x in v]
    assert abs(np.mean(everything) - ELO_MEAN) < 1e-6
    assert all(x["ci95"][0] <= x["rating"] <= x["ci95"][1] for v in ratings.values() for x in v)
    assert "| tank \\ ranged | teacher | random:1 |" in (out / "matrix.md").read_text()
    assert "## tank" in (out / "ratings.md").read_text()
    first = (out / "matrix.md").read_text()

    # Second run: everything comes from the cache and the outputs are the same.
    calls.clear()
    assert tool.main(argv, runner=runner) == 0
    assert calls == [] and "0 pairs played, 4 from the cache" in capsys.readouterr().out
    assert (out / "matrix.md").read_text() == first
    assert all(p["cached"] for p in json.loads((out / "matrix.json").read_text())["pairs"])

    # Uncommitted changes to the match code: the cache is neither read nor written.
    monkeypatch.setattr(tool, "code_version", lambda root: None)
    assert tool.main(argv, runner=runner) == 0
    assert len(calls) == 4 and "cache is not used" in capsys.readouterr().err
    assert len(os.listdir(tmp_path / "cache")) == 4


def test_default_excluded_reason_is_listed_in_the_outputs(tmp_path, monkeypatch):
    tool = load_tool()
    monkeypatch.setattr(tool, "code_version", lambda root: None)
    registry = write_registry(tmp_path / "models.json", ["tank_vs_ranged_v1"])

    def runner(a, b, **kwargs):
        return run_matches(a, b, **kwargs)
    assert tool.main(["--seeds", "5", "--exclude", "teacher", "--registry", registry,
                      "--cache", str(tmp_path / "cache"), "--out", str(tmp_path / "out"), "--bootstrap", "5"],
                     runner=runner) == 0
    for name in ("matrix.md", "ratings.md"):
        text = (tmp_path / "out" / name).read_text()
        assert "`model:tank_vs_ranged_v1` is excluded by default: trained before mirror augmentation" in text
        assert "`chase_fire` is excluded by default: its path-finding is not mirror-symmetric" in text
    excluded = json.loads((tmp_path / "out" / "ratings.json").read_text())["excluded"]
    assert excluded[0]["spec"] == "model:tank_vs_ranged_v1"
