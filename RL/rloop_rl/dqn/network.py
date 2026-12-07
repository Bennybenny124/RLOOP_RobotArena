"""Q-network over Observation v1: a CNN on the probe grid and an MLP on the vector features."""
from dataclasses import asdict, dataclass, field
from typing import Any, Dict, Tuple

import torch
from torch import nn


@dataclass(frozen=True)
class NetworkConfig:
    """Architecture of ``QNetwork``. Stored in checkpoint metadata; loading compares it.

    Probe CNN: 3x3 convolutions (padding 1) with ``conv_channels`` / ``conv_strides``, ReLU,
    flattened into a ``probe_features`` linear layer. Vec MLP: ``vec_hidden`` layers. Head:
    concatenation -> ``head_hidden`` -> ``num_actions`` Q-values, or with ``dueling`` a value
    and an advantage stream combined as V + A - mean(A).
    """
    probe_shape: Tuple[int, int, int] = (2, 25, 25)
    vec_size: int = 16
    num_actions: int = 18
    conv_channels: Tuple[int, ...] = (32, 64, 64)
    conv_strides: Tuple[int, ...] = (1, 2, 2)
    probe_features: int = 256
    vec_hidden: Tuple[int, ...] = (128, 128)
    head_hidden: int = 256
    dueling: bool = False

    def to_dict(self) -> Dict[str, Any]:
        return {k: (list(v) if isinstance(v, tuple) else v) for k, v in asdict(self).items()}

    @classmethod
    def from_dict(cls, d: Dict[str, Any]) -> "NetworkConfig":
        known = set(cls.__dataclass_fields__)
        unknown = set(d) - known
        if unknown:
            raise ValueError(f"unknown network config fields {sorted(unknown)}")
        return cls(**{k: (tuple(v) if isinstance(v, list) else v) for k, v in d.items()})


def _conv_out(size: int, stride: int) -> int:
    return (size + 2 - 3) // stride + 1


class QNetwork(nn.Module):
    """``forward(probe, vec)``: probe bool/float [B, C, H, W], vec float [B, V] -> Q [B, A]."""

    def __init__(self, config: NetworkConfig = NetworkConfig()):
        super().__init__()
        if len(config.conv_channels) != len(config.conv_strides) or not config.conv_channels:
            raise ValueError("conv_channels and conv_strides must be non-empty and of equal length")
        self.config = config
        c, h, w = config.probe_shape
        layers = []
        for out_c, stride in zip(config.conv_channels, config.conv_strides):
            layers += [nn.Conv2d(c, out_c, 3, stride=stride, padding=1), nn.ReLU()]
            c, h, w = out_c, _conv_out(h, stride), _conv_out(w, stride)
        layers += [nn.Flatten(), nn.Linear(c * h * w, config.probe_features), nn.ReLU()]
        self.probe_net = nn.Sequential(*layers)
        layers, width = [], config.vec_size
        for hidden in config.vec_hidden:
            layers += [nn.Linear(width, hidden), nn.ReLU()]
            width = hidden
        self.vec_net = nn.Sequential(*layers)
        self.trunk = nn.Sequential(nn.Linear(config.probe_features + width, config.head_hidden), nn.ReLU())
        if config.dueling:
            self.value = nn.Linear(config.head_hidden, 1)
            self.advantage = nn.Linear(config.head_hidden, config.num_actions)
        else:
            self.q = nn.Linear(config.head_hidden, config.num_actions)

    def forward(self, probe: torch.Tensor, vec: torch.Tensor) -> torch.Tensor:
        features = torch.cat([self.probe_net(probe.float()), self.vec_net(vec.float())], dim=1)
        x = self.trunk(features)
        if self.config.dueling:
            advantage = self.advantage(x)
            return self.value(x) + advantage - advantage.mean(dim=1, keepdim=True)
        return self.q(x)
