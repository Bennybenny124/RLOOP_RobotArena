"""Python training environment over the rloop_native bindings.

The package adds no gameplay rules and no observation code: observations come only from the
C++ buildObservation through rloop_native. Randomness (episode seeds, learner side, spawn
jitter) and the reward live here, never in the Core.
"""
from .env import TrainEnv
from .opponents import ChaseFireOpponent, ConstantOpponent, RandomOpponent
from .policy import Policy
from .reward import RewardWeights, compute_reward
from .scenarios import Scenario, ScenarioSampler, parse_matchup

__all__ = [
    "ChaseFireOpponent",
    "ConstantOpponent",
    "Policy",
    "RandomOpponent",
    "RewardWeights",
    "Scenario",
    "ScenarioSampler",
    "TrainEnv",
    "compute_reward",
    "parse_matchup",
]
