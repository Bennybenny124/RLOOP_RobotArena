"""Registry of released models (RL/models.json) and their download from Hugging Face.

A released model is named ``<learner>_vs_<opponent>_v<N>`` and stored in a Hugging Face model
repo under ``<matchup>/<name>/best.pt``. The registry pins the repo commit (not the tag, which can
move) and the file's sha256, which is checked after every download. No torch is needed here, and
``huggingface_hub`` is imported only when a model is actually downloaded.
"""
import hashlib
import json
import os
import re
from typing import Any, Callable, Dict, Optional

SCHEMA_VERSION = 1
DEFAULT_REPO = "ycchiu226/rloop-robotarena-agents"
DEFAULT_REGISTRY = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "models.json")
NAME_PATTERN = re.compile(r"^(tank|scout|ranged)_vs_(tank|scout|ranged)_v[1-9][0-9]*$")
FIELDS = ("repo", "revision", "path", "sha256", "matchup", "decisions", "git_commit")
_HEX40 = re.compile(r"^[0-9a-f]{40}$")
_HEX64 = re.compile(r"^[0-9a-f]{64}$")
_REPO = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*/[A-Za-z0-9][A-Za-z0-9._-]*$")

Downloader = Callable[[str, str, str], str]  # (repo_id, filename, revision) -> local path


class RegistryError(ValueError):
    """Invalid registry, unknown model, failed download or sha256 mismatch."""


def name_matchup(name: str) -> str:
    """Matchup of a release name ('ranged_vs_tank_v1' -> 'ranged_vs_tank'); raises RegistryError
    unless the name follows <learner>_vs_<opponent>_v<N>."""
    if not isinstance(name, str) or not NAME_PATTERN.match(name):
        raise RegistryError(f"invalid model name {name!r}; expected <learner>_vs_<opponent>_v<N> "
                            "with roles tank, scout or ranged and N >= 1")
    return name.rsplit("_v", 1)[0]


def model_folder(name: str) -> str:
    """Folder of a released model in the Hugging Face repo: <matchup>/<name>."""
    return f"{name_matchup(name)}/{name}"


def validate_entry(name: str, entry: Any) -> Dict[str, Any]:
    """Raises RegistryError unless ``entry`` is a complete, consistent registry entry for ``name``."""
    matchup = name_matchup(name)
    if not isinstance(entry, dict):
        raise RegistryError(f"{name}: entry must be an object")
    missing = [k for k in FIELDS if k not in entry]
    unknown = sorted(set(entry) - set(FIELDS))
    if missing or unknown:
        raise RegistryError(f"{name}: missing fields {missing}, unknown fields {unknown}")
    if not isinstance(entry["repo"], str) or not _REPO.match(entry["repo"]):
        raise RegistryError(f"{name}: repo {entry['repo']!r} is not <owner>/<name>")
    if not isinstance(entry["revision"], str) or not _HEX40.match(entry["revision"]):
        raise RegistryError(f"{name}: revision must be a 40-hex commit SHA, not {entry['revision']!r}")
    if entry["path"] != f"{model_folder(name)}/best.pt":
        raise RegistryError(f"{name}: path {entry['path']!r} != {model_folder(name)}/best.pt")
    if not isinstance(entry["sha256"], str) or not _HEX64.match(entry["sha256"]):
        raise RegistryError(f"{name}: sha256 must be 64 lowercase hex digits")
    if entry["matchup"] != matchup:
        raise RegistryError(f"{name}: matchup {entry['matchup']!r} != {matchup!r} (from the name)")
    if isinstance(entry["decisions"], bool) or not isinstance(entry["decisions"], int) or entry["decisions"] < 0:
        raise RegistryError(f"{name}: decisions must be a non-negative integer")
    if not isinstance(entry["git_commit"], str) or not _HEX40.match(entry["git_commit"]):
        raise RegistryError(f"{name}: git_commit must be a clean 40-hex commit, not {entry['git_commit']!r}")
    return entry


def load_registry(path: Optional[str] = None) -> Dict[str, Dict[str, Any]]:
    """{name: entry} from the registry file (RL/models.json by default), validated."""
    path = path or DEFAULT_REGISTRY
    try:
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
    except (OSError, ValueError) as error:
        raise RegistryError(f"cannot read model registry {path}: {error}") from None
    if not isinstance(data, dict) or data.get("schema_version") != SCHEMA_VERSION:
        raise RegistryError(f"{path}: schema_version must be {SCHEMA_VERSION}")
    if set(data) != {"schema_version", "models"} or not isinstance(data["models"], dict):
        raise RegistryError(f"{path}: expected exactly the keys schema_version and models (an object)")
    for name, entry in data["models"].items():
        validate_entry(name, entry)
    return data["models"]


def save_registry(models: Dict[str, Dict[str, Any]], path: Optional[str] = None) -> None:
    """Writes the registry (entries validated, names sorted) atomically."""
    path = path or DEFAULT_REGISTRY
    for name, entry in models.items():
        validate_entry(name, entry)
    data = {"schema_version": SCHEMA_VERSION,
            "models": {name: {k: models[name][k] for k in FIELDS} for name in sorted(models)}}
    tmp = f"{path}.tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)
        f.write("\n")
    os.replace(tmp, path)


def sha256_file(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def hf_download(repo_id: str, filename: str, revision: str) -> str:
    """Downloads one file of a model repo into the Hugging Face cache (uses the stored login)."""
    try:
        from huggingface_hub import hf_hub_download
    except ImportError:
        raise RegistryError("downloading registered models needs huggingface_hub "
                            "(pip install -r RL/requirements.txt)") from None
    return hf_hub_download(repo_id=repo_id, filename=filename, revision=revision)


def resolve(name: str, registry: Optional[Dict[str, Dict[str, Any]]] = None,
            downloader: Optional[Downloader] = None) -> str:
    """Local path of the registered model ``name``: downloaded at the pinned revision (cached by
    huggingface_hub) and checked against the registered sha256."""
    models = load_registry() if registry is None else registry
    if name not in models:
        known = ", ".join(sorted(models)) or "none"
        raise RegistryError(f"model {name!r} is not in the registry (registered: {known})")
    entry = validate_entry(name, models[name])
    download = downloader or hf_download
    try:
        path = download(entry["repo"], entry["path"], entry["revision"])
    except RegistryError:
        raise
    except Exception as error:  # network, authentication or missing file errors of the downloader
        raise RegistryError(f"cannot download {name} from {entry['repo']}@{entry['revision'][:12]}: "
                            f"{type(error).__name__}: {error}") from None
    got = sha256_file(path)
    if got != entry["sha256"]:
        raise RegistryError(f"{name}: sha256 of {path} is {got}, registry says {entry['sha256']}")
    return path
