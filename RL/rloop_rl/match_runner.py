"""Policy-vs-policy evaluation over VecArena.

Each seed is played twice, once with policy ``a`` as player 0 and once as player 1, with the
same mirrored spawn offset. All matches run together in one VecArena with no auto-reset; a
finished env is not advanced any more (the Core reports Terminal), so its statistics stop.
Either player may be a ``NativeTeacher``: the teacher of its role then decides every tick
inside VecArena.
No reward is computed. ``phi_end`` is the same quantity as in TrainEnv episode records.
"""
import math
from dataclasses import dataclass, field
from typing import Any, Dict, List, Optional, Sequence, Union

import numpy as np
import rloop_native as rn

from .opponents import NativeTeacher
from .policy import Policy
from .reward import outcome
from .scenarios import ScenarioSampler
from .replay_recording import ReplayRecording, policy_metadata

ATTACK_RESULTS = tuple(name.rstrip("_") for name, _ in
                       sorted(rn.AttackResult.__members__.items(), key=lambda item: int(item[1])))
_ADVANCED = int(rn.StepStatus.Advanced)
_TERMINAL = int(rn.StepStatus.Terminal)
_RESULT_NAMES = {1: "win", -1: "loss", 0: "draw"}
_HIT = (ATTACK_RESULTS.index("Hit"), ATTACK_RESULTS.index("Reduced"))
_WASTED = (ATTACK_RESULTS.index("OutOfRange"), ATTACK_RESULTS.index("Blocked"))
_WILSON_Z = 1.959963984540054  # two-sided 95%


@dataclass
class MatchReport:
    records: List[Dict[str, Any]]  # one per match, in order (seed, a_side = 0), (seed, a_side = 1), ...
    summary: Dict[str, Any] = field(default_factory=dict)
    settings: Dict[str, Any] = field(default_factory=dict)

    def to_dict(self) -> Dict[str, Any]:
        return {"settings": self.settings, "summary": self.summary, "records": self.records}


