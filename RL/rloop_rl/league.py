"""Opponent pools for automated alternating training (RL/tools/league.py).

Prioritized fictitious self-play (PFSP): before each generation, the learner's starting point
(its previous generation) is looked up in the cross-play matrix. Every opponent-role entry j it
has played gets the weight (1 - p_j)^2, where p_j is the learner's score rate against j (a draw
counts half), so opponents it still loses to get more of the pool. Fixed floors keep a minimum
share for the newest opponent, the older agents of the other role together (history), the native
teacher, random and idle; the rest of the pool is split by the PFSP weights. The history floor
guards against forgetting: the score rates are those of the learner's starting point, so an
opponent it beat at the start would otherwise get almost no share however much it is forgotten
during training. Shares are turned into env slots by the largest-remainder method, exactly
as OpponentPool does, and opponents that get no slot are left out.

No torch, no rloop_native.
"""
from dataclasses import dataclass
from typing import Any, Dict, List, Mapping, Optional, Sequence, Tuple

import numpy as np

from .opponent_pool import largest_remainder

# Minimum pool share of each candidate kind, split evenly among the candidates of that kind; the
# remaining 0.35 is split by the PFSP weights.
FLOORS = {"latest": 0.3, "history": 0.15, "teacher": 0.1, "random": 0.05, "idle": 0.05}


@dataclass(frozen=True)
class Candidate:
    """An opponent for the learner: ``name`` in the training pool, its policy ``spec``, its
    ``label`` in the cross-play matrix (None if it is not in the matrix, like idle) and its
    ``kind`` for the floors ("latest", "teacher", "random", "idle" or "history")."""
    name: str
    spec: str
    label: Optional[str]
    kind: str


def score_rates(matrix: Mapping[str, Any], learner: str, learner_is_row: bool) -> Dict[str, float]:
    """{opponent label: score rate of ``learner``} from a cross_play.py matrix.json: wins plus
    half the draws, over the matches of the pair. The learner is a row entry (first role of the
    matrix's matchup) or a column entry."""
    rates = {}
    for pair in matrix["pairs"]:
        if learner_is_row and pair["row"] == learner:
            rates[pair["col"]] = (pair["win"] + 0.5 * pair["draw"]) / pair["matches"]
        elif not learner_is_row and pair["col"] == learner:
            rates[pair["row"]] = (pair["loss"] + 0.5 * pair["draw"]) / pair["matches"]
    return rates


def pfsp_pool(candidates: Sequence[Candidate], rates: Mapping[str, float], n_envs: int,
              floors: Mapping[str, float] = FLOORS) -> List[Dict[str, Any]]:
    """One record per candidate: name, spec, label, kind, p (score rate or None), floor, pfsp
    (normalized PFSP weight), share and envs (env slots out of ``n_envs``).

    A candidate's floor is the floor of its kind divided by the number of candidates of that kind.
    share = floor + (1 - sum of floors) * pfsp. A candidate without a score rate gets PFSP
    weight 0. If no candidate has a positive PFSP weight (the learner never drops a point), the
    free part follows the floors instead."""
    names = [c.name for c in candidates]
    if len(set(names)) != len(names) or not candidates:
        raise ValueError("candidates must be non-empty with unique names")
    if n_envs < 1:
        raise ValueError("n_envs must be at least 1")
    kinds = [c.kind for c in candidates]
    floor = np.array([float(floors.get(k, 0.0)) / kinds.count(k) for k in kinds])
    if any(v < 0 for v in floors.values()) or floor.sum() > 1.0 + 1e-12:
        raise ValueError("floors must be non-negative and sum to at most 1")
    p = [rates.get(c.label) if c.label is not None else None for c in candidates]
    weight = np.array([(1.0 - x) ** 2 if x is not None else 0.0 for x in p])
    if weight.sum() > 0:
        pfsp = weight / weight.sum()
    elif floor.sum() > 0:
        pfsp = floor / floor.sum()
    else:
        pfsp = np.full(len(candidates), 1.0 / len(candidates))
    share = floor + (1.0 - floor.sum()) * pfsp
    envs = largest_remainder(share, n_envs)
    return [{"name": c.name, "spec": c.spec, "label": c.label, "kind": c.kind, "p": p[k], "floor": float(floor[k]),
             "pfsp": float(pfsp[k]), "share": float(share[k]), "envs": int(envs[k])} for k, c in enumerate(candidates)]


def pool_arguments(pool: Sequence[Mapping[str, Any]]) -> Tuple[str, str]:
    """(--opponents, --schedule) for train_dqn.py: the candidates with at least one env slot, in
    one phase whose weights are the slot counts, so the trainer reproduces them exactly."""
    used = [e for e in pool if e["envs"] > 0]
    if not used:
        raise ValueError("no opponent has an env slot")
    for e in used:
        if any(ch in e["name"] for ch in ",=:;") or any(ch in e["spec"] for ch in ",;"):
            raise ValueError(f"opponent {e['name']!r} / {e['spec']!r} cannot be written as a train_dqn.py option")
    opponents = ",".join(f"{e['name']}={e['spec']}" for e in used)
    schedule = "0:" + ",".join(f"{e['name']}={e['envs']}" for e in used)
    return opponents, schedule


def generation_roles(first_role: str, other_role: str, generations: int) -> List[str]:
    """Learner role of generations 1..generations, alternating from ``first_role``."""
    return [first_role if g % 2 == 1 else other_role for g in range(1, generations + 1)]
