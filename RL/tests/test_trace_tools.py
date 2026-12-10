"""trace_match.py and plots: seed parsing, selection, a CLI run writing traces, plots and an index."""
import importlib.util
import json
import os
import subprocess
import sys

import pytest

from rloop_rl import make_policy, run_matches
from rloop_rl.trace import load_trace, trace_match

RL_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(RL_DIR, "tools", "trace_match.py")


def load_tool():
    spec = importlib.util.spec_from_file_location("trace_match", TOOL)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_seed_parsing():
    tool = load_tool()
    assert tool.parse_seeds("1000-1003,1010") == [1000, 1001, 1002, 1003, 1010]
    assert tool.parse_seeds("7") == [7]
    for bad in ("5-3", "a", "1,1", "1-"):
        with pytest.raises(ValueError):
            tool.parse_seeds(bad)


def run_tool(tmp_path, *extra):
    out = tmp_path / "out"
    result = subprocess.run([sys.executable, TOOL, "--matchup", "tank_vs_ranged", "--a", "chase_fire", "--b", "teacher",
                             "--seeds", "0-2", "--out", str(out), *extra],
                            capture_output=True, text=True, env=os.environ.copy(), check=True)
    return out, json.loads((out / "index.json").read_text()), result


def test_cli_writes_selected_traces_without_plots(tmp_path):
    out, index, result = run_tool(tmp_path, "--side", "1", "--limit", "2", "--no-plot")
    assert index["summary"]["matches"] == 6 and "6 matches" in result.stdout
    assert [t["a_side"] for t in index["traced"]] == [1, 1] and [t["seed"] for t in index["traced"]] == [0, 1]
    assert all("plot" not in t for t in index["traced"])
    for entry in index["traced"]:
        trace = load_trace(str(out / entry["trace"]))
        assert trace["record"]["result"] == entry["result"] and trace["ticks"] == entry["ticks"]
        assert trace["players"] == {"a": "chase_fire", "b": "teacher"}
    assert sorted(os.listdir(out)) == sorted(["index.json"] + [t["trace"] for t in index["traced"]])


def test_cli_selects_by_result(tmp_path):
    report = run_matches(make_policy("chase_fire"), make_policy("teacher"), "tank_vs_ranged", seeds=range(3))
    expected = [(r["seed"], r["a_side"]) for r in report.records if r["result"] == "loss"]
    _, index, _ = run_tool(tmp_path, "--select", "loss", "--no-plot")
    assert [(t["seed"], t["a_side"]) for t in index["traced"]] == expected


def test_cli_plots(tmp_path):
    pytest.importorskip("matplotlib")
    out, index, _ = run_tool(tmp_path, "--limit", "1")
    png = out / index["traced"][0]["plot"]
    assert png.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n" and png.stat().st_size > 10_000


def test_plot_trace_marks_ko_and_shots(tmp_path):
    pytest.importorskip("matplotlib")
    from rloop_rl.trace_plot import plot_trace, title
    report = run_matches(make_policy("teacher"), make_policy("chase_fire"), "tank_vs_ranged", seeds=[3],
                         record_actions=True)
    trace = trace_match(report.records[0], "tank_vs_ranged", players={"a": "teacher", "b": "chase_fire"})
    assert title(trace).startswith("seed 3: teacher (tank, side 0) vs chase_fire (ranged)")
    plot_trace(trace, str(tmp_path / "t.png"))
    assert (tmp_path / "t.png").stat().st_size > 10_000


def test_analyze_cli_groups_traces(tmp_path):
    out, index, _ = run_tool(tmp_path, "--no-plot")
    analysis = tmp_path / "analysis"
    extra = [] if importlib.util.find_spec("matplotlib") else ["--no-plot"]
    result = subprocess.run([sys.executable, os.path.join(RL_DIR, "tools", "analyze_matches.py"), str(out),
                             "--out", str(analysis), *extra],
                            capture_output=True, text=True, env=os.environ.copy(), check=True)
    summary = json.loads((analysis / "summary.json").read_text())
    assert summary["groups"]["all"]["matches"] == 6
    assert summary["groups"]["side 0"]["matches"] == summary["groups"]["side 1"]["matches"] == 3
    results = [t["result"] for t in index["traced"]]
    for name in set(results):
        n = sum(r == name for r, t in zip(results, index["traced"]) if t["a_side"] == 0)
        if n:
            assert summary["groups"][f"side 0 {name}"]["matches"] == n
    assert summary["random_boxes"]["seeds"] == 3
    assert summary["random_boxes"]["left"] + summary["random_boxes"]["right"] == summary["random_boxes"]["boxes"] > 0
    assert "| all | 6 |" in result.stdout and (analysis / "summary.md").exists()
    assert (analysis / "heatmaps.png").exists() == (not extra)
