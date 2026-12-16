# UE5.6 local NNE inference spike (#67)

> **Historical experiment, not the production workflow.** #79 replaces the NNE UAsset path with native ONNX Runtime reading loose ONNX + JSON files. Follow [current AI controller setup](ue5-ai-controller.md) for builds, PIE and drop-in models. The NNERuntimeORT plugin is disabled and the six imported assets are removed from the active branch; PR #95 preserves the original experiment. The export commands remain applicable. The UE NNE results below do not validate the new native backend.

This is a diagnostic actor, not the production AI controller. It neither starts nor advances AArena, and it does not contact a model service. At the time of the spike, synchronous FP32 NNERuntimeORTCpu was selected based on the representative trained-model Editor tests below; that decision was superseded by the loose-file requirement in #79. Packaged compatibility is not yet demonstrated.

## Model contract

Obtain the trusted local registered best.pt checkpoint from the RL team and export it using the command below, or obtain an equivalent validated ONNX export and reference report directly. Use fixed batch size one, no external ONNX data files. The test expects exact tensor names and dimensions:

| Name | Direction | Shape | Type |
| --- | --- | --- | --- |
| probe | input | [1,2,25,25] | float32 |
| vec | input | [1,16] | float32 |
| q_values | output | [1,18] | float32 |

The probe is flattened as channel, row, column in Core ObservationV1 order, with values 0 or 1. The vector follows the exact existing observation field order. Q-values are in ActionV2 index order; first index wins an exact argmax tie. The smoke test checks tensor contracts but does not validate training metadata or model identity itself. Keep those artifacts for the later production catalog and parity report.

## Offline checkpoint export (Windows PowerShell)

