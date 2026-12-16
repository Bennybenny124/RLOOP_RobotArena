"""Per-episode arena configurations: matchup roles, learner side and spawns (jittered, random or mixed).

Python-side randomness (learner side, spawn mode, spawn jitter or random spawns) is drawn here from a numpy Generator
seeded with the episode seed. The Core receives the same seed with the ArenaConfig and derives
only its random box layout from it.
"""
import copy
from dataclasses import dataclass
from typing import Any, Dict, List, Optional, Tuple

import numpy as np
import rloop_native as rn

ROLES = {"tank": rn.RobotType.Tank, "scout": rn.RobotType.Scout, "ranged": rn.RobotType.Ranged}
SPAWN_MODES = ("fixed", "random", "mixed")
SPAWN_ATTEMPTS = 10_000
SPAWN_CLEARANCE_CM = 1.0  # gap between a random spawn and an authored obstacle


ROLE_STAT_FIELDS = ("attack_damage", "cooldown_ms")  # fields an opponent's role stats may override


def parse_role_stats(text: str) -> Dict[str, int]:
    """'attack_damage=1,cooldown_ms=2400' -> {"attack_damage": 1, "cooldown_ms": 2400}: positive integers
    in the Core's units (attack_damage in micro-HP, cooldown_ms in ms) for the fields in ROLE_STAT_FIELDS."""
    stats: Dict[str, int] = {}
    for pair in text.split(","):
        field, sep, value = pair.partition("=")
        if not sep or field not in ROLE_STAT_FIELDS or field in stats:
            raise ValueError(f"invalid role stat {pair!r}; expected unique field=value with field in {ROLE_STAT_FIELDS}")
        try:
            number = int(value)
        except ValueError:
            raise ValueError(f"invalid role stat {pair!r}; the value must be an integer") from None
        if number < 1:
            raise ValueError(f"invalid role stat {pair!r}; the value must be at least 1")
        stats[field] = number
    return stats


def apply_role_stats(config: "rn.ArenaConfig", role: "rn.RobotType", stats: Dict[str, int]) -> None:
    """Overrides fields of ``role``'s RobotTypeConfig in ``config`` in place (see ROLE_STAT_FIELDS). In a
    matchup the two robots have different roles, so this changes only the robot of that role."""
    types = config.robot_types[int(role)]
    for field, value in stats.items():
        if field not in ROLE_STAT_FIELDS:
            raise ValueError(f"role stat {field!r} is not one of {ROLE_STAT_FIELDS}")
        setattr(types, field, int(value))


def parse_matchup(matchup: str) -> Tuple["rn.RobotType", "rn.RobotType"]:
    """'ranged_vs_tank' -> (learner role, opponent role). Same-role matchups are rejected."""
    parts = matchup.split("_vs_")
    if len(parts) != 2 or parts[0] not in ROLES or parts[1] not in ROLES:
        raise ValueError(f"matchup must be '<role>_vs_<role>' with roles {sorted(ROLES)}, got {matchup!r}")
    if parts[0] == parts[1]:
        raise ValueError(f"matchup {matchup!r} pits a role against itself")
    return ROLES[parts[0]], ROLES[parts[1]]


def config_to_dict(config: "rn.ArenaConfig") -> Dict[str, Any]:
    """JSON-friendly copy of every ArenaConfig field (role stats in micro-HP / ms / cm, map,
    random box count), for run configs and model metadata."""
    def vec2(v):
        return [float(v.x), float(v.y)]
    m = config.map
    return {
        "tick_rate_hz": int(config.tick_rate_hz),
        "max_ticks": int(config.max_ticks),
        "push_speed_multiplier": float(config.push_speed_multiplier),
        "box_speed_cap": float(config.box_speed_cap),
        "out_of_combat_delay_ms": int(config.out_of_combat_delay_ms),
        "robot_types": [{
            "max_hp": int(t.max_hp), "attack_damage": int(t.attack_damage), "cooldown_ms": int(t.cooldown_ms),
            "attack_range": float(t.attack_range), "move_speed": float(t.move_speed),
            "regen_per_second": int(t.regen_per_second), "half_extent": float(t.half_extent),
        } for t in config.robot_types],
        "map": {
            "width": float(m.width), "height": float(m.height), "random_box_count": int(m.random_box_count),
            "robots": [{"type": int(r.type), "spawn": vec2(r.spawn)} for r in m.robots],
            "obstacles": [{"id": int(o.id), "type": int(o.type), "center": vec2(o.center),
                           "half_extent": vec2(o.half_extent)} for o in m.obstacles],
        },
    }


def arena_differences(recorded: Dict[str, Any], current: Dict[str, Any]) -> List[str]:
    """Fields that differ between two config_to_dict results, as 'path: recorded != current'
    lines (e.g. 'map.random_box_count: 0 != 3', 'robot_types[2].move_speed: 300.0 != 320.0').
    Lists of different length are reported as one line."""
    out: List[str] = []
    missing = object()

    def walk(a, b, path):
        if isinstance(a, dict) and isinstance(b, dict):
            for key in list(b) + [k for k in a if k not in b]:
                walk(a.get(key, missing), b.get(key, missing), f"{path}.{key}" if path else str(key))
        elif isinstance(a, list) and isinstance(b, list) and len(a) == len(b):
            for i, (x, y) in enumerate(zip(a, b)):
                walk(x, y, f"{path}[{i}]")
        elif isinstance(a, list) and isinstance(b, list):
            out.append(f"{path}: {len(a)} entries != {len(b)} entries")
        elif a is missing or b is missing:
            out.append(f"{path}: {'missing' if a is missing else repr(a)} != {'missing' if b is missing else repr(b)}")
        elif a != b:
            out.append(f"{path}: {a!r} != {b!r}")

    walk(recorded, current, "")
    return out


