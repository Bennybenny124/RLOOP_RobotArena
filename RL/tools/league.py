"""Automated alternating training: a league of Tank and Ranged generations with a PFSP pool.

Generation 0 is the latest registered agent of each role (or --start). Generations 1..N train
the two roles in turn, each fine-tuned from the previous generation of its role (--init-from)
with mirror augmentation (with --start ROLE=scratch, generation 0 of that role is its native
teacher and the role's first generation trains from a random network for --scratch-decisions,
with --scratch-train-args when given; --role-train-args adds options to every generation of one role),
against an opponent pool weighted by prioritized fictitious self-play
(rloop_rl.league) from the cross-play matrix, with a floor for the older agents of the other role;
best.pt is selected by the score rate against the newest opponent generation and, with
--select-history-weight, against those older agents. After each generation the cross-play matrix
is extended (cross_play.py, cached) and the new generation's matches against the newest opponent
are traced and analyzed per side.

Everything goes to <root>/<name>/: gen_<NN>_<role>/ (a train_dqn.py run plus traces/),
models/<label>.pt (best.pt of each generation, named for the matrix), cross_play/after_gen_<NN>/,
league.json (settings, per-generation pools and results, rating history) and report.md.
Rerunning the same --name resumes after the last completed generation. Nothing is uploaded.

  RLOOP_NATIVE_DIR=<build>/python python RL/tools/league.py --name league1 --generations 4 --threads 4
"""
import argparse
import importlib.util
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
TOOLS = os.path.dirname(os.path.abspath(__file__))
RL_DIR = os.path.dirname(TOOLS)
REPO = os.path.dirname(RL_DIR)
sys.path.insert(0, RL_DIR)

from rloop_rl.league import FLOORS, Candidate, generation_roles, pfsp_pool, pool_arguments, score_rates
from rloop_rl.model_registry import load_registry, name_matchup, sha256_file

STATE_VERSION = 1
LABEL = re.compile(r"^[A-Za-z0-9_]+$")
# Fixed per-generation training recipe (the manual rounds #55, #58, #60).
RECIPE = ["--mirror", "--buffer-size", "1000000", "--learning-starts", "100000", "--seed", "0"]


