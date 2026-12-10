"""Per-tick traces of recorded matches, for analysis and plots.

A trace replays one ``run_matches(..., record_actions=True)`` record on a single ``rn.Arena``:
recorded actions for Python policies, an ``rn.Teacher`` asked every tick for a native teacher
player (action -1), exactly as VecArena does. Every tick it keeps both robots' position,
velocity, HP and cooldown, the applied actions, both players' line-of-sight multiplier (from
the C++ observation), the movable box positions and the attack events. The replay is checked
against the record; a mismatch raises TraceMismatch.

The trace format (``rloop_trace``, version 1) is an analysis output, not the replay format of
docs/spec.md §1.13. Index conventions: arrays are indexed by player (0 or 1), not by a/b;
``a_side`` says which player is ``a``. Tick arrays have T + 1 rows (row 0 = after reset, row t
= after tick t); ``actions`` has T rows (row t - 1 = actions applied in tick t).
"""
import gzip
import json
from typing import Any, Dict, List, Optional

import numpy as np
import rloop_native as rn

from .match_runner import ATTACK_RESULTS
from .scenarios import ScenarioSampler, config_to_dict

FORMAT = "rloop_trace"
FORMAT_VERSION = 1
_LOS = rn.observation_spec()["vec_names"].index("los_multiplier")
_MOVABLE = int(rn.ObstacleType.Movable)
_RESULTS = {int(rn.MatchResult.Draw): "draw", int(rn.MatchResult.Player0Win): 0, int(rn.MatchResult.Player1Win): 1}


class TraceMismatch(RuntimeError):
    """The replayed match differs from its run_matches record."""


def episode_config(record: Dict[str, Any], matchup: str, jitter_cm: float,
                   base_config: Optional["rn.ArenaConfig"] = None) -> "rn.ArenaConfig":
    """The ArenaConfig run_matches used for this record (same sampler, seed and side)."""
    return ScenarioSampler(matchup, jitter_cm, learner_side=record["a_side"],
                           base_config=base_config).sample(record["seed"]).config


