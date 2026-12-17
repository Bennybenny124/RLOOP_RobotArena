"""Teacher demonstrations: the recorded episodes replay exactly in TrainEnv (same observations,
rewards and end), the split by shares and the files, n-step transitions as the ReplayBuffer stores
them, mirror images and the margin mask of DemoBuffer."""
import numpy as np
import pytest
import rloop_native as rn

from rloop_rl import OpponentPool, RewardWeights, ScenarioSampler, TrainEnv, make_policy
from rloop_rl.demos import (TERMS, DemoBuffer, Demos, check_demos, collect_demos, load_demos, nstep_indices, pack,
                            save_demos, term_weights)
from rloop_rl.mirror import X_FIELDS, mirror_actions

MATCHUP = "scout_vs_tank"
WEIGHTS = RewardWeights(hp=0.5, terminal=1.0, wasted_shot=0.01, time=0.001, draw=0.2)
SPAWN = {"spawn": "mixed", "min_spawn_distance_cm": 100.0, "random_spawn_prob": 0.5}


def short_base(max_ticks=600):
    base = rn.ArenaConfig()
    base.max_ticks = max_ticks
    return base


@pytest.mark.parametrize("spec,stats,seed", [("teacher", {"cooldown_ms": 2100}, 11), ("guard", {}, 12),
                                             ("constant:0", {}, 13)])
def test_a_demo_episode_replays_exactly_in_train_env(spec, stats, seed):
    base = short_base()
    demos = collect_demos(MATCHUP, {"opp": spec}, {"opp": 1.0}, 1, role_stats={"opp": stats} if stats else None,
                          seed=seed, base_config=base, **SPAWN)
    assert demos.episodes == 1
    T = int(demos.ep_len[0])
    # Episode 0 of opponent 0 has the seed of episode 0 of env 0 of a TrainEnv with the same seed.
    sampler = ScenarioSampler(MATCHUP, 30.0, base_config=base, **SPAWN)
    pool = OpponentPool({"opp": make_policy(spec, 6)}, [(0, {"opp": 1.0})])
    env = TrainEnv(1, sampler, pool, WEIGHTS, repeat=6, seed=seed, opponent_stats={"opp": stats} if stats else None)
    probe, vec = env.reset()
    assert int(env.learner_side[0]) == int(demos.ep_side[0])
    rewards = demos.terms @ term_weights(WEIGHTS)
    obs_probe = np.unpackbits(demos.obs_probe, axis=1, count=2 * 25 * 25).astype(bool).reshape(-1, 2, 25, 25)
    for t in range(T):
        np.testing.assert_array_equal(probe[0], obs_probe[t])
        np.testing.assert_array_equal(vec[0], demos.obs_vec[t])
        probe, vec, reward, done, info = env.step(np.array([demos.action[t]]))
        assert reward[0] == pytest.approx(rewards[t], abs=1e-12)
        assert bool(done[0]) == (t == T - 1)
    np.testing.assert_array_equal(info["terminal_vec"][0], demos.obs_vec[T])
    record = info["episodes"][0]
    assert {"win": 1, "loss": -1, "draw": 0}[record["result"]] == int(demos.ep_result[0])
    # The HP terms sum to phi_end, whose sign is the result.
    assert demos.terms[:T, TERMS.index("hp")].sum() == pytest.approx(record["phi_end"], abs=1e-9)


def test_decisions_are_split_by_shares_reproducibly_and_survive_save_and_load(tmp_path):
    base = short_base(300)
    kwargs = dict(seed=5, base_config=base, **SPAWN)
    demos = collect_demos(MATCHUP, {"idle": "constant:0", "guard": "guard"}, {"idle": 1.0, "guard": 3.0}, 300, **kwargs)
    per = demos.meta["per_opponent"]
    assert per["idle"]["target_decisions"] == 75 and per["guard"]["target_decisions"] == 225
    longest = 300 // 6 + 1
    for name, s in per.items():
        assert s["target_decisions"] <= s["decisions"] < s["target_decisions"] + longest
        assert s["win"] + s["loss"] + s["draw"] == s["episodes"]
        assert s["decisions"] == int(demos.ep_len[demos.ep_opponent == demos.meta["opponents"].index(name)].sum())
    assert demos.decisions == int(demos.ep_len.sum()) == len(demos.terms)
    assert len(demos.obs_vec) == demos.decisions + demos.episodes
    assert set(demos.ep_side.tolist()) <= {0, 1} and len(set(demos.ep_seed.tolist())) == demos.episodes
    again = collect_demos(MATCHUP, {"idle": "constant:0", "guard": "guard"}, {"idle": 1.0, "guard": 3.0}, 300, **kwargs)
    save_demos(demos, str(tmp_path / "d"))
    loaded = load_demos(str(tmp_path / "d"))
    for other in (again, loaded):
        for key in ("obs_probe", "obs_vec", "action", "terms", "ep_len", "ep_result", "ep_seed", "ep_side"):
            np.testing.assert_array_equal(getattr(other, key), getattr(demos, key))
    assert loaded.meta == demos.meta
    check_demos(loaded, MATCHUP, 6)
    for matchup, repeat in (("tank_vs_scout", 6), (MATCHUP, 3)):
        with pytest.raises(ValueError):
            check_demos(loaded, matchup, repeat)
    with pytest.raises(ValueError):
        collect_demos(MATCHUP, {"idle": "constant:0"}, {"idle": 1.0, "other": 1.0}, 10)
    with pytest.raises(ValueError):
        collect_demos(MATCHUP, {"idle": "constant:0"}, {"idle": 0.0}, 10)


