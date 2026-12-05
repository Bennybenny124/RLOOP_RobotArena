"""The interface shared by baseline opponents and trained agents."""
from typing import Protocol

import numpy as np


class Policy(Protocol):
    """Chooses one action (0-17, ``move_id * 2 + attack``) per observation in a batch.

    probe: bool [B, 2, 25, 25] and vec: float32 [B, 16] are Observation v1 of the acting
    player (see rloop_native.observation_spec()). Returns int64 [B]. A policy must not keep
    references to the arrays it receives; they may be reused by the caller.
    """

    def act(self, probe: np.ndarray, vec: np.ndarray) -> np.ndarray: ...
