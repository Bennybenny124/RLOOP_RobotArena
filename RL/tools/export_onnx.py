"""Offline export of a registered local RLOOP checkpoint to a UE-ready ONNX file.

No rloop_native, training environment, Hugging Face, or downloads are needed.
Run from the repository root; see docs/ue5-model-inference.md.
"""
import argparse
import json
from pathlib import Path
import sys
import tempfile

import numpy as np
import onnx
import onnxruntime as ort
import torch

# Import the existing pure-PyTorch architecture and registry helpers without
# importing rloop_rl.__init__, which requires the compiled native extension.
RL = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(RL / "rloop_rl"))
sys.path.insert(0, str(RL / "rloop_rl" / "dqn"))
from network import NetworkConfig, QNetwork
from model_registry import load_registry, sha256_file

# Fixed export ABI for this spike (docs/observation-v1.md, CoreTypes.h).
# Deliberately not an implementation of observation generation.
OBS = {"schema_version": 1, "fingerprint": 0x99FE5F23592883B4}
ACTION = {"schema_version": 2, "num_actions": 18}
INPUTS = {"probe": [1, 2, 25, 25], "vec": [1, 16]}
OUTPUT = {"q_values": [1, 18]}
OPSET = 17
ATOL = RTOL = 1e-4


def export_model(checkpoint, model_id, output_dir, registry=None):
    checkpoint = Path(checkpoint)
    output_dir = Path(output_dir)
    entries = load_registry() if registry is None else registry
    if model_id not in entries:
        raise ValueError(f"Unregistered model ID: {model_id}")
    entry = entries[model_id]
    digest = sha256_file(checkpoint)
    if digest != entry["sha256"]:
        raise ValueError(f"SHA-256 mismatch for {model_id}: got {digest}, expected {entry['sha256']}")
    data = torch.load(checkpoint, map_location="cpu", weights_only=True)
    if not isinstance(data, dict) or not isinstance(data.get("metadata"), dict) or "model" not in data:
        raise ValueError("Expected a RLOOP checkpoint containing metadata and model")
    meta = data["metadata"]
    for key, expected in (
        ("format", "rloop_dqn"), ("format_version", 1),
        ("observation", OBS), ("action", ACTION), ("matchup", entry["matchup"]),
    ):
        if meta.get(key) != expected:
            raise ValueError(f"Checkpoint {key} mismatch: {meta.get(key)!r} != {expected!r}")
    if type(meta.get("repeat")) is not int or meta["repeat"] < 1:
        raise ValueError("Invalid checkpoint repeat")
    config = NetworkConfig.from_dict(meta["network"])
    if (tuple(config.probe_shape), config.vec_size, config.num_actions) != ((2, 25, 25), 16, 18):
        raise ValueError("Network shapes do not match the fixed export ABI")
    model = QNetwork(config)
    model.load_state_dict(data["model"], strict=True)
    model.float().eval()

    rng = np.random.default_rng(67)
    cases = [("zeros", np.zeros(INPUTS["probe"], np.float32), np.zeros(INPUTS["vec"], np.float32))]
    # Synthetic tensors test layout/operations; these are not actual Core observations.
    for i in range(8):
        cases.append((f"synthetic_{i}", (rng.random(INPUTS["probe"]) < .2).astype(np.float32),
                      rng.uniform(-1, 1, INPUTS["vec"]).astype(np.float32)))

    output_dir.mkdir(parents=True, exist_ok=True)
    destination = output_dir / f"{model_id}.onnx"
    report_path = output_dir / f"{model_id}.json"
    if destination.exists() or report_path.exists():
        raise FileExistsError(f"Output already exists; use another output directory or remove the old pair: {destination}")

    with tempfile.TemporaryDirectory(dir=output_dir) as tmp:
        path = Path(tmp) / destination.name
        with torch.inference_mode():
            torch.onnx.export(model, (torch.from_numpy(cases[0][1]), torch.from_numpy(cases[0][2])),
                              str(path), input_names=list(INPUTS), output_names=list(OUTPUT),
                              opset_version=OPSET, dynamo=False, external_data=False)
        onnx.checker.check_model(str(path))
        session = ort.InferenceSession(str(path), providers=["CPUExecutionProvider"])
        for actual, expected in ((session.get_inputs(), INPUTS), (session.get_outputs(), OUTPUT)):
            if {x.name: x.shape for x in actual} != expected or any(x.type != "tensor(float)" for x in actual):
                raise ValueError("Exported tensor names, shapes or dtypes do not match the ABI")

        references = []
        max_error = 0.0
        for name, probe, vec in cases:
            with torch.inference_mode():
                expected = model(torch.from_numpy(probe), torch.from_numpy(vec)).numpy()
            actual = session.run(["q_values"], {"probe": probe, "vec": vec})[0]
            if not np.isfinite(expected).all() or not np.isfinite(actual).all():
                raise ValueError(f"Non-finite output in {name}")
            np.testing.assert_allclose(actual, expected, rtol=RTOL, atol=ATOL)
            if int(actual.argmax()) != int(expected.argmax()):
                raise ValueError(f"Argmax differs in {name}; inspect near-ties before accepting export")
            error = float(np.max(np.abs(actual - expected)))
            max_error = max(max_error, error)
            references.append({"name": name, "probe": probe.ravel().tolist(), "vec": vec.ravel().tolist(),
                               "q_values": expected.ravel().tolist(), "action": int(expected.argmax()),
                               "max_abs_error": error})

        report = {
            "export_schema_version": 1, "model_id": model_id, "matchup": meta["matchup"],
            "repeat": meta["repeat"], "network": config.to_dict(),
            "observation": {"schema_version": OBS["schema_version"], "fingerprint": f"0x{OBS['fingerprint']:016x}"},
            "action": ACTION, "checkpoint_sha256": digest, "onnx_sha256": sha256_file(path),
            "checkpoint_bytes": checkpoint.stat().st_size, "onnx_bytes": path.stat().st_size,
            "parameter_count": sum(p.numel() for p in model.parameters()),
            "inputs": INPUTS, "outputs": OUTPUT, "dtype": "float32", "opset": OPSET,
            "torch_version": str(torch.__version__), "onnx_version": onnx.__version__,
            "onnxruntime_version": ort.__version__, "rtol": RTOL, "atol": ATOL,
            "max_abs_error": max_error, "reference_kind": "synthetic", "references": references,
        }
        tmp_report = Path(tmp) / report_path.name
        tmp_report.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
        del session  # release any file handles before moving on Windows
        path.replace(destination)
        tmp_report.replace(report_path)

    print(f"PASS: {model_id}; {len(references)} PyTorch/ORT reference cases; max abs error={max_error:.8g}")
    print(f"Checkpoint: {report['checkpoint_bytes']:,} bytes ({report['checkpoint_bytes'] / 2**20:.2f} MiB)")
    print(f"ONNX:       {report['onnx_bytes']:,} bytes ({report['onnx_bytes'] / 2**20:.2f} MiB)")
    print(f"Parameters: {report['parameter_count']:,}; repeat={report['repeat']}")
    print(f"Model: {destination}\nReport: {report_path}")
    print("Zero-input reference Q-values:", references[0]["q_values"])
    return report


