# Internal Win64 packaging (early #80)

This is the **internal test candidate** workflow, not a production release or completion of #80. It targets the current playable Arena prototype on UE 5.6 / Win64 Development. Keep logs available; no standalone installer, Shipping build or extra platform is implied.

## Build owner: one-time setup

- Use Windows x64, UE 5.6 (Launcher or compatible installed engine), supported MSVC C++ toolchain and Windows SDK, Windows PowerShell 5.1+, Git + Git LFS, CMake 3.20+ (for ctest --test-dir), and Windows tar.exe. Verify the UE toolchain can build Win64 before the first candidate.
- Use a dedicated clean checkout/worktree if convenient, separate from ongoing development. Close Unreal Editor and save/commit all intended changes, including map/Blueprint changes. By default the script refuses a dirty checkout. Commit intended project changes; only explicitly allowed local third-party Content assets may remain uncommitted (see below).
- Ensure adequate disk space and network for the first dependency/model fetch. Reuse the same checkout, UE Derived Data Cache and CMake cache for later versions. Do not delete caches routinely. Use a fresh checkout or clear only the relevant generated caches if diagnosing a stale build.
- Keep source history and the build output separate. All generated output lives in ignored Saved/Packages and Saved/PackagingCore.

## Build a candidate

For the first candidate, from the existing repository root with Unreal Editor closed, fetch and check out the packaging bootstrap branch while it is under review:

    git status --short
    git fetch origin
    git switch chore/80-internal-packaging
    git pull --ff-only origin chore/80-internal-packaging
    git lfs install
    git lfs pull

If the branch does not exist locally, use git switch --track origin/chore/80-internal-packaging instead. Preserve any uncommitted work before switching; do not reset or discard it. After the bootstrap PR merges, start subsequent releases on a short-lived branch from current main instead. Check the actual UE installation path, cmake --version, and git status --short (must be empty unless using the explicit local-content exception). From the repository root:

    powershell -ExecutionPolicy Bypass -File Scripts/PackageInternal.ps1 -EngineRoot "C:\Program Files\Epic Games\UE_5.6" -Version v0.1.0-internal.1

The example version is a suggested identifier, not an approved release number. Increment the internal suffix for each new candidate; never replace a distributed ZIP. The command:

1. Verifies the clean commit and UE major/minor version, fetches Git LFS, invokes the existing pinned ONNX Runtime installer, and verifies tracked ONNX/JSON model IDs, byte lengths and SHA-256.
2. Builds and runs the enabled headless tests in Debug (assertions active). This does not enable currently disabled tests or substitute for UE tests.
3. Invokes Unreal Automation Tool BuildCookRun for Win64 Development, cooks /Game/Arena and its dependencies, stages prerequisites and archives into a new directory. Reuse of local caches is intentional; this is reproducible by inputs, not a promise of bit-identical binaries. The default startup map remains in DefaultEngine.ini.
4. Checks the bootstrap and game executables, cooked containers, prerequisite installer, and byte-identical staged native ORT DLL/notices and every tracked model/report. No model or runtime copy by hand is needed; Build.cs stages these NonUFS files.
5. Writes BUILD_INFO.json with version, full commit, engine Build.version, configuration, model inventory and hashes; creates a ZIP of the complete Windows package and a separate SHA-256 file. The manifest marks standalone smoke as pending. Headless test log stays local beside the ZIP.

Find outputs in Saved/Packages/RLOOP-<version>-Win64-Development-<commit12>/. The archive directory contains the unpacked build. The ZIP and .sha256 are the handoff candidates. A failing command or staging check aborts before successful handoff; do not distribute incomplete output. A failed run may leave local files for diagnosis. Use another internal version or move the failed directory away before retrying.

The build script does not upload anything, tag releases, modify game settings or push main. Only the game owner decides when to promote a candidate. The repository is currently public: approved playtest packages will be downloadable by anyone. Review course policy, UE and third-party asset/runtime redistribution rights before public publication; do not distribute unlicensed assets, private logs, credentials, private training checkpoints or source SDKs. Keep the exact tested ZIP immutable.

## Local third-party / Fab content exception

Do not commit raw third-party assets merely to make Git clean. If the game references locally installed assets, keep them in their original Content subdirectories and explicitly allow those paths for the build. Example only; substitute the actual directories shown by git status --short:

    powershell -ExecutionPolicy Bypass -File Scripts/PackageInternal.ps1 -EngineRoot "C:\Program Files\Epic Games\UE_5.6" -Version v0.1.0-internal.1 -LocalAssetPaths "Content/FabPackA;Content/FabPackB"

