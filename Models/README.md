# Deployable AI model releases

This directory is the canonical source of versioned ONNX releases for UE5. It contains published export pairs, not training checkpoints or generated UE assets. See [local inference verification](../docs/ue5-model-inference.md) and [training model registry](../RL/README.md#sharing-models).

## Layout and identity

Use lowercase names of the form `<own_role>_vs_<opponent_role>_v<N>` (positive integer N, no leading zero). For example:

```text
Saved/RLOOP/Checkpoints/tank_vs_ranged_v3.pt      # local source, ignored
Models/tank_vs_ranged/tank_vs_ranged_v3.onnx     # Git LFS
Models/tank_vs_ranged/tank_vs_ranged_v3.json     # ordinary Git
Content/AI/Models/Tank/tank_vs_ranged_v3.uasset   # imported NNE asset, Git LFS
```

The JSON is the unmodified report from `RL/tools/export_onnx.py`, including export schema version, release ID, ordered matchup, original checkpoint and ONNX SHA-256, sizes, observation fingerprint (hex string), action schema/count, repeat, input/output ABI, opset, versions and reference results. The ONNX is a single FP32 file, fixed batch one. Do not reuse an existing release ID for changed weights or artifacts. Add a new numeric version rather than replacing an approved release. Older versions remain available for explicit selection; do not delete them without team review.

The source .pt can be renamed from the training output best.pt to the release ID. Renaming does not change its hash. `RL/models.json` remains the source-checkpoint registry; this directory is its deployable ONNX counterpart. A registry entry alone does not mean a deployable model exists.

## One-time developer setup

Install Git LFS (https://git-lfs.com/), then run in the repository:

```sh
git lfs install
git lfs pull
git lfs ls-files
```

The committed root .gitattributes tracks ONNX under Models and model UAssets under Content/AI/Models with LFS. Do not manually upload weights through the GitHub web file editor; use Git with LFS installed and confirm storage/bandwidth access with the repository owner. Do not migrate existing history. Previously committed ordinary Git UAssets are grandfathered; leave their history intact. New model assets at the canonical path must use the LFS rules. Existing non-model assets are unaffected. Check attributes before adding a binary:

```sh
git check-attr filter -- Models/tank_vs_ranged/tank_vs_ranged_v3.onnx
# expected: filter: lfs
```

LFS fetches are developer-time operations, never game runtime operations.

## Publish a release (RL team)

1. Start a focused branch from current main, register the checkpoint using the existing RL release workflow and obtain its exact registered weights locally.
2. Name the local checkpoint after the release, e.g. `Saved/RLOOP/Checkpoints/tank_vs_ranged_v4.pt`.
3. Install the CPU export dependencies per [the inference guide](../docs/ue5-model-inference.md#offline-checkpoint-export-windows-powershell). Run from the repository root:

```sh
python RL/tools/export_onnx.py --checkpoint Saved/RLOOP/Checkpoints/tank_vs_ranged_v4.pt --publish
```

The CLI infers the release ID from the filename stem, verifies it and its SHA-256 against RL/models.json, and writes the ONNX + JSON into Models/tank_vs_ranged/ only after synthetic PyTorch/ORT checks pass. For a checkpoint still called best.pt, pass --model tank_vs_ranged_v4. Without --publish, output defaults to the ignored Saved/RLOOP/ModelExports directory for local experiments. --output-dir remains available instead of --publish. Do not overwrite an existing pair.

4. Review the report, record model sizes and validation results; stage the exact ONNX and JSON pair plus any new RL/models.json entry. Verify LFS tracking with git lfs status and git lfs ls-files. Do not stage PT files or temporary test assets.
5. Open a PR to main following [CONTRIBUTING](../CONTRIBUTING.md). Synthetic parity is necessary but not sufficient for production use; record actual Core-observation and UE5 parity/cook evidence separately.

## Unreal integration boundary (#79)

The game developer imports each approved ONNX into the canonical Content/AI/Models/<OwnRole>/ folder as an NNE Model Data asset with the same release ID, then registers its matching metadata and ensures the model is cooked. The JSON beside the ONNX is the source of identity and ABI information; it is not automatically available at runtime just because it is in this directory. The compact runtime catalog is `Content/AI/Metadata/ModelCatalog.json`. After importing approved assets, run `python RL/tools/build_ue_model_catalog.py` (stdlib only; actual LFS files required) and commit the catalog. The generator checks ONNX hashes and registry metadata, and includes only imported assets. The runtime checks the catalog ABI and each selected model's zero-input reference. Cook configuration includes /Game/AI/Models and stages AI/Metadata as UFS; standalone verification remains #80. A published ONNX pair without an imported, compatible, cooked model is not a selectable runtime release.

The runtime will filter by ordered roles, default to the highest numeric compatible available version and allow older versions per AI slot. Game execution must not depend on Python, Hugging Face, Git/LFS, downloads or internet access.
