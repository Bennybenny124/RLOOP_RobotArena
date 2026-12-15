# Deployable AI model releases

This directory is the **actual runtime model directory**. The game reads loose ONNX + export JSON pairs directly from disk using native ONNX Runtime CPU (#79). No UE import, UAsset, fixed catalog, model Cook, Python, Git LFS or network is required at game runtime.

## Layout and identity

Use lowercase `<own_role>_vs_<opponent_role>_v<N>` with a positive numeric version (no leading zero), e.g.:

```text
Saved/RLOOP/Checkpoints/tank_vs_ranged_v3.pt    # source checkpoint, ignored
Models/tank_vs_ranged/tank_vs_ranged_v3.onnx   # Git LFS; loose runtime file
Models/tank_vs_ranged/tank_vs_ranged_v3.json   # ordinary Git; loose metadata
```

The export JSON is the unmodified report from `RL/tools/export_onnx.py`, including export schema, ordered matchup, checkpoint/ONNX hashes, sizes, observation/action ABI, repeat, opset and reference results. The ONNX is one fixed batch-one FP32 file (opset 17, embedded weights). Do not overwrite an approved release ID; add a new version. Use trusted team exports only: metadata hashes detect corruption, not malicious model provenance. `RL/models.json` is the source training registry, not a required runtime registry. No catalog regeneration is needed.

## Export and publish (RL team)

Install Git LFS, run `git lfs install` and `git lfs pull` for the repository, and obtain the exact registered local checkpoint. See [export instructions](../docs/ue5-model-inference.md#offline-checkpoint-export-windows-powershell). For a release:

```sh
python RL/tools/export_onnx.py --checkpoint Saved/RLOOP/Checkpoints/tank_vs_ranged_v4.pt --publish
```

The exporter verifies the checkpoint SHA-256 and metadata, creates the ONNX and JSON pair and runs synthetic PyTorch/ORT parity. For original best.pt pass --model explicitly. The checkpoint stays ignored. Stage only the ONNX + JSON and any registry changes; check `git lfs status` and `git lfs ls-files`. New ONNX uses Git LFS. Prior UAsset history is grandfathered; do not migrate history. The original #67 imported assets are retired from the active branch, not from history.

## Drop-in game testing (no UE5 required)

Copy both files to `Models/<matchup>/` under the game project directory. In PIE this is the repository root. A normal Windows packaged build has a bootstrap EXE and a nested RLOOP_RobotArena project directory: put the pair under `<package>/RLOOP_RobotArena/Models/<matchup>/`, not beside the bootstrap EXE. The exact directory is printed in a successful native ORT load log.

Reopen Start Game / match setup to discover new versions. Each computer slot offers Teacher, AI (Latest) or a specific compatible release. AI (Latest) chooses the highest numeric compatible available version. Missing/invalid selections cannot silently fall back to Teacher or a UAsset. The source JSON's ABI and file size are checked when listing; the actual ONNX bytes are SHA-256 checked and used to create a native CPU session at match start, then tensor contract and zero-reference Q-values/action are checked. The match pins the selected release ID; use new IDs for changed weights. Existing sessions are unaffected by adding files.

Win64 builds stage the existing ONNX/JSON files as NonUFS loose files plus the pinned native ORT DLL and notices. New compatible models can be added without a new build. Packaging and offline execution remain to be tested in #80. See [AI controller](../docs/ue5-ai-controller.md) for native SDK setup and PIE.
