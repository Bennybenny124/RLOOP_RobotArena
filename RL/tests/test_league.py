"""League (automated alternating training): PFSP pool shares, train_dqn.py pool options,
alternation and the --init-from chain, resume, refusals, state and report, with the trainer,
cross-play and trace tools replaced by fakes (no torch); plus a tiny real 2-generation run
(skipped without torch)."""
import importlib.util
import json
import os

import numpy as np
import pytest

from rloop_rl.league import FLOORS, Candidate, generation_roles, pfsp_pool, pool_arguments, score_rates
from rloop_rl.opponent_pool import largest_remainder

RL_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(RL_DIR, "tools", "league.py")


def load_tool():
    spec = importlib.util.spec_from_file_location("league_tool", TOOL)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_score_rates_for_row_and_column_learners():
    matrix = {"pairs": [{"row": "t1", "col": "r1", "win": 6, "loss": 2, "draw": 2, "matches": 10},
                        {"row": "t1", "col": "r2", "win": 0, "loss": 10, "draw": 0, "matches": 10},
                        {"row": "t2", "col": "r1", "win": 1, "loss": 7, "draw": 2, "matches": 10}]}
    assert score_rates(matrix, "t1", True) == {"r1": 0.7, "r2": 0.0}
    assert score_rates(matrix, "r1", False) == {"t1": 0.3, "t2": 0.8}


def test_pfsp_shares_follow_floors_and_squared_losses():
    cands = [Candidate("latest", "dqn:l.pt", "L", "latest"), Candidate("old", "dqn:o.pt", "O", "history"),
             Candidate("unseen", "dqn:u.pt", "U", "history"), Candidate("teacher", "teacher", "teacher", "teacher"),
             Candidate("random", "random:1", "random:1", "random"), Candidate("idle", "constant:0", None, "idle")]
    rates = {"L": 0.4, "O": 0.9, "teacher": 0.8, "random:1": 1.0}
    pool = pfsp_pool(cands, rates, 64)
    by = {e["name"]: e for e in pool}
    w = {"latest": 0.36, "old": 0.01, "teacher": 0.04}  # (1 - p)^2
    total = sum(w.values())
    # Floors 0.3 latest, 0.15 history split over two, 0.1 teacher, 0.05 random and idle; 0.35 by PFSP.
    assert by["latest"]["share"] == pytest.approx(0.3 + 0.35 * w["latest"] / total)
    assert by["old"]["share"] == pytest.approx(0.075 + 0.35 * w["old"] / total) and by["old"]["floor"] == 0.075
    assert by["unseen"]["share"] == pytest.approx(0.075) and by["unseen"]["p"] is None  # not in the matrix
    assert by["teacher"]["share"] == pytest.approx(0.1 + 0.35 * w["teacher"] / total)
    assert by["random"]["share"] == pytest.approx(0.05)  # never drops a point: floor only
    assert by["idle"]["share"] == pytest.approx(0.05) and by["idle"]["p"] is None
    assert sum(e["share"] for e in pool) == pytest.approx(1.0)
    assert [e["envs"] for e in pool] == list(largest_remainder([e["share"] for e in pool], 64))
    # Without the history floor, an opponent without a score rate gets nothing.
    no_history = {e["name"]: e for e in pfsp_pool(cands, rates, 64, floors={**FLOORS, "history": 0.0})}
    assert no_history["latest"]["share"] == pytest.approx(0.3 + 0.5 * w["latest"] / total)
    assert no_history["old"]["share"] == pytest.approx(0.5 * w["old"] / total)
    assert no_history["unseen"]["share"] == 0.0 and no_history["unseen"]["envs"] == 0
    # A learner that never drops a point (no history): the free half follows the floors.
    flat = {e["name"]: e["share"] for e in pfsp_pool(cands[:1] + cands[3:], {"L": 1.0, "teacher": 1.0}, 64)}
    assert flat["latest"] == pytest.approx(0.3 + 0.5 * 0.3 / 0.5)
    with pytest.raises(ValueError):
        pfsp_pool(cands + cands[:1], {}, 64)
    with pytest.raises(ValueError):
        pfsp_pool(cands, {}, 64, floors={**FLOORS, "history": 0.6})
    with pytest.raises(ValueError):
        pfsp_pool(cands, {}, 64, floors={**FLOORS, "history": -0.1})


