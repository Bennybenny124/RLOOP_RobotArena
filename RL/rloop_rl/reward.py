"""Reward v0, computed from the per-call statistics of VecArena (integer micro-HP).

    r = w_hp   * [d(self_hp / self_max) - d(opp_hp / opp_max)]   every decision step
      + w_term * {+1 win, -1 loss, 0 draw}                       terminal step only
      - w_wasted_shot * (#OutOfRange + #Blocked shots of the learner)
      - w_time                                                   every decision step
      - w_draw   * {1 draw, 0 otherwise}                         terminal step only

HP is tracked per player from the call statistics as hp + healed - damage_taken (the Core
reports damage already limited to the target's remaining HP and healing limited to max HP, so
this equals the Core HP; the extra max(0, .) only guards hand-built inputs). The HP terms of
an episode therefore sum to w_hp * phi_end, where phi_end = self_hp/self_max - opp_hp/opp_max
at the end.
phi_end always has the sign of the result (win > 0, loss < 0, draw = 0), so the episode total
w_term * sign(phi_end) + w_hp * phi_end orders outcomes the same way as the win rules. A draw
penalty 0 <= w_draw < w_term keeps that order (a draw ends between every win and every loss).
"""
from dataclasses import asdict, dataclass
from typing import Dict, NamedTuple

import numpy as np
import rloop_native as rn

_P0_WIN = int(rn.MatchResult.Player0Win)
_P1_WIN = int(rn.MatchResult.Player1Win)
_DRAW = int(rn.MatchResult.Draw)
_OUT_OF_RANGE = int(rn.AttackResult.OutOfRange)
_BLOCKED = int(rn.AttackResult.Blocked)


@dataclass(frozen=True)
class RewardWeights:
    hp: float = 0.5
    terminal: float = 1.0
    wasted_shot: float = 0.0
    time: float = 0.0
    draw: float = 0.0

    def to_dict(self) -> Dict[str, float]:
        return asdict(self)


class RewardResult(NamedTuple):
    reward: np.ndarray            # float64 [N]
    terms: Dict[str, np.ndarray]  # 'hp', 'terminal', 'wasted_shot', 'time', 'draw', each float64 [N]
    hp_after: np.ndarray          # int64 [N, 2] tracked HP by player after this call


def outcome(result: np.ndarray, done: np.ndarray, learner_side: np.ndarray) -> np.ndarray:
    """+1 learner win, -1 loss, 0 draw or still running; int64 [N]."""
    result = np.asarray(result)
    win = np.where(learner_side == 0, result == _P0_WIN, result == _P1_WIN)
    loss = np.where(learner_side == 0, result == _P1_WIN, result == _P0_WIN)
    return np.where(np.asarray(done, dtype=bool), win.astype(np.int64) - loss.astype(np.int64), 0)


def compute_reward(outputs, learner_side: np.ndarray, hp_before: np.ndarray, max_hp: np.ndarray,
                   weights: RewardWeights) -> RewardResult:
    """Reward of one VecArena.step call for every env.

    outputs: VecOutputs of the step (or any object with done, result, damage_taken [N,2],
    healed [N,2] and attack_counts [N,2,6]). learner_side: int [N]. hp_before, max_hp:
    int64 [N,2] micro-HP by player before the call and from the episode config.
    """
    side = np.asarray(learner_side, dtype=np.int64)
    n = side.shape[0]
    rows = np.arange(n)
    hp_before = np.asarray(hp_before, dtype=np.int64)
    max_hp = np.asarray(max_hp, dtype=np.int64)
    hp_after = np.maximum(0, hp_before + np.asarray(outputs.healed, dtype=np.int64)
                          - np.asarray(outputs.damage_taken, dtype=np.int64))
    frac_delta = (hp_after - hp_before) / max_hp  # float64 [N, 2]
    hp_term = weights.hp * (frac_delta[rows, side] - frac_delta[rows, 1 - side])

    terminal_term = weights.terminal * outcome(outputs.result, outputs.done, side).astype(np.float64)

    counts = np.asarray(outputs.attack_counts)[rows, side]
    wasted = (counts[:, _OUT_OF_RANGE] + counts[:, _BLOCKED]).astype(np.float64)
    wasted_term = -weights.wasted_shot * wasted

    time_term = np.full(n, -weights.time, dtype=np.float64)

    drawn = np.asarray(outputs.done, dtype=bool) & (np.asarray(outputs.result) == _DRAW)
    draw_term = -weights.draw * drawn.astype(np.float64)

    terms = {"hp": hp_term, "terminal": terminal_term, "wasted_shot": wasted_term, "time": time_term,
             "draw": draw_term}
    return RewardResult(hp_term + terminal_term + wasted_term + time_term + draw_term, terms, hp_after)
