"""Plots of match traces (rloop_rl.trace). Needs matplotlib, imported only when plotting."""
from typing import Any, Dict

import numpy as np

COLORS = {"a": "tab:blue", "b": "tab:red"}
CMAPS = {"a": "Blues", "b": "Reds"}
SHOT_STYLE = {  # attack result -> (marker, filled, label)
    "Hit": ("o", True, "hit"),
    "Reduced": ("o", False, "reduced (box)"),
    "Blocked": ("x", True, "blocked"),
    "OutOfRange": (".", True, "out of range"),
}


def _pyplot():
    try:
        import matplotlib
    except ImportError:
        raise RuntimeError("plotting traces needs matplotlib (pip install -r RL/requirements.txt)") from None
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    return plt


def title(trace: Dict[str, Any]) -> str:
    r = trace["record"]
    role_a, role_b = trace["matchup"].split("_vs_")
    players = trace.get("players") or {}
    return (f"seed {trace['seed']}: {players.get('a', 'a')} ({role_a}, side {trace['a_side']}) vs "
            f"{players.get('b', 'b')} ({role_b})\n{r['result']} by {r['end']} at tick {r['ticks']}, "
            f"phi_end {r['phi_end']:+.3f}")


def plot_trace(trace: Dict[str, Any], path: str) -> None:
    """Writes a PNG with the map (cover, boxes at start and end, both paths shaded by time,
    shots by result, KO position) and the HP / distance / line-of-sight time series."""
    plt = _pyplot()
    from matplotlib.collections import LineCollection
    from matplotlib.patches import Rectangle

    side = trace["a_side"]
    index = {"a": side, "b": 1 - side}
    pos = np.asarray(trace["position"], dtype=float)
    hp = np.asarray(trace["hp"], dtype=float) / np.asarray(trace["max_hp"], dtype=float)
    los = np.asarray(trace["los"], dtype=float)
    boxes = np.asarray(trace["boxes"], dtype=float).reshape(len(pos), -1, 2)
    width, height = trace["arena"]["map"]["width"], trace["arena"]["map"]["height"]
    rate = trace["arena"]["tick_rate_hz"]
    seconds = np.arange(len(pos)) / rate

    fig, (ax, ts) = plt.subplots(2, 1, figsize=(9, 11), gridspec_kw={"height_ratios": [3, 1.3]})
    ax.set_title(title(trace), fontsize=10)
    ax.add_patch(Rectangle((-width / 2, -height / 2), width, height, fill=False, lw=1.5, ec="black"))
    for o in trace["fixed_obstacles"]:
        (cx, cy), (hx, hy) = o["center"], o["half_extent"]
        ax.add_patch(Rectangle((cx - hx, cy - hy), 2 * hx, 2 * hy, color="0.35"))
    for k, box in enumerate(trace["movable_boxes"]):
        hx, hy = box["half_extent"]
        (sx, sy), (ex, ey) = boxes[0, k], boxes[-1, k]
        ax.add_patch(Rectangle((sx - hx, sy - hy), 2 * hx, 2 * hy, fill=False, ls="--", ec="saddlebrown", lw=1))
        ax.add_patch(Rectangle((ex - hx, ey - hy), 2 * hx, 2 * hy, color="burlywood", alpha=0.6))
    for key, p in index.items():
        xy = pos[:, p]
        segments = np.stack([xy[:-1], xy[1:]], axis=1)
        lc = LineCollection(segments, cmap=CMAPS[key], norm=plt.Normalize(-0.3 * len(xy), len(xy)), lw=2)
        lc.set_array(np.arange(len(segments)))
        ax.add_collection(lc)
        ax.plot(*xy[0], marker="o", ms=10, mfc="white", mec=COLORS[key], mew=2, ls="none",
                label=f"{key} start ({'side ' + str(p)})")
        knocked_out = hp[-1, p] == 0
        ax.plot(*xy[-1], marker="X" if knocked_out else "s", ms=11 if knocked_out else 8, color=COLORS[key], ls="none",
                label=f"{key} end{' (KO)' if knocked_out else ''}")
        shots = [e for e in trace["attacks"] if e["player"] == p and e["result"] in SHOT_STYLE]
        for result, (marker, filled, label) in SHOT_STYLE.items():
            pts = np.array([e["from"] for e in shots if e["result"] == result]).reshape(-1, 2)
            if len(pts):
                ax.plot(pts[:, 0], pts[:, 1], marker=marker, ls="none", ms=5, mew=1,
                        mfc=COLORS[key] if filled else "none", mec=COLORS[key], color=COLORS[key], alpha=0.8,
                        label=f"{key} shot: {label} ({len(pts)})")
    ax.set_xlim(-width / 2 - 20, width / 2 + 20)
    ax.set_ylim(-height / 2 - 20, height / 2 + 20)
    ax.set_aspect("equal")
    ax.set_xlabel("x (cm)")
    ax.set_ylabel("y (cm)")
    ax.legend(fontsize=7, loc="upper left", bbox_to_anchor=(1.01, 1.0), borderaxespad=0)

    for key, p in index.items():
        ts.plot(seconds, hp[:, p], color=COLORS[key], label=f"{key} HP")
    ts.fill_between(seconds, 0, 1, where=los[:, side] > 0, color="green", alpha=0.12, step="post",
                    transform=ts.get_xaxis_transform(), label="a has line of sight")
    ts.set_ylim(-0.02, 1.02)
    ts.set_xlabel("time (s)")
    ts.set_ylabel("HP fraction")
    dist = ts.twinx()
    dist.plot(seconds, np.linalg.norm(pos[:, 0] - pos[:, 1], axis=1), color="0.4", lw=1, ls=":", label="distance")
    dist.set_ylabel("distance (cm)")
    lines = ts.get_legend_handles_labels()
    more = dist.get_legend_handles_labels()
    ts.legend(lines[0] + more[0], lines[1] + more[1], fontsize=7, loc="upper left", bbox_to_anchor=(1.12, 1.0),
              borderaxespad=0)
    fig.tight_layout()
    fig.savefig(path, dpi=110, bbox_inches="tight")
    plt.close(fig)