def test_pool_arguments_keep_only_opponents_with_env_slots():
    pool = [{"name": "a", "spec": "dqn:x/a.pt", "envs": 40}, {"name": "b", "spec": "teacher", "envs": 0},
            {"name": "c", "spec": "random:1", "envs": 24}]
    assert pool_arguments(pool) == ("a=dqn:x/a.pt,c=random:1", "0:a=40,c=24")
    with pytest.raises(ValueError):
        pool_arguments([{"name": "a=b", "spec": "teacher", "envs": 1}])
    with pytest.raises(ValueError):
        pool_arguments([{"name": "a", "spec": "teacher", "envs": 0}])
    assert generation_roles("tank", "ranged", 4) == ["tank", "ranged", "tank", "ranged"]


def option(argv, name):
    return argv[argv.index(name) + 1]


class Fakes:
    """Trainer, cross-play and traces that only write the files the league reads."""

    def __init__(self, rates=None, fail_train_at=None, registered=()):
        self.train_calls, self.cross_calls, self.trace_calls = [], [], []
        self.rates = rates or {}
        self.fail_train_at = fail_train_at
        self.registered = list(registered)  # (role, name) of registered models in the matrix

    def train(self, argv, log):
        self.train_calls.append(argv)
        if self.fail_train_at == len(self.train_calls):
            raise RuntimeError("interrupted")
        run = os.path.join(option(argv, "--runs-root"), option(argv, "--name"))
        os.makedirs(run, exist_ok=True)
        with open(os.path.join(run, "best.pt"), "wb") as f:
            f.write(option(argv, "--name").encode())
        with open(os.path.join(run, "config.json"), "w") as f:
            json.dump({"resolved": {"git_commit": "c" * 40}}, f)
        target = option(argv, "--eval-target")
        with open(os.path.join(run, "metrics.jsonl"), "w") as f:
            best = {"kind": "eval", "decisions": 300, "best": True,
                    "opponents": {target: {"win": 30, "loss": 15, "draw": 5}}}
            if "--eval-select" in argv:
                best["selection"] = {"score": 0.6, "phi_end_mean": 0.1}
            f.write(json.dumps(best) + "\n")
            f.write(json.dumps({"kind": "eval", "decisions": 400, "best": False, "opponents": {}}) + "\n")

    def cross_play(self, argv):
        self.cross_calls.append(argv)
        entries = {"tank": [], "ranged": []}
        for role, name in self.registered:
            entries[role].append({"label": name, "spec": f"model:{name}"})
        for k, item in enumerate(argv):
            if item == "--include":
                role, spec = argv[k + 1].split("=", 1)
                entries[role].append({"label": os.path.splitext(os.path.basename(spec[4:]))[0], "spec": spec})
        for role in entries:
            entries[role] += [{"label": "teacher", "spec": "teacher"}, {"label": "random:1", "spec": "random:1"}]
        rows, cols = ([e["label"] for e in entries[role]] for role in ("tank", "ranged"))
        pairs = []
        for r in rows:
            for c in cols:
                p = self.rates.get((r, c), 0.5)
                pairs.append({"row": r, "col": c, "win": int(100 * p), "loss": 100 - int(100 * p), "draw": 0,
                              "matches": 100})
        out = option(argv, "--out")
        os.makedirs(out, exist_ok=True)
        with open(os.path.join(out, "matrix.json"), "w") as f:
            json.dump({"pairs": pairs}, f)
        ratings = {role: [{**e, "rating": 1500.0 + i, "ci95": [1490.0 + i, 1510.0 + i]}
                          for i, e in enumerate(es)] for role, es in entries.items()}
        with open(os.path.join(out, "ratings.json"), "w") as f:
            json.dump({"ratings": ratings}, f)
        return 0

    def traces(self, trace_argv, analyze_argv, log):
        self.trace_calls.append((trace_argv, analyze_argv))

    def hooks(self):
        return {"train": self.train, "cross_play": self.cross_play, "traces": self.traces, "dirty": lambda: False,
                "models": {}}


