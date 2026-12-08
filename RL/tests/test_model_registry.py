"""Model registry: name rules, registry validation, sha256-checked resolve with a fake downloader
(no network, no huggingface_hub) and the model:<name> policy spec."""
import copy
import hashlib
import json
import os

import numpy as np
import pytest

from rloop_rl import make_policy, model_registry
from rloop_rl.model_registry import (RegistryError, load_registry, model_folder, name_matchup, resolve,
                                     save_registry, validate_entry)

REVISION = "0123456789abcdef0123456789abcdef01234567"
COMMIT = "89abcdef0123456789abcdef0123456789abcdef"


def entry(name="ranged_vs_tank_v1", data=b"weights", **overrides):
    e = {"repo": "owner/agents", "revision": REVISION, "path": f"{model_folder(name)}/best.pt",
         "sha256": hashlib.sha256(data).hexdigest(), "matchup": name_matchup(name), "decisions": 5_000_000,
         "git_commit": COMMIT}
    e.update(overrides)
    return e


def write_registry(path, models, schema_version=1):
    path.write_text(json.dumps({"schema_version": schema_version, "models": models}), encoding="utf-8")
    return str(path)


def test_the_registry_in_the_repo_is_valid():
    load_registry()


@pytest.mark.parametrize("name,matchup", [("ranged_vs_tank_v1", "ranged_vs_tank"), ("tank_vs_ranged_v12", "tank_vs_ranged"),
                                          ("scout_vs_scout_v3", "scout_vs_scout")])
def test_valid_names(name, matchup):
    assert name_matchup(name) == matchup
    assert model_folder(name) == f"{matchup}/{name}"


@pytest.mark.parametrize("name", ["ranged_vs_tank", "ranged_vs_tank_v0", "ranged_vs_tank_v01", "exp_ranged_vs_tank_v1",
                                  "Ranged_vs_tank_v1", "ranged_vs_dog_v1", "ranged_vs_tank_v1.pt", "", None])
def test_invalid_names_are_rejected(name):
    with pytest.raises(RegistryError):
        name_matchup(name)


@pytest.mark.parametrize("change", [
    {"revision": "main"}, {"revision": REVISION.upper()}, {"revision": REVISION[:12]},
    {"sha256": "x" * 64}, {"sha256": "ab"},
    {"path": "ranged_vs_tank/ranged_vs_tank_v1/last.pt"}, {"path": "best.pt"},
    {"matchup": "tank_vs_ranged"},
    {"decisions": -1}, {"decisions": 1.5}, {"decisions": True},
    {"git_commit": COMMIT + "-dirty"}, {"git_commit": "unknown"},
    {"repo": "agents"}, {"repo": "owner/agents/extra"},
    {"extra": 1},
])
def test_invalid_entries_are_rejected(change):
    validate_entry("ranged_vs_tank_v1", entry())
    with pytest.raises(RegistryError):
        validate_entry("ranged_vs_tank_v1", entry(**change))


@pytest.mark.parametrize("field", ["repo", "revision", "path", "sha256", "matchup", "decisions", "git_commit"])
def test_missing_fields_are_rejected(field):
    e = entry()
    del e[field]
    with pytest.raises(RegistryError, match="missing"):
        validate_entry("ranged_vs_tank_v1", e)


def test_registry_file_validation(tmp_path):
    good = write_registry(tmp_path / "good.json", {"ranged_vs_tank_v1": entry()})
    assert load_registry(good) == {"ranged_vs_tank_v1": entry()}
    for bad in (write_registry(tmp_path / "v2.json", {}, schema_version=2),
                write_registry(tmp_path / "name.json", {"exp_run": entry()})):
        with pytest.raises(RegistryError):
            load_registry(bad)
    (tmp_path / "junk.json").write_text("{", encoding="utf-8")
    (tmp_path / "extra.json").write_text('{"schema_version": 1, "models": {}, "x": 1}', encoding="utf-8")
    for bad in ("junk.json", "extra.json", "missing.json"):
        with pytest.raises(RegistryError):
            load_registry(str(tmp_path / bad))


def test_save_registry_round_trip_sorted(tmp_path):
    path = str(tmp_path / "models.json")
    models = {"tank_vs_ranged_v1": entry("tank_vs_ranged_v1"), "ranged_vs_tank_v1": entry()}
    save_registry(models, path)
    assert load_registry(path) == models
    assert list(json.load(open(path))["models"]) == ["ranged_vs_tank_v1", "tank_vs_ranged_v1"]
    with pytest.raises(RegistryError):
        save_registry({"ranged_vs_tank_v1": entry(revision="main")}, path)
    assert load_registry(path) == models  # unchanged


