# RLOOP — Robot Arena

Two-robot arena with PvP, PvC, CvC; headless C++ gameplay core, Python DQN training, and Unreal Engine 5 presentation.

## Windows Shipping build

Launch `Play/RLOOP_RobotArena.exe` directly. The UE output layout
`Play/Windows/RLOOP_RobotArena.exe` also works. Keep `Models/` and
`Maps/Maps.json` beside the **Play folder**. The game reads the shared model
pairs and writes map changes back to that catalog. Close other map editors
before changing maps. The [Development playtest](Playtest/README.md) has its
own data layout and launcher.

When packaging Win64 Shipping, use a clean output directory and put the
complete Windows build under `Play/`. Preserve the native runtime and notices.
Distribute `Play/`, `Maps/` and `Models/` together with the actual Git LFS
weights. Check the menu, a native AI match, and map creation and deletion in
a writable test copy before distributing.

## Documentation

- [Gameplay and technical specification (v1.2)](docs/spec.md)
- [Core simulation v2: API, provisional geometry, combat and local PvP](docs/core-simulation-v2.md)
- [Observation v1: what an agent sees](docs/observation-v1.md)
- [Python bindings, VecArena, training environment, match runner and traces, DQN training and model sharing (RL/)](RL/README.md)
- [UE5.6 local NNE inference smoke test and feasibility results (#67)](docs/ue5-model-inference.md)
- [Model export (.pt → .onnx), release management and drop-in game testing](Models/README.md)
- [Local AI controller and match setup (#79)](docs/ue5-ai-controller.md)
- [Internal Development playtest](Playtest/README.md)
- [Internal Win64 packaging and test handoff (#80)](docs/internal-packaging.md)
- [Local map catalog (schema v1)](docs/map-library.md)
- [Contributing / Git conventions](CONTRIBUTING.md)
- [Historical specification v1.0](docs/archive/RLOOP_spec_v1.0.md)

## Development stage

The C++ Core provides fixed-step two-player simulation, three configurable robot archetypes, 18 discrete actions, kinematic box pushing/collision, simultaneous combat, cooldown/regen and exact HP-ratio timeout results. UE5's AArena owns one active match, persistent per-slot controllers, fixed-step execution and lifecycle; the snapshot presenter generates Blueprint-authored visuals with instanced static mesh tiles, while the optional debug overlay consumes authoritative snapshots and ordered tick events. UE5 supplies a keyboard adapter and rule-based Tank, Scout and Ranged teachers. Scout continues fleeing toward the farthest reachable protected position during recovery rather than stopping at the old safety distance. Fixture values and collision details are provisional, not final gameplay balance. Observation v1 is implemented in the Core. The Core also provides a `Policy` interface, and an optional pybind11 module with batched `VecArena` plus the Python training environment `rloop_rl` (reward v0, baseline opponents, opponent pool, match runner) and a PyTorch DQN trainer live in `RL/`; `VecArena` can also let the native teachers control either player (see below). The headless ReplayV1 configuration, canonical SHA-256 digests, bounded JSONL stream codec and recorder/verifier are implemented (#75; see [ReplayV1](docs/replay-v1.md)). RL training and evaluation can optionally record complete matches to the shared format, with collision-safe naming and atomic publication (see [RL replay recording](RL/README.md#formal-replay-recording-replayv1)). UE5 recording, local replay scan and native playback library resolve the selected immutable map from the Git-tracked `Maps/Maps.json` catalog. Matching Map ID/content are required; the map library prevents deletion of built-ins and referenced maps. The native Sandbox creates immutable custom maps using the same presenter and fixed overhead editing camera.

## Headless build and test

Requires CMake 3.16+ and a C++17 compiler; no Unreal Engine, Python or third-party C++ libraries required.

```sh
cmake -S . -B build-headless -DCMAKE_BUILD_TYPE=Release
cmake --build build-headless --config Release
ctest --test-dir build-headless -C Release --output-on-failure
```

CTest: world_simulation, kinematics, combat, controllers, velocity, line_of_sight, observation, policy, observation_golden, tank_teacher, scout_teacher, ranged_teacher. CMake and UE5 compile the same Core sources in `Source/RLOOP_RobotArena/`.

## Python module (optional)

`-DRLOOP_BUILD_PYTHON=ON` additionally builds the pybind11 module `rloop_native` (batched `VecArena` for training, with optional native teacher control). It is off by default and not part of the Headless Core workflow; a separate workflow (`.github/workflows/python-rl.yml`) builds it on Ubuntu and runs `RL/tests` without PyTorch, so the DQN tests are skipped there. The pure-Python training environment `RL/rloop_rl` (reward v0, baseline opponents, opponent pool, match runner) runs on top of it, and `RL/tools/train_dqn.py` trains a DQN agent with PyTorch. Released agents are shared through a private Hugging Face repo and referenced by name from `RL/models.json`. Build, install, training and usage are in [RL/README.md](RL/README.md).

## Editor configuration (UE5.6)

For Debug matches, edit Arena Map > Map Config in BP_Arena Class Defaults or the placed actor's Details panel. Both production and Debug use the actor's Robot Abilities > Robot Abilities (Tank/Scout/Ranged); production map geometry comes from the selected catalog entry. Restart PIE to load edits. See the [configuration guide](docs/core-simulation-v2.md#editor-configuration-and-reusable-instances).

## Blueprint presentation API (UE5.6)

In a BP_Arena child, implement OnVisualSceneReady(Generation) to query GetRobotVisual(0/1) and initialize both Robot Blueprints with their opponent references. OnVisualSceneCleared identifies the removed generation; on restart a replacement scene may already be available. OnMatchStateChanged reports actual state changes, not Running-to-Running restarts. TryGetRobotPresentationState provides committed position, velocity, role, ordinary HP, cooldown seconds and alive state; GetSimulationTimeSeconds uses committed tick time, and GetMatchGenerationId guards stale callbacks. OnCombatEventsCommitted supplies a nonempty ordered attack/heal batch once per advancement, including cooldown attempts (not shots). For out-of-range shots, Blueprint and debug rays stop at the nearest fixed cover within range (Blocked) or at maximum range (OutOfRange). This visual adjustment leaves raw Core events, RL and replay verification unchanged. Blueprint owns animation, targeting, HUD and effects. Do not invoke match mutation functions from these callbacks; schedule requests outside the callback. See [Blueprint presentation boundary](docs/core-simulation-v2.md#blueprint-presentation-boundary) for ordering, units and manual checks.

## Play the authored arena (UE5.6)

Open `Content/Arena.umap` (also the configured editor startup/game default map) and run PIE. The repository includes the baseline arena presentation: `Content/Blueprints/BP_Arena`, `BP_BaseRobot`, the Tank/Scout/Ranged child assets, box/cover/wall/corner assets, `BP_LaserBeam` and `BP_TrackingLight`, with meshes and materials in `Content/Meshes` and `Content/Materials`. Use the existing level rather than rebuilding the theme from scratch. The level owns the floor and persistent lighting; the presenter owns the generated robot/cover/boundary visuals. By default Arena Menu > Enable Game Menus shows the native main menu at BeginPlay; disable it to retain the automatic Debug match. Use R at the result screen to restart the captured match. Configure geometry and abilities in the Arena settings as before. For setup, event wiring and verification see [authored arena baseline](docs/core-simulation-v2.md#authored-arena-baseline-ue56).

Run `git lfs pull` to fetch model weights and packaged binaries. Check redistribution rights before sharing third-party assets.

The game shows weapon tracking, damped spotlights, laser beams and player-colored attack range rings. Each ring shows the role’s nominal reach. Fixed cover can still block a shot inside the ring. Setup previews the selected map and robots immediately. The final release omits extra combat effects and audio ([#34](https://github.com/Bennybenny124/RLOOP_RobotArena/issues/34)) and drop animations ([#70](https://github.com/Bennybenny124/RLOOP_RobotArena/issues/70)).

## Game menus (UE5.6)

For Win64 AI builds, first run `powershell -ExecutionPolicy Bypass -File Scripts/SetupOnnxRuntime.ps1` and `git lfs pull` (see [AI controller setup](docs/ue5-ai-controller.md)). Production AI reads loose ONNX/JSON files, not UAssets. Open Arena.umap and keep Arena Menu > Enable Game Menus and Local PvP enabled on the placed BP_Arena. Native fallback menus work without new UMG assets. Start Game selects PvP (both keyboard), PvC (P0 keyboard, P1 computer) or CvC (both computer), and two distinct roles; each computer can use its role teacher or an installed AI model. Choose AI (Latest) or a concrete compatible release in the native menu; existing custom Widget Blueprints need the optional combo boxes described in [AI controller setup](docs/ue5-ai-controller.md). Choose a map from the local catalog; the selected immutable map ID is captured with each match. Start initializes tick zero, hides menus, and waits three seconds before advancing Core; At the result screen, R restarts a live match with the same setup and a fresh seed when random boxes are enabled. Replay restarts reuse the recorded seed. Manage Replays opens the native local library; Record Match defaults on in the native setup, and completed games are saved to Saved/Replays. Manage Maps opens the native JSON catalog library (see [map library](docs/map-library.md)), including shared map/replay thumbnails and reference-protected deletion. The + New Map entry opens the native 3D sandbox; see [sandbox editing and verification](docs/map-library.md#sandbox-mode). See [UE5 replay verification](docs/ue5-replay.md).

For editable UMG layouts, select the placed BP_Arena outside PIE and click Arena Menu > Generate Menu Widget Blueprints. The generator creates nine editable menu and row templates plus an empty WBP_HUD under /Game/UI/Generated/PolishV2. It checks bindings and fills empty class slots. Existing assets and assigned classes are preserved. Switch previously assigned slots to the new classes to use the new templates, then Save All. Setup uses four horizontal selectors for map, game mode and both roles. Older layouts missing these controls use the native setup at runtime. See the [wiring guide](docs/playable-match-flow.md) for binding names, library row templates and verification. Finished automatically displays the result menu with Restart and Exit Match, while BP_Arena owns the HP/time HUD. Keep its existing widget reference for updates and Set Visibility. The empty HUD template is optional and never mounted by C++. GetRemainingTimeSeconds and GetCountdownRemainingSeconds supplement the existing snapshot/result API. The old direct StartMatchWithConfig path remains immediate for debug/tests.

## Modular visual assets (UE5.6)

Create role child Blueprints from RobotVisual and cover/wall/corner children from ArenaVisualActor. In Class Defaults set Nominal Footprint Cm to the required full XY dimensions (robot 50 cm, movable cover 80 cm, tiles 100 cm), and enable Allow Quarter Turn only for walls/corners. Replace/calibrate meshes under VisualRoot in the Blueprint viewport; add presentation-only logic in Blueprint. The generic native cube is a starting point, not a set of subtype assets; there is no runtime scaling. See [visual asset authoring and grid layout](docs/core-simulation-v2.md#modular-visual-assets-ue5) for the contract and manual checks. On BP_Arena or a placed Arena actor, expand Arena Visual > Visual Theme and assign the seven authored Blueprint classes. Place the floor directly in the level, centered on world XY (0,0), with its top at Z=0 and covering the configured playable rectangle. The presenter does not spawn, validate, or destroy the floor; size the permanent floor to cover the production maximum 1500 x 1300 cm playable rectangle (1700 x 1500 cm including perimeter walls). Enable Visual Presentation, disable Draw Debug Arena to see only meshes, and start PIE. Repeated tiles (straight walls, corners, fixed covers) use one authored static mesh component per asset, instanced under a shared actor; robots and movable boxes are individual actors. Missing/incompatible mappings log a presentation initialization error without stopping simulation. Debug drawing is controlled only by Draw Debug Arena. Map Config > Random Box Count defaults to 3 additional 80 cm movable boxes at match start/restart, beyond the authored obstacle array. Set it to 0 for a fixed layout; headless/Python uses the supplied reset seed. After initialization the presenter only sets the locations of robots and movable covers; static batches, rotation and scale are untouched. See the [snapshot presenter setup](docs/core-simulation-v2.md#snapshot-presenter-ue5).

## Local PvP / teacher debug (UE5.6)

Compile the project, place one Arena actor in a level, disable Arena Menu > Enable Game Menus, enable Local PvP and Draw Debug Arena, start Play in Editor and focus the viewport. Player 0: WASD + Space; Player 1: IJKL + Right Ctrl; R restarts. Under Arena Map > Map Config, set either Player0 (blue) or Player1 (red) > Controller Type to Tank Teacher, Scout Teacher or Ranged Teacher for PvC, or choose teachers for both slots for CvC. Each teacher spawns its matching role using the selected ability configuration; Keyboard preserves the selected Robot Type. Ranged normally kites, but inside the opponent's attack range it prioritizes buffered escape while retaining independent fire requests. Keep Local PvP enabled for automatic advancement in all these modes (the legacy property name is retained). Teacher/AI-only matches do not require a local PlayerController. For a model, select AI Model, Robot Type and optional Model Id (empty chooses latest compatible). AArena exposes StartMatch, StartMatchWithConfig, RestartMatch, PauseMatch, ResumeMatch, StopMatch and state/result/error queries to Blueprint. R restarts the last successfully captured configuration; StartMatch captures the current inline settings. The debug overlay displays robot HP/cooldowns, live obstacles, laser events and match result. See the [debug guide and manual checklist](docs/core-simulation-v2.md#ue5-local-debug-pvp). The debug viewer can be retained as an overlay or used without the visual theme.

Production setup previews the selected map and roles without generating random boxes. Only Sandbox is orthographic. Menu uses the first built-in map and an editable perspective camera; setup/match share an authored perspective transform with map-size response. P pauses, the separate editable pause menu offers Continue/Quit, and free navigation uses UE's stock DefaultPawn only while possessed. PvP/PvC resume via fixed view and countdown; CvC/replay retain their observer. See [camera and pause controls](docs/playable-match-flow.md#production-camera-setup-preview-and-pause).
