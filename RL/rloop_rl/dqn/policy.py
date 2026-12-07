"""Greedy policy over a Q-network, usable wherever a Policy is (TrainEnv, run_matches)."""
import numpy as np
import torch
from torch import nn


class QPolicy:
    """``act`` returns argmax_a Q(obs, a) (ties to the lowest action) as int64 [B]."""

    def __init__(self, network: nn.Module, device="cpu"):
        self.device = torch.device(device)
        self.network = network.to(self.device)

    @torch.no_grad()
    def q_values(self, probe: np.ndarray, vec: np.ndarray) -> torch.Tensor:
        was_training = self.network.training
        self.network.eval()
        try:
            probe_t = torch.as_tensor(np.asarray(probe, dtype=bool), device=self.device)
            vec_t = torch.as_tensor(np.asarray(vec, dtype=np.float32), device=self.device)
            return self.network(probe_t, vec_t)
        finally:
            self.network.train(was_training)

    def act(self, probe: np.ndarray, vec: np.ndarray) -> np.ndarray:
        return self.q_values(probe, vec).argmax(dim=1).cpu().numpy().astype(np.int64)
