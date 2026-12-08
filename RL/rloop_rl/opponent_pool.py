"""Opponent pool for TrainEnv: which opponent controls each env slot, by training phase."""
from typing import Mapping, Sequence, Tuple, Union

import numpy as np

from .opponents import NativeTeacher
from .policy import Policy

Opponent = Union[Policy, NativeTeacher]


def largest_remainder(weights: Sequence[float], total: int) -> np.ndarray:
    """Splits ``total`` slots in proportion to ``weights`` (non-negative, positive sum).

    Every entry gets the floor of its exact share; the slots left over go to the largest
    remainders, ties to the earlier entry. Returns int64 counts that sum to ``total``.
    """
    w = np.asarray(weights, dtype=np.float64)
    exact = w / w.sum() * total
    counts = np.floor(exact).astype(np.int64)
    remainder = exact - counts
    order = sorted(range(len(w)), key=lambda k: (-remainder[k], k))
    for k in order[:total - int(counts.sum())]:
        counts[k] += 1
    return counts


def interleave(counts: Sequence[int]) -> np.ndarray:
    """Orders ``counts[k]`` copies of each index k so that every prefix of length i holds as
    close to ``counts[k] * i / total`` copies of k as possible: slot i goes to the k with the
    largest deficit ``counts[k] * (i + 1) / total - assigned[k]``, ties to the smaller k.
    Integer arithmetic, so the order is exact and platform independent."""
    counts = np.asarray(counts, dtype=np.int64)
    total = int(counts.sum())
    assigned = np.zeros_like(counts)
    slots = np.empty(total, dtype=np.int64)
    for i in range(total):
        k = int(np.argmax(counts * (i + 1) - assigned * total))  # argmax returns the first maximum
        slots[i] = k
        assigned[k] += 1
    return slots


class OpponentPool:
    """Named opponents and a schedule of phases that assigns one of them to every env slot.

    ``opponents`` maps a name to a Policy or a ``NativeTeacher()``; the name order is the
    opponent index order. ``schedule`` is a list of ``(from_decision, weights)`` phases: the
    first starts at 0, later ones at strictly increasing learner-decision counts, and
    ``weights`` maps opponent names to non-negative weights (missing names weigh 0, the sum
    must be positive). The weights of a phase are turned into env counts by
    ``largest_remainder`` and the slots are ordered by ``interleave``, so they are shares of
    env slots, i.e. of collected transitions, not of episodes.

    The pool itself is stateless; ``TrainEnv`` asks it for the slot assignment of the current
    phase whenever an env resets, so a phase change applies to each env at its next reset.
    """

    def __init__(self, opponents: Mapping[str, Opponent], schedule: Sequence[Tuple[int, Mapping[str, float]]]):
        if not opponents:
            raise ValueError("the pool needs at least one opponent")
        self.names: Tuple[str, ...] = tuple(opponents)
        self.opponents: Tuple[Opponent, ...] = tuple(opponents.values())
        for name, opponent in zip(self.names, self.opponents):
            if not isinstance(name, str) or not name:
                raise ValueError(f"opponent names must be non-empty strings, got {name!r}")
            if not isinstance(opponent, NativeTeacher) and not callable(getattr(opponent, "act", None)):
                raise TypeError(f"opponent {name!r} is neither a Policy nor a NativeTeacher")
        self.is_teacher = np.array([isinstance(o, NativeTeacher) for o in self.opponents], dtype=bool)
        if not schedule:
            raise ValueError("the schedule needs at least one phase")
        starts, weights = [], []
        for start, phase_weights in schedule:
            if not isinstance(start, (int, np.integer)) or isinstance(start, bool):
                raise ValueError(f"phase start must be an integer, got {start!r}")
            unknown = set(phase_weights) - set(self.names)
            if unknown:
                raise ValueError(f"phase weights name unknown opponents {sorted(unknown)}")
            w = np.array([float(phase_weights.get(name, 0.0)) for name in self.names])
            if not np.all(np.isfinite(w)) or np.any(w < 0) or w.sum() <= 0:
                raise ValueError(f"phase weights must be finite, non-negative and not all zero, got {dict(phase_weights)}")
            starts.append(int(start))
            weights.append(w / w.sum())
        if starts[0] != 0:
            raise ValueError("the first phase must start at decision 0")
        if any(b <= a for a, b in zip(starts, starts[1:])):
            raise ValueError("phase starts must be strictly increasing")
        self.starts: Tuple[int, ...] = tuple(starts)
        self.weights: Tuple[np.ndarray, ...] = tuple(weights)
        self._slots = {}

    @property
    def has_teacher(self) -> bool:
        return bool(self.is_teacher.any())

    def phase_at(self, decisions: int) -> int:
        """Index of the phase active after ``decisions`` learner decisions."""
        return int(np.searchsorted(self.starts, decisions, side="right")) - 1

    def counts(self, phase: int, n_envs: int) -> np.ndarray:
        """int64 [len(names)]: env slots per opponent in ``phase``."""
        return largest_remainder(self.weights[phase], n_envs)

    def slots(self, phase: int, n_envs: int) -> np.ndarray:
        """int64 [n_envs]: opponent index of every env slot in ``phase`` (read-only)."""
        key = (phase, n_envs)
        if key not in self._slots:
            slots = interleave(self.counts(phase, n_envs))
            slots.flags.writeable = False
            self._slots[key] = slots
        return self._slots[key]

    def describe(self) -> dict:
        """JSON-friendly summary: names, kinds and the schedule as weight maps."""
        return {
            "opponents": {name: ("teacher" if t else type(o).__name__)
                          for name, o, t in zip(self.names, self.opponents, self.is_teacher)},
            "schedule": [[start, {n: float(x) for n, x in zip(self.names, w)}]
                         for start, w in zip(self.starts, self.weights)],
        }

    @classmethod
    def single(cls, opponent: Opponent, name: str = "opponent") -> "OpponentPool":
        """A pool with one opponent on every slot."""
        return cls({name: opponent}, [(0, {name: 1.0})])
