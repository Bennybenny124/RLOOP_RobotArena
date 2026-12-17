# RLOOP playtest

The game owner decides when to publish a new Win64 Development build. Model contributors independently maintain the root Models directory. No automatic builds or uploads are triggered by model updates or source commits.

## Tester

1. Pull the repository and run git lfs pull (Git LFS is only needed to download, not to run the game).
2. Add trusted matching ONNX + JSON files to ../Models/<matchup>/ using the existing release naming convention.
3. Double-click Play.bat. On a new game version it verifies/extracts Latest/Game.zip; every launch validates and mirrors root Models into the local game cache. Close the game before editing models; relaunch to pick up changes. The root Models folder is never modified by the launcher. Play.bat launches with -dx11 for compatibility: the first Win64 Development archive crashed during default DX12 startup but the owner reported successful DX11 startup. DX12 root cause remains unverified.

If no Latest package has been published yet, the launcher stops with a clear error. If prerequisites are required, check Engine/Extras/Redist/en-us in the extracted cache for vc_redist.x64.exe or UE(5)PrereqSetup_x64.exe; otherwise use the official Microsoft x64 Visual C++ redistributable (see packaging SOP). The .cache directory is ignored and may contain local saves/logs; do not commit it or delete it without backing up wanted data. Different game versions have separate extracted directories. See [packaging and release SOP](../docs/internal-packaging.md).

This is a class-project playtest, not a production release. The repository is currently public; anyone can download published files. Do not add private credentials/logs, raw third-party assets or binaries without redistribution rights.