A single directory or exact file works too. Separate multiple paths with semicolons inside quotes. The Content root itself, staged changes, deletions, conflicts and unrelated dirty files are rejected. The script checks the allowlisted files (including ignored files inside those paths), records repository-relative paths and SHA-256 in BUILD_INFO.json, and compares inputs before/after dependency setup and build. Such a candidate is a commit plus local content, not reproducible from Git alone. Preserve the licensed source assets separately in authorized storage. Do not use this exception for ordinary uncommitted gameplay Blueprints/code. Avoid stash/clean/reset of required assets; if a Fab pack is not needed, a separate clean checkout is another option.

When promoting from the same checkout, pass the same -LocalAssetPaths value to PublishPlaytest.ps1 and stage only the two Latest files. Never use git add . for this publication. Confirm the license for every included asset permits distribution in cooked games; do not publish standalone/raw assets or packs with incompatible rights. Verify the actual cooked package before uploading.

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
| Distribution review | Verify third-party asset/runtime rights, absence of unintended secrets/editor/training files and public redistribution rights | NOT TESTED |

For rapid subsequent candidates repeat the core gate; prioritize changed areas, but always exercise startup, representative full matches and native AI on the actual extracted candidate. Test all six current model releases and wider #80 flows before final acceptance. Record unimplemented or untested features explicitly. Replay/map management, production camera policy, parity/timing, Shipping and full #80 acceptance remain separate; do not imply they have passed.

## Owner-only manual promotion

After the candidate passes the smoke checklist and public redistribution review, execute in a clean checkout (or with the explicit local-content exception) containing the packaging tooling (prefer a short-lived release branch from main):

    powershell -ExecutionPolicy Bypass -File Scripts/PublishPlaytest.ps1 -CandidateZip "Saved\Packages\<candidate>\<candidate>.zip" -Approved

This copies the tested candidate into Playtest/Latest/Game.zip and writes matching VERSION.json. No automatic commit, push or upload. Review the two changed files, then:

    git add -- Playtest/Latest/Game.zip Playtest/Latest/VERSION.json
    git lfs status
    git commit -m "build(infra): publish playtest v0.1.0-internal.1"
    git push -u origin <release-branch>

For the first candidate, the existing packaging bootstrap PR may carry the first approved package; subsequent publications use a focused release PR to main per CONTRIBUTING.md. After the approved release merges, tag the publication commit with the version ID. Commit both files together; only merging the approved release PR changes what teammates launch. Model-only PRs do not rebuild or replace the ZIP. Use a new version ID for every promotion. The current design keeps a single latest ZIP via LFS; historical LFS objects still consume storage and repeated downloads consume bandwidth. The promotion script conservatively rejects ZIPs >= 2 GB (GitHub Free per-file limit); review size/quota and use a different distribution design if needed. See https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-git-large-file-storage and https://docs.github.com/en/billing/concepts/product-billing/git-lfs.

## Tester: no development environment

Pull main and git lfs pull, place trusted matching ONNX/JSON into root Models/<matchup>/, then double-click Playtest/Play.bat. The launcher verifies and extracts the ZIP once per digest, validates model files and replaces only the extracted runtime Models mirror on every launch. It never edits the root Models, never downloads automatically and never runs UAT. Close the game before adding/removing models; relaunch to refresh. The archived ZIP includes the original staged model snapshot for standalone smoke testing, but the launcher uses current root Models instead. A model incompatible with the published game's ABI is not guaranteed to run; existing runtime validation remains authoritative. Do not bypass the launcher if testing current root Models.

If prerequisites are missing, run Engine/Extras/Redist/en-us/UEPrereqSetup_x64.exe in the extracted Playtest/.cache version directory. Keep local saves/logs backed up before deleting a cache; each game version has its own cache directory. Report version/commit, environment, mode, roles, model IDs, repro and relevant logs privately. See [Playtest README](../Playtest/README.md).

## Follow-up and handoff

The current branch is short-lived per CONTRIBUTING.md; playtest ownership, version IDs and review requirements are defined there. Review and merge the packaging tooling into main after the first Win64 smoke evidence is attached; do not use a permanent release branch. Future candidates run the same command from any clean committed checkout containing the tooling. A private distribution location may be added later if required. Do not attach a privileged self-hosted runner to untrusted public PR jobs. Build and promotion are manually triggered; existing GitHub headless/Python CI is unchanged.