def league_argv(tmp_path, generations=4, *extra):
    return ["--name", "lg", "--generations", str(generations), "--root", str(tmp_path / "league"),
            "--start", f"tank=dqn:{tmp_path / 't0.pt'}", "--start", f"ranged=dqn:{tmp_path / 'r0.pt'}",
            "--first-role", "tank", "--cache", str(tmp_path / "cache"), *extra]


def test_four_generations_alternate_and_chain_their_weights(tmp_path):
    tool = load_tool()
    fakes = Fakes(rates={("t0", "r0"): 0.2, ("t0", "random:1"): 1.0, ("t0", "ranged_vs_tank_v2"): 0.98},
                  registered=[("ranged", "ranged_vs_tank_v2")])
    # The league1 settings: no history floor, best.pt by the win rate against the newest opponent.
    argv = league_argv(tmp_path, 4, "--history-floor", "0", "--select-history-weight", "0")
    assert tool.main(argv, **fakes.hooks()) == 0
    home = tmp_path / "league" / "lg"
    models = home / "models"
    calls = fakes.train_calls
    assert [option(a, "--matchup") for a in calls] == ["tank_vs_ranged", "ranged_vs_tank"] * 2
    assert [option(a, "--init-from") for a in calls] == [
        f"dqn:{tmp_path / 't0.pt'}", f"dqn:{tmp_path / 'r0.pt'}", f"dqn:{models / 'lg_g01_tank.pt'}",
        f"dqn:{models / 'lg_g02_ranged.pt'}"]
    assert [option(a, "--eval-target") for a in calls] == ["r0", "lg_g01_tank", "lg_g02_ranged", "lg_g03_tank"]
    for a in calls:
        assert "--mirror" in a and option(a, "--decisions") == "5000000" and option(a, "--buffer-size") == "1000000"
        assert option(a, "--learning-starts") == "100000" and option(a, "--seed") == "0" and "--force" in a
        assert "--eval-select" not in a
    # Generation 1: t0 scores 0.98 against the registered ranged_vs_tank_v2, 0.2 against r0,
    # 0.5 against the teacher and 1.0 against random.
    w = {"ranged_vs_tank_v2": 0.02 ** 2, "r0": 0.8 ** 2, "teacher": 0.5 ** 2}
    total = sum(w.values())
    shares = {"ranged_vs_tank_v2": 0.5 * w["ranged_vs_tank_v2"] / total, "r0": 0.3 + 0.5 * w["r0"] / total,
              "teacher": 0.1 + 0.5 * w["teacher"] / total, "random": 0.05, "idle": 0.05}
    envs = dict(zip(shares, map(int, largest_remainder(list(shares.values()), 64))))
    assert envs["ranged_vs_tank_v2"] == 0  # left out of the pool
    used = [n for n in shares if envs[n]]
    assert option(calls[0], "--opponents") == (f"r0=dqn:{tmp_path / 'r0.pt'},teacher=teacher,random=random:1,"
                                               "idle=constant:0")
    assert option(calls[0], "--schedule") == "0:" + ",".join(f"{n}={envs[n]}" for n in used)
    # Generation 3 (Tank) learns from lg_g01_tank, which scores 0.5 against everything: the registered
    # model and the older generation r0 are history opponents with env slots.
    assert option(calls[2], "--opponents").startswith(
        f"ranged_vs_tank_v2=model:ranged_vs_tank_v2,r0=dqn:{tmp_path / 'r0.pt'},lg_g02_ranged=dqn:")
    # Cross-play after generations 0..4, each with every dqn entry so far.
    assert [os.path.basename(option(a, "--out")) for a in fakes.cross_calls] == [f"after_gen_{g:02d}"
                                                                              for g in range(5)]
    last = fakes.cross_calls[-1]
    includes = [last[k + 1] for k, x in enumerate(last) if x == "--include"]
    assert includes == [f"tank=dqn:{tmp_path / 't0.pt'}", f"ranged=dqn:{tmp_path / 'r0.pt'}"] + [
        f"{r}=dqn:{models / f'lg_g{g:02d}_{r}.pt'}" for g, r in enumerate(["tank", "ranged", "tank", "ranged"], 1)]
    # Traces: the new generation against the newest opponent, on the held-out seeds.
    trace, analyze = fakes.trace_calls[1]
    assert option(trace, "--a") == f"dqn:{models / 'lg_g02_ranged.pt'}"
    assert option(trace, "--b") == f"dqn:{models / 'lg_g01_tank.pt'}" and option(trace, "--seeds") == "1000-1099"
    assert "--no-plot" not in analyze
    state = json.loads((home / "league.json").read_text())
    assert [g["label"] for g in state["generations"]] == ["lg_g01_tank", "lg_g02_ranged", "lg_g03_tank",
                                                          "lg_g04_ranged"]
    g1 = state["generations"][0]
    assert g1["best"] == {"decisions": 300, "win": 30, "loss": 15, "draw": 5, "selection": None}
    assert g1["git_commit"] == "c" * 40 and g1["eval_select"] is None
    assert {e["name"]: e["envs"] for e in g1["pool"]} == envs
    assert (models / "lg_g01_tank.pt").read_bytes() == b"gen_01_tank"
    assert [r["after_gen"] for r in state["ratings"]] == [0, 1, 2, 3, 4]
    report = (home / "report.md").read_text()
    assert "| 1 | tank | `t0` | `r0` | 300 | 30/15/5 |" in report and "## Ratings: ranged" in report
    assert "| `lg_g04_ranged` |" in report


