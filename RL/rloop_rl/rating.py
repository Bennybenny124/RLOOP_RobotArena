"""Bradley–Terry ratings for two-role (bipartite) match results.

Row entries (the first role of a matchup, for example Tank agents) only play column entries
(the second role, for example Ranged agents). The model is

    P(row i beats column j) = sigmoid(r_i - c_j)

with a draw counted as half a win for each side. A Gaussian prior N(0, prior_sd^2) on every
rating keeps perfect records finite and fixes the free offset: at the maximum, the ratings of
all entries sum to zero. Ratings are in natural units (log-odds); ``to_elo`` converts them to
the Elo scale. Only ratings of the same role are comparable: the offset between the two roles
also absorbs the balance of the roles themselves.

NumPy only; no torch.
"""
import math
from typing import Optional, Tuple

import numpy as np

ELO_PER_UNIT = 400.0 / math.log(10.0)  # Elo points per natural unit of log-odds
ELO_MEAN = 1500.0
PRIOR_SD = 3.0  # natural units (about 520 Elo): weak next to 200 matches per pair


def to_elo(ratings: np.ndarray) -> np.ndarray:
    """Natural-unit ratings (mean 0) on the Elo scale (mean ELO_MEAN)."""
    return ELO_MEAN + ELO_PER_UNIT * np.asarray(ratings, dtype=np.float64)


def _objective(theta, rows, scores, games, prior_sd):
    r, c = theta[:rows], theta[rows:]
    d = r[:, None] - c[None, :]
    # log sigmoid(d) and log sigmoid(-d), computed stably
    log_p = -np.logaddexp(0.0, -d)
    log_q = -np.logaddexp(0.0, d)
    return float(np.sum(scores * log_p + (games - scores) * log_q) - 0.5 * np.sum(theta ** 2) / prior_sd ** 2)


def fit_bradley_terry(scores: np.ndarray, games: np.ndarray, prior_sd: float = PRIOR_SD,
                      tol: float = 1e-10, max_iter: int = 100) -> Tuple[np.ndarray, np.ndarray]:
    """Maximum a posteriori ratings (row_ratings, column_ratings) in natural units.

    ``scores[i, j]`` is the total score of row entry i against column entry j (1 per win, 0.5
    per draw) out of ``games[i, j]`` matches; unplayed pairs have 0 games. Newton's method with
    backtracking on the concave log posterior."""
    scores = np.asarray(scores, dtype=np.float64)
    games = np.asarray(games, dtype=np.float64)
    if scores.ndim != 2 or scores.shape != games.shape:
        raise ValueError("scores and games must be 2-D arrays of the same shape")
    if np.any(games < 0) or np.any(scores < 0) or np.any(scores > games):
        raise ValueError("need 0 <= scores <= games")
    if prior_sd <= 0:
        raise ValueError("prior_sd must be positive")
    rows, cols = scores.shape
    theta = np.zeros(rows + cols)
    value = _objective(theta, rows, scores, games, prior_sd)
    for _ in range(max_iter):
        r, c = theta[:rows], theta[rows:]
        p = 1.0 / (1.0 + np.exp(-(r[:, None] - c[None, :])))
        resid = scores - games * p
        grad = np.concatenate([resid.sum(axis=1), -resid.sum(axis=0)]) - theta / prior_sd ** 2
        w = games * p * (1.0 - p)
        hess = np.zeros((rows + cols, rows + cols))
        hess[:rows, :rows] = -np.diag(w.sum(axis=1))
        hess[rows:, rows:] = -np.diag(w.sum(axis=0))
        hess[:rows, rows:] = w
        hess[rows:, :rows] = w.T
        hess -= np.eye(rows + cols) / prior_sd ** 2
        step = np.linalg.solve(hess, -grad)
        t = 1.0
        while True:
            candidate = theta + t * step
            new_value = _objective(candidate, rows, scores, games, prior_sd)
            if new_value >= value - 1e-12 or t < 1e-8:
                break
            t *= 0.5
        theta, value = candidate, new_value
        if np.max(np.abs(t * step)) < tol:
            break
    return theta[:rows], theta[rows:]


def bootstrap_intervals(seed_scores: np.ndarray, seed_games: np.ndarray, reps: int = 1000, level: float = 0.95,
                        rng_seed: int = 0, prior_sd: float = PRIOR_SD,
                        rng: Optional[np.random.Generator] = None) -> Tuple[np.ndarray, np.ndarray]:
    """Percentile intervals of the ratings by bootstrap over seeds.

    ``seed_scores[i, j, s]`` / ``seed_games[i, j, s]``: score and matches of row i against
    column j on seed s (both sides of a seed together). Every replicate draws the seeds with
    replacement, the same draw for all pairs, since a seed fixes the conditions of every pair.
    Returns (low, high) arrays over the concatenated row and column entries, in natural units."""
    seed_scores = np.asarray(seed_scores, dtype=np.float64)
    seed_games = np.asarray(seed_games, dtype=np.float64)
    if seed_scores.ndim != 3 or seed_scores.shape != seed_games.shape:
        raise ValueError("seed_scores and seed_games must be 3-D arrays of the same shape")
    if reps < 1 or not 0 < level < 1:
        raise ValueError("need reps >= 1 and 0 < level < 1")
    rng = rng or np.random.default_rng(rng_seed)
    n_seeds = seed_scores.shape[2]
    samples = []
    for _ in range(reps):
        pick = rng.integers(0, n_seeds, n_seeds)
        r, c = fit_bradley_terry(seed_scores[:, :, pick].sum(axis=2), seed_games[:, :, pick].sum(axis=2), prior_sd)
        samples.append(np.concatenate([r, c]))
    samples = np.array(samples)
    tail = (1.0 - level) / 2.0
    return np.quantile(samples, tail, axis=0), np.quantile(samples, 1.0 - tail, axis=0)
