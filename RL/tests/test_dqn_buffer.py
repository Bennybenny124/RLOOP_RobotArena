"""Replay buffer: packbits round trip, hand-computed n-step returns and bootstrap masks (episode
ending inside the window, timeouts, auto-reset boundaries) and ring wrap-around."""
import numpy as np
import pytest

pytest.importorskip("torch")
from rloop_rl.dqn import ReplayBuffer, pack_probes, unpack_probes  # noqa: E402

PROBE = (2, 25, 25)


def obs(n_envs, values):
    """Observations whose vec[:, 0] carries a label and whose probe is a label-derived pattern."""
    values = np.asarray(values, dtype=np.float32)
    vec = np.zeros((n_envs, 16), dtype=np.float32)
    vec[:, 0] = values
    probe = np.zeros((n_envs,) + PROBE, dtype=bool)
    for i, v in enumerate(values):
        probe[i].flat[int(v) % 1250] = True
        probe[i, 1, int(v) % 25, :] = True
    return probe, vec


def transitions(buf):
    """Stored transitions in write order as (obs label, action, reward, discount, next label)."""
    order = [(buf.cursor - buf.size + k) % buf.capacity for k in range(buf.size)]
    t = buf.get(order)
    return [(float(t["vec"][k, 0]), int(t["action"][k]), float(t["reward"][k]), float(t["discount"][k]),
             float(t["next_vec"][k, 0])) for k in range(buf.size)]


def test_packbits_round_trip_is_exact():
    rng = np.random.default_rng(0)
    probe = rng.random((7,) + PROBE) < 0.3
    packed = pack_probes(probe)
    assert packed.shape == (7, 157) and packed.dtype == np.uint8
    np.testing.assert_array_equal(unpack_probes(packed, PROBE), probe)
    # Through the buffer: observation and next observation come back bit-exact.
    buf = ReplayBuffer(16, n_envs=7, n_step=1)
    next_probe = rng.random((7,) + PROBE) < 0.5
    vec = rng.standard_normal((7, 16)).astype(np.float32)
    next_vec = rng.standard_normal((7, 16)).astype(np.float32)
    assert buf.add(probe, vec, np.arange(7), np.zeros(7), np.zeros(7, bool), next_probe, next_vec) == 7
    t = buf.get(np.arange(7))
    np.testing.assert_array_equal(t["probe"], probe)
    np.testing.assert_array_equal(t["next_probe"], next_probe)
    np.testing.assert_array_equal(t["vec"], vec)
    np.testing.assert_array_equal(t["next_vec"], next_vec)
    np.testing.assert_array_equal(t["discount"], np.float32(0.99))
    assert buf.nbytes == 16 * (2 * 157 + 2 * 64 + 8 + 4 + 4)


def run(buf, steps):
    """steps: list of (obs labels [N], actions [N], rewards [N], done [N], next labels [N])."""
    n = buf.n_envs
    for labels, actions, rewards, done, next_labels in steps:
        probe, vec = obs(n, labels)
        next_probe, next_vec = obs(n, next_labels)
        buf.add(probe, vec, np.array(actions), np.array(rewards, dtype=np.float64), np.array(done, bool),
                next_probe, next_vec)
    return transitions(buf)


def test_n_step_returns_with_a_full_window_and_a_terminal_flush():
    # gamma 0.5, n 3. Episode: obs 0..4, rewards 1..5, done after step 4 (next label 99 is terminal).
    buf = ReplayBuffer(32, n_envs=1, n_step=3, gamma=0.5)
    steps = [([t], [t + 10], [t + 1], [t == 4], [99 if t == 4 else t + 1]) for t in range(5)]
    got = run(buf, steps)
    assert got == [
        (0, 10, 1 + 0.5 * 2 + 0.25 * 3, 0.125, 3),  # bootstraps from the obs after step 2
        (1, 11, 2 + 0.5 * 3 + 0.25 * 4, 0.125, 4),
        (2, 12, 3 + 0.5 * 4 + 0.25 * 5, 0.0, 99),   # window reaches the end: no bootstrap
        (3, 13, 4 + 0.5 * 5, 0.0, 99),
        (4, 14, 5, 0.0, 99),
    ]


def test_episode_ending_inside_the_window_and_auto_reset_boundary():
    # Episode A: 2 steps (ends before the window fills). Episode B starts right after the reset.
    buf = ReplayBuffer(32, n_envs=1, n_step=3, gamma=0.5)
    got = run(buf, [
        ([0], [0], [1.0], [False], [1]),
        ([1], [1], [2.0], [True], [50]),     # A ends; the next observation is A's final one
        ([100], [2], [4.0], [False], [101]),  # B's first observation (after the auto-reset)
        ([101], [3], [8.0], [False], [102]),
        ([102], [4], [16.0], [False], [103]),
    ])
    assert got == [
        (0, 0, 1 + 0.5 * 2, 0.0, 50),
        (1, 1, 2, 0.0, 50),
        (100, 2, 4 + 0.5 * 8 + 0.25 * 16, 0.125, 103),  # no reward from episode A leaks in
    ]


