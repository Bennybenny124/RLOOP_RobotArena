"""Python training environment and match runner over the rloop_native bindings.

The package adds no gameplay rules and no observation code: observations come only from the
C++ buildObservation through rloop_native. Episode seeds, learner side, spawn jitter and the
reward live here; the Core only derives its random box layout from the seed it is given.
"""
from .env import TrainEnv
from .replay_recording import ReplayRecording
from .match_runner import MatchReport, run_matches, summarize
from .opponent_pool import OpponentPool
from .opponents import ChaseFireOpponent, ConstantOpponent, GuardOpponent, NativeTeacher, RandomOpponent
from .policy import Policy
from .policy_specs import make_policy
from .reward import RewardWeights, compute_reward
from .scenarios import (Scenario, ScenarioSampler, apply_role_stats, arena_differences, config_to_dict, parse_matchup,
                        parse_role_stats)

__all__ = [
    "ChaseFireOpponent",
    "ConstantOpponent",
    "GuardOpponent",
    "MatchReport",
    "NativeTeacher",
    "OpponentPool",
    "Policy",
    "RandomOpponent",
    "RewardWeights",
    "ReplayRecording",
    "Scenario",
    "ScenarioSampler",
    "TrainEnv",
    "apply_role_stats",
    "arena_differences",
    "compute_reward",
    "config_to_dict",
    "make_policy",
    "parse_matchup",
    "parse_role_stats",
    "run_matches",
    "summarize",
]