def export_destination(checkpoint, model_id=None, output_dir=None, publish=False, registry=None):
    """Resolve a registered release and its destination without downloads."""
    checkpoint = Path(checkpoint)
    entries = load_registry() if registry is None else registry
    name = model_id if model_id is not None else checkpoint.stem
    if name not in entries:
        raise ValueError(f"Unregistered model ID: {name}; name the file after its release or use --model")
    if publish and output_dir is not None:
        raise ValueError("--publish and --output-dir are mutually exclusive")
    if publish:
        output_dir = RL.parent / "Models" / entries[name]["matchup"]
    elif output_dir is None:
        output_dir = RL.parent / "Saved" / "RLOOP" / "ModelExports"
    return name, Path(output_dir)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checkpoint", required=True, type=Path, help="Local .pt file, preferably named after its release")
    parser.add_argument("--model", help="Exact release ID from RL/models.json (defaults to checkpoint filename stem)")
    destination = parser.add_mutually_exclusive_group()
    destination.add_argument("--output-dir", type=Path, help="Custom destination; default is Saved/RLOOP/ModelExports")
    destination.add_argument("--publish", action="store_true", help="Export to Models/<matchup>/ for a reviewed release PR")
    args = parser.parse_args()
    try:
        name, output_dir = export_destination(args.checkpoint, args.model, args.output_dir, args.publish)
        export_model(args.checkpoint, name, output_dir)
    except Exception as error:
        parser.exit(1, f"FAIL: {type(error).__name__}: {error}\n")


if __name__ == "__main__":
    main()
