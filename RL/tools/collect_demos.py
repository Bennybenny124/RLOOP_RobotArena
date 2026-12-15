"""Collects demonstrations of the learner role's native teacher for train_dqn.py --demos.

The teacher decides every --repeat ticks and holds its action, as a DQN learner does, against the
opponents of --opponents (same specs and --opponent-stats as train_dqn.py); --shares splits the
--decisions between them. Writes <runs-root>/demos/<name>/demos.npz and meta.json (settings and
the teacher's results per opponent). Run with the module on the path, e.g.

  RLOOP_NATIVE_DIR=<build>/python python RL/tools/collect_demos.py --name scout_teacher \\
      --matchup scout_vs_tank --decisions 300000 \\
      --opponents idle=constant:0,guard=guard,low=teacher,mid=teacher \\
      --opponent-stats low:cooldown_ms=2100 --opponent-stats mid:cooldown_ms=1200 \\
      --shares idle=0.1,guard=0.3,low=0.35,mid=0.25 --spawn mixed --spawn-min-distance 100
"""
import argparse
import os
import sys
import time

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import rloop_native as rn

from rloop_rl import parse_role_stats
from rloop_rl.demos import collect_demos, save_demos


def parse_pairs(text, what):
    """'a=x,b=y' -> {"a": "x", "b": "y"} (order kept, unique names)."""
    out = {}
    for item in text.split(","):
        name, sep, value = item.partition("=")
        if not sep or not name or not value or name in out:
            raise ValueError(f"invalid {what} entry {item!r}; expected unique name=value")
        out[name] = value
    return out


def parse_args(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--name", required=True, help="output directory name under <runs-root>/demos")
    p.add_argument("--runs-root", default="runs")
    p.add_argument("--force", action="store_true", help="overwrite an existing demonstration set")
    p.add_argument("--matchup", required=True, help="<role>_vs_<role>; the teacher plays the first role")
    p.add_argument("--decisions", type=int, required=True, help="teacher decisions to record in total")
    p.add_argument("--opponents", required=True, help="name=policy spec,... (see match.py)")
    p.add_argument("--shares", required=True, help="name=weight,... one positive weight per opponent")
    p.add_argument("--opponent-stats", action="append", default=[], metavar="NAME:FIELD=VALUE,...",
                   help="override the opponent role's stats against opponent NAME (as in train_dqn.py)")
    p.add_argument("--seed", type=int, default=100_000, help="base of the episode seeds")
    p.add_argument("--repeat", type=int, default=6, help="ticks per teacher decision (the learner's repeat)")
    p.add_argument("--jitter-cm", type=float, default=30.0)
    p.add_argument("--spawn", choices=("fixed", "random", "mixed"), default="fixed")
    p.add_argument("--spawn-min-distance", type=float, default=300.0)
    p.add_argument("--spawn-random-prob", type=float, default=0.5)
    p.add_argument("--max-ticks", type=int, default=None, help="override the Core default match length")
    args = p.parse_args(argv)
    if args.decisions < 1 or args.repeat < 1:
        p.error("--decisions and --repeat must be at least 1")
    try:
        args.opponent_specs = parse_pairs(args.opponents, "--opponents")
        shares = parse_pairs(args.shares, "--shares")
        args.share_weights = {n: float(v) for n, v in shares.items()}
        args.role_stats = {}
        for item in args.opponent_stats:
            name, sep, stats = item.partition(":")
            if not sep or name not in args.opponent_specs or name in args.role_stats:
                raise ValueError(f"invalid --opponent-stats {item!r}; expected NAME:FIELD=VALUE,... once per opponent")
            args.role_stats[name] = parse_role_stats(stats)
    except ValueError as error:
        p.error(str(error))
    if set(args.share_weights) != set(args.opponent_specs) or not all(w > 0 for w in args.share_weights.values()):
        p.error("--shares must give a positive weight to each opponent of --opponents")
    return args


def main(argv=None):
    args = parse_args(argv)
    out_dir = os.path.join(args.runs_root, "demos", args.name)
    if os.path.exists(out_dir) and not args.force:
        raise SystemExit(f"{out_dir} exists; choose another --name or pass --force")
    base = rn.ArenaConfig()
    if args.max_ticks is not None:
        base.max_ticks = args.max_ticks
    t0 = time.perf_counter()
    last = {"t": t0}

    def progress(name, done, target):
        now = time.perf_counter()
        if now - last["t"] >= 10 or done >= target:
            last["t"] = now
            print(f"  {name}: {min(done, target)}/{target} decisions ({now - t0:.0f} s)", flush=True)

    demos = collect_demos(args.matchup, args.opponent_specs, args.share_weights, args.decisions,
                          role_stats=args.role_stats, seed=args.seed, repeat=args.repeat, jitter_cm=args.jitter_cm,
                          spawn=args.spawn, min_spawn_distance_cm=args.spawn_min_distance,
                          random_spawn_prob=args.spawn_random_prob, base_config=base, progress=progress)
    demos.meta["seconds"] = time.perf_counter() - t0
    save_demos(demos, out_dir)
    for name, s in demos.meta["per_opponent"].items():
        print(f"{name}: {s['decisions']} decisions, {s['episodes']} episodes, teacher {s['win']}/{s['loss']}/{s['draw']}")
    print(f"done: {demos.decisions} decisions, {demos.episodes} episodes in {demos.meta['seconds']:.0f} s; "
          f"outputs in {out_dir}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
