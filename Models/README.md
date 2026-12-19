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

Only the person exporting needs Python; only the person building the game needs UE5 and the native SDK. Players need neither.

### 1. Choose a release ID and register the checkpoint

A release ID is `<own_role>_vs_<opponent_role>_v<N>`. The role order matters, and versions are integers, not strings (v10 > v9). Current releases are tank_vs_ranged_v1–v3 and v11–v14, and ranged_vs_tank_v1–v3 and v11–v14 (v11–v14 are the generations of the league `league5`, see [RL sharing models](../RL/README.md#names-and-layout); v4–v10 are unused). There are no Scout releases yet. For new weights use a new unused ID; v4 below is an example, not an existing release.

The existing exporter **requires a registered checkpoint** in `RL/models.json`, with matching SHA-256 and matchup. For a new official release, follow [RL sharing models](../RL/README.md#sharing-models): use the release name for the run directory, evaluate it, then use `RL/tools/upload_model.py --run runs/tank_vs_ranged_v4 --eval <heldout-report.json> --dry-run` to check the upload. Remove --dry-run to publish to the private Hugging Face repo and write the registry entry. That workflow needs the training environment and authorized HF access; the export itself does not. Do not commit HF credentials. The existing exporter does not support unregistered experimental PT files directly; do not bypass its hash/metadata checks.

### 2. Prepare the export environment (Windows PowerShell)

From the repository root, using an existing Python 3.11/3.12 environment or creating one if needed:

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install torch --index-url https://download.pytorch.org/whl/cpu
.\.venv\Scripts\python.exe -m pip install numpy onnx onnxruntime
New-Item -ItemType Directory -Force Saved/RLOOP/Checkpoints
```

Use PyTorch >= 2.6. A compatible existing environment is fine; no need to recreate it. The conversion needs no CUDA, native rloop binding, Unreal Engine or HF connection. Package installation needs network access if packages are not cached. Copy the exact registered best.pt into Saved/RLOOP/Checkpoints, preferably named after the release.

### 3. Convert PT to ONNX + JSON

Example: reproduce a registered v3 pair into the ignored default output directory (does not overwrite the published pair):

```powershell
.\.venv\Scripts\python.exe RL/tools/export_onnx.py --checkpoint "Saved/RLOOP/Checkpoints/tank_vs_ranged_v3.pt"
```

For a new registered release, either publish to the repository's runtime directory, or export directly to a separate test folder:

```powershell
.\.venv\Scripts\python.exe RL/tools/export_onnx.py --checkpoint "Saved/RLOOP/Checkpoints/tank_vs_ranged_v4.pt" --publish
.\.venv\Scripts\python.exe RL/tools/export_onnx.py --checkpoint "runs/tank_vs_ranged_v4/best.pt" --model tank_vs_ranged_v4 --output-dir "Saved/RLOOP/ModelExports/tank_vs_ranged"
```

Choose one command per destination. Both commands require v4 to have been registered first. On Linux/macOS use the corresponding Python executable (e.g. .venv/bin/python).

| CLI parameter | Meaning |
| --- | --- |
| --checkpoint PATH | Required local PT checkpoint path. |
| --model ID | Optional exact registered release ID; default is checkpoint filename stem. Required for a generic filename such as best.pt. |
| --output-dir DIR | Optional exact output directory; default Saved/RLOOP/ModelExports. No automatic matchup subfolder when explicitly supplied. |
| --publish | Write to Models/<matchup>/ for a release PR. Mutually exclusive with --output-dir. |
| --help | Show CLI usage. |

Export settings are intentionally fixed, not CLI overrides: ONNX opset 17, FP32, batch size 1, embedded weights (external_data=False), legacy torch exporter (dynamo=False), eval mode, CPU. Input probe [1,2,25,25] (0/1 FP32, Core channel/row/column order); vec [1,16] FP32; output q_values [1,18] FP32 in ActionV2 order. Observation schema=1, fingerprint=0x99fe5f23592883b4; action schema=2, 18 actions. Network architecture and repeat come from checkpoint metadata (all six current releases use repeat=6, 10 decisions/s at 60 Hz); never edit repeat in JSON to tune gameplay. First maximum Q-value selects the action. Exporter compares PyTorch and CPU ORT on zero and eight deterministic synthetic inputs with atol=rtol=1e-4 and exact argmax; checks finite outputs and ONNX tensor contract. Keep the generated JSON unchanged. The runtime additionally checks the actual file SHA-256, tensor ABI and zero reference. A PASS on export is not proof of trained-model quality or packaged runtime compatibility.

### 4. Publish or distribute

For team testing, send the ONNX and matching JSON together (not PT, not UAsset); see the packaged folder below. For an official release PR, install Git LFS and commit the registry update, ONNX and JSON:

```powershell
git lfs install
git lfs pull
git add RL/models.json Models/tank_vs_ranged/tank_vs_ranged_v4.onnx Models/tank_vs_ranged/tank_vs_ranged_v4.json
git lfs status
git lfs ls-files
git commit -m "feat(rl): publish tank_vs_ranged_v4 ONNX release"
```

Review before pushing; never overwrite an existing ID or commit PT, .venv, Saved or SDK binaries. If export refuses existing output, choose another output directory rather than replacing approved files. Git LFS stores ONNX; ordinary Git stores JSON. Prior imported UAsset history is grandfathered; do not migrate history. No new model import or catalog regeneration is needed.

## Drop-in game testing (no UE5 required)

Copy both files to `Models/<matchup>/` under the game project directory. In PIE this is the repository root. A normal Windows packaged build has a bootstrap EXE and a nested RLOOP_RobotArena project directory: put the pair under `<package>/RLOOP_RobotArena/Models/<matchup>/`, not beside the bootstrap EXE. The exact directory is printed in a successful native ORT load log.

Reopen Start Game / match setup to discover new versions. Each computer slot offers Teacher, AI (Latest) or a specific compatible release. AI (Latest) chooses the highest numeric compatible available version. Missing/invalid selections cannot silently fall back to Teacher or a UAsset. The source JSON's ABI and file size are checked when listing; the actual ONNX bytes are SHA-256 checked and used to create a native CPU session at match start, then tensor contract and zero-reference Q-values/action are checked. The match pins the selected release ID; use new IDs for changed weights. Existing sessions are unaffected by adding files.

Win64 builds stage the existing ONNX/JSON files as NonUFS loose files plus the pinned native ORT DLL and notices. New compatible models can be added without a new build. The [internal packaging workflow](../docs/internal-packaging.md) checks tracked source and staged model bytes; offline runtime verification remains to be tested in #80. See [AI controller](../docs/ue5-ai-controller.md) for native SDK setup and PIE.

## Model management and troubleshooting

- **Add:** copy the same-basename .onnx and .json into the correct ordered-pair subfolder. Return to the main menu and reopen Start Game to refresh; a running match retains its already-loaded model. Choose the explicit version to compare releases. AI (Latest) chooses the highest available numeric version, not the highest win rate.
- **Remove/disable:** close the match and move both files outside Models; reopen setup. Keep a backup outside that directory. Do not rename a release to a different version or change its metadata. Restart uses its previously captured ID; if removed, restart fails rather than silently changing opponent.
- **Missing version:** check both files exist, the folder and basename match metadata, and ONNX file size matches the report (a tiny Git LFS pointer is not a model). Git users run git lfs pull; players request the actual pair. Same-role matches are not supported by formal setup. Unsupported Scout pair needs a new trained compatible release or explicit Teacher.
- **Load failure:** preserve the JSON from export, verify its onnx_sha256 against the file (PowerShell Get-FileHash -Algorithm SHA256), and check the error / LogRloopAI. Use trusted team files. A corrupt pair or incompatible model must not fall back to UAsset/Teacher.
- **Share a bug report:** include release ID, matchup, mode, build version, reproduction steps and log lines with backend=NativeORT and model path. No need to share the source PT or tokens.

For repository playtesting, maintain only the root Models directory and launch [Playtest/Play.bat](../Playtest/README.md). The launcher validates and mirrors the current pairs into the extracted game on each launch; close and relaunch after model changes. Do not commit the extracted cache or modify the owner-managed Latest package.
