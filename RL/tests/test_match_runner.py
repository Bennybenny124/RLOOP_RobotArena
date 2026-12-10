import json
import os
import subprocess
import sys

import numpy as np
import pytest
import rloop_native as rn

from rloop_rl import (ChaseFireOpponent, ConstantOpponent, NativeTeacher, ScenarioSampler, make_policy, run_matches,
                      summarize)
from rloop_rl.match_runner import ATTACK_RESULTS, wilson_interval
from rl_replay import empty_map_config, historical_balance_config

RL_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def replay_match(record, a, b, matchup, jitter_cm, repeat, base_config=None):
    """Plays the match of `record` again on a single rn.Arena with the same policies and
    returns the same statistics, collected from the Core events. A NativeTeacher player is an
    rn.Teacher asked every tick from the pre-tick state."""
    side = record["a_side"]
    config = ScenarioSampler(matchup, jitter_cm, learner_side=side, base_config=base_config).sample(record["seed"]).config
    arena = rn.Arena()
    arena.reset(record["seed"], config)
    teachers = {p: rn.Teacher(config, p) for policy, p in ((a, side), (b, 1 - side)) if isinstance(policy, NativeTeacher)}
    dealt, healed = [0, 0], [0, 0]
    attacks = np.zeros((2, len(ATTACK_RESULTS)), dtype=np.int64)
    while not arena.is_terminal():
        actions = [0, 0]
        for policy, p in ((a, side), (b, 1 - side)):
            if p not in teachers:
                probe, vec = arena.observe(p)
                actions[p] = int(policy.act(probe[None], vec[None])[0])
        for _ in range(repeat):
            for p, teacher in teachers.items():
                actions[p] = teacher.action(arena.state())
            for e in arena.step(*actions).events:
                if e.kind == rn.EventKind.Attack:
                    attacks[e.player, int(e.result_code)] += 1
                    dealt[e.player] += e.actual_damage
                elif e.kind == rn.EventKind.Healed:
                    healed[e.player] += e.healed
            if arena.is_terminal():
                break
    state = arena.state()
    stats = {}
    for key, p in (("a", side), ("b", 1 - side)):
        robot = state.robots[p]
        stats[key] = {"hp": robot.hp, "hp_frac": robot.hp / robot.max_hp, "damage_dealt": dealt[p],
                      "healed": healed[p], "attacks": dict(zip(ATTACK_RESULTS, attacks[p].tolist()))}
    return state, stats


class ChaseThenIdle:
    """Chases and fires (ChaseFire) while more than `until` of the match time remains, then
    stands still, so the damaged opponent heals after the out-of-combat delay."""

    def __init__(self, until):
        self.until = until
        self._chase = ChaseFireOpponent()
        self._time = rn.observation_spec()["vec_names"].index("time_remaining")

    def act(self, probe, vec):
        return np.where(vec[:, self._time] > self.until, self._chase.act(probe, vec), 0).astype(np.int64)


def _policy(spec):
    return ChaseThenIdle(0.7) if spec == "chase_then_idle" else make_policy(spec)