def test_history_floor_and_best_selection_over_older_agents(tmp_path):
    tool = load_tool()
    fakes = Fakes(rates={("t0", "r0"): 0.2, ("t0", "random:1"): 1.0, ("t0", "ranged_vs_tank_v2"): 0.98},
                  registered=[("ranged", "ranged_vs_tank_v2")])
    assert tool.main(league_argv(tmp_path, 3), **fakes.hooks()) == 0  # default floors and selection
    calls = fakes.train_calls
    # Generation 1: the registered ranged_vs_tank_v2 is the only history agent and keeps the whole
    # history floor although t0 scores 0.98 against it; 0.35 of the pool is split by PFSP.
    w = {"ranged_vs_tank_v2": 0.02 ** 2, "r0": 0.8 ** 2, "teacher": 0.5 ** 2}
    total = sum(w.values())
    shares = {"ranged_vs_tank_v2": 0.15 + 0.35 * w["ranged_vs_tank_v2"] / total, "r0": 0.3 + 0.35 * w["r0"] / total,
              "teacher": 0.1 + 0.35 * w["teacher"] / total, "random": 0.05, "idle": 0.05}
    envs = dict(zip(shares, map(int, largest_remainder(list(shares.values()), 64))))
    assert envs["ranged_vs_tank_v2"] == 10
    assert option(calls[0], "--schedule") == "0:" + ",".join(f"{n}={e}" for n, e in envs.items())
    # best.pt: half the newest opponent, half the history agents with env slots.
    assert [option(a, "--eval-select") for a in calls] == [
        "r0=0.5,ranged_vs_tank_v2=0.5", "lg_g01_tank=0.5,t0=0.5", "lg_g02_ranged=0.5,ranged_vs_tank_v2=0.25,r0=0.25"]
    home = tmp_path / "league" / "lg"
    state = json.loads((home / "league.json").read_text())
    assert state["settings"]["floors"]["history"] == 0.15 and state["settings"]["select_history_weight"] == 0.5
    g1 = state["generations"][0]
    assert g1["eval_select"] == "r0=0.5,ranged_vs_tank_v2=0.5" and g1["best"]["selection"] == 0.6
    assert "| 1 | tank | `t0` | `r0` | 300 | 30/15/5 | 0.600 |" in (home / "report.md").read_text()
    # No history agent with an env slot, or weight 0: the win rate against the newest opponent.
    pool = [{"name": "a", "kind": "latest", "envs": 40}, {"name": "h", "kind": "history", "envs": 0},
            {"name": "t", "kind": "teacher", "envs": 24}]
    assert tool.eval_selection(pool, 0.5) is None
    pool[1]["envs"] = 3
    assert tool.eval_selection(pool, 0.5) == "a=0.5,h=0.5" and tool.eval_selection(pool, 0.0) is None
    for bad in (["--history-floor", "0.6"], ["--history-floor", "-0.1"], ["--select-history-weight", "1"]):
        with pytest.raises(SystemExit):
            tool.parse_args(["--name", "x", *bad])


