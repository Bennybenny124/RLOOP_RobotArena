"""DQN checkpoints: save -> load gives identical Q-values; every mismatched metadata field and
inconsistent weights are rejected."""
import copy

import numpy as np
import pytest

torch = pytest.importorskip("torch")
import rloop_native as rn  # noqa: E402

from rloop_rl.dqn import (CheckpointError, NetworkConfig, QNetwork, QPolicy, build_metadata, git_commit,  # noqa: E402
                          load_checkpoint, load_policy, save_checkpoint)


def metadata(config=NetworkConfig(), **overrides):
    meta = build_metadata(config, matchup="ranged_vs_tank", repeat=6,
                          reward_weights={"hp": 0.5, "terminal": 1.0, "wasted_shot": 0.0, "time": 0.0},
                          gamma=0.99, n_step=3, decisions=1234, commit="abc")
    meta.update(overrides)
    return meta


def inputs(n=16, seed=0):
    rng = np.random.default_rng(seed)
    return rng.random((n, 2, 25, 25)) < 0.2, rng.standard_normal((n, 16)).astype(np.float32)


@pytest.mark.parametrize("dueling", [False, True])
def test_save_load_round_trip_gives_identical_q_values(tmp_path, dueling):
    torch.manual_seed(1)
    config = NetworkConfig(dueling=dueling)
    net = QNetwork(config)
    path = str(tmp_path / "model.pt")
    save_checkpoint(path, net, metadata(config))
    loaded, meta = load_checkpoint(path, repeat=6, network=config)
    probe, vec = inputs()
    np.testing.assert_array_equal(QPolicy(net).q_values(probe, vec).numpy(), QPolicy(loaded).q_values(probe, vec).numpy())
    assert meta == metadata(config)
    assert meta["observation"]["fingerprint"] == rn.observation_spec()["fingerprint"]
    assert meta["action"]["schema_version"] == rn.action_spec()["schema_version"]
    np.testing.assert_array_equal(load_policy(path, repeat=6).act(probe, vec), QPolicy(net).act(probe, vec))
    assert not (tmp_path / "model.pt.tmp").exists()


def nested(path, value):
    def apply(meta):
        meta[path[0]][path[1]] = value
    return apply


@pytest.mark.parametrize("mutate", [
    lambda m: m.update(format="other"),
    lambda m: m.update(format_version=2),
    nested(("observation", "schema_version"), 2),
    nested(("observation", "fingerprint"), 12345),
    nested(("action", "schema_version"), 1),
    nested(("action", "num_actions"), 9),
    lambda m: m.update(repeat=4),
    nested(("network", "vec_size"), 15),        # does not fit the observation schema
    nested(("network", "num_actions"), 17),     # does not fit the action schema
    nested(("network", "unknown_field"), 1),
    lambda m: m.pop("network"),
], ids=["format", "format_version", "obs_version", "obs_fingerprint", "action_version", "num_actions",
        "repeat", "net_vec_size", "net_actions", "net_unknown", "net_missing"])
def test_each_mismatched_metadata_field_is_rejected(tmp_path, mutate):
    net = QNetwork()
    meta = metadata()
    mutate(meta)
    path = str(tmp_path / "bad.pt")
    torch.save({"metadata": meta, "model": net.state_dict()}, path)
    with pytest.raises(CheckpointError):
        load_checkpoint(path, repeat=6)


def test_caller_expectations_are_checked(tmp_path):
    path = str(tmp_path / "model.pt")
    save_checkpoint(path, QNetwork(), metadata())
    load_checkpoint(path)  # no expectations: only the schemas are checked
    with pytest.raises(CheckpointError):
        load_checkpoint(path, repeat=4)
    with pytest.raises(CheckpointError):
        load_checkpoint(path, network=NetworkConfig(dueling=True))
    with pytest.raises(CheckpointError):
        load_checkpoint(path, network=NetworkConfig(head_hidden=128))


def test_weights_that_do_not_match_the_stored_architecture_are_rejected(tmp_path):
    path = str(tmp_path / "bad.pt")
    torch.save({"metadata": metadata(NetworkConfig(dueling=True)), "model": QNetwork().state_dict()}, path)
    with pytest.raises(CheckpointError):
        load_checkpoint(path)
    with pytest.raises(CheckpointError):
        save_checkpoint(path, QNetwork(), metadata(NetworkConfig(dueling=True)))


def test_unreadable_files_are_rejected(tmp_path):
    with pytest.raises(CheckpointError):
        load_checkpoint(str(tmp_path / "missing.pt"))
    junk = tmp_path / "junk.pt"
    junk.write_bytes(b"not a checkpoint")
    with pytest.raises(CheckpointError):
        load_checkpoint(str(junk))
    torch.save({"weights": 1}, str(tmp_path / "other.pt"))
    with pytest.raises(CheckpointError):
        load_checkpoint(str(tmp_path / "other.pt"))


def test_metadata_records_the_training_settings():
    meta = metadata()
    for key in ("observation", "action", "repeat", "matchup", "reward_weights", "gamma", "n_step", "network",
                "decisions", "git_commit"):
        assert key in meta
    assert meta["network"] == NetworkConfig().to_dict()
    commit = git_commit()
    assert commit == "unknown" or len(commit.split("-")[0]) == 40
    assert copy.deepcopy(meta) == meta