@pytest.mark.parametrize("matchup,a,b,empty,expected", [
    ("ranged_vs_tank", "chase_fire", "constant:1", False, {"draw"}),            # stuck at the pillar
    ("ranged_vs_tank", "constant:17", "chase_fire", False, {"loss"}),
    ("tank_vs_ranged", "chase_fire", "chase_fire", True, {"win"}),
    ("scout_vs_ranged", "chase_fire", "constant:9", True, {"loss"}),
    ("ranged_vs_tank", "chase_then_idle", "constant:0", True, {"win"}),        # timeout win, tank heals
    ("ranged_vs_tank", "teacher", "teacher", False, {"loss"}),
    ("ranged_vs_tank", "chase_fire", "teacher", False, {"loss"}),
    ("tank_vs_ranged", "teacher", "constant:17", True, {"win"}),
])
def test_records_match_an_arena_replay(matchup, a, b, empty, expected):
    base = historical_balance_config(empty_map_config(max_ticks=900) if empty else None)
    report = run_matches(_policy(a), _policy(b), matchup, seeds=[0, 5, 9], repeat=6, base_config=base)
    assert len(report.records) == 6
    assert {r["result"] for r in report.records} == expected
    if a == "chase_then_idle":
        assert all(r["end"] == "timeout" and r["b"]["healed"] > 0 and r["phi_end"] > 0 for r in report.records)
    for record in report.records:
        state, stats = replay_match(record, _policy(a), _policy(b), matchup, 30.0, 6, base)
        assert record["ticks"] == state.tick
        p = record["a_side"]
        expected = {int(rn.MatchResult.Draw): "draw",
                    int(rn.MatchResult.Player0Win): "win" if p == 0 else "loss",
                    int(rn.MatchResult.Player1Win): "win" if p == 1 else "loss"}[int(state.result)]
        assert record["result"] == expected
        for key in ("a", "b"):
            assert record[key] == stats[key]
        assert record["phi_end"] == pytest.approx(stats["a"]["hp_frac"] - stats["b"]["hp_frac"])


def test_reproducible_and_independent_of_threads():
    def run(threads):
        return run_matches(ChaseFireOpponent(), make_policy("random:3"), "ranged_vs_tank", seeds=range(6),
                           num_threads=threads).to_dict()
    first = run(1)
    assert run(1) == first
    assert run(3) == first


def replay_actions(record, matchup, repeat, jitter_cm=30.0):
    """Final state and per-player attack counts of a match replayed from its recorded actions
    (-1 = native teacher, asked every tick)."""
    config = ScenarioSampler(matchup, jitter_cm, learner_side=record["a_side"]).sample(record["seed"]).config
    arena = rn.Arena()
    arena.reset(record["seed"], config)
    teachers = {p: rn.Teacher(config, p) for p in (0, 1) if record["actions"][0][p] == -1}
    attacks = np.zeros((2, len(ATTACK_RESULTS)), dtype=np.int64)
    for joint in record["actions"]:
        assert not arena.is_terminal()
        actions = list(joint)
        for _ in range(repeat):
            for p, teacher in teachers.items():
                actions[p] = teacher.action(arena.state())
            for e in arena.step(*actions).events:
                if e.kind == rn.EventKind.Attack:
                    attacks[e.player, int(e.result_code)] += 1
            if arena.is_terminal():
                break
    assert arena.is_terminal()
    return arena.state(), attacks


