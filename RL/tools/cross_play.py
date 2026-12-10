"""Cross-play matrix and Bradley–Terry ratings of registered agents and baselines.

Every entry of the first role of --matchup (rows, for example Tank) plays every entry of the
second role (columns, for example Ranged) on the same held-out seeds, each seed once from each
side with mirrored spawn jitter, like match.py. The entries of a role are the registered models
trained for that role against the other one (RL/models.json) plus the role's native teacher and
random:1, minus DEFAULT_EXCLUDED (listed with the reason in the outputs); --include and
--exclude adjust the lists.

Each pair's result is cached under --cache, keyed by everything that decides it (see
cache_key), so adding a model only plays the new pairs. Writes to --out:
  matrix.json, matrix.md    per pair W/L/D, win rate of the row entry, mean phi_end, per side
  ratings.json, ratings.md  Bradley–Terry ratings (Elo scale) with bootstrap 95% intervals

  RLOOP_NATIVE_DIR=<build>/python python RL/tools/cross_play.py --threads 4 --out runs/cross_play/all
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
RL_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, RL_DIR)
import numpy as np
import rloop_native as rn

from rloop_rl import config_to_dict, make_policy, parse_matchup, run_matches
from rloop_rl.model_registry import load_registry, name_matchup, resolve, sha256_file
from rloop_rl.rating import ELO_MEAN, ELO_PER_UNIT, PRIOR_SD, bootstrap_intervals, fit_bradley_terry, to_elo

CACHE_VERSION = 1
# DQN inference always runs on the CPU, like match.py: on a GPU, rounding differences can flip
# the greedy action where two Q-values are nearly equal, and so change a few match results.
INFERENCE_DEVICE = "cpu"
BUILTINS = ("teacher", "chase_fire", "random:1")
# Registered models left out unless --include names them, with the reason shown in the outputs.
DEFAULT_EXCLUDED = {
    "model:tank_vs_ranged_v1": "trained before mirror augmentation; plays two very different strategies on the two "
                               "spawn sides; superseded by tank_vs_ranged_v2",
    "chase_fire": "its path-finding is not mirror-symmetric: it gets stuck far more often from one spawn side than "
                  "from the other (#60), so its results depend on the side as much as on its opponent",
}
# The code that decides a match: the Core and native teachers, the bindings, and the Python
# side of scenarios, built-in opponents, DQN inference and the match runner.
CODE_PATHS = ("Source/RLOOP_RobotArena", "RL/bindings", "RL/rloop_rl/match_runner.py", "RL/rloop_rl/scenarios.py",
              "RL/rloop_rl/opponents.py", "RL/rloop_rl/reward.py", "RL/rloop_rl/dqn/network.py",
              "RL/rloop_rl/dqn/policy.py")


def parse_seeds(text):
    """'1000-1099' or '1000,1005-1007' -> list of seeds (no repeats)."""
    seeds = []
    for part in text.split(","):
        first, sep, last = part.partition("-")
        try:
            lo, hi = int(first), int(last) if sep else int(first)
        except ValueError:
            raise ValueError(f"invalid seed range {part!r}") from None
        if hi < lo:
            raise ValueError(f"invalid seed range {part!r}")
        seeds.extend(range(lo, hi + 1))
    if len(set(seeds)) != len(seeds):
        raise ValueError("seeds repeat")
    return seeds


def parse_args(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--matchup", default="tank_vs_ranged", help="<row role>_vs_<column role>")
    p.add_argument("--seeds", default="1000-1099", help="seeds and ranges, e.g. 1000-1099 or 1000,1005-1007")
    p.add_argument("--jitter-cm", type=float, default=30.0)
    p.add_argument("--repeat", type=int, default=6)
    p.add_argument("--threads", type=int, default=1)
    p.add_argument("--include", action="append", default=[], metavar="SPEC",
                   help="add an entry (model:<name> joins the role it was trained for; dqn:<path> needs "
                        "ROLE=dqn:<path>; a built-in spec joins both roles); overrides the default exclusions")
    p.add_argument("--exclude", action="append", default=[], metavar="SPEC", help="remove an entry from both roles")
    p.add_argument("--registry", default=None, help="model registry (default RL/models.json)")
    p.add_argument("--cache", default=os.path.join("runs", "cross_play", "cache"))
    p.add_argument("--out", required=True, help="output directory")
    p.add_argument("--bootstrap", type=int, default=1000, help="bootstrap replicates for the rating intervals")
    args = p.parse_args(argv)
    try:
        args.seed_list = parse_seeds(args.seeds)
        parse_matchup(args.matchup)
        args.roles = tuple(args.matchup.split("_vs_"))
    except ValueError as error:
        p.error(str(error))
    if args.threads < 1 or args.repeat < 1 or args.bootstrap < 1:
        p.error("--threads, --repeat and --bootstrap must be at least 1")
    return args


def code_version(repo_root):
    """{path: git object id at HEAD} of CODE_PATHS, or None if any of them differs from HEAD
    (uncommitted changes), in which case results are neither read from nor written to the cache."""
    try:
        dirty = subprocess.run(["git", "status", "--porcelain", "--", *CODE_PATHS], cwd=repo_root,
                               capture_output=True, text=True, check=True).stdout.strip()
        if dirty:
            return None
        return {path: subprocess.run(["git", "rev-parse", f"HEAD:{path}"], cwd=repo_root, capture_output=True,
                                     text=True, check=True).stdout.strip() for path in CODE_PATHS}
    except (OSError, subprocess.CalledProcessError):
        return None


def cache_key(row, col, settings, code):
    """sha256 of everything that decides a pair's result: both players' identities (checkpoint
    sha256 or built-in spec), the matchup, seeds, jitter, repeat, base arena, inference device
    and torch version, and code version."""
    payload = {"version": CACHE_VERSION, "row": row["identity"], "col": col["identity"], **settings, "code": code}
    return hashlib.sha256(json.dumps(payload, sort_keys=True).encode()).hexdigest()


def build_entries(args, models, downloader=None):
    """(rows, cols, excluded): entry dicts {"label", "spec", "identity", "path"} per role, and the
    default-excluded entries with their reasons."""
    row_role, col_role = args.roles
    entries = {row_role: [], col_role: []}
    excluded = []
    removed = set(args.exclude)
    included = set(args.include)

    def add(role, label, spec, identity, path=None):
        # The identity (cache key) of a checkpoint is its sha256 alone: the same weights give the
        # same results whatever their name or download path.
        if spec in removed or any(e["spec"] == spec for e in entries[role]):
            return
        entries[role].append({"label": label, "spec": spec, "identity": identity, "path": path})

    def add_model(name):
        learner, opponent = name_matchup(name).split("_vs_")
        if {learner, opponent} != {row_role, col_role}:
            return False
        path = resolve(name, registry=models, downloader=downloader)
        add(learner, name, f"model:{name}", {"sha256": sha256_file(path)}, path)
        return True

    for name in sorted(models):
        spec = f"model:{name}"
        if spec in DEFAULT_EXCLUDED and spec not in included:
            if spec not in removed:
                excluded.append({"spec": spec, "reason": DEFAULT_EXCLUDED[spec]})
            continue
        add_model(name)
    for spec in BUILTINS:
        if spec in DEFAULT_EXCLUDED and spec not in included:
            if spec not in removed:
                excluded.append({"spec": spec, "reason": DEFAULT_EXCLUDED[spec]})
            continue
        for role in (row_role, col_role):
            add(role, spec, spec, {"spec": spec})
    for spec in args.include:
        role, sep, rest = spec.partition("=")
        if sep and role in (row_role, col_role) and rest.startswith("dqn:"):
            add(role, os.path.splitext(os.path.basename(rest[4:]))[0], rest, {"sha256": sha256_file(rest[4:])},
                rest[4:])
        elif spec.startswith("model:"):
            if spec[6:] not in models or not add_model(spec[6:]):
                raise SystemExit(f"--include {spec}: not a registered model of {args.matchup}")
        elif spec.startswith("dqn:"):
            raise SystemExit(f"--include {spec}: give the role, e.g. {row_role}={spec}")
        else:
            make_policy(spec)  # validates the spec
            for role in (row_role, col_role):
                add(role, spec, spec, {"spec": spec})
    return entries[row_role], entries[col_role], excluded


def policy(entry, args):
    spec = entry["spec"]
    if entry["path"] is not None:
        spec = f"dqn:{entry['path']}"  # a model is already resolved and checked against the registry
    return make_policy(spec, args.repeat, "cpu")  # see INFERENCE_DEVICE


def play_pair(row, col, args, runner):
    report = runner(policy(row, args), policy(col, args), matchup=args.matchup, seeds=args.seed_list,
                    jitter_cm=args.jitter_cm, repeat=args.repeat, num_threads=args.threads)
    per_seed = {s: 0.0 for s in args.seed_list}
    for r in report.records:
        per_seed[r["seed"]] += {"win": 1.0, "draw": 0.5, "loss": 0.0}[r["result"]]
    s = report.summary
    return {"matches": s["matches"], "win": s["win"], "loss": s["loss"], "draw": s["draw"], "win_rate": s["win_rate"],
            "phi_end_mean": s["phi_end"]["mean"], "by_row_side": s["by_a_side"], "end": s["end"],
            "mean_ticks": s["mean_ticks"], "seed_scores": [per_seed[seed] for seed in args.seed_list]}


def fmt_ci(lo, hi):
    return f"[{lo:.0f}, {hi:.0f}]"


def write_outputs(args, rows, cols, excluded, pairs, settings):
    os.makedirs(args.out, exist_ok=True)
    n_r, n_c, n_s = len(rows), len(cols), len(args.seed_list)
    seed_scores = np.zeros((n_r, n_c, n_s))
    for (i, j), pair in pairs.items():
        seed_scores[i, j] = pair["seed_scores"]
    seed_games = np.full((n_r, n_c, n_s), 2.0)
    r, c = fit_bradley_terry(seed_scores.sum(axis=2), seed_games.sum(axis=2))
    lo, hi = bootstrap_intervals(seed_scores, seed_games, reps=args.bootstrap)
    row_role, col_role = args.roles
    rating_rows = {}
    for role, ents, values, offset, sign in ((row_role, rows, r, 0, 1), (col_role, cols, c, n_r, -1)):
        out = []
        for k, e in enumerate(ents):
            if role == row_role:
                score = sum(pairs[(k, j)]["win"] + 0.5 * pairs[(k, j)]["draw"] for j in range(n_c))
                matches = sum(pairs[(k, j)]["matches"] for j in range(n_c))
            else:
                score = sum(pairs[(i, k)]["loss"] + 0.5 * pairs[(i, k)]["draw"] for i in range(n_r))
                matches = sum(pairs[(i, k)]["matches"] for i in range(n_r))
            out.append({"label": e["label"], "spec": e["spec"], "rating": float(to_elo(values[k])),
                        "ci95": [float(to_elo(lo[offset + k])), float(to_elo(hi[offset + k]))],
                        "matches": matches, "score_rate": score / matches})
        rating_rows[role] = sorted(out, key=lambda x: -x["rating"])
    excluded_note = [f"- `{x['spec']}` is excluded by default: {x['reason']} (`--include {x['spec']}` adds it)."
                     for x in excluded]
    header = (f"{args.matchup}, seeds {args.seeds} (each from both sides), jitter {args.jitter_cm:g} cm, "
              f"repeat {args.repeat}")

    matrix = {"settings": settings, "rows": rows, "cols": cols, "excluded": excluded,
              "pairs": [{"row": rows[i]["label"], "col": cols[j]["label"], **pair}
                        for (i, j), pair in sorted(pairs.items())]}
    with open(os.path.join(args.out, "matrix.json"), "w", encoding="utf-8") as f:
        json.dump(matrix, f, indent=1)
    lines = [f"# Cross-play matrix", "", header, "",
             f"Win rate of the {row_role} entry (row), with W/L/D; each cell is {2 * n_s} matches.", "",
             f"| {row_role} \\ {col_role} | " + " | ".join(e["label"] for e in cols) + " |",
             "|---|" + "---|" * n_c]
    for i, e in enumerate(rows):
        cells = []
        for j in range(n_c):
            x = pairs[(i, j)]
            cells.append(f"{x['win_rate']:.1%} ({x['win']}/{x['loss']}/{x['draw']})")
        lines.append(f"| {e['label']} | " + " | ".join(cells) + " |")
    lines += [""] + excluded_note
    with open(os.path.join(args.out, "matrix.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines).rstrip() + "\n")

    with open(os.path.join(args.out, "ratings.json"), "w", encoding="utf-8") as f:
        json.dump({"settings": settings, "model": "bradley_terry", "prior_sd": PRIOR_SD, "elo_per_unit": ELO_PER_UNIT,
                   "elo_mean": ELO_MEAN, "bootstrap": args.bootstrap, "ratings": rating_rows, "excluded": excluded},
                  f, indent=1)
    lines = ["# Bradley–Terry ratings", "", header, "",
             f"Elo scale, mean of all entries {ELO_MEAN:g}; a draw counts as half a win. 95% intervals by bootstrap "
             f"over seeds ({args.bootstrap} replicates). Ratings compare entries of the same role only: the offset "
             "between the roles also absorbs the balance of the roles themselves.", ""]
    for role in (row_role, col_role):
        lines += [f"## {role}", "", "| Entry | Rating | 95% interval | Matches | Score |", "|---|---|---|---|---|"]
        for x in rating_rows[role]:
            lines.append(f"| {x['label']} | {x['rating']:.0f} | {fmt_ci(*x['ci95'])} | {x['matches']} | "
                         f"{x['score_rate']:.1%} |")
        lines.append("")
    lines += excluded_note
    with open(os.path.join(args.out, "ratings.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines).rstrip() + "\n")
    return rating_rows


def main(argv=None, runner=run_matches, downloader=None):
    args = parse_args(argv)
    models = load_registry(args.registry)
    rows, cols, excluded = build_entries(args, models, downloader)
    if not rows or not cols:
        raise SystemExit("each role needs at least one entry")
    code = code_version(os.path.dirname(RL_DIR))
    if code is None:
        print("warning: the code that decides a match differs from git HEAD (or git is unavailable); "
              "the cache is not used", file=sys.stderr, flush=True)
    inference = {"device": INFERENCE_DEVICE, "torch": None}
    if any(e["path"] is not None for e in rows + cols):
        import torch  # only with checkpoint entries
        inference["torch"] = torch.__version__
    settings = {"matchup": args.matchup, "seeds": args.seed_list, "jitter_cm": float(args.jitter_cm),
                "repeat": int(args.repeat), "arena": config_to_dict(rn.ArenaConfig()), "inference": inference}
    os.makedirs(args.cache, exist_ok=True)
    pairs, played = {}, 0
    for i, row in enumerate(rows):
        for j, col in enumerate(cols):
            key = cache_key(row, col, settings, code) if code is not None else None
            path = os.path.join(args.cache, f"{key}.json") if key else None
            if path and os.path.exists(path):
                with open(path, encoding="utf-8") as f:
                    pairs[(i, j)] = {**json.load(f)["result"], "key": key, "cached": True}
                continue
            result = play_pair(row, col, args, runner)
            played += 1
            print(f"{row['label']} vs {col['label']}: {result['win']}/{result['loss']}/{result['draw']}", flush=True)
            if path:
                tmp = f"{path}.tmp"
                with open(tmp, "w", encoding="utf-8") as f:
                    json.dump({"row": row["spec"], "col": col["spec"], "row_identity": row["identity"],
                               "col_identity": col["identity"], "result": result}, f)
                os.replace(tmp, path)
            pairs[(i, j)] = {**result, "key": key, "cached": False}
    rating_rows = write_outputs(args, rows, cols, excluded, pairs, {**settings, "code": code})
    print(f"{len(rows)} x {len(cols)} entries, {played} pairs played, {len(pairs) - played} from the cache; "
          f"outputs in {args.out}", flush=True)
    for role, ratings in rating_rows.items():
        print(f"{role}: " + ", ".join(f"{x['label']} {x['rating']:.0f}" for x in ratings), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
