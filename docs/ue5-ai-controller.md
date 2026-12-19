# Local AI controllers (#79) — loose ONNX files

Production inference is native ONNX Runtime 1.22.0 CPU (Win64), not UE NNE. The existing Core Controller/PolicyController, ObservationV1 and ActionV2 contracts are unchanged. A model receives the probe in channel/row/column FP32 order and the vector unchanged; first maximum Q-value selects the action. Each slot owns an independent ORT session and decision-repeat state. The native DLL and ORT Env are initialized once and intentionally remain resident until process exit (including across PIE stop/start); per-match teardown releases tensors, session, memory info and options, not the shared runtime. This avoids unloading native code while UE threads may retain ORT thread-local state. At repeat=6 the first decision is made at tick zero and held for six simulation steps; countdown and pause do not consume ticks. Restart recreates sessions for the captured concrete release IDs.

## One-time Win64 developer setup

Close Unreal Editor. From the repository root:

```powershell
git lfs pull
powershell -ExecutionPolicy Bypass -File Scripts/SetupOnnxRuntime.ps1
```

This downloads the official pinned [ONNX Runtime 1.22.0 Win64 CPU SDK](https://github.com/microsoft/onnxruntime/releases/tag/v1.22.0) from Microsoft GitHub, verifies the release digest when published, extracts headers, a distinctly named RloopOnnxRuntime.dll and license/notices into ignored ThirdParty/ONNXRuntime/1.22.0. The installer is idempotent; internet is needed only for SDK setup and Git LFS fetch. The game does not require the SDK headers, Python, UE Editor or internet. Build Development Editor Win64 with the editor closed (regenerate project files if necessary). The existing NNE diagnostic actor is historical; NNERuntimeORT is explicitly disabled. No production controller uses NNE and the old model UAssets, fixed runtime catalog and catalog generator have been removed. The #67 diagnostic actor can be consulted in PR #95; it is not an AI backend. Other platforms are not yet supported for native AI; existing non-AI paths remain.

## Match setup and Blueprint

Use native fallback or the [stepper setup WBP](playable-match-flow.md) with two optional Combo Box (String) variables Player0ComputerComboBox and Player1ComputerComboBox. No Event Graph wiring is needed. Choose PvC or CvC and two distinct roles; each computer slot offers Teacher (backward-compatible default), AI (Latest) or an exact compatible model ID. AI (Latest) chooses the highest numeric version; role changes reset the model selection for the new pair. An explicitly selected release that disappears is rejected rather than replaced. Scout has no currently published AI. Human slots use Keyboard. Reopening match setup rescans loose files. Missing or incompatible selections disable Start without a separate controller label or error panel. If a custom layout omits the computer combos, its computer slots use Teacher.

Blueprint callers can pass FArenaMatchSetup to StartConfiguredMatch with MapId (default: default, from Maps/Maps.json), Player0Computer/Player1Computer = AI and optional Player0ModelId/Player1ModelId. GetModelId(slot) exposes captured concrete identity. Debug mode accepts AI Model in Arena Map > Map Config > Player0/Player1 > Controller Type.

## Runtime paths and validation

The source of truth is the existing unmodified export JSON and ONNX pair under `FPaths::ProjectDir()/Models/<matchup>/`. The game uses no AssetRegistry, UNNEModelData, NNE fallback, generated catalog or HF/registry service. The native backend loads the pinned DLL by its absolute project-relative path and checks its version; sessions are created from the SHA-256-verified ONNX bytes. Exact tensor names, fixed FP32 shapes and zero-reference parity are checked at start. Runtime inference errors reject the tick rather than silently substituting actions. Only trusted team model files should be loaded; a matching hash does not establish authenticity. A missing or malformed metadata/file pair is not selectable.

## Quick PIE verification

1. Select CvC, Tank and Ranged, AI (Latest) for both.
2. Output Log filter LogRloopAI. Expect NativeORT 1.22.0 CPU SHA256/reference PASS, Ready: ... backend=NativeORT repeat=6 onnx=<absolute .onnx path>, and First gameplay decision: ... backend=NativeORT action=... for both after countdown.
3. To prove file-backed behavior, exit the match, temporarily move the desired ONNX file out of Models (leave its JSON) and reopen setup. Its explicit selection must be unavailable/rejected; AI (Latest) may legitimately select the next available version. Restore the file afterward. No UAsset is required. Adding a new compatible, trusted export pair then reopening setup should make that version selectable.
4. Complete a match and verify both NativeORT session resources released messages and the result menu. Restart and finish again, exit to setup, then stop/restart PIE. The process runtime initialized line should only appear on the first successful load in a fresh Editor process. Optional automation RLOOP.AI.DecisionRepeat and RLOOP.AI.LocalModels also cover repeat, released native models and repeated terminal-match session destruction/recreation. A crash at match completion was reported after the first native PIE success. After commit 65aed74 changed the runtime lifetime, the developer reported the retest succeeded; the exact original crash site was not captured.

## Recorded PIE evidence (2026-12-16 Taiwan time)

Developer-reported Windows UE5.6 build and PIE logs after b693d2b: both `tank_vs_ranged_v3` and `ranged_vs_tank_v3` loaded their actual project Models/*.onnx files with NativeORT 1.22.0 CPU SHA256/reference PASS, Ready backend=NativeORT repeat=6, then first gameplay decisions 2 and 17 respectively. Initial terminal match crashed; after 65aed74 the developer reported the retest succeeded. This demonstrates native file-backed inference and a successful retest of the reported terminal failure; no crash stack, repeated restart/stop tests, all-version native parity, full actual-observation Python parity, dual-session timing or automation results have been supplied. The #67 NNE latency numbers are not measurements of Native ORT. Do not mark these additional checks or packaging as passed. For model release management see [Models/README.md](../Models/README.md). The remaining broader runtime checks are tracked with #80, replay metadata integration with #77.

## Packaging

Build.cs stages the existing loose model pairs and the native DLL/notices as NonUFS. The standard Windows package uses `<package>/RLOOP_RobotArena/Models/<matchup>/` and `<package>/RLOOP_RobotArena/ThirdParty/ONNXRuntime/1.22.0/bin/`. Copy a new compatible pair into the former and reopen match setup without rebuilding. Native ORT PIE was verified as above. DLL staging, clean machine prerequisites and offline Development/Shipping behavior require actual packaged verification in #80; the original NNE spike does not prove native ORT compatibility. For the first internal test package use Development Win64 so logs remain available; check startup map, packaged DLL, all six ONNX/JSON pairs, result screen and a drop-in model before distributing the entire package folder (not only the EXE).

Use the [internal packaging workflow](internal-packaging.md) to build a versioned Development candidate and verify staged native ORT/model bytes before manual offline smoke tests. The script does not establish packaged runtime success by itself.

For team playtesting, root Models is the independent model source and Playtest/Play.bat mirrors it into the cached approved game at launch. Owner-approved game releases are manually promoted; model changes do not trigger packaging.
