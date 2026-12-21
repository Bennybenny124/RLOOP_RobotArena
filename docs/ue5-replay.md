# UE5 Replay — map catalog integration (#75–#78)

ReplayV1 uses the shared Core codec/recorder and local file adapter. Each
recording references the immutable map ID and SHA-256 from Maps/Maps.json
rather than the placed actor's inline geometry. The default entry matches
the original Core MapConfig. Older replays with different inline map IDs or
geometry hashes require their exact original map definition to be available
in the catalog; never rewrite hashes to force playback. The live map and
replay libraries share a fixed-cover/perimeter thumbnail. Built-in maps and
custom maps referenced by replay headers cannot be deleted. Unreadable or
incompatible headers block custom deletion until reference uncertainty is
resolved. Use Manage Maps > + New Map to create a new catalog map in the
[sandbox](map-library.md#sandbox-mode).

Replay reconstructs the starting layout from the recorded seed before the
countdown, without a drop animation. Like CvC, it starts at the authored
perspective view and uses a hidden DefaultPawn for free navigation during
countdown, play and pause.

Live matches and replays use the same AArena simulation loop. When recording,
AArena passes the action pair used by each successful Core step directly to
the recorder. `GetAdvancedTicks()` exposes tick numbers and ordered events.
It does not provide a second action history.

## Build and PIE verification

1. Build RLOOP_RobotArenaEditor Development Win64 against UE5.6 (native ORT
   setup and Git LFS steps in README). Close Editor before compiling UCLASS
   changes. Open Arena.umap, enable Enable Game Menus and Local PvP.
2. Start Game selects a catalog map, two distinct roles and PvP/PvC/CvC.
   Record Match defaults true. Use the four horizontal selectors and
   RecordMatchCheckBox in the generated setup. Older setup classes missing
   the selectors fall back to the native screen. Finish normally and check
   the result for Replay Saved and Output Log for the filename. Only
   completed recorded matches publish files.
3. Exit Match, Back, Manage Replays. The library scans Saved/Replays on
   entry and refresh. A row shows the filename without extension, outcome
   and an exact-match map thumbnail when available. The outcome is
   `Player 1 wins`, `Player2 wins` or `Draw`. Invalid headers have no
   outcome. Watch and Delete stay visible and are disabled until a row is
   selected. An unavailable replay enables only Delete. Click Delete twice
   on the same selection to remove a file. The first click changes the button
   to `Confirm Deletion`. Refresh or select another row to cancel. Watch rereads
   the full file and verifies the map ID, digest, configuration and all
   committed actions/events/states before playback.
4. Select a replay recorded on a different map than the last live match,
   then Watch. The shared three-second countdown holds tick zero and both
   replay controllers consume recorded actions by pre-step tick. No original
   model, teacher or human input is required. Output Log Replay verification
   PASS confirms an exact terminal match. The result shows only the outcome. R restarts
   playback with the same seed and actions from the result screen. P pauses or continues; paused Quit or terminal Exit Match returns to the library. Playback resumes without changing camera position or restarting countdown. See [match flow](playable-match-flow.md) for navigation.
5. Manage Maps: check built-in Delete disabled; a custom referenced map
   cannot be deleted even through the repository. Delete the last referencing
   replay through Manage Replays and check that the custom map becomes
   deletable. Invalid/unreadable replay headers deliberately block custom
   deletion. No cascade delete.
6. The selected map is captured on start/restart. Check a missing map ID,
   incompatible digest, corrupt map catalog and truncated/tampered replay
   fail with an error rather than substituting another map.

## RL to UE smoke

With the unchanged default Core MapConfig and the checked-in default catalog
entry, run the rebuilt native Python module:

    python RL/tools/match.py --matchup tank_vs_ranged --a teacher --b chase_fire --games 1 --jitter-cm 0 --replay-every 1 --replay-map-id default

The default output is project Saved/Replays. Copy the .rloopreplay files into
the game's Saved/Replays if using a different checkout. Use the same
build/numerical compatibility contract. Previously generated test-map
recordings need the exact matching catalog ID/content.

## Automation and boundaries

Run RLOOP.Arena.MapRepository, RLOOP.Arena.ReplayLifecycle and
RLOOP.Arena.MenuLayout in Editor Automation, plus the existing Arena suite.
The catalog and lifecycle tests isolate their data under Saved, verify the
default-map hash, custom-map selection, recording-off/abort, reference
protection, cross-map playback, exact final digest, same seed restart and
deletion after the last reference. Headless CTest and Python suites remain
independent.

File publication requires same-volume hard-link support. Full replay
verification is synchronous on Watch and at save. No import UI, source
filters, seek or speed controls. UE5 compile/automation, actual PIE and
packaged-runtime checks must be performed locally; do not mark them passed
until verified.
