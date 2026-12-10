"""Match traces: replays from recorded actions equal the run_matches records (Python policies,
native teachers, DQN), the per-tick arrays are consistent, tampered actions are detected, and
the file format round-trips."""
import numpy as np
import pytest
import rloop_native as rn

from rloop_rl import make_policy, run_matches
from rloop_rl.trace import FORMAT_VERSION, TraceMismatch, load_trace, save_trace, trace_match


def short_config(max_ticks=900):
    config = rn.ArenaConfig()
    config.max_ticks = max_ticks
    return config


def traced(a, b, matchup="tank_vs_ranged", seeds=range(2), base=None, policies=None):
    base = base or short_config()
    pa, pb = policies or (make_policy(a), make_policy(b))
    report = run_matches(pa, pb, matchup, seeds=seeds, base_config=base, record_actions=True)
    return report, [trace_match(r, matchup, base_config=base, players={"a": a, "b": b}) for r in report.records]


@pytest.mark.parametrize("a,b", [("chase_fire", "random:3"), ("teacher", "chase_fire"), ("random:5", "teacher"),
                                 ("teacher", "teacher")])
def test_traces_replay_the_recorded_matches(a, b):
    report, traces = traced(a, b)
    for record, trace in zip(report.records, traces):
        T = trace["ticks"]
        assert T == record["ticks"] and trace["record"] == {k: v for k, v in record.items() if k != "actions"}
        assert trace["format_version"] == FORMAT_VERSION and trace["players"] == {"a": a, "b": b}
        side = record["a_side"]
        assert trace["teacher_players"] == sorted(p for p, spec in ((side, a), (1 - side, b)) if spec == "teacher")
        for key, shape in (("position", (T + 1, 2, 2)), ("velocity", (T + 1, 2, 2)), ("hp", (T + 1, 2)),
                           ("cooldown_ticks", (T + 1, 2)), ("los", (T + 1, 2)), ("actions", (T, 2))):
            assert np.asarray(trace[key]).shape == shape, key
        assert np.asarray(trace["boxes"]).shape == (T + 1, len(trace["movable_boxes"]), 2)
        actions = np.asarray(trace["actions"])
        assert np.all((actions >= 0) & (actions < rn.NUM_ACTIONS))
        # Recorded Python actions are held for `repeat` ticks; teachers may change every tick.
        recorded = np.repeat(np.asarray(record["actions"]), 6, axis=0)[:T]
        for p in (0, 1):
            if p not in trace["teacher_players"]:
                np.testing.assert_array_equal(actions[:, p], recorded[:, p])
        hp = np.asarray(trace["hp"])
        assert hp[0].tolist() == trace["max_hp"] and hp[-1, side] == record["a"]["hp"]
        np.testing.assert_array_equal(trace["position"][0], record["spawns"])
        los = np.asarray(trace["los"])
        assert np.all((los >= 0) & (los <= 1))
        hits = [e for e in trace["attacks"] if e["player"] == side and e["result"] in ("Hit", "Reduced")]
        assert sum(e["damage"] for e in hits) == record["a"]["damage_dealt"]
        assert all(1 <= e["tick"] <= T for e in trace["attacks"])


def test_dqn_traces_replay_the_recorded_matches(tmp_path):
    torch = pytest.importorskip("torch")
    from rloop_rl.dqn import NetworkConfig, QNetwork, build_metadata, save_checkpoint
    torch.manual_seed(2)
    path = str(tmp_path / "net.pt")
    save_checkpoint(path, QNetwork(NetworkConfig()), build_metadata(
        NetworkConfig(), matchup="tank_vs_ranged", repeat=6, reward_weights={}, gamma=0.99, n_step=3, decisions=0))
    report, traces = traced(f"dqn:{path}", "teacher", seeds=[4])
    assert [t["ticks"] for t in traces] == [r["ticks"] for r in report.records]


def test_tampered_actions_and_missing_actions_are_detected():
    report = run_matches(make_policy("chase_fire"), make_policy("teacher"), "tank_vs_ranged", seeds=[1],
                         base_config=short_config(), record_actions=True)
    record = dict(report.records[0])
    actions = [list(a) for a in record["actions"]]
    p = record["a_side"]
    actions[2][p] = 17 if actions[2][p] != 17 else 1
    with pytest.raises(TraceMismatch):
        trace_match(dict(record, actions=actions), "tank_vs_ranged", base_config=short_config())
    with pytest.raises(TraceMismatch):  # the match would need more decisions than recorded
        trace_match(dict(record, actions=record["actions"][:-3]), "tank_vs_ranged", base_config=short_config())
    with pytest.raises(ValueError):
        trace_match({k: v for k, v in record.items() if k != "actions"}, "tank_vs_ranged")


def test_trace_file_round_trip(tmp_path):
    _, traces = traced("chase_fire", "teacher", seeds=[0])
    path = str(tmp_path / "t.json.gz")
    save_trace(traces[0], path)
    loaded = load_trace(path)
    assert loaded["ticks"] == traces[0]["ticks"] and loaded["attacks"] == traces[0]["attacks"]
    np.testing.assert_array_equal(loaded["position"], traces[0]["position"])
    bad = dict(traces[0], format_version=FORMAT_VERSION + 1)
    save_trace(bad, path)
    with pytest.raises(ValueError, match="version"):
        load_trace(path)
