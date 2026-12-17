"""DQN learner: Double DQN and vanilla targets against hand-computed values on a toy network,
Huber loss, target synchronization schedule and the exploration helpers."""
import numpy as np
import pytest

torch = pytest.importorskip("torch")
from torch import nn  # noqa: E402

from rloop_rl.dqn import DQNLearner, LearnerConfig, QNetwork, QPolicy, epsilon_greedy, linear_epsilon  # noqa: E402


class ToyNet(nn.Module):
    """Q(probe, vec) = vec[:, :2] @ W: ignores the probe, two vec inputs, three actions."""

    def __init__(self, w):
        super().__init__()
        self.w = nn.Parameter(torch.tensor(w, dtype=torch.float32))

    def forward(self, probe, vec):
        return vec[:, :2].float() @ self.w


ONLINE_W = [[1.0, 0.0, 2.0],
            [0.0, 3.0, -1.0]]
TARGET_W = [[0.5, 4.0, 1.0],
            [2.0, 0.0, 1.0]]


def batch(next_vec, reward, discount, vec=None, action=None):
    n = len(reward)
    next_vec = np.asarray(next_vec, dtype=np.float32)
    return {
        "probe": np.zeros((n, 2, 25, 25), bool),
        "vec": np.asarray(vec if vec is not None else next_vec, dtype=np.float32),
        "action": np.asarray(action if action is not None else np.zeros(n), dtype=np.int64),
        "reward": np.asarray(reward, dtype=np.float32),
        "discount": np.asarray(discount, dtype=np.float32),
        "next_probe": np.zeros((n, 2, 25, 25), bool),
        "next_vec": next_vec,
    }


def learner(double, **kw):
    lrn = DQNLearner(ToyNet(ONLINE_W), LearnerConfig(double=double, **kw))
    lrn.target.w.data = torch.tensor(TARGET_W)
    return lrn


def test_double_and_vanilla_targets_match_hand_computation():
    b = batch(next_vec=[[1.0, 0.0], [0.0, 1.0], [1.0, 1.0]], reward=[1.0, -1.0, 0.5], discount=[0.5, 0.25, 0.0])
    t = {k: torch.as_tensor(v) for k, v in b.items()}
    # next 0 = (1, 0): online Q = [1, 0, 2] -> a* = 2; target Q = [0.5, 4, 1]
    #   double  1 + 0.5 * 1 = 1.5     vanilla 1 + 0.5 * 4 = 3
    # next 1 = (0, 1): online Q = [0, 3, -1] -> a* = 1; target Q = [2, 0, 1]
    #   double -1 + 0.25 * 0 = -1     vanilla -1 + 0.25 * 2 = -0.5
    # next 2: discount 0 (terminal) -> target = reward = 0.5 in both cases
    np.testing.assert_allclose(learner(True).targets(t).numpy(), [1.5, -1.0, 0.5])
    np.testing.assert_allclose(learner(False).targets(t).numpy(), [3.0, -0.5, 0.5])


def test_update_uses_huber_loss_on_the_chosen_action():
    lrn = learner(True, lr=1e-3, huber_delta=1.0)
    # Q(vec=(1,0), a=0) = 1 and Q(vec=(0,1), a=1) = 3; targets 1.5 and -1 (see above, discount
    # 0.5 / 0.25). Errors -0.5 and 4: Huber = (0.5 * 0.25 + (4 - 0.5)) / 2.
    b = batch(next_vec=[[1.0, 0.0], [0.0, 1.0]], reward=[1.0, -1.0], discount=[0.5, 0.25],
              vec=[[1.0, 0.0], [0.0, 1.0]], action=[0, 1])
    before = lrn.online.w.detach().clone()
    stats = lrn.update(b)
    assert stats["loss"] == pytest.approx((0.125 + 3.5) / 2)
    assert stats["q_mean"] == pytest.approx(2.0)
    assert not torch.equal(lrn.online.w, before)
    assert lrn.updates == 1


def test_margin_loss_only_on_masked_rows_and_only_with_a_weight():
    # Q(vec=(1,0)) = [1, 0, 2] and Q(vec=(0,1)) = [0, 3, -1]; margin 0.5.
    #   row 0, a_E = 0: max(1, 0.5, 2.5) - 1 = 1.5     row 1, a_E = 1: max(0.5, 3, -0.5) - 3 = 0
    #   row 2, a_E = 2 (vec (1,0)): max(1.5, 0.5, 2) - 2 = 0
    vec = [[1.0, 0.0], [0.0, 1.0], [1.0, 0.0]]
    b = batch(next_vec=vec, reward=[0.0, 0.0, 0.0], discount=[0.0, 0.0, 0.0], vec=vec, action=[0, 1, 2])
    lrn = learner(True, demo_margin=0.5, demo_margin_weight=2.0)
    with torch.no_grad():
        q_all = lrn.online(torch.zeros(3, 2, 25, 25), torch.tensor(vec))
    action = torch.tensor([0, 1, 2])
    assert float(lrn.margin_loss(q_all, action, torch.tensor([1.0, 1.0, 1.0]))) == pytest.approx(0.5)
    assert float(lrn.margin_loss(q_all, action, torch.tensor([1.0, 0.0, 0.0]))) == pytest.approx(1.5)
    assert float(lrn.margin_loss(q_all, action, torch.tensor([0.0, 1.0, 1.0]))) == 0.0
    assert float(lrn.margin_loss(q_all, action, torch.zeros(3))) == 0.0
    plain = learner(True).update(dict(b))
    assert "margin_loss" not in plain
    no_weight = learner(True, demo_margin=0.5).update(dict(b, margin_mask=np.ones(3, np.float32)))
    assert "margin_loss" not in no_weight and no_weight["loss"] == pytest.approx(plain["loss"])
    stats = lrn.update(dict(b, margin_mask=np.array([1.0, 0.0, 0.0], np.float32)))
    assert stats["margin_loss"] == pytest.approx(1.5) and stats["loss"] == pytest.approx(plain["loss"])
    # The margin term moves the weights: Q(row 0, a_E) up, Q(row 0, a=2) down.
    w = lrn.online.w.detach()
    assert w[0, 0] > ONLINE_W[0][0] and w[0, 2] < ONLINE_W[0][2]