def test_resume_after_an_interrupted_generation(tmp_path):
    tool = load_tool()
    fakes = Fakes(fail_train_at=2)
    with pytest.raises(RuntimeError):
        tool.main(league_argv(tmp_path, 2), **fakes.hooks())
    state_path = tmp_path / "league" / "lg" / "league.json"
    assert [g["gen"] for g in json.loads(state_path.read_text())["generations"]] == [1]
    again = Fakes()
    assert tool.main(league_argv(tmp_path, 2), **again.hooks()) == 0
    assert [option(a, "--name") for a in again.train_calls] == ["gen_02_ranged"]  # generation 1 kept
    assert [g["gen"] for g in json.loads(state_path.read_text())["generations"]] == [1, 2]
    # A longer league continues; other settings are refused.
    longer = Fakes()
    assert tool.main(league_argv(tmp_path, 3), **longer.hooks()) == 0
    assert [option(a, "--name") for a in longer.train_calls] == ["gen_03_tank"]
    with pytest.raises(SystemExit):
        tool.main(league_argv(tmp_path, 3, "--decisions", "100"), **Fakes().hooks())


def test_generations_from_scratch_start_against_the_teachers(tmp_path):
    tool = load_tool()
    fakes = Fakes()
    argv = ["--name", "lg", "--generations", "4", "--root", str(tmp_path / "league"), "--start", "tank=scratch",
            "--start", "ranged=scratch", "--first-role", "tank", "--cache", str(tmp_path / "cache"),
            "--scratch-decisions", "10000000", "--history-floor", "0.3"]
    assert tool.main(argv, **fakes.hooks()) == 0
    home = tmp_path / "league" / "lg"
    models = home / "models"
    calls = fakes.train_calls
    # The first generation of each role starts from a random network, for --scratch-decisions.
    assert ["--init-from" in a for a in calls] == [False, False, True, True]
    assert [option(a, "--init-from") for a in calls[2:]] == [f"dqn:{models / 'lg_g01_tank.pt'}",
                                                             f"dqn:{models / 'lg_g02_ranged.pt'}"]
    assert [option(a, "--decisions") for a in calls] == ["10000000", "10000000", "5000000", "5000000"]
    assert [option(a, "--eval-target") for a in calls] == ["teacher", "lg_g01_tank", "lg_g02_ranged", "lg_g03_tank"]
    # Generation 1: the Ranged teacher is the newest opponent (floor 0.3 of the 0.4 in floors) and
    # the learner has no results, so the pool follows the floors alone: 0.75 / 0.125 / 0.125.
    assert option(calls[0], "--opponents") == "teacher=teacher,random=random:1,idle=constant:0"
    assert option(calls[0], "--schedule") == "0:teacher=48,random=8,idle=8"
    # Generation 2: lg_g01_tank is the newest opponent and the Tank teacher keeps its own floor.
    assert option(calls[1], "--opponents").startswith(f"lg_g01_tank=dqn:{models / 'lg_g01_tank.pt'},teacher=teacher")
    assert "--eval-select" not in calls[0] and "--eval-select" not in calls[1] and "--eval-select" not in calls[2]
    assert option(calls[3], "--eval-select") == "lg_g03_tank=0.5,lg_g01_tank=0.5"
    last = fakes.cross_calls[-1]
    includes = [last[k + 1] for k, x in enumerate(last) if x == "--include"]
    assert includes == [f"{r}=dqn:{models / f'lg_g{g:02d}_{r}.pt'}"
                        for g, r in enumerate(["tank", "ranged", "tank", "ranged"], 1)]
    assert option(fakes.trace_calls[0][0], "--b") == "teacher"
    state = json.loads((home / "league.json").read_text())
    assert state["start"]["tank"] == {"label": "teacher", "spec": "teacher", "path": None, "scratch": True,
                                      "role": "tank"}
    assert [(g["init_from"], g["decisions"]) for g in state["generations"]] == [
        ("scratch", 10_000_000), ("scratch", 10_000_000), ("lg_g01_tank", 5_000_000), ("lg_g02_ranged", 5_000_000)]
    report = (home / "report.md").read_text()
    assert "5,000,000 decisions per generation (10,000,000 from scratch)" in report
    assert "| 1 | tank | `scratch` | `teacher` | 300 | 30/15/5 |" in report
    assert "Extra training options" not in report
    for bad in (["0"], ["tank=0"], ["scout=5"], ["many"], ["tank=x"]):
        with pytest.raises(SystemExit):
            tool.parse_args(["--name", "x", *sum((["--scratch-decisions", v] for v in bad), [])])
    assert tool.parse_args(["--name", "x", "--decisions", "7"]).scratch_decisions == {"tank": 7, "ranged": 7}
    later = tool.parse_args(["--name", "x", "--scratch-decisions", "9", "--scratch-decisions", "ranged=12"])
    assert later.scratch_decisions == {"tank": 9, "ranged": 12}


