"""Aggregates match traces (trace_match.py output) by the side and result of player a.

  python RL/tools/analyze_matches.py runs/traces/tank_v1_vs_teacher --out runs/traces/tank_v1_vs_teacher/analysis

Reads every *.json.gz trace in the given directories (or files) and writes, to --out:
- summary.json: per-match metrics (rloop_rl.trace.trace_metrics) and per-group means;
- summary.md: the group table (also printed);
- heatmaps.png: where a and b spent their ticks, per side of a (unless --no-plot);
- the random box layout check: per seed, how many random boxes start left (x < 0) and right
  of the mirror axis, to rule out a layout bias between the sides.
Trace all matches (--select all) to compare groups.
"""
import argparse
import glob
import json
import os
import sys

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np

from rloop_rl.trace import STUCK_CM, STUCK_TICKS, load_trace, trace_metrics

SHOT_KINDS = ("Hit", "Reduced", "Blocked", "OutOfRange")


def parse_args(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("inputs", nargs="+", help="trace directories or .json.gz files")
    p.add_argument("--out", required=True)
    p.add_argument("--stuck-ticks", type=int, default=STUCK_TICKS, help="minimum length of a stuck run")
    p.add_argument("--stuck-cm", type=float, default=STUCK_CM, help="per-tick movement below which a move is stuck")
    p.add_argument("--no-plot", action="store_true")
    return p.parse_args(argv)


def trace_files(inputs):
    files = []
    for item in inputs:
        files += sorted(glob.glob(os.path.join(item, "*.json.gz"))) if os.path.isdir(item) else [item]
    if not files:
        raise SystemExit("no traces found")
    return files


def group_summary(rows):
    """Means of the per-match metrics of one group."""
    out = {"matches": len(rows), "mean_ticks": float(np.mean([r["ticks"] for r in rows])),
           "mean_distance": float(np.mean([r["mean_distance"] for r in rows]))}
    for key in ("a", "b"):
        ps = [r[key] for r in rows]
        first = [p["first_hit_tick"] for p in ps if p["first_hit_tick"] is not None]
        out[key] = {
            "stuck_share": float(np.mean([p["stuck_share"] for p in ps])),
            "los_share": float(np.mean([p["los_share"] for p in ps])),
            "in_range_los_share": float(np.mean([p["in_range_los_share"] for p in ps])),
            "hp_frac_end": float(np.mean([p["hp_frac_end"] for p in ps])),
            "shots_per_match": {k: float(np.mean([p["shots"].get(k, 0) for p in ps])) for k in SHOT_KINDS},
            "matches_with_a_hit": len(first),
            "median_first_hit_tick": float(np.median(first)) if first else None,
        }
    return out


def groups(rows):
    keys = [("all", lambda r: True)]
    for side in (0, 1):
        keys.append((f"side {side}", lambda r, s=side: r["a_side"] == s))
        for result in ("win", "loss", "draw"):
            keys.append((f"side {side} {result}", lambda r, s=side, x=result: r["a_side"] == s and r["result"] == x))
    out = {}
    for name, keep in keys:
        selected = [r for r in rows if keep(r)]
        if selected:
            out[name] = group_summary(selected)
    return out


def table(summary):
    head = ("| group | n | ticks | dist | a stuck | a LOS | a in range+LOS | a hit/red/blk/oor | a HP end "
            "| b stuck | b LOS | b in range+LOS | b hit/red/blk/oor | b HP end |")
    lines = [head, "|" + "---|" * 14]
    for name, g in summary.items():
        cells = [name, str(g["matches"]), f"{g['mean_ticks']:.0f}", f"{g['mean_distance']:.0f}"]
        for key in ("a", "b"):
            p = g[key]
            shots = "/".join(f"{p['shots_per_match'][k]:.1f}" for k in SHOT_KINDS)
            cells += [f"{p['stuck_share']:.2f}", f"{p['los_share']:.2f}", f"{p['in_range_los_share']:.2f}", shots,
                      f"{p['hp_frac_end']:.2f}"]
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines)


def box_layout(traces):
    """Random boxes (movable boxes not in the base map) at reset, once per seed."""
    per_seed = {}
    for t in traces:
        base_ids = {o["id"] for o in t["arena"]["map"]["obstacles"]}
        start = np.asarray(t["boxes"][0], dtype=float).reshape(-1, 2)
        xs = [float(start[k, 0]) for k, b in enumerate(t["movable_boxes"]) if b["id"] not in base_ids]
        per_seed[t["seed"]] = xs
    xs = [x for v in per_seed.values() for x in v]
    return {"seeds": len(per_seed), "boxes": len(xs), "left": sum(x < 0 for x in xs), "right": sum(x > 0 for x in xs),
            "mean_x": float(np.mean(xs)) if xs else None}


def heatmaps(traces, path):
    from rloop_rl.trace_plot import _pyplot
    plt = _pyplot()
    from matplotlib.patches import Rectangle
    t0 = traces[0]
    width, height = t0["arena"]["map"]["width"], t0["arena"]["map"]["height"]
    bins = [np.arange(-width / 2, width / 2 + 1, 50.0), np.arange(-height / 2, height / 2 + 1, 50.0)]
    fig, axes = plt.subplots(2, 2, figsize=(12, 10))
    for row, key in enumerate(("a", "b")):
        for col, side in enumerate((0, 1)):
            ax = axes[row, col]
            pts = [np.asarray(t["position"], dtype=float)[:, side if key == "a" else 1 - side]
                   for t in traces if t["a_side"] == side]
            ax.set_title(f"{key} positions, a on side {side} ({len(pts)} matches)", fontsize=10)
            if pts:
                xy = np.concatenate(pts)
                h, _, _ = np.histogram2d(xy[:, 0], xy[:, 1], bins=bins)
                ax.imshow(np.log1p(h.T), origin="lower", extent=(bins[0][0], bins[0][-1], bins[1][0], bins[1][-1]),
                          cmap="magma")
            for o in t0["fixed_obstacles"]:
                (cx, cy), (hx, hy) = o["center"], o["half_extent"]
                ax.add_patch(Rectangle((cx - hx, cy - hy), 2 * hx, 2 * hy, fill=False, ec="cyan", lw=1))
            ax.set_aspect("equal")
    fig.suptitle(f"{t0['players'].get('a', 'a')} vs {t0['players'].get('b', 'b')} ({t0['matchup']}): "
                 "log(1 + ticks) per 50 cm cell; cyan = fixed cover", fontsize=10)
    fig.tight_layout()
    fig.savefig(path, dpi=100)
    plt.close(fig)


def main(argv=None):
    args = parse_args(argv)
    traces = [load_trace(f) for f in trace_files(args.inputs)]
    rows = [trace_metrics(t, args.stuck_ticks, args.stuck_cm) for t in traces]
    summary = groups(rows)
    layout = box_layout(traces)
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "summary.json"), "w", encoding="utf-8") as f:
        json.dump({"stuck_ticks": args.stuck_ticks, "stuck_cm": args.stuck_cm, "groups": summary,
                   "random_boxes": layout, "matches": rows}, f, indent=1)
    text = table(summary)
    note = (f"\nRandom boxes at reset over {layout['seeds']} seeds: {layout['boxes']} boxes, "
            f"{layout['left']} left / {layout['right']} right, mean x {layout['mean_x']}\n")
    with open(os.path.join(args.out, "summary.md"), "w", encoding="utf-8") as f:
        f.write(text + "\n" + note)
    print(text + "\n" + note)
    if not args.no_plot:
        heatmaps(traces, os.path.join(args.out, "heatmaps.png"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
