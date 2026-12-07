"""Hand-written PyTorch DQN for rloop_rl (needs torch; the rest of rloop_rl stays NumPy-only).

Observations come only from rloop_native; this package adds the network, the replay buffer,
the learner, a greedy QPolicy and checkpoints with checked metadata.
"""
from .buffer import ReplayBuffer, pack_probes, unpack_probes
from .checkpoint import (CheckpointError, build_metadata, check_metadata, git_commit, load_checkpoint,
                         save_checkpoint)
from .learner import DQNLearner, LearnerConfig, epsilon_greedy, linear_epsilon
from .network import NetworkConfig, QNetwork
from .policy import QPolicy


def load_policy(path: str, device="cpu", repeat=None) -> QPolicy:
    """Greedy QPolicy from a checkpoint (see load_checkpoint)."""
    network, _ = load_checkpoint(path, device=device, repeat=repeat)
    return QPolicy(network, device)


__all__ = [
    "CheckpointError", "DQNLearner", "LearnerConfig", "NetworkConfig", "QNetwork", "QPolicy", "ReplayBuffer",
    "build_metadata", "check_metadata", "epsilon_greedy", "git_commit", "linear_epsilon", "load_checkpoint",
    "load_policy", "pack_probes", "save_checkpoint", "unpack_probes",
]