def test_scratch_generations_have_their_own_decisions_and_training_options(tmp_path):
    tool = load_tool()
    fakes = Fakes()
    argv = ["--name", "lg", "--generations", "3", "--root", str(tmp_path / "league"), "--start", "tank=scratch",
            "--start", "ranged=scratch", "--first-role", "ranged", "--cache", str(tmp_path / "cache"),
            "--scratch-decisions", "ranged=12000000", "--scratch-decisions", "tank=6000000",
            "--scratch-train-args", "--spawn random --w-time 0.0005",
            "--train-args", "--spawn mixed --w-time 0.0005 --w-wasted-shot 0.002"]
    assert tool.main(argv, **fakes.hooks()) == 0
    calls = fakes.train_calls
    assert [option(a, "--matchup") for a in calls] == ["ranged_vs_tank", "tank_vs_ranged", "ranged_vs_tank"]
    assert [option(a, "--decisions") for a in calls] == ["12000000", "6000000", "5000000"]
    assert [option(a, "--spawn") for a in calls] == ["random", "random", "mixed"]
    assert ["--w-wasted-shot" in a for a in calls] == [False, False, True]
    home = tmp_path / "league" / "lg"
    state = json.loads((home / "league.json").read_text())
    assert state["settings"]["scratch_decisions"] == {"tank": 6_000_000, "ranged": 12_000_000}
    assert [g["train_args"] for g in state["generations"]] == [
        "--spawn random --w-time 0.0005", "--spawn random --w-time 0.0005",
        "--spawn mixed --w-time 0.0005 --w-wasted-shot 0.002"]
    report = (home / "report.md").read_text()
    assert "5,000,000 decisions per generation (from scratch: tank 6,000,000, ranged 12,000,000)" in report
    assert ("Extra training options: `--spawn mixed --w-time 0.0005 --w-wasted-shot 0.002`; from scratch: "
            "`--spawn random --w-time 0.0005`.") in report
    # Resuming with more generations keeps the settings; other training options are refused.
    assert tool.main([*argv[:3], "4", *argv[4:]], **fakes.hooks()) == 0
    assert len(fakes.train_calls) == 4 and option(fakes.train_calls[3], "--spawn") == "mixed"
    with pytest.raises(SystemExit):
        tool.main([*argv[:-1], "--spawn mixed"], **fakes.hooks())
    # --gen-decisions is not a setting: a resumed league takes it for the new generations.
    assert tool.main([*argv[:3], "5", *argv[4:], "--gen-decisions", "5=10000000", "--gen-decisions", "9=1"],
                     **fakes.hooks()) == 0
    assert [option(a, "--decisions") for a in fakes.train_calls] == [
        "12000000", "6000000", "5000000", "5000000", "10000000"]
    state = json.loads((home / "league.json").read_text())
    assert [g["decisions"] for g in state["generations"]] == [12_000_000, 6_000_000, 5_000_000, 5_000_000,
                                                              10_000_000]
    assert "Decisions set per generation (`--gen-decisions`): generation 5 10,000,000." in (
        home / "report.md").read_text()
    for bad in ("5", "0=10", "5=0", "x=10"):
        with pytest.raises(SystemExit):
            tool.parse_args(["--name", "x", "--gen-decisions", bad])