class FakeHub:
    """Downloader stand-in: serves files from a dict {(repo, path, revision): bytes}."""

    def __init__(self, root, files):
        self.root, self.files, self.calls = root, files, []

    def __call__(self, repo_id, filename, revision):
        self.calls.append((repo_id, filename, revision))
        data = self.files[(repo_id, filename, revision)]  # KeyError like a missing remote file
        path = os.path.join(self.root, f"download_{len(self.calls)}.pt")
        with open(path, "wb") as f:
            f.write(data)
        return path


def test_resolve_downloads_the_pinned_revision_and_checks_sha256(tmp_path):
    e = entry(data=b"weights")
    hub = FakeHub(str(tmp_path), {("owner/agents", e["path"], REVISION): b"weights"})
    path = resolve("ranged_vs_tank_v1", {"ranged_vs_tank_v1": e}, downloader=hub)
    assert open(path, "rb").read() == b"weights"
    assert hub.calls == [("owner/agents", "ranged_vs_tank/ranged_vs_tank_v1/best.pt", REVISION)]


def test_resolve_rejects_a_sha256_mismatch_unknown_names_and_download_errors(tmp_path):
    e = entry(data=b"weights")
    hub = FakeHub(str(tmp_path), {("owner/agents", e["path"], REVISION): b"tampered"})
    with pytest.raises(RegistryError, match="sha256"):
        resolve("ranged_vs_tank_v1", {"ranged_vs_tank_v1": e}, downloader=hub)
    with pytest.raises(RegistryError, match="not in the registry"):
        resolve("tank_vs_ranged_v1", {"ranged_vs_tank_v1": e}, downloader=hub)
    with pytest.raises(RegistryError, match="cannot download"):
        resolve("ranged_vs_tank_v1", {"ranged_vs_tank_v1": entry(revision="f" * 40)}, downloader=hub)


def test_model_spec_errors_are_policy_spec_errors(tmp_path, monkeypatch):
    monkeypatch.setattr(model_registry, "DEFAULT_REGISTRY", write_registry(tmp_path / "models.json", {}))
    with pytest.raises(ValueError, match="invalid policy spec 'model:ranged_vs_tank_v9'.*not in the registry"):
        make_policy("model:ranged_vs_tank_v9")
    with pytest.raises(ValueError, match="invalid policy spec"):
        make_policy("model:")


def test_model_spec_loads_the_checked_checkpoint(tmp_path, monkeypatch):
    torch = pytest.importorskip("torch")
    from rloop_rl.dqn import NetworkConfig, QNetwork, QPolicy, build_metadata, save_checkpoint
    torch.manual_seed(0)
    net = QNetwork(NetworkConfig())
    ckpt = tmp_path / "best.pt"
    save_checkpoint(str(ckpt), net, build_metadata(NetworkConfig(), matchup="ranged_vs_tank", repeat=6,
                                                   reward_weights={"hp": 0.5}, gamma=0.99, n_step=3,
                                                   decisions=10, commit=COMMIT))
    data = ckpt.read_bytes()
    e = entry(data=data)
    hub = FakeHub(str(tmp_path), {("owner/agents", e["path"], REVISION): data})
    monkeypatch.setattr(model_registry, "DEFAULT_REGISTRY",
                        write_registry(tmp_path / "models.json", {"ranged_vs_tank_v1": e}))
    monkeypatch.setattr(model_registry, "hf_download", hub)
    policy = make_policy("model:ranged_vs_tank_v1", repeat=6)
    rng = np.random.default_rng(0)
    probe, vec = rng.random((4, 2, 25, 25)) < 0.2, rng.standard_normal((4, 16)).astype(np.float32)
    np.testing.assert_array_equal(policy.act(probe, vec), QPolicy(net).act(probe, vec))
    with pytest.raises(ValueError, match="repeat"):
        make_policy("model:ranged_vs_tank_v1", repeat=4)
    # The registry pins the bytes: a different upload under the same revision is refused.
    tampered = copy.copy(hub.files)
    tampered[("owner/agents", e["path"], REVISION)] = data + b"\0"
    hub.files = tampered
    with pytest.raises(ValueError, match="sha256"):
        make_policy("model:ranged_vs_tank_v1")