def trace_match(record: Dict[str, Any], matchup: str, jitter_cm: float = 30.0, repeat: int = 6,
                base_config: Optional["rn.ArenaConfig"] = None,
                players: Optional[Dict[str, str]] = None) -> Dict[str, Any]:
    """Replays a recorded match (its record must hold ``actions``) and returns its trace.
    ``matchup``, ``jitter_cm``, ``repeat`` and ``base_config`` must be the ones run_matches
    used. ``players`` ({"a": spec, "b": spec}) is only stored, for labels."""
    if "actions" not in record:
        raise ValueError("the record has no actions; run run_matches with record_actions=True")
    config = episode_config(record, matchup, jitter_cm, base_config)
    arena = rn.Arena()
    arena.reset(record["seed"], config)
    teachers = {p: rn.Teacher(config, p) for p in (0, 1) if record["actions"] and record["actions"][0][p] == -1}

    movable = [o.id for o in arena.state().obstacles if int(o.type) == _MOVABLE]
    rows: Dict[str, List[Any]] = {k: [] for k in ("position", "velocity", "hp", "cooldown_ticks", "los", "boxes")}

    def snapshot():
        state = arena.state()
        rows["position"].append([[r.position.x, r.position.y] for r in state.robots])
        rows["velocity"].append([[r.velocity.x, r.velocity.y] for r in state.robots])
        rows["hp"].append([r.hp for r in state.robots])
        rows["cooldown_ticks"].append([r.cooldown_ticks for r in state.robots])
        rows["los"].append([float(arena.observe(p)[1][_LOS]) for p in (0, 1)])
        centers = {o.id: o.center for o in state.obstacles}
        rows["boxes"].append([[centers[i].x, centers[i].y] for i in movable])

    snapshot()
    applied, attacks = [], []
    dealt, healed = [0, 0], [0, 0]
    counts = np.zeros((2, len(ATTACK_RESULTS)), dtype=np.int64)
    for joint in record["actions"]:
        if arena.is_terminal():
            raise TraceMismatch("the match ended before its recorded actions did")
        actions = [int(joint[0]), int(joint[1])]
        for _ in range(repeat):
            tick = arena.state().tick + 1
            for p, teacher in teachers.items():
                actions[p] = int(teacher.action(arena.state()))
            result = arena.step(*actions)
            for e in result.events:
                if e.kind == rn.EventKind.Attack:
                    code = int(e.result_code)
                    counts[e.player, code] += 1
                    dealt[e.player] += e.actual_damage
                    attacks.append({"tick": tick, "player": int(e.player), "result": ATTACK_RESULTS[code],
                                    "damage": int(e.actual_damage), "from": [e.from_pos.x, e.from_pos.y],
                                    "to": [e.to_pos.x, e.to_pos.y]})
                elif e.kind == rn.EventKind.Healed:
                    healed[e.player] += e.healed
            applied.append(list(actions))
            snapshot()
            if arena.is_terminal():
                break
    _check(record, arena.state(), dealt, healed, counts)

    state = arena.state()
    obstacles = config.map.obstacles
    return {
        "format": FORMAT,
        "format_version": FORMAT_VERSION,
        "matchup": matchup,
        "seed": int(record["seed"]),
        "a_side": int(record["a_side"]),
        "jitter_cm": float(jitter_cm),
        "repeat": int(repeat),
        "players": dict(players or {}),
        "teacher_players": sorted(teachers),
        "arena": config_to_dict(config),
        "max_hp": [int(r.max_hp) for r in state.robots],
        "record": {k: v for k, v in record.items() if k != "actions"},
        "fixed_obstacles": [{"id": int(o.id), "center": [o.center.x, o.center.y],
                             "half_extent": [o.half_extent.x, o.half_extent.y]}
                            for o in obstacles if int(o.type) != _MOVABLE],
        "movable_boxes": [{"id": int(o.id), "half_extent": [o.half_extent.x, o.half_extent.y]}
                          for o in state.obstacles if int(o.type) == _MOVABLE],
        "ticks": int(state.tick),
        **rows,
        "actions": applied,
        "attacks": attacks,
    }


def _check(record, state, dealt, healed, counts):
    side = record["a_side"]
    winner = _RESULTS.get(int(state.result))
    result = "draw" if winner == "draw" else ("win" if winner == side else "loss")
    end = "ko" if min(r.hp for r in state.robots) == 0 else "timeout"
    got = {"ticks": int(state.tick), "result": result, "end": end}
    for key, p in (("a", side), ("b", 1 - side)):
        got[key] = {"hp": int(state.robots[p].hp), "damage_dealt": int(dealt[p]), "healed": int(healed[p]),
                    "attacks": dict(zip(ATTACK_RESULTS, counts[p].tolist()))}
    want = {"ticks": record["ticks"], "result": record["result"], "end": record["end"]}
    for key in ("a", "b"):
        want[key] = {k: record[key][k] for k in ("hp", "damage_dealt", "healed", "attacks")}
    if got != want:
        raise TraceMismatch(f"replay of seed {record['seed']} side {side} differs from its record: "
                            f"replay {got}, record {want}")


def save_trace(trace: Dict[str, Any], path: str) -> None:
    """Writes a trace as gzip-compressed JSON (use a .json.gz name)."""
    with gzip.open(path, "wt", encoding="utf-8") as f:
        json.dump(trace, f, separators=(",", ":"))


def load_trace(path: str) -> Dict[str, Any]:
    """Reads a trace written by save_trace; raises ValueError for another format or version."""
    with gzip.open(path, "rt", encoding="utf-8") as f:
        trace = json.load(f)
    if not isinstance(trace, dict) or trace.get("format") != FORMAT:
        raise ValueError(f"{path} is not an {FORMAT} file")
    if trace.get("format_version") != FORMAT_VERSION:
        raise ValueError(f"{path}: trace format version {trace.get('format_version')} != {FORMAT_VERSION}")
    return trace
