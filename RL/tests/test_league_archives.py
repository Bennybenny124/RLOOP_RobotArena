"""Format checks of RL/league_archives.json, the record of leagues archived on Hugging Face."""

import json
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
ARCHIVES = ROOT / "RL" / "league_archives.json"
HEX40 = re.compile(r"^[0-9a-f]{40}$")
HEX64 = re.compile(r"^[0-9a-f]{64}$")
ARCHIVE_KEYS = {"repo", "revision", "path", "log", "matchup", "generations"}
GEN_KEYS = {"gen", "label", "role", "decisions", "init_from", "path", "sha256", "git_commit", "equivalent_commit"}


def _load():
    data = json.loads(ARCHIVES.read_text(encoding="utf-8"))
    assert set(data) == {"schema_version", "archives"}
    assert data["schema_version"] == 1
    assert data["archives"]
    return data["archives"]


def test_archive_entries_are_well_formed():
    for name, entry in _load().items():
        assert re.fullmatch(r"[a-z][a-z0-9]*", name), name
        assert set(entry) == ARCHIVE_KEYS, name
        assert HEX40.fullmatch(entry["revision"])
        assert entry["path"].startswith("leagues/") and entry["path"].endswith("/" + name)
        assert entry["log"] == entry["path"] + ".log"
        roles = entry["matchup"].split("_vs_")
        assert len(roles) == 2 and all(r in ("tank", "scout", "ranged") for r in roles)
        gens = entry["generations"]
        assert [g["gen"] for g in gens] == list(range(1, len(gens) + 1))
        for i, g in enumerate(gens):
            assert set(g) == GEN_KEYS
            assert g["role"] in roles
            if i:
                assert g["role"] != gens[i - 1]["role"], "roles alternate"
            assert g["label"] == f"{name}_g{g['gen']:02d}_{g['role']}"
            assert g["path"] == f"gen_{g['gen']:02d}_{g['role']}/best.pt"
            assert isinstance(g["decisions"], int) and g["decisions"] > 0
            assert isinstance(g["init_from"], str) and g["init_from"]
            assert HEX64.fullmatch(g["sha256"])
            assert HEX40.fullmatch(g["git_commit"]) and HEX40.fullmatch(g["equivalent_commit"])
        assert len({g["sha256"] for g in gens}) == len(gens)


def test_equivalent_commits_are_in_the_history():
    git = shutil.which("git")
    if git is None or not (ROOT / ".git").exists():
        pytest.skip("no Git checkout")
    shallow = subprocess.run([git, "rev-parse", "--is-shallow-repository"], cwd=ROOT,
                             capture_output=True, text=True).stdout.strip()
    for entry in _load().values():
        for g in entry["generations"]:
            found = subprocess.run([git, "cat-file", "-e", g["equivalent_commit"] + "^{commit}"],
                                   cwd=ROOT, capture_output=True).returncode == 0
            if not found and shallow == "true":
                pytest.skip("shallow clone")
            assert found, g["equivalent_commit"]
