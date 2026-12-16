"""Baseline opponents. They read only Observation v1, like any Policy, and reimplement no
gameplay rule; they exist to test the training pipeline, not as the rule-based teacher."""
import numpy as np
import rloop_native as rn

NUM_ACTIONS = rn.NUM_ACTIONS
_VEC = rn.observation_spec()["vec_names"]
_REL_X = _VEC.index("rel_x")
_REL_Y = _VEC.index("rel_y")
_DIST_OWN = _VEC.index("dist_over_own_range")
_LOS = _VEC.index("los_multiplier")

# Movement ids are stop, N, NE, E, SE, S, SW, W, NW (north = +Y). Sector k of the direction
# angle (k * 45 degrees counterclockwise from +X) maps to these ids.
_SECTOR_TO_MOVE = np.array([3, 2, 1, 8, 7, 6, 5, 4], dtype=np.int64)  # E, NE, N, NW, W, SW, S, SE


class NativeTeacher:
    """Marks a player as controlled by the native rule-based teacher of its role. The teacher
    runs inside VecArena and decides every tick from the full world state, with no Python
    call; it is not a Policy and has no act(). Accepted as the opponent of TrainEnv and as
    either player of run_matches."""

    def __repr__(self) -> str:
        return "NativeTeacher()"


class RandomOpponent:
    """Uniform random action from its own seeded Generator."""

    def __init__(self, seed: int = 0):
        self._rng = np.random.default_rng(seed)

    def act(self, probe: np.ndarray, vec: np.ndarray) -> np.ndarray:
        return self._rng.integers(0, NUM_ACTIONS, size=len(vec), dtype=np.int64)


class ConstantOpponent:
    """Always the same action, e.g. 0 (stand still) or 1 (stand still and fire)."""

    def __init__(self, action: int = 0):
        if not 0 <= action < NUM_ACTIONS:
            raise ValueError(f"action must be in 0..{NUM_ACTIONS - 1}")
        self.action = int(action)

    def act(self, probe: np.ndarray, vec: np.ndarray) -> np.ndarray:
        return np.full(len(vec), self.action, dtype=np.int64)


class ChaseFireOpponent:
    """Moves in the 8-way direction closest to the opponent and fires when the opponent is
    within its own attack range (``dist_over_own_range <= 1``). Ignores cover."""

    def act(self, probe: np.ndarray, vec: np.ndarray) -> np.ndarray:
        vec = np.asarray(vec)
        rel_x, rel_y = vec[:, _REL_X].astype(np.float64), vec[:, _REL_Y].astype(np.float64)
        sector = np.rint(np.arctan2(rel_y, rel_x) / (np.pi / 4)).astype(np.int64) % 8
        move = np.where((rel_x == 0) & (rel_y == 0), 0, _SECTOR_TO_MOVE[sector])
        fire = (vec[:, _DIST_OWN] <= 1.0).astype(np.int64)
        return move * 2 + fire


class GuardOpponent:
    """Stays where it is and fires only when the opponent is within its own attack range
    (``dist_over_own_range <= 1``) and not hidden behind fixed cover (``los_multiplier > 0``).
    Unlike ``constant:1`` it does not keep firing out of range, so the Core's out-of-combat
    timer is not reset by its own shots and it regenerates between engagements. The action is
    held for ``repeat`` ticks, so a target that leaves within that time can still draw a shot."""

    def act(self, probe: np.ndarray, vec: np.ndarray) -> np.ndarray:
        vec = np.asarray(vec)
        fire = (vec[:, _DIST_OWN] <= 1.0) & (vec[:, _LOS] > 0.0)
        return fire.astype(np.int64)  # move id 0 (stop) * 2 + attack
