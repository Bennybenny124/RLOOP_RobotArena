"""Replay buffer with per-env n-step returns and bit-packed probes (NumPy only)."""
from typing import Dict, Optional

import numpy as np


def pack_probes(probe: np.ndarray) -> np.ndarray:
    """bool [B, ...] -> uint8 [B, ceil(cells / 8)]."""
    probe = np.asarray(probe, dtype=bool)
    return np.packbits(probe.reshape(len(probe), -1), axis=1)


def unpack_probes(packed: np.ndarray, shape) -> np.ndarray:
    """Inverse of ``pack_probes``: uint8 [B, bytes] -> bool [B, *shape]."""
    cells = int(np.prod(shape))
    return np.unpackbits(packed, axis=1, count=cells).astype(bool).reshape((len(packed),) + tuple(shape))


class ReplayBuffer:
    """Ring buffer of n-step transitions collected from ``n_envs`` parallel envs.

    ``add`` takes one env step for every env: the observation the action was chosen from,
    the action, the reward, ``done`` and the next observation (``info["terminal_*"]`` of
    TrainEnv, i.e. the final observation for done envs). Per env it keeps the last ``n_step``
    steps; a transition is stored once n steps are pending, with

        reward   = sum_{j<n} gamma^j r_{t+j}
        discount = gamma^n            (bootstrap from next_obs = observation after step t+n-1)

    At ``done`` every pending step of that env is flushed with its truncated return and
    ``discount = 0``: any episode end, including a timeout, is terminal and never
    bootstrapped. Pending steps never cross an episode boundary, so auto-resets are safe.
    The target is ``reward + discount * max_a Q(next_obs, a)``.

    Probes are stored with ``np.packbits``; the next observation is stored separately.
    Transitions emitted by one ``add`` are written in env order (full windows first, then
    the flushes of done envs).
    """

    def __init__(self, capacity: int, n_envs: int, n_step: int = 3, gamma: float = 0.99,
                 probe_shape=(2, 25, 25), vec_size: int = 16):
        if capacity < 1 or n_envs < 1 or n_step < 1:
            raise ValueError("capacity, n_envs and n_step must be at least 1")
        if not 0.0 <= gamma <= 1.0:
            raise ValueError("gamma must be in [0, 1]")
        self.capacity, self.n_envs, self.n_step, self.gamma = int(capacity), int(n_envs), int(n_step), float(gamma)
        self.probe_shape = tuple(probe_shape)
        self.vec_size = int(vec_size)
        packed = (int(np.prod(self.probe_shape)) + 7) // 8
        self.probe = np.zeros((self.capacity, packed), dtype=np.uint8)
        self.vec = np.zeros((self.capacity, self.vec_size), dtype=np.float32)
        self.action = np.zeros(self.capacity, dtype=np.int64)
        self.reward = np.zeros(self.capacity, dtype=np.float32)
        self.discount = np.zeros(self.capacity, dtype=np.float32)
        self.next_probe = np.zeros((self.capacity, packed), dtype=np.uint8)
        self.next_vec = np.zeros((self.capacity, self.vec_size), dtype=np.float32)
        self.size = 0
        self.cursor = 0
        self.added = 0  # transitions written in total
        # Pending steps per env, oldest first.
        self._p_probe = np.zeros((self.n_envs, self.n_step, packed), dtype=np.uint8)
        self._p_vec = np.zeros((self.n_envs, self.n_step, self.vec_size), dtype=np.float32)
        self._p_action = np.zeros((self.n_envs, self.n_step), dtype=np.int64)
        self._p_reward = np.zeros((self.n_envs, self.n_step), dtype=np.float64)
        self._p_count = np.zeros(self.n_envs, dtype=np.int64)
        self._powers = self.gamma ** np.arange(self.n_step + 1, dtype=np.float64)

    @property
    def nbytes(self) -> int:
        return sum(a.nbytes for a in (self.probe, self.vec, self.action, self.reward, self.discount,
                                      self.next_probe, self.next_vec))

    def add(self, probe, vec, action, reward, done, next_probe, next_vec) -> int:
        """Adds one step of every env; returns the number of transitions written."""
        n = self.n_envs
        action = np.asarray(action, dtype=np.int64)
        reward = np.asarray(reward, dtype=np.float64)
        done = np.asarray(done, dtype=bool)
        vec, next_vec = np.asarray(vec, dtype=np.float32), np.asarray(next_vec, dtype=np.float32)
        if (action.shape != (n,) or reward.shape != (n,) or done.shape != (n,) or len(probe) != n
                or vec.shape != (n, self.vec_size) or next_vec.shape != (n, self.vec_size) or len(next_probe) != n):
            raise ValueError(f"add expects one entry per env ({n})")
        rows = np.arange(n)
        slot = self._p_count
        self._p_probe[rows, slot] = pack_probes(probe)
        self._p_vec[rows, slot] = vec
        self._p_action[rows, slot] = action
        self._p_reward[rows, slot] = reward
        self._p_count += 1
        next_packed = pack_probes(next_probe)
        written = 0

        full = np.flatnonzero((self._p_count == self.n_step) & ~done)
        if full.size:
            ret = self._p_reward[full] @ self._powers[:self.n_step]
            self._write(self._p_probe[full, 0], self._p_vec[full, 0], self._p_action[full, 0], ret,
                        np.full(full.size, self._powers[self.n_step]), next_packed[full], next_vec[full])
            written += full.size
            for arr in (self._p_probe, self._p_vec, self._p_action, self._p_reward):
                arr[full, :-1] = arr[full, 1:]
            self._p_count[full] -= 1

        for i in np.flatnonzero(done):
            k = int(self._p_count[i])
            r = self._p_reward[i, :k]
            ret = np.array([r[s:] @ self._powers[:k - s] for s in range(k)])
            self._write(self._p_probe[i, :k], self._p_vec[i, :k], self._p_action[i, :k], ret, np.zeros(k),
                        np.repeat(next_packed[i:i + 1], k, axis=0), np.repeat(next_vec[i:i + 1], k, axis=0))
            written += k
            self._p_count[i] = 0
        return written

    def _write(self, probe, vec, action, reward, discount, next_probe, next_vec) -> None:
        idx = (self.cursor + np.arange(len(action))) % self.capacity
        self.probe[idx] = probe
        self.vec[idx] = vec
        self.action[idx] = action
        self.reward[idx] = reward
        self.discount[idx] = discount
        self.next_probe[idx] = next_probe
        self.next_vec[idx] = next_vec
        self.cursor = int((self.cursor + len(action)) % self.capacity)
        self.size = min(self.capacity, self.size + len(action))
        self.added += len(action)

    def get(self, idx) -> Dict[str, np.ndarray]:
        """Stored transitions at ``idx`` with unpacked probes."""
        idx = np.asarray(idx, dtype=np.int64)
        return {
            "probe": unpack_probes(self.probe[idx], self.probe_shape),
            "vec": self.vec[idx],
            "action": self.action[idx],
            "reward": self.reward[idx],
            "discount": self.discount[idx],
            "next_probe": unpack_probes(self.next_probe[idx], self.probe_shape),
            "next_vec": self.next_vec[idx],
        }

    def sample(self, batch_size: int, rng: np.random.Generator) -> Dict[str, np.ndarray]:
        """Uniform sample with replacement from the stored transitions."""
        if self.size == 0:
            raise ValueError("the buffer is empty")
        return self.get(rng.integers(0, self.size, size=batch_size))
