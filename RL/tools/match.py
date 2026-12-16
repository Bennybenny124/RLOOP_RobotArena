"""Plays one policy against another and prints win/loss/draw and match statistics.

Each seed 0..games-1 (shifted by --seed-offset) is played once from each side with mirrored
spawn jitter; the seed also sets the Core's random box layout. Unless --jitter-cm is 0, the two
exact-spawn matches of seed 0 (with its random boxes) are also played and reported separately as
canonical games. Run with the module on the path, e.g.

  RLOOP_NATIVE_DIR=<build>/python python RL/tools/match.py --matchup ranged_vs_tank \
      --a chase_fire --b random --games 100 --json match.json
"""
import argparse
import json
import os
import sys

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import rloop_native as rn

from rloop_rl.replay_recording import add_replay_arguments, validate_replay_arguments, recording_from_args
from rloop_rl import config_to_dict, make_policy, parse_matchup, run_matches
from rloop_rl.policy_specs import SPEC_HELP, checkpoint_info, checkpoint_warnings


def parse_args(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--matchup", required=True, help="<role>_vs_<role>; --a plays the first role")
    parser.add_argument("--a", required=True, help=f"policy spec: {SPEC_HELP}")
    parser.add_argument("--b", required=True, help=f"policy spec: {SPEC_HELP}")
    parser.add_argument("--games", type=int, default=100, help="number of seeds (2 matches each)")
    parser.add_argument("--seed-offset", type=int, default=0)
    parser.add_argument("--jitter-cm", type=float, default=30.0)
    parser.add_argument("--repeat", type=int, default=6)
    parser.add_argument("--threads", type=int, default=1)
    parser.add_argument("--json", help="write settings, summary and every match record to this file")
    add_replay_arguments(parser)
    args = parser.parse_args(argv)
    validate_replay_arguments(parser, args)
    if args.games < 1:
        parser.error("--games must be at least 1")
    return args


def _rate(value):
    return "-" if value is None else f"{value:.3f}"


def format_summary(title, summary):
    s = summary
    lines = [
        f"{title}: {s['matches']} matches  W/L/D {s['win']}/{s['loss']}/{s['draw']}  "
        f"win rate {s['win_rate']:.3f} [{s['win_rate_ci95'][0]:.3f}, {s['win_rate_ci95'][1]:.3f}]",
        "  by a side: " + "  ".join(f"side {k} W/L/D {v['win']}/{v['loss']}/{v['draw']}"
                                    for k, v in s["by_a_side"].items()),
        f"  end: ko {s['end']['ko']}, timeout {s['end']['timeout']}  mean ticks {s['mean_ticks']:.1f}",
        f"  phi_end: mean {s['phi_end']['mean']:+.3f} std {s['phi_end']['std']:.3f} "
        f"min {s['phi_end']['min']:+.3f} max {s['phi_end']['max']:+.3f}",
    ]
    for key in ("a", "b"):
        p = s[key]
        lines.append(f"  {key}: mean damage {p['mean_damage_dealt_hp']:.1f} HP  mean hp {p['mean_hp_frac']:.3f}  "
                     f"fired {p['fired']}  hit rate {_rate(p['hit_rate'])}  wasted rate {_rate(p['wasted_rate'])}")
    return "\n".join(lines)


def format_canonical(records):
    return "\n".join(f"  a side {r['a_side']}: {r['result']} by {r['end']} at tick {r['ticks']}, "
                     f"phi_end {r['phi_end']:+.3f}" for r in records)


def warn_checkpoints(args):
    """Warns on stderr when a dqn:/model: player was trained for the other role or in an arena
    other than the default one these matches use."""
    roles = args.matchup.split("_vs_")
    arena = config_to_dict(rn.ArenaConfig())
    for player, spec, role in (("a", args.a, roles[0]), ("b", args.b, roles[1])):
        info = checkpoint_info(spec)
        for warning in checkpoint_warnings(info, role, arena) if info else ():
            print(f"warning: --{player} {warning}", file=sys.stderr, flush=True)


def main(argv=None):
    args = parse_args(argv)
    parse_matchup(args.matchup)
    warn_checkpoints(args)
    common = dict(matchup=args.matchup, repeat=args.repeat, num_threads=args.threads,
                  replay_recording=recording_from_args(args, rn.ArenaConfig().map),
                  replay_identities=(args.a, args.b))
    seeds = range(args.seed_offset, args.seed_offset + args.games)
    report = run_matches(make_policy(args.a, args.repeat), make_policy(args.b, args.repeat), seeds=seeds, jitter_cm=args.jitter_cm, **common)
    print(f"{args.a} vs {args.b} ({args.matchup}, jitter {args.jitter_cm} cm, repeat {args.repeat})")
    print(format_summary("evaluation", report.summary))
    output = {"args": vars(args), "observation_spec": {k: rn.observation_spec()[k] for k in ("schema_version", "fingerprint")},
              **report.to_dict()}
    if args.jitter_cm != 0:
        canonical = run_matches(make_policy(args.a, args.repeat), make_policy(args.b, args.repeat), seeds=[0], jitter_cm=0.0, **common)
        print("canonical (exact spawns):")
        print(format_canonical(canonical.records))
        output["canonical"] = canonical.to_dict()
    if args.json:
        with open(args.json, "w", encoding="utf-8") as f:
            json.dump(output, f, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