def test_timeout_is_terminal_even_when_the_window_is_full():
    # A 3-step episode that ends by timeout (reward 0 on the last step) at exactly n steps.
    buf = ReplayBuffer(32, n_envs=1, n_step=3, gamma=0.5)
    got = run(buf, [([t], [t], [1.0 if t < 2 else 0.0], [t == 2], [t + 1]) for t in range(3)])
    assert got == [(0, 0, 1.5, 0.0, 3), (1, 1, 1.0, 0.0, 3), (2, 2, 0.0, 0.0, 3)]


def reference(episodes, n, gamma):
    """Plain per-episode n-step transitions: (obs, action, return, discount, next obs label)."""
    out = []
    for ep in episodes:
        T = len(ep)
        for s in range(T):
            end = min(s + n, T)
            ret = sum(gamma ** (j - s) * ep[j][2] for j in range(s, end))
            out.append((ep[s][0], ep[s][1], ret, gamma ** n if end - s == n and end < T else 0.0, ep[end - 1][4]))
    return out


def test_many_envs_match_a_per_episode_reference():
    rng = np.random.default_rng(3)
    n_envs, n, gamma, steps = 5, 3, 0.9, 60
    buf = ReplayBuffer(10_000, n_envs=n_envs, n_step=n, gamma=gamma)
    current = [[] for _ in range(n_envs)]
    episodes = []
    labels = np.arange(n_envs, dtype=np.float64)
    label = n_envs
    for _ in range(steps):
        actions = rng.integers(0, 18, n_envs)
        rewards = rng.integers(-3, 4, n_envs).astype(np.float64)
        done = rng.random(n_envs) < 0.2
        next_labels = np.arange(label, label + n_envs, dtype=np.float64)
        label += n_envs
        probe, vec = obs(n_envs, labels)
        next_probe, next_vec = obs(n_envs, next_labels)
        buf.add(probe, vec, actions, rewards, done, next_probe, next_vec)
        new_labels = next_labels.copy()
        for i in range(n_envs):
            current[i].append((labels[i], int(actions[i]), rewards[i], bool(done[i]), next_labels[i]))
            if done[i]:
                episodes.append(current[i])
                current[i] = []
                new_labels[i] = label  # first observation of the next episode
                label += 1
        labels = new_labels
    # Unfinished episodes contribute only their full windows (padding never enters them).
    expected = reference(episodes, n, gamma)
    for ep in current:
        expected += reference([ep + [(-1, 0, 0.0, False, -1)] * n], n, gamma)[:max(0, len(ep) - n + 1)]
    got = transitions(buf)
    key = lambda t: t[0]
    assert len(got) == len(expected)
    for g, e in zip(sorted(got, key=key), sorted(expected, key=key)):
        assert g[0] == e[0] and g[1] == e[1] and g[4] == e[4]
        assert g[2] == pytest.approx(e[2], rel=1e-6) and g[3] == pytest.approx(e[3], rel=1e-6)


def test_ring_buffer_overwrites_the_oldest():
    buf = ReplayBuffer(4, n_envs=1, n_step=1, gamma=0.5)
    run(buf, [([t], [t], [t], [False], [t + 1]) for t in range(6)])
    assert buf.size == 4 and buf.added == 6 and buf.cursor == 2
    assert [t[0] for t in transitions(buf)] == [2, 3, 4, 5]
    batch = buf.sample(64, np.random.default_rng(0))
    assert set(batch["vec"][:, 0].tolist()) <= {2.0, 3.0, 4.0, 5.0}
    assert batch["probe"].shape == (64,) + PROBE and batch["probe"].dtype == bool


def test_invalid_use_is_rejected():
    with pytest.raises(ValueError):
        ReplayBuffer(0, 1)
    with pytest.raises(ValueError):
        ReplayBuffer(4, 1, n_step=0)
    with pytest.raises(ValueError):
        ReplayBuffer(4, 1, gamma=1.5)
    buf = ReplayBuffer(4, n_envs=2)
    with pytest.raises(ValueError):
        buf.sample(1, np.random.default_rng(0))
    probe, vec = obs(2, [0, 1])
    with pytest.raises(ValueError):
        buf.add(probe, vec, np.zeros(3, np.int64), np.zeros(2), np.zeros(2, bool), probe, vec)
