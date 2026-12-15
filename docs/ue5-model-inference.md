# UE5.6 local NNE inference spike (#67)

This is a diagnostic actor, not the production AI controller. It neither starts nor advances AArena, and it does not contact a model service. Runtime selection is provisional until real-model parity and a packaged run have been measured.

## Model contract

Obtain a trusted, single-file FP32 ONNX export from the RL team, along with the release ID, original checkpoint SHA-256, ONNX SHA-256, checkpoint metadata (observation schema/fingerprint, action schema/count, matchup, repeat), original and exported file sizes, and reference inputs/Q-values. Use fixed batch size one, no external ONNX data files. The test expects exact tensor names and dimensions:

| Name | Direction | Shape | Type |
| --- | --- | --- | --- |
| probe | input | [1,2,25,25] | float32 |
| vec | input | [1,16] | float32 |
| q_values | output | [1,18] | float32 |

The probe is flattened as channel, row, column in Core ObservationV1 order, with values 0 or 1. The vector follows the exact existing observation field order. Q-values are in ActionV2 index order; first index wins an exact argmax tie. The smoke test checks tensor contracts but does not validate training metadata or model identity itself. Keep those artifacts for the later production catalog and parity report.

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

Create a temporary test map containing the actor with a saved hard reference to the local model asset, set Run On Begin Play, and include the test map in the cook. Package a Development build for the target platform, launch the test map with logging enabled and network disabled, and check the saved log for LogRloopNNE. Verify the same tensor results and reference cases. Do not commit temporary levels, trained model assets or ONNX weights to ordinary Git history. Remove the temporary map from production packaging/startup settings when finished.

## Limitations / outstanding evidence

- Actual UE5.6 compilation and execution, model file inventory, real-model export/parity, two-model timing and packaged offline compatibility must be verified on the developer's machine. This diagnostic implementation is not proof those steps pass.
- If the runtime is unavailable or rejects a model, inspect the UE5.6 NNE headers, plugin/platform support and the ONNX export/opset before changing runtime. Native ONNX Runtime is a fallback if the NNE CPU runtime is unsuitable.
- Issue #79 owns gameplay integration, per-slot model version selection, decision repeat, model metadata validation and lifetime. No Core gameplay or observation changes are needed for this smoke test.
