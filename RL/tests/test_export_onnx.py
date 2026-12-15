"""Optional export test: skipped without ONNX/PyTorch dependencies."""
import importlib.util
from pathlib import Path

import pytest

torch = pytest.importorskip("torch")
pytest.importorskip("onnx")
pytest.importorskip("onnxruntime")

spec = importlib.util.spec_from_file_location("export_onnx", Path(__file__).resolve().parents[1] / "tools" / "export_onnx.py")
exporter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(exporter)


@pytest.mark.parametrize("dueling", [False, True])
def test_export_roundtrip(tmp_path, dueling):
    torch.manual_seed(67)
    config = exporter.NetworkConfig(dueling=dueling)
    model = exporter.QNetwork(config)
    source = tmp_path / "best.pt"
    torch.save({"metadata": {"format": "rloop_dqn", "format_version": 1,
                             "observation": exporter.OBS, "action": exporter.ACTION,
                             "matchup": "tank_vs_ranged", "repeat": 6,
                             "network": config.to_dict()}, "model": model.state_dict()}, source)
    name = "tank_vs_ranged_v3"
    registry = {name: {"sha256": exporter.sha256_file(source), "matchup": "tank_vs_ranged"}}
    report = exporter.export_model(source, name, tmp_path / "out", registry)
    assert report["repeat"] == 6 and len(report["references"]) == 9
    assert report["onnx_bytes"] > 0
    assert report["checkpoint_bytes"] == source.stat().st_size
    assert (tmp_path / "out" / (name + ".onnx")).is_file()
    assert (tmp_path / "out" / (name + ".json")).is_file()
    with pytest.raises(ValueError, match="SHA-256 mismatch"):
        exporter.export_model(source, name, tmp_path / "bad", {name: {**registry[name], "sha256": "0" * 64}})


def test_export_destination(tmp_path):
    name = "tank_vs_ranged_v3"
    registry = {name: {"matchup": "tank_vs_ranged"}}
    checkpoint = tmp_path / (name + ".pt")
    assert exporter.export_destination(checkpoint, registry=registry) == (
        name, exporter.RL.parent / "Saved" / "RLOOP" / "ModelExports")
    assert exporter.export_destination(checkpoint, publish=True, registry=registry) == (
        name, exporter.RL.parent / "Models" / "tank_vs_ranged")
    assert exporter.export_destination(tmp_path / "best.pt", name, tmp_path, registry=registry) == (name, tmp_path)
    with pytest.raises(ValueError, match="Unregistered model"):
        exporter.export_destination(tmp_path / "best.pt", registry=registry)
    with pytest.raises(ValueError, match="mutually exclusive"):
        exporter.export_destination(checkpoint, output_dir=tmp_path, publish=True, registry=registry)