@pytest.mark.parametrize("a,b", [("random:3", "chase_fire"), ("teacher", "random:4")])
def test_recorded_actions_replay_the_match(a, b):
    plain = run_matches(make_policy(a), make_policy(b), "tank_vs_ranged", seeds=range(3))
    report = run_matches(make_policy(a), make_policy(b), "tank_vs_ranged", seeds=range(3), record_actions=True)
    assert all("actions" not in r for r in plain.records)
    assert [{k: v for k, v in r.items() if k != "actions"} for r in report.records] == plain.records
    for record in report.records:
        actions = np.array(record["actions"])
        assert actions.shape == (-(-record["ticks"] // 6), 2)
        a_col, b_col = actions[:, record["a_side"]], actions[:, 1 - record["a_side"]]
        for col, spec in ((a_col, a), (b_col, b)):
            if spec == "teacher":
                assert np.all(col == -1)
            else:
                assert np.all((col >= 0) & (col < rn.NUM_ACTIONS))
        state, attacks = replay_actions(record, "tank_vs_ranged", 6)
        assert state.tick == record["ticks"]
        assert state.robots[record["a_side"]].hp == record["a"]["hp"]
        assert state.robots[1 - record["a_side"]].hp == record["b"]["hp"]
        assert attacks[record["a_side"]].tolist() == list(record["a"]["attacks"].values())


def test_each_seed_is_played_from_both_sides_with_mirrored_spawns():
    report = run_matches(ConstantOpponent(0), ConstantOpponent(0), "ranged_vs_tank", seeds=[2, 7, 11],
                         base_config=empty_map_config(max_ticks=12))
    records = report.records
    assert [(r["seed"], r["a_side"]) for r in records] == [(2, 0), (2, 1), (7, 0), (7, 1), (11, 0), (11, 1)]
    for left, right in zip(records[::2], records[1::2]):
        assert left["spawns"] == right["spawns"]
        (x0, y0), (x1, y1) = left["spawns"]
        assert x1 == pytest.approx(-x0) and y1 == y0
    assert len({tuple(r["spawns"][0]) for r in records}) == 3


def test_empty_map_sanity():
    base = empty_map_config()
    win = run_matches(ChaseFireOpponent(), ConstantOpponent(0), "tank_vs_ranged", seeds=range(4), base_config=base)
    assert win.summary["win"] == 8 and win.summary["end"]["ko"] == 8
    assert all(r["b"]["hp"] == 0 and r["phi_end"] > 0 for r in win.records)
    loss = run_matches(ConstantOpponent(0), ChaseFireOpponent(), "ranged_vs_tank", seeds=range(4), base_config=base)
    assert loss.summary["loss"] == 8 and loss.summary["by_a_side"] == {"0": {"win": 0, "loss": 4, "draw": 0},
                                                                    "1": {"win": 0, "loss": 4, "draw": 0}}
    idle = run_matches(ConstantOpponent(0), ConstantOpponent(0), "ranged_vs_tank", seeds=range(2),
                       base_config=empty_map_config(max_ticks=120))
    assert idle.summary["draw"] == 4 and idle.summary["end"]["timeout"] == 4
    assert all(r["ticks"] == 120 and r["phi_end"] == 0 for r in idle.records)
    assert idle.summary["a"]["fired"] == 0 and idle.summary["a"]["hit_rate"] is None


def _record(result, side, phi, a_attacks=None):
    attacks = dict.fromkeys(ATTACK_RESULTS, 0)
    attacks.update(a_attacks or {})
    player = {"hp_frac": 0.5, "hp": 1, "damage_dealt": 3_000_000, "healed": 0, "attacks": attacks}
    return {"seed": 0, "a_side": side, "result": result, "end": "ko" if result != "draw" else "timeout",
            "ticks": 100, "phi_end": phi, "a": player, "b": dict(player, attacks=dict.fromkeys(ATTACK_RESULTS, 0))}


def test_summary_arithmetic():
    records = [_record("win", 0, 0.5, {"Hit": 3, "Reduced": 1, "OutOfRange": 2, "Blocked": 2, "OnCooldown": 9}),
               _record("win", 1, 0.25), _record("loss", 1, -0.5), _record("draw", 0, 0.0)]
    s = summarize(records)
    assert (s["matches"], s["win"], s["loss"], s["draw"]) == (4, 2, 1, 1)
    assert s["win_rate"] == 0.5
    assert s["by_a_side"] == {"0": {"win": 1, "loss": 0, "draw": 1}, "1": {"win": 1, "loss": 1, "draw": 0}}
    assert s["end"] == {"ko": 3, "timeout": 1}
    assert s["phi_end"]["mean"] == pytest.approx(0.0625)
    assert s["phi_end"]["std"] == pytest.approx(np.std([0.5, 0.25, -0.5, 0.0]))
    assert (s["phi_end"]["min"], s["phi_end"]["max"]) == (-0.5, 0.5)
    assert s["a"]["fired"] == 8 and s["a"]["hit_rate"] == 0.5 and s["a"]["wasted_rate"] == 0.5
    assert s["a"]["mean_damage_dealt_hp"] == pytest.approx(3.0)
    assert s["b"]["fired"] == 0 and s["b"]["hit_rate"] is None and s["b"]["wasted_rate"] is None
    with pytest.raises(ValueError):
        summarize([])


def test_wilson_interval():
    low, high = wilson_interval(50, 100)
    assert low == pytest.approx(0.4038, abs=1e-4) and high == pytest.approx(0.5962, abs=1e-4)
    assert wilson_interval(0, 10)[0] == 0.0 and wilson_interval(10, 10)[1] == pytest.approx(1.0)
    assert wilson_interval(0, 10)[1] == pytest.approx(0.2775, abs=1e-4)


def test_invalid_use_is_rejected():
    assert isinstance(make_policy("teacher"), NativeTeacher)
    for spec in ("", "chase", "random:x", "constant", "constant:18", "chase_fire:1", "teacher:1"):
        with pytest.raises(ValueError):
            make_policy(spec)
    with pytest.raises(ValueError):
        run_matches(ChaseFireOpponent(), ChaseFireOpponent(), "tank_vs_tank", seeds=[0])
    with pytest.raises(ValueError):
        run_matches(ChaseFireOpponent(), ChaseFireOpponent(), "ranged_vs_tank", seeds=[])

    class Broken:
        def act(self, probe, vec):
            return np.zeros(len(vec) + 1, dtype=np.int64)

    with pytest.raises(ValueError):
        run_matches(Broken(), ChaseFireOpponent(), "ranged_vs_tank", seeds=[0])


def test_cli_writes_json(tmp_path):
    path = tmp_path / "match.json"
    result = subprocess.run(
        [sys.executable, os.path.join(RL_DIR, "tools", "match.py"), "--matchup", "ranged_vs_tank", "--a", "chase_fire",
         "--b", "random:2", "--games", "3", "--threads", "2", "--json", str(path)],
        capture_output=True, text=True, env=os.environ.copy(), check=True)
    assert "evaluation: 6 matches" in result.stdout and "canonical" in result.stdout
    data = json.loads(path.read_text())
    assert data["settings"]["seeds"] == [0, 1, 2] and len(data["records"]) == 6
    assert data["summary"]["matches"] == 6
    assert data["observation_spec"]["fingerprint"] == rn.observation_spec()["fingerprint"]
    assert [r["a_side"] for r in data["canonical"]["records"]] == [0, 1]
    assert data["canonical"]["settings"]["jitter_cm"] == 0.0


def test_cli_runs_teachers(tmp_path):
    path = tmp_path / "teachers.json"
    subprocess.run(
        [sys.executable, os.path.join(RL_DIR, "tools", "match.py"), "--matchup", "ranged_vs_tank", "--a", "teacher",
         "--b", "teacher", "--games", "2", "--json", str(path)],
        capture_output=True, text=True, env=os.environ.copy(), check=True)
    data = json.loads(path.read_text())
    assert data["summary"]["matches"] == 4
    # The CLI uses current Core defaults, so verify outcomes against single-arena replay
    # instead of assuming a particular balance-dependent winner.
    for record in data["records"]:
        state, _ = replay_match(record, NativeTeacher(), NativeTeacher(), "ranged_vs_tank", 30.0, 6)
        side = record["a_side"]
        expected = {int(rn.MatchResult.Draw): "draw",
                    int(rn.MatchResult.Player0Win): "win" if side == 0 else "loss",
                    int(rn.MatchResult.Player1Win): "win" if side == 1 else "loss"}[int(state.result)]
        assert record["result"] == expected


def test_both_matches_of_a_seed_share_the_random_box_layout():
    config = rn.ArenaConfig()
    assert config.map.random_box_count > 0
    layouts = {}
    for seed in (0, 1):
        for side in (0, 1):
            sampled = ScenarioSampler("ranged_vs_tank", 30.0, learner_side=side).sample(seed).config
            arena = rn.Arena()
            arena.reset(seed, sampled)
            layouts[seed, side] = [(o.id, o.center.x, o.center.y) for o in arena.state().obstacles]
    assert layouts[0, 0] == layouts[0, 1] and layouts[1, 0] == layouts[1, 1]
    assert layouts[0, 0] != layouts[1, 0]