def last_option(argv, name):
    return argv[len(argv) - 1 - argv[::-1].index(name) + 1]


def test_role_training_options_follow_every_generation_of_their_role(tmp_path):
    tool = load_tool()
    fakes = Fakes()
    argv = ["--name", "lg", "--generations", "3", "--root", str(tmp_path / "league"), "--start", "tank=scratch",
            "--start", "ranged=scratch", "--first-role", "ranged", "--cache", str(tmp_path / "cache"),
            "--scratch-train-args", "--spawn random",
            "--train-args", "--spawn mixed --w-wasted-shot 0.002",
            "--role-train-args", "ranged=--w-wasted-shot 0.01 --spawn-min-distance 100"]
    assert tool.main(argv, **fakes.hooks()) == 0
    calls = fakes.train_calls
    # Appended after the scratch or common options, so the role's values come last and win.
    assert [last_option(a, "--w-wasted-shot") if "--w-wasted-shot" in a else None for a in calls] == [
        "0.01", None, "0.01"]
    assert [option(a, "--spawn") for a in calls] == ["random", "random", "mixed"]
    assert ["--spawn-min-distance" in a for a in calls] == [True, False, True]
    home = tmp_path / "league" / "lg"
    state = json.loads((home / "league.json").read_text())
    assert state["settings"]["role_train_args"] == {"ranged": "--w-wasted-shot 0.01 --spawn-min-distance 100"}
    assert [g["train_args"] for g in state["generations"]] == [
        "--spawn random --w-wasted-shot 0.01 --spawn-min-distance 100", "--spawn random",
        "--spawn mixed --w-wasted-shot 0.002 --w-wasted-shot 0.01 --spawn-min-distance 100"]
    assert ("Extra training options per role (after the others): "
            "ranged `--w-wasted-shot 0.01 --spawn-min-distance 100`.") in (home / "report.md").read_text()
    # Part of the settings: resuming needs the same per-role options.
    assert tool.main([*argv[:3], "4", *argv[4:]], **fakes.hooks()) == 0
    assert last_option(fakes.train_calls[3], "--w-wasted-shot") == "0.002"  # generation 4 is a tank
    for changed in ([*argv[:-1], "ranged=--w-wasted-shot 0.02"], argv[:-2]):
        with pytest.raises(SystemExit):
            tool.main([*changed[:3], "5", *changed[4:]], **fakes.hooks())
    # Without the option, the settings have no per-role entry (leagues started before it still resume).
    plain = Fakes()
    assert tool.main(league_argv(tmp_path / "plain", 1), **plain.hooks()) == 0
    assert "role_train_args" not in json.loads((tmp_path / "plain" / "league" / "lg" / "league.json").read_text())[
        "settings"]
    for bad in (["--role-train-args", "scout=--w-draw 0.1"], ["--role-train-args", "tank"],
                ["--role-train-args", "tank=--w-draw 0.1", "--role-train-args", "tank=--w-time 0.1"],
                ["--role-train-args", "tank=--spawn 'random"]):
        with pytest.raises(SystemExit):
            tool.parse_args(["--name", "x", *bad])
    assert tool.parse_args(["--name", "x", "--role-train-args", "tank="]).role_train_args == {"tank": ""}


