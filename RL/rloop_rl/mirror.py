"""Left-right mirror (x -> -x) of observations and actions, for data augmentation.

The default arena is mirror-symmetric about x = 0 and Observation v1 is in world coordinates,
so a transition and its mirror image are both plausible: the mirror image of a match is a
match with mirrored spawns, cover and boxes. Mirroring:
- probe: columns reversed (column i + 12 samples self + (50 i, 50 j) cm, so column -i is the
  mirror of column i; rows and channels unchanged);
- vec: self_vx, opp_vx and rel_x negated; every other field is unchanged by a mirror;
- action: move direction mirrored (NE <-> NW, E <-> W, SE <-> SW; stop, N, S unchanged),
  attack bit unchanged.
Mirroring twice is the identity.
"""
import numpy as np
import rloop_native as rn

_SPEC = rn.observation_spec()
_ACTIONS = rn.action_spec()
X_FIELDS = tuple(_SPEC["vec_names"].index(name) for name in ("self_vx", "opp_vx", "rel_x"))
_MOVES = list(_ACTIONS["move_names"])
_MIRROR_MOVE = {"stop": "stop", "N": "N", "NE": "NW", "E": "W", "SE": "SW", "S": "S", "SW": "SE", "W": "E",
                "NW": "NE"}
MOVE_MIRROR = np.array([_MOVES.index(_MIRROR_MOVE[m]) for m in _MOVES], dtype=np.int64)
ACTION_MIRROR = np.array([MOVE_MIRROR[a // 2] * 2 + a % 2 for a in range(int(_ACTIONS["num_actions"]))],
                         dtype=np.int64)
_SIGN = np.ones(int(_SPEC["vec_shape"][0]), dtype=np.float32)
_SIGN[list(X_FIELDS)] = -1.0


def mirror_probe(probe: np.ndarray) -> np.ndarray:
    """[..., 2, 25, 25] -> the same with columns reversed (a new array)."""
    return np.ascontiguousarray(np.asarray(probe)[..., ::-1])


def mirror_vec(vec: np.ndarray) -> np.ndarray:
    """[..., 16] -> the same with the x components negated (a new array, same dtype)."""
    vec = np.asarray(vec)
    return (vec * _SIGN.astype(vec.dtype)).astype(vec.dtype, copy=False)


def mirror_actions(actions: np.ndarray) -> np.ndarray:
    """Integer actions -> mirrored actions."""
    return ACTION_MIRROR[np.asarray(actions, dtype=np.int64)]
