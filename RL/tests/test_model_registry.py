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
    from rloop_rl.policy_specs import checkpoint_info
    info = checkpoint_info("model:ranged_vs_tank_v1")
    assert info["sha256"] == e["sha256"] and info["metadata"]["decisions"] == 10
    assert info["model"] == {"name": "ranged_vs_tank_v1", "repo": "owner/agents", "revision": REVISION}
    assert checkpoint_info("teacher") is None
    # The registry pins the bytes: a different upload under the same revision is refused.
    tampered = copy.copy(hub.files)
    tampered[("owner/agents", e["path"], REVISION)] = data + b"\0"
    hub.files = tampered
    with pytest.raises(ValueError, match="sha256"):
        make_policy("model:ranged_vs_tank_v1")


# --- upload tool --------------------------------------------------------------------------------

def load_upload_module():
    import importlib.util
    path = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools", "upload_model.py")
    spec = importlib.util.spec_from_file_location("upload_model", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class Ref:
    def __init__(self, name):
        self.name = name


class FakeApi:
    """HfApi stand-in that records calls; upload_folder keeps a copy of the uploaded files."""

    def __init__(self, tags=(), files=()):
        self.tags, self.remote_files, self.calls, self.uploaded = list(tags), set(files), [], {}

    def create_repo(self, repo_id, private=None, exist_ok=False):
        self.calls.append(("create_repo", repo_id, private, exist_ok))

    def list_repo_refs(self, repo_id):
        return type("Refs", (), {"tags": [Ref(t) for t in self.tags]})()

    def file_exists(self, repo_id, filename):
        return filename in self.remote_files

    def upload_folder(self, repo_id, folder_path, path_in_repo, commit_message):
        self.calls.append(("upload_folder", repo_id, path_in_repo, commit_message))
        for d, _, files in os.walk(folder_path):
            for f in files:
                full = os.path.join(d, f)
                self.uploaded[os.path.relpath(full, folder_path)] = open(full, "rb").read()
        return type("CommitInfo", (), {"oid": REVISION})()

    def create_tag(self, repo_id, tag, revision):
        self.calls.append(("create_tag", repo_id, tag, revision))


def make_run(root, name="ranged_vs_tank_v1", matchup="ranged_vs_tank", commit=COMMIT, **extra):
    torch = pytest.importorskip("torch")
    from rloop_rl.dqn import NetworkConfig, QNetwork, build_metadata, save_checkpoint
    torch.manual_seed(0)
    run = root / name
    run.mkdir()
    meta = build_metadata(NetworkConfig(), matchup=matchup, repeat=6, reward_weights={"hp": 0.5}, gamma=0.99,
                          n_step=3, decisions=4096, commit=commit, updates=12,
                          opponent_pool={"names": ["teacher"], "schedule": [[0, {"teacher": 1.0}]]}, **extra)
    save_checkpoint(str(run / "best.pt"), QNetwork(NetworkConfig()), meta)
    (run / "config.json").write_text('{"name": "%s"}' % name, encoding="utf-8")
    result = {"matches": 4, "win": 3, "loss": 1, "draw": 0, "win_rate": 0.75, "phi_end_mean": 0.25}
    (run / "metrics.jsonl").write_text(
        json.dumps({"kind": "train", "decisions": 2048}) + "\n" +
        json.dumps({"kind": "eval", "decisions": 4096, "best": True, "opponents": {"teacher": result}}) + "\n",
        encoding="utf-8")
    return run


def eval_file(root, name="heldout.json"):
    path = root / name
    summary = {"matches": 200, "win": 130, "loss": 69, "draw": 1, "win_rate": 0.65, "phi_end": {"mean": 0.06}}
    path.write_text(json.dumps({"args": {"matchup": "ranged_vs_tank", "a": "dqn:x.pt", "b": "teacher",
                                         "games": 100, "seed_offset": 1000}, "summary": summary}), encoding="utf-8")
    return str(path)


def test_upload_uploads_the_run_tags_it_and_registers_it(tmp_path, capsys):
    upload = load_upload_module()
    run = make_run(tmp_path)
    registry = write_registry(tmp_path / "models.json", {"tank_vs_ranged_v1": entry("tank_vs_ranged_v1")})
    api = FakeApi(tags=["tank_vs_ranged_v1"])
    assert upload.main(["--run", str(run), "--eval", eval_file(tmp_path), "--repo", "owner/agents",
                        "--registry", registry], api=api) == 0
    folder = "ranged_vs_tank/ranged_vs_tank_v1"
    assert api.calls == [("create_repo", "owner/agents", True, True),
                         ("upload_folder", "owner/agents", folder, "Add ranged_vs_tank_v1"),
                         ("create_tag", "owner/agents", "ranged_vs_tank_v1", REVISION)]
    assert sorted(api.uploaded) == ["README.md", "best.pt", "config.json", "eval/heldout.json", "metrics.jsonl"]
    assert api.uploaded["best.pt"] == (run / "best.pt").read_bytes()
    card = api.uploaded["README.md"].decode()
    assert "# ranged_vs_tank_v1" in card and COMMIT in card and "| teacher | 4 | 3 / 1 / 0 | 0.750 | +0.250 |" in card
    assert "seeds 1000-1099" in card and "| 200 | 130 / 69 / 1 | 0.650 | +0.060 |" in card
    assert "Mirror augmentation" not in card and "Initialized from" not in card  # not recorded in this checkpoint
    models = load_registry(registry)
    assert models["ranged_vs_tank_v1"] == {
        "repo": "owner/agents", "revision": REVISION, "path": f"{folder}/best.pt",
        "sha256": hashlib.sha256((run / "best.pt").read_bytes()).hexdigest(), "matchup": "ranged_vs_tank",
        "decisions": 4096, "git_commit": COMMIT}
    assert models["tank_vs_ranged_v1"] == entry("tank_vs_ranged_v1")  # other entries kept


def test_model_card_shows_mirror_augmentation_and_initial_weights(tmp_path):
    upload = load_upload_module()
    init = {"spec": "model:ranged_vs_tank_v1", "sha256": "e" * 64, "matchup": "ranged_vs_tank", "decisions": 5_000_000,
            "git_commit": "f" * 40, "model": {"name": "ranged_vs_tank_v1", "repo": "owner/agents", "revision": "1" * 40}}
    run = make_run(tmp_path, name="ranged_vs_tank_v2", mirror=True, init_from=init)
    api = FakeApi()
    assert upload.main(["--run", str(run), "--repo", "owner/agents",
                        "--registry", write_registry(tmp_path / "models.json", {})], api=api) == 0
    card = api.uploaded["README.md"].decode()
    assert "| Mirror augmentation | yes |" in card
    assert (f"| Initialized from | `ranged_vs_tank_v1` (5,000,000 decisions, git commit `{'f' * 40}`, "
            f"sha256 `{'e' * 64}`) |") in card


def test_dry_run_uploads_nothing(tmp_path, capsys):
    upload = load_upload_module()
    run = make_run(tmp_path)
    registry = write_registry(tmp_path / "models.json", {})
    api = FakeApi()
    assert upload.main(["--run", str(run), "--registry", registry, "--dry-run"], api=api) == 0
    assert api.calls == [] and load_registry(registry) == {}
    assert "best.pt" in capsys.readouterr().out


@pytest.mark.parametrize("case", ["bad_name", "experiment", "matchup", "dirty", "unknown_commit", "registered",
                                  "remote_tag", "remote_file", "missing_file", "bad_eval"])
def test_upload_refusals(tmp_path, capsys, case):
    upload = load_upload_module()
    name = {"bad_name": "ranged_vs_tank", "experiment": "exp_ranged_vs_tank_v1"}.get(case, "ranged_vs_tank_v1")
    run = make_run(tmp_path, name=name, matchup="tank_vs_ranged" if case == "matchup" else "ranged_vs_tank",
                   commit={"dirty": COMMIT + "-dirty", "unknown_commit": "unknown"}.get(case, COMMIT))
    models = {"ranged_vs_tank_v1": entry()} if case == "registered" else {}
    registry = write_registry(tmp_path / "models.json", models)
    api = FakeApi(tags=["ranged_vs_tank_v1"] if case == "remote_tag" else (),
                  files=["ranged_vs_tank/ranged_vs_tank_v1/best.pt"] if case == "remote_file" else ())
    if case == "missing_file":
        (run / "metrics.jsonl").unlink()
    argv = ["--run", str(run), "--registry", registry]
    if case == "bad_eval":
        (tmp_path / "bad.json").write_text("{}", encoding="utf-8")
        argv += ["--eval", str(tmp_path / "bad.json")]
    assert upload.main(argv, api=api) == 1
    assert "error:" in capsys.readouterr().err
    assert not any(call[0] in ("upload_folder", "create_tag") for call in api.calls)
    assert load_registry(registry) == models
