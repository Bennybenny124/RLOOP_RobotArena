"""DQN checkpoints: weights plus metadata that is checked on load."""
import os
import pickle
import subprocess
from typing import Any, Dict, Optional, Tuple

import rloop_native as rn
import torch

from .network import NetworkConfig, QNetwork

FORMAT = "rloop_dqn"
FORMAT_VERSION = 1


class CheckpointError(ValueError):
    """The checkpoint is unreadable or does not fit the current schemas or the caller."""


def git_commit() -> str:
    """HEAD of the repository holding this file, "-dirty" if tracked files differ, or "unknown"."""
    here = os.path.dirname(os.path.abspath(__file__))
    try:
        head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=here, capture_output=True, text=True,
                              check=True).stdout.strip()
        dirty = subprocess.run(["git", "status", "--porcelain", "--untracked-files=no"], cwd=here,
                               capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return "unknown"
    return head + ("-dirty" if dirty else "")


def build_metadata(network: NetworkConfig, *, matchup: str, repeat: int, reward_weights: Dict[str, float],
                   gamma: float, n_step: int, decisions: int, commit: Optional[str] = None,
                   **extra: Any) -> Dict[str, Any]:
    """Metadata of a checkpoint trained now, against the schemas of the loaded rloop_native."""
    obs, act = rn.observation_spec(), rn.action_spec()
    return {
        "format": FORMAT,
        "format_version": FORMAT_VERSION,
        "observation": {"schema_version": int(obs["schema_version"]), "fingerprint": int(obs["fingerprint"])},
        "action": {"schema_version": int(act["schema_version"]), "num_actions": int(act["num_actions"])},
        "repeat": int(repeat),
        "matchup": matchup,
        "reward_weights": {k: float(v) for k, v in reward_weights.items()},
        "gamma": float(gamma),
        "n_step": int(n_step),
        "network": network.to_dict(),
        "decisions": int(decisions),
        "git_commit": git_commit() if commit is None else commit,
        **extra,
    }


def save_checkpoint(path: str, network: QNetwork, metadata: Dict[str, Any]) -> None:
    """Writes {"metadata", "model"} atomically (temporary file, then rename)."""
    if metadata.get("network") != network.config.to_dict():
        raise CheckpointError("metadata network does not describe the saved network")
    tmp = f"{path}.tmp"
    torch.save({"metadata": metadata, "model": network.state_dict()}, tmp)
    os.replace(tmp, path)


def check_metadata(metadata: Dict[str, Any], repeat: Optional[int] = None,
                   network: Optional[NetworkConfig] = None) -> NetworkConfig:
    """Raises CheckpointError unless the metadata fits the current observation and action
    schemas, the probe/vec/action sizes of those schemas and, if given, the caller's
    ``repeat`` and ``network``. Returns the checkpoint's NetworkConfig."""
    if not isinstance(metadata, dict) or metadata.get("format") != FORMAT:
        raise CheckpointError("not an rloop DQN checkpoint")
    if metadata.get("format_version") != FORMAT_VERSION:
        raise CheckpointError(f"checkpoint format version {metadata.get('format_version')} != {FORMAT_VERSION}")
    obs, act = rn.observation_spec(), rn.action_spec()
    got_obs, got_act = metadata.get("observation", {}), metadata.get("action", {})
    if got_obs.get("schema_version") != obs["schema_version"]:
        raise CheckpointError(f"observation schema version {got_obs.get('schema_version')} != {obs['schema_version']}")
    if got_obs.get("fingerprint") != obs["fingerprint"]:
        raise CheckpointError(f"observation fingerprint {got_obs.get('fingerprint')} != {obs['fingerprint']}")
    if got_act.get("schema_version") != act["schema_version"]:
        raise CheckpointError(f"action schema version {got_act.get('schema_version')} != {act['schema_version']}")
    if got_act.get("num_actions") != act["num_actions"]:
        raise CheckpointError(f"action count {got_act.get('num_actions')} != {act['num_actions']}")
    if repeat is not None and metadata.get("repeat") != repeat:
        raise CheckpointError(f"checkpoint repeat {metadata.get('repeat')} != {repeat}")
    try:
        config = NetworkConfig.from_dict(metadata["network"])
    except (KeyError, TypeError, ValueError) as error:
        raise CheckpointError(f"invalid network config: {error}") from None
    if (tuple(config.probe_shape) != tuple(obs["probe_shape"]) or config.vec_size != obs["vec_shape"][0]
            or config.num_actions != act["num_actions"]):
        raise CheckpointError("network input/output sizes do not match the observation and action schemas")
    if network is not None and config != network:
        raise CheckpointError(f"checkpoint network {config} != expected {network}")
    return config


def load_checkpoint(path: str, device="cpu", repeat: Optional[int] = None,
                    network: Optional[NetworkConfig] = None) -> Tuple[QNetwork, Dict[str, Any]]:
    """Loads a checkpoint written by ``save_checkpoint`` after ``check_metadata``; the weights
    must match the stored architecture exactly. Returns (network on ``device``, metadata)."""
    try:
        data = torch.load(path, map_location=device, weights_only=True)
    except (OSError, RuntimeError, EOFError, pickle.UnpicklingError) as error:
        raise CheckpointError(f"cannot read checkpoint {path}: {error}") from None
    if not isinstance(data, dict) or "metadata" not in data or "model" not in data:
        raise CheckpointError("not an rloop DQN checkpoint")
    config = check_metadata(data["metadata"], repeat=repeat, network=network)
    model = QNetwork(config)
    try:
        model.load_state_dict(data["model"], strict=True)
    except RuntimeError as error:
        raise CheckpointError(f"weights do not match the stored network: {error}") from None
    return model.to(device), data["metadata"]
