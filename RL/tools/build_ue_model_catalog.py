"""Build the local UE catalog from released ONNX/JSON and imported assets.
Python 3.11+ stdlib only; requires actual LFS files, no engine or network.
"""
import hashlib
import json
import math
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
ROLES = {"tank": "Tank", "scout": "Scout", "ranged": "Ranged"}
ABI_OBS = {"schema_version": 1, "fingerprint": "0x99fe5f23592883b4"}
ABI_ACTION = {"schema_version": 2, "num_actions": 18}


def build(root=ROOT):
    registry = json.loads((root / "RL/models.json").read_text(encoding="utf-8"))["models"]
    models = []
    for path in sorted((root / "Models").glob("*/*.json")):
        report = json.loads(path.read_text(encoding="utf-8"))
        name = path.stem
        match = re.fullmatch(r"(tank|scout|ranged)_vs_(tank|scout|ranged)_v([1-9][0-9]*)", name)
        if not match or match[1] == match[2]:
            raise ValueError(f"Invalid model ID: {name}")
        own, opponent, version = match[1], match[2], int(match[3])
        pair = f"{own}_vs_{opponent}"
        if (path.parent.name != pair or report["model_id"] != name or report["matchup"] != pair
                or registry[name]["matchup"] != pair or registry[name]["sha256"] != report["checkpoint_sha256"]
                or report["export_schema_version"] != 1 or report["observation"] != ABI_OBS
                or report["action"] != ABI_ACTION or report["inputs"] != {"probe": [1, 2, 25, 25], "vec": [1, 16]}
                or report["outputs"] != {"q_values": [1, 18]} or report["dtype"] != "float32" or report["opset"] != 17
                or type(report["repeat"]) is not int or not 1 <= report["repeat"] <= 2147483647
                or version > 2147483647):
            raise ValueError(f"Incompatible export report: {name}")
        onnx = path.with_suffix(".onnx")
        if onnx.stat().st_size != report["onnx_bytes"] or hashlib.sha256(onnx.read_bytes()).hexdigest() != report["onnx_sha256"]:
            raise ValueError(f"ONNX hash/size mismatch (run git lfs pull): {name}")
        asset = root / "Content/AI/Models" / ROLES[own] / (name + ".uasset")
        if not asset.is_file():
            continue  # A source release need not have an imported UE asset yet.
        with asset.open("rb") as stream:
            if stream.read(8) == b"version ":
                raise ValueError(f"UAsset is an LFS pointer (run git lfs pull): {name}")
        zero = next(x for x in report["references"] if x["name"] == "zeros")
        if (len(zero["q_values"]) != 18 or not all(math.isfinite(q) for q in zero["q_values"])
                or len(zero["probe"]) != 1250 or len(zero["vec"]) != 16 or any(zero["probe"]) or any(zero["vec"])):
            raise ValueError(f"Invalid zero reference: {name}")
        entry = {key: report[key] for key in ("model_id", "matchup", "repeat", "observation", "action",
                 "inputs", "outputs", "dtype", "opset", "checkpoint_sha256", "onnx_sha256")}
        entry.update(version=version, asset_path=f"/Game/AI/Models/{ROLES[own]}/{name}.{name}",
                     zero_q_values=zero["q_values"])
        models.append(entry)
    return {"schema_version": 1, "models": sorted(models, key=lambda x: x["model_id"])}


def main():
    out = ROOT / "Content/AI/Metadata/ModelCatalog.json"
    catalog = build()
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(catalog, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(f"Catalog: {len(catalog['models'])} imported releases -> {out}")


if __name__ == "__main__":
    main()