Only the developer converting checkpoints needs Python. Python 3.11 or 3.12 x64 and a CPU PyTorch wheel are recommended; no native binding or CMake build is required for this fixed ObservationV1 export tool.

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install torch --index-url https://download.pytorch.org/whl/cpu
.\.venv\Scripts\python.exe -m pip install numpy onnx onnxruntime
.\.venv\Scripts\python.exe RL/tools/export_onnx.py --checkpoint "Saved/RLOOP/Checkpoints/tank_vs_ranged_v3.pt"
```

Use the actual local checkpoint path, named after the registered release (e.g. tank_vs_ranged_v3.pt). The CLI infers the ID from the stem; for an original best.pt pass --model explicitly. For a reviewed release use --publish to write the ONNX + JSON into Models/<matchup>/ under Git LFS; see [release conventions](../Models/README.md). The script checks the registry SHA-256, checkpoint metadata and network shape, reuses QNetwork, exports a fixed FP32 ONNX opset 17 file, checks the ONNX graph and compares PyTorch vs CPU ONNX Runtime for zero input and eight deterministic synthetic cases. It refuses mismatched weights or reference actions. Output is the .onnx and .json pair in Saved/RLOOP/ModelExports (ignored by Git); exact sizes and zero-input reference Q-values are printed. It refuses to overwrite an existing pair. Use PyTorch 2.6 or newer with the explicit legacy exporter and embedded weights. Package installation may require internet, but conversion and game execution do not. No Hugging Face calls are made. The fixed metadata contract must be revisited when Core schemas change; synthetic input tests do not replace actual Core-observation parity.

Optional test: install pytest and run `python -m pytest RL/tests/test_export_onnx.py` using the export environment. The ordinary Python CI without Torch/ONNX skips this test.

## Editor smoke test

1. Close Unreal Editor before rebuilding. The project enables NNERuntimeORT and links NNE. Build the RLOOP_RobotArenaEditor target (Development Editor, Win64 on Windows).
2. Open the project in UE5.6. Import one local ONNX into the Content Browser (for example /Game/AI/Models/Tank/tank_vs_ranged_v3). Save the NNE Model Data asset. If the asset exposes Target Runtimes, include NNERuntimeORTCpu.
3. Create a temporary test level (or use an unsaved copy of the arena). In Place Actors search for NNE Inference Test Actor; alternatively find the native class in C++ Classes and drag it into the level. Select the actor.
4. In Details > NNE Test, assign Model Asset. Leave Probe Input, Vector Input and Expected QValues empty for the first run. Default benchmark: 1000 runs, 10 warm-ups; set Benchmark Runs to 0 to skip timing.
5. Open Window > Output Log and filter for LogRloopNNE. Click Run Inference Test in Details. No PIE or running match is required.
6. Inspect the tensor logs, 18 Q-values, argmax (0-17), benchmark min/mean/p95/max and final PASS or error. PASS without a reference is only a smoke test, not evidence of PyTorch parity. Capture the full log, including UE/runtime/model identity and hardware separately.

## Reference comparison

For each reference case, populate Probe Input with exactly 1250 floats (0/1), Vector Input with 16 floats and Expected QValues with 18 floats in the order specified above. Empty input arrays independently mean zero-filled tensors. Compare against the same checkpoint and identical inputs. The optional reference check uses abs(actual - expected) <= AbsoluteTolerance + RelativeTolerance * abs(expected) for every Q-value, plus exact argmax agreement. Defaults are 1e-4 for both tolerances; do not loosen them without documenting the numerical evidence. Inspect near-ties separately rather than assuming a different argmax is acceptable. Run multiple actual Core observations including both role directions before concluding parity.

Benchmarking reuses one model instance and the same buffers. It measures synchronous RunSync wall time only, excluding model creation, warm-up, output validation and logging. The single-model microbenchmark does not establish two-controller game-frame performance.

## Packaged Development smoke test

Create a temporary test map containing the actor with a saved hard reference to the local model asset, set Run On Begin Play, and include the test map in the cook. Package a Development build for the target platform, launch the test map with logging enabled and network disabled, and check the saved log for LogRloopNNE. Verify the same tensor results and reference cases. Do not commit temporary levels or test assets. Approved ONNX and imported model UAssets use Git LFS at the canonical paths in [release conventions](../Models/README.md), not ordinary Git history. Remove the temporary map from production packaging/startup settings when finished.

## Recorded feasibility results (2026-12-16, Taiwan local time)

Developer-reported UE5.6 Editor logs from the Windows development machine, using the actual registered `tank_vs_ranged_v3` checkpoint exported to ONNX opset 17 and imported at the time of testing as `/Game/Models/Tank/tank_vs_ranged_v3`. The canonical location for new assets remains `/Game/AI/Models/<OwnRole>/`. The diagnostic actor compiled and ran; the runtime reported `NNERuntimeORTCpu` and accepted FP32 tensors probe [1,2,25,25], vec [1,16], q_values [1,18].

| Case | Reference parity | UE / PyTorch argmax | Max abs Q error | Min / mean / p95 / max RunSync (ms) |
| --- | --- | --- | ---: | --- |
| Zero input, initial smoke test | Not run | 7 / — | — | 0.0666 / 0.0799 / 0.0905 / 0.2381 |
| Zero input, reference | PASS | 7 / 7 | 3.91155481e-08 | 0.0672 / 0.0767 / 0.0849 / 0.2106 |
| Nonzero synthetic_0, reference | PASS | 16 / 16 | 2.38418579e-07 | 0.0707 / 0.0806 / 0.0887 / 0.2190 |

Each benchmark used 1,000 timed calls after 10 warm-ups, one model instance, and reused buffers. Reference tolerances were the actor defaults (absolute and relative 1e-4); both supplied reference comparisons passed. These inputs are synthetic, not real Core observations. Exact hardware, PyTorch/ONNX/ORT versions and artifact sizes are not in the supplied UE logs; retain the generated JSON reports for export versions, model hashes and sizes. No dual-model, full-frame or standalone measurements were performed.

**Original spike decision (superseded):** use synchronous CPU inference with NNERuntimeORTCpu and existing Core observation/action contracts. #79 now uses native ORT for loose-file loading. The measured single-model cost (~0.08 ms) justifies starting with a simple synchronous adapter, rather than GPU or asynchronous inference; this is not a guarantee of performance across all models or hardware. Native ONNX Runtime is now the sole production backend; there is no NNE fallback.

## Scope closure and remaining evidence

The representative Editor export, tensor checks, inference, numeric/action parity and timing establish feasibility. To prioritize playable AI controllers, the team defers broader production validation instead of expanding the diagnostic actor.

- #79: the production adapter uses native ORT instead of the historical NNE calls; see [AI controller setup](ue5-ai-controller.md). The six released ONNX files are each 3,927,167 bytes (23,563,002 bytes total); all reports record repeat=6 and nine synthetic reference cases, with maximum reported PyTorch/ORT absolute error 1.9073486328125e-6 across releases. LFS ONNX pointers match source-report hashes and sizes. Verify all releases in UE, actual Core-observation parity, action repeat, independent controller lifetime, two-AI timing and PvC/CvC. Native ORT v3/v3 PIE startup/reference and initial gameplay actions were subsequently confirmed by developer logs; terminal retest succeeded after the runtime-lifetime fix. See the current AI controller setup for evidence and outstanding checks. The #67 timing is historical NNE only.
- #80: verify loose ONNX/JSON, native ORT DLL and notices in a standalone Development build and final release, with networking disabled and no Python, Git/LFS or Editor dependency at runtime; record target platform, runtime dependencies, licensing, model file inventory and reproducible packaging steps. The historical NNE packaged smoke-test procedure above is superseded; follow the native ORT packaging guide. Packaged testing has not been executed.
- The Git LFS rules and publication convention are defined. Actual ONNX commits and LFS staging are developer-side tasks; the historical UAssets have been retired without history migration. See [release conventions](../Models/README.md).
- Do not infer production readiness or packaged compatibility from the Editor smoke test. No automatic batch test framework is required for #67. If later tests fail, inspect the actual engine headers, runtime, export/opset and model metadata before switching runtimes.