def parse_args(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--name", required=True, help="league name (letters, digits, _)")
    p.add_argument("--generations", type=int, default=4)
    p.add_argument("--matchup", default="tank_vs_ranged", help="<role>_vs_<role> of the cross-play matrix")
    p.add_argument("--first-role", help="role of generation 1 (default: the role whose latest registered agent "
                                        "was trained from the older commit)")
    p.add_argument("--start", action="append", default=[], metavar="ROLE=SPEC",
                   help="generation 0 of a role: model:<name>, dqn:<path> or scratch (the role's teacher is "
                        "generation 0 and its first generation starts from a random network; default: latest "
                        "registered model)")
    p.add_argument("--history-floor", type=float, default=FLOORS["history"],
                   help="pool share kept for the older agents of the other role together (0 = none)")
    p.add_argument("--select-history-weight", type=float, default=0.5,
                   help="weight of the older agents in the pool, together, when best.pt is selected; the newest "
                        "opponent has the rest (0 = select by the win rate against the newest opponent only)")
    p.add_argument("--decisions", type=int, default=5_000_000)
    p.add_argument("--scratch-decisions", action="append", default=[], metavar="[ROLE=]N",
                   help="decisions of a generation that starts from scratch, for every role or for ROLE "
                        "(repeatable; default: --decisions)")
    p.add_argument("--gen-decisions", action="append", default=[], metavar="GEN=N",
                   help="decisions of generation GEN, overriding --decisions and --scratch-decisions (repeatable; "
                        "not part of the settings, so it may be given when a league is resumed or extended)")
    p.add_argument("--envs", type=int, default=64)
    p.add_argument("--threads", type=int, default=4)
    p.add_argument("--seeds", default="1000-1099", help="held-out seeds for cross-play and traces")
    p.add_argument("--bootstrap", type=int, default=1000)
    p.add_argument("--root", default=os.path.join("runs", "league"))
    p.add_argument("--registry", default=None,
                   help="registry for generation 0 and cross-play (for tests: train_dqn.py and trace_match.py "
                        "always resolve model:<name> through RL/models.json)")
    p.add_argument("--cache", default=os.path.join("runs", "cross_play", "cache"))
    p.add_argument("--train-args", default="", help="extra train_dqn.py options, e.g. for smoke runs")
    p.add_argument("--scratch-train-args", default=None,
                   help="extra train_dqn.py options of the generations that start from scratch, instead of "
                        "--train-args (default: --train-args)")
    p.add_argument("--role-train-args", action="append", default=[], metavar="ROLE=ARGS",
                   help="extra train_dqn.py options for every generation of ROLE, appended after --train-args or "
                        "--scratch-train-args so they take precedence (repeatable, once per role)")
    p.add_argument("--no-plot", action="store_true", help="no heat maps in the per-generation analysis")
    args = p.parse_args(argv)
    if not LABEL.match(args.name):
        p.error("--name may hold only letters, digits and _")
    if args.generations < 1 or args.envs < 1 or args.decisions < 1 or args.threads < 1:
        p.error("--generations, --envs, --decisions and --threads must be at least 1")
    if not 0 <= args.history_floor <= 0.5 or not 0 <= args.select_history_weight < 1:
        p.error("--history-floor must be in [0, 0.5] and --select-history-weight in [0, 1)")
    args.roles = tuple(args.matchup.split("_vs_"))
    if len(args.roles) != 2 or args.roles[0] == args.roles[1]:
        p.error("--matchup must be <role>_vs_<other role>")
    if args.first_role is not None and args.first_role not in args.roles:
        p.error(f"--first-role must be one of {args.roles}")
    scratch = {role: args.decisions for role in args.roles}
    for item in args.scratch_decisions:
        role, sep, n = item.rpartition("=")
        if sep and role not in args.roles:
            p.error(f"--scratch-decisions {item!r}: ROLE must be one of {args.roles}")
        try:
            value = int(n)
        except ValueError:
            p.error(f"--scratch-decisions {item!r}: expected [ROLE=]N")
        if value < 1:
            p.error("--scratch-decisions must be at least 1")
        for r in ([role] if sep else args.roles):
            scratch[r] = value
    args.scratch_decisions = scratch
    per_gen = {}
    for item in args.gen_decisions:
        gen, sep, n = item.partition("=")
        try:
            gen, n = int(gen), int(n)
        except ValueError:
            p.error(f"--gen-decisions {item!r}: expected GEN=N")
        if not sep or gen < 1 or n < 1:
            p.error(f"--gen-decisions {item!r}: GEN and N must be at least 1")
        per_gen[gen] = n
    args.gen_decisions = per_gen
    per_role = {}
    for item in args.role_train_args:
        role, sep, extra = item.partition("=")
        if not sep or role not in args.roles:
            p.error(f"--role-train-args {item!r}: expected ROLE=ARGS with ROLE one of {args.roles}")
        if role in per_role:
            p.error(f"--role-train-args: {role} given twice")
        try:
            shlex.split(extra)
        except ValueError as error:
            p.error(f"--role-train-args {item!r}: {error}")
        per_role[role] = extra
    args.role_train_args = per_role
    return args


def other(roles, role):
    return roles[1] if role == roles[0] else roles[0]


def git_dirty():
    out = subprocess.run(["git", "status", "--porcelain", "--untracked-files=no"], cwd=REPO, capture_output=True,
                         text=True, check=True).stdout.strip()
    return bool(out)


def is_ancestor(a, b):
    return subprocess.run(["git", "merge-base", "--is-ancestor", a, b], cwd=REPO).returncode == 0


def entry_for_spec(spec):
    """Generation-0 entry {"label", "spec", "path"} for model:<name> or dqn:<path>; for scratch,
    the role's teacher, marked as not a starting point for training."""
    if spec == "scratch":
        return {"label": "teacher", "spec": "teacher", "path": None, "scratch": True}
    kind, _, arg = spec.partition(":")
    if kind == "model" and arg:
        return {"label": arg, "spec": spec, "path": None}
    if kind == "dqn" and arg:
        label = os.path.splitext(os.path.basename(arg))[0]
        if not LABEL.match(label):
            raise SystemExit(f"--start {spec}: the file name must hold only letters, digits and _")
        return {"label": label, "spec": spec, "path": arg}
    raise SystemExit(f"--start: {spec!r} is neither model:<name>, dqn:<path> nor scratch")


def generation_zero(args, models):
    """({role: entry}, first role) of generation 0."""
    start = {}
    for item in args.start:
        role, sep, spec = item.partition("=")
        if not sep or role not in args.roles:
            raise SystemExit(f"--start {item!r}: expected ROLE=SPEC with ROLE in {args.roles}")
        start[role] = {**entry_for_spec(spec), "role": role}
    for role in args.roles:
        if role in start:
            continue
        matchup = f"{role}_vs_{other(args.roles, role)}"
        names = [n for n in models if name_matchup(n) == matchup]
        if not names:
            raise SystemExit(f"no registered {matchup} model; pass --start {role}=<spec>")
        latest = max(names, key=lambda n: int(n.rsplit("_v", 1)[1]))
        start[role] = {**entry_for_spec(f"model:{latest}"), "role": role, "git_commit": models[latest]["git_commit"]}
    first = args.first_role
    if first is None:
        a, b = (start[r].get("git_commit") for r in args.roles)
        if a is None or b is None:
            raise SystemExit("--first-role is needed when generation 0 is not two registered models")
        first = args.roles[0] if is_ancestor(a, b) else args.roles[1]
    return start, first


def load_tool(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(TOOLS, f"{name}.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run_cross_play(argv):
    """cross_play.py in this process (it only reads checkpoints on the CPU)."""
    return load_tool("cross_play").main(argv)


def run_tool(script, argv, log):
    with open(log, "a", encoding="utf-8") as f:
        subprocess.run([sys.executable, os.path.join(TOOLS, script), *argv], stdout=f, stderr=subprocess.STDOUT,
                       check=True, env=os.environ.copy())


def run_train(argv, log):
    run_tool("train_dqn.py", argv, log)


def run_traces(trace_argv, analyze_argv, log):
    run_tool("trace_match.py", trace_argv, log)
    run_tool("analyze_matches.py", analyze_argv, log)


def write_json(path, data):
    tmp = f"{path}.tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=1)
    os.replace(tmp, path)


def candidates_for(entries, latest_label):
    """Pool candidates from the opponent role's cross-play entries ({"label", "spec"} of
    ratings.json): the registered models, generation 0 and every league generation of that role
    (``latest_label`` is "latest", the others "history"), the teacher and random; plus idle,
    which is not in the matrix. The teacher is "latest" when it is the newest opponent (generation
    0 of a role that starts from scratch)."""
    cands = []
    for e in entries:
        if e["spec"] == "teacher" and e["label"] == latest_label:
            cands.append(Candidate("teacher", "teacher", e["label"], "latest"))
        elif e["spec"] == "teacher":
            cands.append(Candidate("teacher", "teacher", e["label"], "teacher"))
        elif e["spec"].startswith("random"):
            cands.append(Candidate("random", e["spec"], e["label"], "random"))
        else:
            name = re.sub(r"[^A-Za-z0-9_]", "_", e["label"])
            cands.append(Candidate(name, e["spec"], e["label"], "latest" if e["label"] == latest_label else "history"))
    if not any(c.kind == "latest" for c in cands):
        raise SystemExit(f"the newest opponent {latest_label!r} is missing from the cross-play matrix")
    return cands + [Candidate("idle", "constant:0", None, "idle")]


def eval_selection(pool, history_weight):
    """--eval-select for train_dqn.py: the newest opponent with weight 1 - ``history_weight`` and
    the history agents with an env slot sharing ``history_weight``; None (the win rate against
    the newest opponent) when there are none or the weight is 0."""
    latest = next(e["name"] for e in pool if e["kind"] == "latest")
    history = [e["name"] for e in pool if e["kind"] == "history" and e["envs"] > 0]
    if not history or history_weight == 0:
        return None
    weights = [(latest, 1.0 - history_weight)] + [(n, history_weight / len(history)) for n in history]
    return ",".join(f"{n}={w:.6g}" for n, w in weights)


def run_league(args, train=run_train, cross_play=run_cross_play, traces=run_traces, dirty=git_dirty, models=None):
    if dirty():
        raise SystemExit("uncommitted changes to tracked files: commit them first, so that every generation "
                         "records a clean training commit")
    models = load_registry(args.registry) if models is None else models
    home = os.path.join(args.root, args.name)
    os.makedirs(os.path.join(home, "models"), exist_ok=True)
    state_path = os.path.join(home, "league.json")
    start, first = generation_zero(args, models)
    floors = {**FLOORS, "history": args.history_floor}
    settings = {"roles": list(args.roles), "matchup": args.matchup, "first_role": first, "decisions": args.decisions,
                "scratch_decisions": args.scratch_decisions, "envs": args.envs, "seeds": args.seeds, "floors": floors,
                "select_history_weight": args.select_history_weight, "recipe": RECIPE, "train_args": args.train_args,
                "scratch_train_args": args.scratch_train_args}
    if args.role_train_args:  # only when given, so leagues started before the option still resume
        settings["role_train_args"] = args.role_train_args
    if os.path.exists(state_path):
        with open(state_path, encoding="utf-8") as f:
            state = json.load(f)
        if state["settings"] != settings or state["start"] != start:
            raise SystemExit(f"{state_path} was started with other settings; use another --name")
    else:
        state = {"version": STATE_VERSION, "name": args.name, "settings": settings, "start": start,
                 "generations": [], "ratings": []}
        write_json(state_path, state)
    roles = generation_roles(first, other(args.roles, first), args.generations)
    row_role = args.roles[0]

    def cross(after):
        includes = []
        for e in list(state["start"].values()) + state["generations"]:
            if e["spec"].startswith("dqn:"):
                includes += ["--include", f"{e['role']}={e['spec']}"]
        out = os.path.join(home, "cross_play", f"after_gen_{after:02d}")
        argv = ["--matchup", args.matchup, "--seeds", args.seeds, "--threads", str(args.threads), "--cache",
                args.cache, "--out", out, "--bootstrap", str(args.bootstrap), *includes]
        if args.registry:
            argv += ["--registry", args.registry]
        cross_play(argv)
        with open(os.path.join(out, "matrix.json"), encoding="utf-8") as f:
            matrix = json.load(f)
        with open(os.path.join(out, "ratings.json"), encoding="utf-8") as f:
            ratings = json.load(f)["ratings"]
        state["ratings"] = [r for r in state["ratings"] if r["after_gen"] != after]
        state["ratings"].append({"after_gen": after, "ratings": {role: [{"label": x["label"], "rating": x["rating"],
                                                                         "ci95": x["ci95"]} for x in xs]
                                                                  for role, xs in ratings.items()}})
        write_json(state_path, state)
        return matrix, ratings

    for g in range(len(state["generations"]) + 1, args.generations + 1):
        role = roles[g - 1]
        opp_role = other(args.roles, role)
        matrix, ratings = cross(g - 1)
        learner = ([state["start"][role]] + [x for x in state["generations"] if x["role"] == role])[-1]
        latest = ([state["start"][opp_role]] + [x for x in state["generations"] if x["role"] == opp_role])[-1]
        cands = candidates_for(ratings[opp_role], latest["label"])
        scratch = bool(learner.get("scratch"))
        # A learner from scratch has no results yet: its pool follows the floors alone.
        rates = {} if scratch else score_rates(matrix, learner["label"], learner_is_row=(role == row_role))
        pool = pfsp_pool(cands, rates, args.envs, floors=floors)
        opponents, schedule = pool_arguments(pool)
        selection = eval_selection(pool, args.select_history_weight)
        label = f"{args.name}_g{g:02d}_{role}"
        run_name = f"gen_{g:02d}_{role}"
        run_dir = os.path.join(home, run_name)
        log = os.path.join(home, f"{run_name}.log")
        init_from = "scratch" if scratch else learner["label"]
        decisions = args.gen_decisions.get(g, args.scratch_decisions[role] if scratch else args.decisions)
        train_args = args.scratch_train_args if scratch and args.scratch_train_args is not None else args.train_args
        if role in args.role_train_args:
            train_args = " ".join(a for a in (train_args, args.role_train_args[role]) if a)
        print(f"[gen {g}] {role} from {init_from} against {latest['label']}: "
              + ", ".join(f"{e['name']} {e['envs']}" for e in pool if e["envs"]), flush=True)
        t0 = time.time()
        train(["--name", run_name, "--runs-root", home, "--force", "--matchup", f"{role}_vs_{opp_role}",
               "--threads", str(args.threads), "--envs", str(args.envs), "--decisions", str(decisions),
               *RECIPE, *([] if scratch else ["--init-from", learner["spec"]]), "--opponents", opponents,
               "--schedule", schedule,
               "--eval-target", latest["label"], *(["--eval-select", selection] if selection else []),
               *shlex.split(train_args)], log)
        model = os.path.join(home, "models", f"{label}.pt")
        shutil.copyfile(os.path.join(run_dir, "best.pt"), model)
        traces(["--matchup", f"{role}_vs_{opp_role}", "--a", f"dqn:{model}", "--b", latest["spec"],
                "--seeds", args.seeds, "--select", "all", "--no-plot", "--threads", str(args.threads),
                "--out", os.path.join(run_dir, "traces")],
               [os.path.join(run_dir, "traces"), "--out", os.path.join(run_dir, "traces", "analysis")]
               + (["--no-plot"] if args.no_plot else []), log)
        with open(os.path.join(run_dir, "config.json"), encoding="utf-8") as f:
            commit = json.load(f)["resolved"]["git_commit"]
        with open(os.path.join(run_dir, "metrics.jsonl"), encoding="utf-8") as f:
            best = [r for r in map(json.loads, f) if r.get("kind") == "eval" and r.get("best")][-1]
        target = best["opponents"][latest["label"]]
        state["generations"].append({
            "gen": g, "role": role, "label": label, "spec": f"dqn:{model}", "path": model, "dir": run_dir,
            "init_from": init_from, "decisions": decisions, "train_args": train_args, "eval_target": latest["label"],
            "eval_select": selection,
            "pool": pool,
            "best": {"decisions": best["decisions"], "win": target["win"], "loss": target["loss"],
                     "draw": target["draw"], "selection": best.get("selection", {}).get("score")},
            "sha256": sha256_file(model), "git_commit": commit, "seconds": round(time.time() - t0)})
        write_json(state_path, state)
        write_report(home, state)
    cross(args.generations)
    write_report(home, state)
    print(f"league {args.name}: {len(state['generations'])} generations; report in {home}/report.md", flush=True)
    return 0


def write_report(home, state):
    s = state["settings"]
    scratch = s.get("scratch_decisions", s["decisions"])
    if not isinstance(scratch, dict):  # leagues started before per-role values
        scratch = {role: scratch for role in s["roles"]}
    values = sorted(set(scratch.values()))
    if values == [s["decisions"]]:
        scratch_text = ""
    elif len(values) == 1:
        scratch_text = f" ({values[0]:,} from scratch)"
    else:
        scratch_text = " (from scratch: " + ", ".join(f"{r} {scratch[r]:,}" for r in s["roles"]) + ")"
    lines = [f"# League {state['name']}", "",
             f"{s['matchup']}, {s['decisions']:,} decisions per generation" + scratch_text
             + f", {s['envs']} envs, seeds {s['seeds']} "
             f"for cross-play and traces. Generation 0: " +
             ", ".join(f"{r} `{e['label']}`" for r, e in state["start"].items()) + ".", "",
             *([f"Extra training options: `{s['train_args']}`; from scratch: `{s['scratch_train_args']}`.", ""]
               if s.get("scratch_train_args") is not None else []),
             *([("Extra training options per role (after the others): "
                 + "; ".join(f"{r} `{s['role_train_args'][r]}`" for r in s["roles"] if r in s["role_train_args"])
                 + "."), ""] if s.get("role_train_args") else []),
             "## Generations", "",
             "| Gen | Role | From | Target | Best at | vs target (W/L/D) | Selection score | Minutes "
             "| Pool (env slots) |",
             "|---|---|---|---|---|---|---|---|---|"]
    for g in state["generations"]:
        pool = ", ".join(f"{e['name']} {e['envs']}" for e in g["pool"] if e["envs"])
        b = g["best"]
        score = "" if b.get("selection") is None else f"{b['selection']:.3f}"
        lines.append(f"| {g['gen']} | {g['role']} | `{g['init_from']}` | `{g['eval_target']}` | {b['decisions']:,} | "
                     f"{b['win']}/{b['loss']}/{b['draw']} | {score} | {g['seconds'] / 60:.0f} | {pool} |")
    usual = {g["gen"]: scratch[g["role"]] if g["init_from"] == "scratch" else s["decisions"]
             for g in state["generations"]}
    overrides = [g for g in state["generations"] if g.get("decisions", usual[g["gen"]]) != usual[g["gen"]]]
    if overrides:
        lines += ["", "Decisions set per generation (`--gen-decisions`): "
                  + ", ".join(f"generation {g['gen']} {g['decisions']:,}" for g in overrides) + "."]
    lines += ["", "Training evaluation: seeds 0-49 against the target and 0-19 against the other pool opponents, "
              "both sides. Selection score: the weighted score rate that selected best.pt (`eval_select` in "
              "`league.json`; empty when best.pt was selected by the win rate against the target). Per-side "
              "analyses: `gen_<NN>_<role>/traces/analysis/summary.md`.", ""]
    for role in s["roles"]:
        labels = []
        for r in state["ratings"]:
            for x in r["ratings"].get(role, []):
                if x["label"] not in labels:
                    labels.append(x["label"])
        if not labels:
            continue
        afters = [r["after_gen"] for r in state["ratings"]]
        lines += [f"## Ratings: {role}", "", "| Entry | " + " | ".join(f"after gen {a}" for a in afters) + " |",
                  "|---|" + "---|" * len(afters)]
        for label in labels:
            cells = []
            for r in state["ratings"]:
                x = next((x for x in r["ratings"].get(role, []) if x["label"] == label), None)
                cells.append(f"{x['rating']:.0f} [{x['ci95'][0]:.0f}, {x['ci95'][1]:.0f}]" if x else "")
            lines.append(f"| `{label}` | " + " | ".join(cells) + " |")
        lines.append("")
    if state["ratings"]:
        last = state["ratings"][-1]["after_gen"]
        lines += [f"Bradley–Terry ratings on the Elo scale with 95% intervals; full matrices in "
                  f"`cross_play/after_gen_<NN>/` (latest: `after_gen_{last:02d}`)."]
    with open(os.path.join(home, "report.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines).rstrip() + "\n")


def main(argv=None, **hooks):
    return run_league(parse_args(argv), **hooks)


if __name__ == "__main__":
    sys.exit(main())