@dataclass
class Scenario:
    config: "rn.ArenaConfig"
    learner_side: int  # player index (0 or 1) controlled by the learner


class ScenarioSampler:
    """Builds the ArenaConfig of one episode from an episode seed.

    The base config (Core defaults unless given) supplies the map, role stats and spawns.
    The learner side is drawn per episode unless ``learner_side`` fixes it. With
    ``jitter_cm > 0`` both spawns get one shared offset (dx, dy), each component uniform in
    [-jitter_cm, jitter_cm], mirrored about x = 0: player 0 moves by (dx, dy) and player 1 by
    (-dx, dy). Mirroring needs mirror-image base spawns. ``jitter_cm=0`` keeps the exact
    spawns (use it for evaluation).

    With ``spawn="random"`` the base spawns and the jitter are ignored: both robots are placed
    uniformly inside the arena, clear of every authored obstacle (by SPAWN_CLEARANCE_CM) and at
    least ``min_spawn_distance_cm`` apart (centre to centre), by rejection sampling. The Core
    keeps its seeded random boxes clear of the spawns. With ``spawn="mixed"`` each episode draws
    random spawns with probability ``random_spawn_prob`` and jittered base spawns otherwise.
    """

    def __init__(self, matchup: str, jitter_cm: float = 30.0, learner_side: Optional[int] = None,
                 base_config: Optional["rn.ArenaConfig"] = None, spawn: str = "fixed",
                 min_spawn_distance_cm: float = 300.0, random_spawn_prob: float = 0.5):
        self.matchup = matchup
        self.learner_role, self.opponent_role = parse_matchup(matchup)
        if jitter_cm < 0:
            raise ValueError("jitter_cm must be non-negative")
        if learner_side not in (None, 0, 1):
            raise ValueError("learner_side must be None, 0 or 1")
        if spawn not in SPAWN_MODES:
            raise ValueError(f"spawn must be one of {SPAWN_MODES}, got {spawn!r}")
        if not min_spawn_distance_cm >= 0:
            raise ValueError("min_spawn_distance_cm must be non-negative")
        if not 0 <= random_spawn_prob <= 1:
            raise ValueError("random_spawn_prob must be in [0, 1]")
        self.jitter_cm = float(jitter_cm)
        self.learner_side = learner_side
        self.spawn = spawn
        self.min_spawn_distance_cm = float(min_spawn_distance_cm)
        self.random_spawn_prob = float(random_spawn_prob)
        self.base_config = copy.deepcopy(base_config) if base_config is not None else rn.ArenaConfig()
        s0, s1 = (r.spawn for r in self.base_config.map.robots)
        if spawn != "random" and self.jitter_cm > 0 and (s1.x != -s0.x or s1.y != s0.y):
            raise ValueError("spawn jitter is mirrored about x = 0 and needs mirror-image base spawns")

    def sample(self, seed: int) -> Scenario:
        rng = np.random.default_rng(seed)
        side = int(rng.integers(0, 2)) if self.learner_side is None else self.learner_side
        config = copy.deepcopy(self.base_config)
        robots = config.map.robots
        robots[side].type = self.learner_role
        robots[1 - side].type = self.opponent_role
        # The mixed draw comes after the side, so fixed and random draw exactly as before.
        if self.spawn == "random" or (self.spawn == "mixed" and rng.random() < self.random_spawn_prob):
            robots[0].spawn, robots[1].spawn = self._random_spawns(rng, config)
            return Scenario(config, side)
        dx, dy = rng.uniform(-self.jitter_cm, self.jitter_cm, size=2) if self.jitter_cm > 0 else (0.0, 0.0)
        s0, s1 = robots[0].spawn, robots[1].spawn
        robots[0].spawn = rn.Vec2(s0.x + dx, s0.y + dy)
        robots[1].spawn = rn.Vec2(s1.x - dx, s1.y + dy)
        return Scenario(config, side)

    def _random_spawns(self, rng: np.random.Generator, config: "rn.ArenaConfig") -> Tuple["rn.Vec2", "rn.Vec2"]:
        m = config.map
        halves = [float(config.robot_types[int(r.type)].half_extent) for r in m.robots]
        boxes = [(o.center.x, o.center.y, o.half_extent.x, o.half_extent.y) for o in m.obstacles]

        def clear(x, y, h):
            return all(abs(x - cx) >= h + hx + SPAWN_CLEARANCE_CM or abs(y - cy) >= h + hy + SPAWN_CLEARANCE_CM
                       for cx, cy, hx, hy in boxes)

        for _ in range(SPAWN_ATTEMPTS):
            points = []
            for h in halves:
                x = rng.uniform(-m.width / 2 + h, m.width / 2 - h)
                y = rng.uniform(-m.height / 2 + h, m.height / 2 - h)
                points.append((float(x), float(y)))
            (x0, y0), (x1, y1) = points
            if (clear(x0, y0, halves[0]) and clear(x1, y1, halves[1])
                    and np.hypot(x1 - x0, y1 - y0) >= self.min_spawn_distance_cm):
                return rn.Vec2(x0, y0), rn.Vec2(x1, y1)
        raise ValueError(f"no valid random spawns in {SPAWN_ATTEMPTS} attempts "
                         f"(min_spawn_distance_cm={self.min_spawn_distance_cm})")
