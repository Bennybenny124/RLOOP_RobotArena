"""DQN learner: (Double) DQN targets on n-step transitions, Huber loss, Adam, hard target sync."""
import copy
from dataclasses import asdict, dataclass
from typing import Dict

import numpy as np
import torch
from torch import nn


@dataclass(frozen=True)
class LearnerConfig:
    gamma: float = 0.99          # also used by the replay buffer for the n-step return
    n_step: int = 3
    double: bool = True          # Double DQN target; False: vanilla max over the target network
    lr: float = 1e-4
    huber_delta: float = 1.0
    grad_clip: float = 10.0      # max global gradient norm
    target_update: int = 2000    # gradient steps between hard target syncs
    batch_size: int = 256

    def to_dict(self):
        return asdict(self)


def linear_epsilon(decisions: int, start: float = 1.0, end: float = 0.05, decay: int = 1_000_000) -> float:
    """Epsilon after ``decisions`` learner decisions: linear from start to end over ``decay``."""
    if decay <= 0:
        return end
    frac = min(1.0, max(0.0, decisions / decay))
    return start + (end - start) * frac


EXPLORE_MODES = ("uniform", "move")


def epsilon_greedy(greedy: np.ndarray, epsilon: float, rng: np.random.Generator, num_actions: int,
                   mode: str = "uniform") -> np.ndarray:
    """Replaces each greedy action by a random one with probability epsilon. ``uniform`` draws any
    action; ``move`` draws a random move but keeps the greedy attack bit (actions are
    move_id * 2 + attack), so exploration never fires a shot the policy did not choose nor holds
    back one it did. Draws a fixed amount of randomness per call (2 values per env) so streams do
    not depend on epsilon or the mode."""
    if mode not in EXPLORE_MODES:
        raise ValueError(f"unknown exploration mode {mode!r}; expected one of {EXPLORE_MODES}")
    greedy = np.asarray(greedy, dtype=np.int64)
    n = len(greedy)
    explore = rng.random(n) < epsilon
    random_actions = rng.integers(0, num_actions, size=n, dtype=np.int64)
    if mode == "move":
        random_actions = random_actions - random_actions % 2 + greedy % 2
    return np.where(explore, random_actions, greedy)


def batch_to_tensors(batch: Dict[str, np.ndarray], device) -> Dict[str, torch.Tensor]:
    return {k: torch.as_tensor(v, device=device) for k, v in batch.items()}


class DQNLearner:
    """Owns the online and target networks and the optimizer. ``update`` does one gradient step
    on a batch from ``ReplayBuffer.sample`` and syncs the target network every
    ``target_update`` steps."""

    def __init__(self, network: nn.Module, config: LearnerConfig = LearnerConfig(), device="cpu"):
        self.config = config
        self.device = torch.device(device)
        self.online = network.to(self.device)
        self.target = copy.deepcopy(self.online)
        for p in self.target.parameters():
            p.requires_grad_(False)
        self.optimizer = torch.optim.Adam(self.online.parameters(), lr=config.lr)
        self.updates = 0
        self.target_syncs = 0

    @torch.no_grad()
    def targets(self, batch: Dict[str, torch.Tensor]) -> torch.Tensor:
        """reward + discount * Q_target(next, a*), a* = argmax of the online network (Double DQN)
        or of the target network itself (vanilla). discount already holds gamma^n or 0."""
        next_q = self.target(batch["next_probe"], batch["next_vec"])
        if self.config.double:
            best = self.online(batch["next_probe"], batch["next_vec"]).argmax(dim=1, keepdim=True)
            bootstrap = next_q.gather(1, best).squeeze(1)
        else:
            bootstrap = next_q.max(dim=1).values
        return batch["reward"].float() + batch["discount"].float() * bootstrap

    def update(self, batch: Dict[str, np.ndarray]) -> Dict[str, float]:
        b = batch_to_tensors(batch, self.device)
        target = self.targets(b)
        q = self.online(b["probe"], b["vec"]).gather(1, b["action"].long().unsqueeze(1)).squeeze(1)
        loss = nn.functional.huber_loss(q, target, delta=self.config.huber_delta)
        self.optimizer.zero_grad(set_to_none=True)
        loss.backward()
        grad_norm = nn.utils.clip_grad_norm_(self.online.parameters(), self.config.grad_clip)
        self.optimizer.step()
        self.updates += 1
        if self.updates % self.config.target_update == 0:
            self.sync_target()
        return {"loss": float(loss.detach()), "q_mean": float(q.detach().mean()), "grad_norm": float(grad_norm)}

    def sync_target(self) -> None:
        self.target.load_state_dict(self.online.state_dict())
        self.target_syncs += 1
