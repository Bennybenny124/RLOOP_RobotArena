# Internal Win64 packaging (early #80)

This is the **internal test candidate** workflow, not a public release or completion of #80. It targets the current playable Arena prototype on UE 5.6 / Win64 Development. Keep logs available; no installer, Shipping build, extra platform or public distribution is implied.

## Build owner: one-time setup

- Use Windows x64, UE 5.6 (Launcher or compatible installed engine), supported MSVC C++ toolchain and Windows SDK, Windows PowerShell 5.1+, Git + Git LFS, CMake 3.20+ (for ctest --test-dir), and Windows tar.exe. Verify the UE toolchain can build Win64 before the first candidate.
- Use a dedicated clean checkout/worktree if convenient, separate from ongoing development. Close Unreal Editor and save/commit all intended changes, including map/Blueprint changes. The script refuses a dirty checkout. Do not package uncommitted editor changes.
- Ensure adequate disk space and network for the first dependency/model fetch. Reuse the same checkout, UE Derived Data Cache and CMake cache for later versions. Do not delete caches routinely. Use a fresh checkout or clear only the relevant generated caches if diagnosing a stale build.
- Keep source history and the build output separate. All generated output lives in ignored Saved/Packages and Saved/PackagingCore.

## Build a candidate

Fetch the desired committed version and check it out in the packaging checkout. From its root:

    powershell -ExecutionPolicy Bypass -File Scripts/PackageInternal.ps1 -EngineRoot "C:\Program Files\Epic Games\UE_5.6" -Version v0.1.0-internal.1

The example version is a suggested identifier, not an approved release number. Increment the internal suffix for each new candidate; never replace a distributed ZIP. The command:

1. Verifies the clean commit and UE major/minor version, fetches Git LFS, invokes the existing pinned ONNX Runtime installer, and verifies tracked ONNX/JSON model IDs, byte lengths and SHA-256.
2. Builds and runs the enabled headless tests in Debug (assertions active). This does not enable currently disabled tests or substitute for UE tests.
3. Invokes Unreal Automation Tool BuildCookRun for Win64 Development, cooks /Game/Arena and its dependencies, stages prerequisites and archives into a new directory. Reuse of local caches is intentional; this is reproducible by inputs, not a promise of bit-identical binaries. The default startup map remains in DefaultEngine.ini.
4. Checks the bootstrap and game executables, cooked containers, prerequisite installer, and byte-identical staged native ORT DLL/notices and every tracked model/report. No model or runtime copy by hand is needed; Build.cs stages these NonUFS files.
5. Writes BUILD_INFO.json with version, full commit, engine Build.version, configuration, model inventory and hashes; creates a ZIP of the complete Windows package and a separate SHA-256 file. The manifest marks standalone smoke as pending. Headless test log stays local beside the ZIP.

Find outputs in Saved/Packages/RLOOP-<version>-Win64-Development-<commit12>/. The archive directory contains the unpacked build. The ZIP and .sha256 are the handoff candidates. A failing command or staging check aborts before successful handoff; do not distribute incomplete output. A failed run may leave local files for diagnosis. Use another internal version or move the failed directory away before retrying.

The script deliberately does not upload anything, tag releases, modify game settings or push main. This repository is public: **do not put internal binaries or private logs in GitHub Releases, public Actions artifacts, issues or Git history.** Share approved ZIP + checksum only through the team's restricted storage, with access checked. Keep the exact tested ZIP immutable; archive any evidence separately. Review all asset/runtime redistribution rights even for internal sharing; do not distribute unlicensed assets, credentials, private training checkpoints or source SDKs.

## Gate before team distribution

The build owner extracts the actual ZIP to a fresh directory, checks its checksum, and runs this checklist. Record PASS / FAIL / NOT TESTED with version, commit, Windows version, hardware, tester, and evidence. Do not mark unexecuted checks passed.

| Check | Expected result | Status |
| --- | --- | --- |
| ZIP integrity and complete directory | Checksum matches; root bootstrap EXE and nested project/Engine directories present | NOT TESTED |
| Clean Windows machine, network off after prerequisites | Install included prerequisite if needed; start without Unreal Editor, Python, Git or Git LFS | NOT TESTED |
| Startup and exit | Main menu on Arena; normal exit; no missing assets or startup errors | NOT TESTED |
| PvP | Distinct roles, keyboard inputs, countdown, full match, result, restart and exit | NOT TESTED |
| PvC and CvC Teacher | Correct roles/controllers; normal match, result and restart | NOT TESTED |
| PvC/CvC native AI | Tank/Ranged available; select Latest and an older explicit version; complete match; log NativeORT 1.22.0 CPU SHA256/reference PASS and first decision | NOT TESTED |
| Repeat sessions | Finish, restart, stop/exit repeatedly; no terminal-session crash | NOT TESTED |
| Loose model drop-in | Add trusted compatible new ID pair under RLOOP_RobotArena/Models/<matchup>; reopen setup; no rebuild; missing/corrupt selection rejected without silent fallback | NOT TESTED |
| Writable data/logs | Run from normal user-writable directory; collect logs, check relaunch persistence for features present in this build | NOT TESTED |
| Distribution review | Verify third-party asset/runtime rights, absence of unintended secrets/editor/training files and private sharing permissions | NOT TESTED |

For rapid subsequent candidates repeat the core gate; prioritize changed areas, but always exercise startup, representative full matches and native AI on the actual extracted candidate. Test all six current model releases and wider #80 flows before final acceptance. Record unimplemented or untested features explicitly. Replay/map management, production camera policy, parity/timing, Shipping and full #80 acceptance remain separate; do not imply they have passed.

## Tester: no development environment

1. Download the ZIP and checksum from the restricted team location; compare Get-FileHash -Algorithm SHA256 <zip> against the supplied checksum. Extract the entire ZIP to a new user-writable directory. Do not copy only the EXE or mix files from builds.
2. If prerequisites are missing, run Engine/Extras/Redist/en-us/UEPrereqSetup_x64.exe from the extracted directory; follow Windows prompts. Launch RLOOP_RobotArena.exe (the root bootstrap) or use the same executable with -log for troubleshooting. No network, UE, Python or LFS needed at runtime.
3. Keep the unmodified candidate and any experimental model additions separate. Use the nested project Models directory for drop-in tests; see [model release instructions](../Models/README.md). Save logs before replacing a build; check the nested project's Saved/Logs or the user's local app data RLOOP_RobotArena/Saved/Logs (actual path depends on UE runtime configuration).
4. Report a reproducible bug privately: BUILD_INFO version/commit, environment, mode, roles, controller/model IDs, steps, expected/actual behavior, frequency, and relevant log excerpt or crash report. Do not post private logs publicly; redact local paths or personal data where appropriate.

## Follow-up and handoff

The current branch is short-lived per CONTRIBUTING.md. Review and merge the packaging tooling into main after the first Win64 smoke evidence is attached; do not use a permanent release branch. Future candidates run the same command from any clean committed checkout containing the tooling. A restricted dedicated Windows runner or private artifact store may be added later, after agreeing on access, UE licensing, storage and budget. Do not attach a privileged self-hosted runner to untrusted public PR jobs. The current local script is the only packaging automation; existing GitHub headless/Python CI is unchanged.