def test_refusals_and_generation_zero(tmp_path, monkeypatch):
    tool = load_tool()
    hooks = {**Fakes().hooks(), "dirty": lambda: True}
    with pytest.raises(SystemExit, match="uncommitted"):
        tool.main(league_argv(tmp_path), **hooks)
    assert not (tmp_path / "league").exists()
    models = {}
    for name, commit in (("tank_vs_ranged_v2", "1"), ("tank_vs_ranged_v3", "2"), ("ranged_vs_tank_v3", "3")):
        models[name] = {"git_commit": commit * 40}
    args = tool.parse_args(["--name", "x"])
    monkeypatch.setattr(tool, "is_ancestor", lambda a, b: (a, b) == ("2" * 40, "3" * 40))
    start, first = tool.generation_zero(args, models)
    assert start["tank"]["spec"] == "model:tank_vs_ranged_v3" and start["ranged"]["label"] == "ranged_vs_tank_v3"
    assert first == "tank"  # tank_v3 was trained from the older commit
    monkeypatch.setattr(tool, "is_ancestor", lambda a, b: False)
    assert tool.generation_zero(args, models)[1] == "ranged"
    for bad in (["--start", "scout=model:x"], ["--start", "tank=teacher"]):
        with pytest.raises(SystemExit):
            tool.generation_zero(tool.parse_args(["--name", "x", *bad]), models)
    with pytest.raises(SystemExit):
        tool.parse_args(["--name", "bad-name"])
    with pytest.raises(SystemExit, match="newest opponent"):
        tool.candidates_for([{"label": "teacher", "spec": "teacher"}], "r0")
    cands = tool.candidates_for([{"label": "chase_fire", "spec": "chase_fire"}, {"label": "r0", "spec": "dqn:r0.pt"}],
                                "r0")
    assert [(c.name, c.kind) for c in cands] == [("chase_fire", "history"), ("r0", "latest"), ("idle", "idle")]


def random_checkpoint(path, matchup):
    torch = pytest.importorskip("torch")
    from rloop_rl import config_to_dict
    from rloop_rl.dqn import NetworkConfig, QNetwork, build_metadata, save_checkpoint
    import rloop_native as rn
    torch.manual_seed(len(matchup))
    save_checkpoint(str(path), QNetwork(NetworkConfig()),
                    build_metadata(NetworkConfig(), matchup=matchup, repeat=6, reward_weights={"hp": 0.5}, gamma=0.99,
                                   n_step=3, decisions=1, commit="d" * 40, arena=config_to_dict(rn.ArenaConfig())))


def test_two_real_generations(tmp_path):
    pytest.importorskip("torch")
    tool = load_tool()
    random_checkpoint(tmp_path / "t0.pt", "tank_vs_ranged")
    random_checkpoint(tmp_path / "r0.pt", "ranged_vs_tank")
    registry = tmp_path / "models.json"
    registry.write_text('{"schema_version": 1, "models": {}}')
    train_args = ("--device cpu --max-ticks 300 --buffer-size 500 --learning-starts 64 --batch-size 16 "
                  "--eval-interval 128 --eval-target-games 1 --eval-games 1 --log-interval 128")
    argv = league_argv(tmp_path, 2, "--decisions", "128", "--envs", "4", "--threads", "1", "--seeds", "5",
                       "--bootstrap", "5", "--registry", str(registry), "--no-plot", "--train-args", train_args)
    assert tool.main(argv, dirty=lambda: False) == 0
    home = tmp_path / "league" / "lg"
    state = json.loads((home / "league.json").read_text())
    assert [g["label"] for g in state["generations"]] == ["lg_g01_tank", "lg_g02_ranged"]
    config = json.loads((home / "gen_02_ranged" / "config.json").read_text())
    assert config["mirror"] and config["resolved"]["init_from"]["spec"] == f"dqn:{tmp_path / 'r0.pt'}"
    assert config["eval_target"] == "lg_g01_tank" and config["envs"] == 4 and config["decisions"] == 128
    assert config["eval_select"] == "lg_g01_tank=0.5,t0=0.5"  # t0 is a history agent of generation 2
    assert state["generations"][1]["best"]["selection"] is not None
    assert (home / "gen_02_ranged" / "traces" / "analysis" / "summary.md").exists()
    ratings = json.loads((home / "cross_play" / "after_gen_02" / "ratings.json").read_text())["ratings"]
    assert {x["label"] for x in ratings["tank"]} == {"t0", "lg_g01_tank", "teacher", "random:1"}
    assert {x["label"] for x in ratings["ranged"]} == {"r0", "lg_g02_ranged", "teacher", "random:1"}
    assert np.isfinite([x["rating"] for x in ratings["tank"]]).all()
    assert "## Ratings: tank" in (home / "report.md").read_text()