def run_matches(a: Union[Policy, NativeTeacher], b: Union[Policy, NativeTeacher], matchup: str, seeds: Sequence[int], jitter_cm: float = 30.0,
                repeat: int = 6, num_threads: int = 1,
                base_config: Optional["rn.ArenaConfig"] = None, record_actions: bool = False,
                replay_recording: Optional[ReplayRecording] = None,
                replay_identities: Sequence[str] = ("", "")) -> MatchReport:
    """Plays ``a`` (first role of ``matchup``) against ``b`` (second role) on every seed, once
    from each side. Returns the per-match records and their summary. With ``record_actions``,
    each record also holds ``actions``: one [player 0 action, player 1 action] pair per decision
    the match lasted (-1 for a native teacher player, which decides every tick inside the Core),
    enough to replay the match exactly (see rloop_rl.trace)."""
    seeds = [int(s) for s in seeds]
    if not seeds:
        raise ValueError("seeds must not be empty")
    if repeat < 1:
        raise ValueError("repeat must be at least 1")
    samplers = [ScenarioSampler(matchup, jitter_cm, learner_side=side, base_config=base_config)
                for side in (0, 1)]
    matches = [(seed, side) for seed in seeds for side in (0, 1)]
    configs = [samplers[side].sample(seed).config for seed, side in matches]
    n = len(matches)
    rows = np.arange(n)
    a_side = np.array([side for _, side in matches], dtype=np.int64)
    b_side = 1 - a_side
    max_hp = np.array([[c.robot_types[int(r.type)].max_hp for r in c.map.robots] for c in configs],
                      dtype=np.int64)

    vec = rn.VecArena(n, num_threads)
    native = {"a": isinstance(a, NativeTeacher), "b": isinstance(b, NativeTeacher)}
    controllers = None
    if native["a"] or native["b"]:
        controllers = [["teacher" if native["a" if p == side else "b"] else None for p in range(2)]
                       for _, side in matches]
    vec.reset_envs(list(range(n)), [seed for seed, _ in matches], configs, controllers)
    if replay_recording is not None:
        if len(replay_identities) != 2:
            raise ValueError("replay_identities must contain two policy identities")
        metadata = [policy_metadata(a, replay_identities[0]), policy_metadata(b, replay_identities[1])]
        for i, (_, side) in enumerate(matches):
            if replay_recording.selected(i):
                replay_recording.begin(vec, i, [metadata[side], metadata[1 - side]])
    hp = max_hp.copy()
    dealt = np.zeros((n, 2), dtype=np.int64)
    healed = np.zeros((n, 2), dtype=np.int64)
    attacks = np.zeros((n, 2, len(ATTACK_RESULTS)), dtype=np.int64)
    joint = np.full((n, 2), -1, dtype=np.int64)  # -1 stays for teacher players (ignored)
    max_steps = max(c.max_ticks for c in configs) // repeat + 2
    out = vec.outputs
    history = []
    for _ in range(max_steps):
        if np.all(out.done):
            break
        if not native["a"]:
            joint[rows, a_side] = _act(a, out.probe[rows, a_side], out.vec[rows, a_side], n, "a")
        if not native["b"]:
            joint[rows, b_side] = _act(b, out.probe[rows, b_side], out.vec[rows, b_side], n, "b")
        if record_actions:
            history.append(joint.copy())
        out = vec.step(joint, repeat=repeat)
        status = np.asarray(out.status)
        if not np.all((status == _ADVANCED) | (status == _TERMINAL)):
            raise RuntimeError(f"unexpected step status {status.tolist()}")
        hp = np.maximum(0, hp + np.asarray(out.healed) - np.asarray(out.damage_taken))
        dealt += np.asarray(out.damage_dealt)
        healed += np.asarray(out.healed)
        attacks += np.asarray(out.attack_counts)
    else:
        raise RuntimeError("matches did not end within max_ticks")

    results = outcome(np.asarray(out.result), np.ones(n, dtype=bool), a_side)
    ticks = np.asarray(out.ticks)
    records = []
    for i, (seed, side) in enumerate(matches):
        players = {}
        for key, p in (("a", side), ("b", 1 - side)):
            players[key] = {
                "hp_frac": float(hp[i, p] / max_hp[i, p]),
                "hp": int(hp[i, p]),
                "damage_dealt": int(dealt[i, p]),
                "healed": int(healed[i, p]),
                "attacks": {name: int(c) for name, c in zip(ATTACK_RESULTS, attacks[i, p])},
            }
        spawns = [[float(r.spawn.x), float(r.spawn.y)] for r in configs[i].map.robots]
        records.append({
            "seed": seed,
            "a_side": side,
            "spawns": spawns,
            "result": _RESULT_NAMES[int(results[i])],
            "end": "ko" if np.any(hp[i] == 0) else "timeout",
            "ticks": int(ticks[i]),
            "phi_end": players["a"]["hp_frac"] - players["b"]["hp_frac"],
            "a": players["a"],
            "b": players["b"],
        })
        if replay_recording is not None and replay_recording.selected(i):
            records[-1]["replay_path"] = replay_recording.save(vec, i, "evaluation")
        if record_actions:  # a match that ended at tick T was stepped ceil(T / repeat) times
            records[-1]["actions"] = [h[i].tolist() for h in history[:-(-int(ticks[i]) // repeat)]]
    settings = {"matchup": matchup, "seeds": seeds, "jitter_cm": float(jitter_cm), "repeat": int(repeat)}
    return MatchReport(records, summarize(records), settings)


def _act(policy: Policy, probe: np.ndarray, vec: np.ndarray, n: int, name: str) -> np.ndarray:
    actions = np.asarray(policy.act(probe, vec))
    if actions.shape != (n,) or actions.dtype.kind not in "iu":
        raise ValueError(f"policy {name} must return an integer array of shape [{n}], "
                         f"got {actions.dtype} {actions.shape}")
    return actions


def wilson_interval(successes: int, n: int, z: float = _WILSON_Z) -> List[float]:
    """Wilson score interval of a binomial proportion."""
    if n <= 0:
        raise ValueError("n must be positive")
    p = successes / n
    denom = 1 + z * z / n
    center = (p + z * z / (2 * n)) / denom
    half = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / denom
    return [max(0.0, center - half), min(1.0, center + half)]


def _counts(records: List[Dict[str, Any]]) -> Dict[str, int]:
    return {name: sum(r["result"] == name for r in records) for name in ("win", "loss", "draw")}


def _player_summary(records: List[Dict[str, Any]], key: str) -> Dict[str, Any]:
    totals = np.zeros(len(ATTACK_RESULTS), dtype=np.int64)
    for r in records:
        totals += np.array([r[key]["attacks"][name] for name in ATTACK_RESULTS], dtype=np.int64)
    hits, wasted = int(totals[list(_HIT)].sum()), int(totals[list(_WASTED)].sum())
    fired = hits + wasted
    return {
        "mean_damage_dealt_hp": float(np.mean([r[key]["damage_dealt"] for r in records])) / rn.HP_SCALE,
        "mean_hp_frac": float(np.mean([r[key]["hp_frac"] for r in records])),
        "fired": fired,
        "hit_rate": hits / fired if fired else None,
        "wasted_rate": wasted / fired if fired else None,
    }


def summarize(records: List[Dict[str, Any]]) -> Dict[str, Any]:
    """Aggregate statistics of match records (see run_matches). The win rate counts draws as
    non-wins; hit and wasted rates are pooled over all matches and are None if nothing was
    fired."""
    if not records:
        raise ValueError("records must not be empty")
    n = len(records)
    counts = _counts(records)
    phi = np.array([r["phi_end"] for r in records], dtype=np.float64)
    return {
        "matches": n,
        **counts,
        "win_rate": counts["win"] / n,
        "win_rate_ci95": wilson_interval(counts["win"], n),
        "by_a_side": {str(side): _counts([r for r in records if r["a_side"] == side]) for side in (0, 1)},
        "end": {end: sum(r["end"] == end for r in records) for end in ("ko", "timeout")},
        "phi_end": {"mean": float(phi.mean()), "std": float(phi.std()),
                    "min": float(phi.min()), "max": float(phi.max())},
        "mean_ticks": float(np.mean([r["ticks"] for r in records])),
        "a": _player_summary(records, "a"),
        "b": _player_summary(records, "b"),
    }
