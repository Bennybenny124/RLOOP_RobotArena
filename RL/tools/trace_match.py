"""Plays matches like match.py, then replays the selected ones tick by tick into traces and plots.

  RLOOP_NATIVE_DIR=<build>/python python RL/tools/trace_match.py --matchup tank_vs_ranged \
      --a model:tank_vs_ranged_v1 --b teacher --seeds 1000-1099 --side 0 --select loss --limit 5 \
      --out runs/traces/tank_v1_vs_teacher

All seeds are played (both sides, mirrored spawn jitter, as in match.py) with the actions
recorded; the matches that pass --side / --select (first --limit of them) are replayed on a
single Arena, checked against their record and written to --out as <name>.json.gz traces
(rloop_trace v1) and <name>.png plots, plus index.json (arguments, summary of all matches and
the traced files). --no-plot skips the plots (and matplotlib).
"""
import argparse
import json
import os
import sys

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import rloop_native as rn

from rloop_rl import config_to_dict, make_policy, parse_matchup, run_matches
from rloop_rl.policy_specs import SPEC_HELP, checkpoint_info, checkpoint_warnings
from rloop_rl.trace import save_trace, trace_match

SELECT = ("all", "win", "loss", "draw", "ko", "timeout")


def parse_seeds(text):
    """'1000-1004,1010' -> [1000, 1001, 1002, 1003, 1004, 1010]."""
    seeds = []
    for part in text.split(","):
        start, sep, end = part.partition("-")
        try:
            first, last = int(start), int(end) if sep else int(start)
        except ValueError:
            raise ValueError(f"invalid seed range {part!r}") from None
        if last < first:
            raise ValueError(f"invalid seed range {part!r}")
        seeds.extend(range(first, last + 1))
    if len(set(seeds)) != len(seeds):
        raise ValueError("seeds repeat")
    return seeds


def parse_args(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--matchup", required=True, help="<role>_vs_<role>; --a plays the first role")
    p.add_argument("--a", required=True, help=f"policy spec: {SPEC_HELP}")
    p.add_argument("--b", required=True, help=f"policy spec: {SPEC_HELP}")
    p.add_argument("--seeds", required=True, help="seeds and ranges, e.g. 1000-1099 or 1000,1005-1007")
    p.add_argument("--side", type=int, choices=(0, 1), help="only matches where --a plays this side")
    p.add_argument("--select", default="all", choices=SELECT, help="only matches with this result (for --a) or end")
    p.add_argument("--limit", type=int, help="trace at most this many of the selected matches")
    p.add_argument("--jitter-cm", type=float, default=30.0)
    p.add_argument("--repeat", type=int, default=6)
    p.add_argument("--threads", type=int, default=1)
    p.add_argument("--out", required=True, help="output directory (created; existing files are overwritten)")
    p.add_argument("--no-plot", action="store_true", help="write traces only")
    args = p.parse_args(argv)
    try:
        args.seed_list = parse_seeds(args.seeds)
        parse_matchup(args.matchup)
    except ValueError as error:
        p.error(str(error))
    if args.limit is not None and args.limit < 1:
        p.error("--limit must be at least 1")
    return args


def selected(record, args):
    if args.side is not None and record["a_side"] != args.side:
        return False
    return args.select == "all" or args.select in (record["result"], record["end"])


def main(argv=None):
    args = parse_args(argv)
    plot = None
    if not args.no_plot:
        from rloop_rl.trace_plot import _pyplot, plot_trace
        _pyplot()  # fail before playing if matplotlib is missing
        plot = plot_trace
    roles = args.matchup.split("_vs_")
    arena = config_to_dict(rn.ArenaConfig())
    for player, spec, role in (("a", args.a, roles[0]), ("b", args.b, roles[1])):
        info = checkpoint_info(spec)
        for warning in checkpoint_warnings(info, role, arena) if info else ():
            print(f"warning: --{player} {warning}", file=sys.stderr, flush=True)

    report = run_matches(make_policy(args.a, args.repeat), make_policy(args.b, args.repeat), args.matchup,
                         seeds=args.seed_list, jitter_cm=args.jitter_cm, repeat=args.repeat,
                         num_threads=args.threads, record_actions=True)
    chosen = [r for r in report.records if selected(r, args)][:args.limit]
    os.makedirs(args.out, exist_ok=True)
    traced = []
    for record in chosen:
        trace = trace_match(record, args.matchup, args.jitter_cm, args.repeat, players={"a": args.a, "b": args.b})
        name = f"seed{record['seed']}_side{record['a_side']}_{record['result']}_{record['end']}"
        save_trace(trace, os.path.join(args.out, f"{name}.json.gz"))
        entry = {"trace": f"{name}.json.gz", "seed": record["seed"], "a_side": record["a_side"],
                 "result": record["result"], "end": record["end"], "ticks": record["ticks"],
                 "phi_end": record["phi_end"]}
        if plot:
            plot(trace, os.path.join(args.out, f"{name}.png"))
            entry["plot"] = f"{name}.png"
        traced.append(entry)
    settings = {k: v for k, v in vars(args).items() if k != "seed_list"}
    with open(os.path.join(args.out, "index.json"), "w", encoding="utf-8") as f:
        json.dump({"args": settings, "summary": report.summary, "traced": traced}, f, indent=1)
    s = report.summary
    print(f"{args.a} vs {args.b} ({args.matchup}): {s['matches']} matches W/L/D {s['win']}/{s['loss']}/{s['draw']}; "
          f"traced {len(traced)} -> {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