def synthetic_demos(lengths, results):
    """Episodes with vec[:, 0] = observation row and vec[x] = row + 0.5 for the x fields."""
    rows = sum(lengths) + len(lengths)
    vec = np.zeros((rows, 16), dtype=np.float32)
    vec[:, 0] = np.arange(rows)
    for x in X_FIELDS:
        vec[:, x] = np.arange(rows) + 0.5
    probe = np.zeros((rows, 2, 25, 25), dtype=bool)
    probe[np.arange(rows), 0, 0, np.arange(rows) % 25] = True
    rng = np.random.default_rng(0)
    lens = np.array(lengths, dtype=np.int64)
    return Demos(obs_probe=pack(probe), obs_vec=vec, action=rng.integers(0, 18, lens.sum()),
                 terms=rng.standard_normal((lens.sum(), len(TERMS))),
                 ep_obs_start=np.concatenate([[0], np.cumsum(lens + 1)[:-1]]).astype(np.int64),
                 ep_step_start=np.concatenate([[0], np.cumsum(lens)[:-1]]).astype(np.int64), ep_len=lens,
                 ep_opponent=np.zeros(len(lens), dtype=np.int64), ep_result=np.array(results, dtype=np.int64),
                 ep_seed=np.arange(len(lens), dtype=np.uint64), ep_side=np.zeros(len(lens), dtype=np.int64))


def test_nstep_transitions_match_the_replay_buffer():
    pytest.importorskip("torch")
    from rloop_rl.dqn import ReplayBuffer
    demos = synthetic_demos([1, 2, 3, 7], [1, -1, 0, 1])
    weights = WEIGHTS
    buffer = ReplayBuffer(100, 1, n_step=3, gamma=0.9)
    rewards = demos.terms @ term_weights(weights)
    for e in range(demos.episodes):
        o, s, T = int(demos.ep_obs_start[e]), int(demos.ep_step_start[e]), int(demos.ep_len[e])
        for t in range(T):
            buffer.add(np.zeros((1, 2, 25, 25), bool), demos.obs_vec[o + t:o + t + 1], demos.action[s + t:s + t + 1],
                       rewards[s + t:s + t + 1], np.array([t == T - 1]), np.zeros((1, 2, 25, 25), bool),
                       demos.obs_vec[o + t + 1:o + t + 2])
    stored = buffer.get(np.arange(buffer.size))
    got = DemoBuffer(demos, weights, 3, 0.9, mirror=False)
    assert got.size == buffer.size == demos.decisions
    key = lambda rows: np.argsort(rows)  # noqa: E731
    order_b, order_d = key(stored["vec"][:, 0]), key(demos.obs_vec[got.obs_index, 0])
    np.testing.assert_array_equal(stored["vec"][order_b, 0], demos.obs_vec[got.obs_index][order_d, 0])
    np.testing.assert_array_equal(stored["next_vec"][order_b, 0], demos.obs_vec[got.next_index][order_d, 0])
    np.testing.assert_allclose(stored["reward"][order_b], got.reward[order_d], rtol=1e-6)
    np.testing.assert_allclose(stored["discount"][order_b], got.discount[order_d], rtol=1e-6)
    np.testing.assert_array_equal(stored["action"][order_b], demos.action[order_d])
    ret, disc, nxt = nstep_indices(1, 3, 0.9, np.array([2.0]))
    assert ret.tolist() == [2.0] and disc.tolist() == [0.0] and nxt.tolist() == [1]


def test_demo_buffer_samples_mirror_images_and_masks_episodes_the_teacher_won():
    demos = synthetic_demos([4, 5, 6], [1, -1, 0])
    buf = DemoBuffer(demos, WEIGHTS, 3, 0.9, mirror=True)
    assert buf.size == 2 * demos.decisions
    batch = buf.sample(4000, np.random.default_rng(1))
    row = batch["vec"][:, 0].astype(np.int64)
    mirrored = batch["vec"][:, X_FIELDS[0]] < 0
    assert mirrored.any() and (~mirrored).any()
    episode = np.searchsorted(demos.ep_obs_start, row, side="right") - 1
    t = row - demos.ep_obs_start[episode]
    step = demos.ep_step_start[episode] + t
    expected = np.where(mirrored, mirror_actions(demos.action[step]), demos.action[step])
    np.testing.assert_array_equal(batch["action"], expected)
    np.testing.assert_array_equal(batch["margin_mask"], (demos.ep_result[episode] > 0).astype(np.float32))
    np.testing.assert_array_equal(batch["next_vec"][:, X_FIELDS[0]] < 0, mirrored)
    cols = np.argmax(batch["probe"][:, 0, 0, :], axis=1)
    np.testing.assert_array_equal(cols, np.where(mirrored, 24 - row % 25, row % 25))
    assert batch["probe"].shape == (4000, 2, 25, 25) and batch["reward"].dtype == np.float32