def test_gradient_norm_is_clipped():
    lrn = learner(True, lr=1.0, grad_clip=0.1)
    lrn.optimizer = torch.optim.SGD(lrn.online.parameters(), lr=1.0)
    b = batch(next_vec=[[0.0, 1.0]], reward=[-100.0], discount=[0.0], vec=[[3.0, 4.0]], action=[0])
    before = lrn.online.w.detach().clone()
    stats = lrn.update(b)
    assert stats["grad_norm"] > 0.1
    assert float(torch.linalg.norm(lrn.online.w.detach() - before)) == pytest.approx(0.1, rel=1e-5)


def test_target_network_syncs_every_target_update_steps():
    lrn = DQNLearner(QNetwork(), LearnerConfig(target_update=3, lr=1e-3))
    rng = np.random.default_rng(0)
    b = batch(next_vec=rng.standard_normal((8, 16)), reward=rng.standard_normal(8), discount=np.full(8, 0.9),
              vec=rng.standard_normal((8, 16)), action=rng.integers(0, 18, 8))

    def same():
        return all(torch.equal(p, q) for p, q in zip(lrn.online.state_dict().values(), lrn.target.state_dict().values()))

    initial = {k: v.clone() for k, v in lrn.target.state_dict().items()}
    assert same()
    for step in range(1, 8):
        lrn.update(b)
        if step % 3 == 0:
            assert same() and lrn.target_syncs == step // 3
        else:
            assert not same()
        if step < 3:
            assert all(torch.equal(initial[k], v) for k, v in lrn.target.state_dict().items())
    assert not any(p.requires_grad for p in lrn.target.parameters())


def test_linear_epsilon():
    assert linear_epsilon(0) == 1.0
    assert linear_epsilon(500_000) == pytest.approx(0.525)
    assert linear_epsilon(1_000_000) == pytest.approx(0.05)
    assert linear_epsilon(5_000_000) == pytest.approx(0.05)
    assert linear_epsilon(10, start=0.5, end=0.1, decay=0) == 0.1


def test_epsilon_greedy():
    greedy = np.arange(1000) % 18
    np.testing.assert_array_equal(epsilon_greedy(greedy, 0.0, np.random.default_rng(1), 18), greedy)
    explored = epsilon_greedy(greedy, 1.0, np.random.default_rng(1), 18)
    assert explored.dtype == np.int64 and explored.min() >= 0 and explored.max() < 18
    assert (explored != greedy).mean() > 0.9
    # The random stream advances by the same amount whatever epsilon is.
    a, b = np.random.default_rng(2), np.random.default_rng(2)
    epsilon_greedy(greedy, 0.0, a, 18)
    epsilon_greedy(greedy, 0.7, b, 18)
    assert a.random() == b.random()


def test_q_policy_is_greedy():
    policy = QPolicy(ToyNet(ONLINE_W))
    probe = np.zeros((3, 2, 25, 25), bool)
    vec = np.zeros((3, 16), np.float32)
    vec[:, :2] = [[1, 0], [0, 1], [0, 0]]
    np.testing.assert_array_equal(policy.act(probe, vec), [2, 1, 0])  # all-zero Q: lowest action
    assert policy.act(probe, vec).dtype == np.int64


def test_move_exploration_keeps_the_greedy_attack_bit_and_the_random_stream():
    greedy = np.arange(18, dtype=np.int64).repeat(50)
    uniform = epsilon_greedy(greedy, 0.5, np.random.default_rng(3), 18)
    move = epsilon_greedy(greedy, 0.5, np.random.default_rng(3), 18, mode="move")
    explored = uniform != greedy
    np.testing.assert_array_equal(move % 2, greedy % 2)              # attack bit always the policy's
    np.testing.assert_array_equal(move // 2, uniform // 2)           # same random moves, same steps
    assert (move[explored] // 2 != greedy[explored] // 2).mean() > 0.8  # moves are explored
    every = epsilon_greedy(greedy, 1.0, np.random.default_rng(4), 18, mode="move")
    assert set(np.unique(every // 2)) == set(range(9))
    a, b = np.random.default_rng(5), np.random.default_rng(5)
    epsilon_greedy(greedy, 0.2, a, 18)
    epsilon_greedy(greedy, 0.2, b, 18, mode="move")
    assert a.random() == b.random()                                   # same amount of randomness drawn
    with pytest.raises(ValueError):
        epsilon_greedy(greedy, 0.1, np.random.default_rng(0), 18, mode="attack")
