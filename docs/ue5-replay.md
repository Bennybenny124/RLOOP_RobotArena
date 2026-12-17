# UE5 Replay — inline map integration (#75–#78)

This branch integrates the shared ReplayV1 codec/recorder, local file adapter,
and native library with the current AArena. It deliberately does not introduce
a replacement map catalog ahead of #69 or a second match lifecycle ahead of
#68/#70/#72. The map resolver is the placed actor's existing inline
FArenaMapConfig and editable Arena Map > Replay Map Id (default: "default").
Every load requires exact ID and SHA-256 match; editing inline geometry or
defaults can make earlier recordings unavailable. No map deletion is enabled.
The full immutable map repository, replay reference index/deletion guard,
shared map thumbnail and production preparation/spectator camera are pending
their respective dependencies. Replay uses the existing overhead DebugCamera
for now. Existing map/menu Blueprint assets need no new binary assets.

## Build and PIE verification

1. Switch to feat/75-replay-system and build RLOOP_RobotArenaEditor Development
   Win64 against UE5.6 (follow the usual native ORT setup and Git LFS steps in
   root README). Close Editor before compiling to ensure UHT sees the new
   UCLASS/UPROPERTY declarations.
2. Open Arena.umap, ensure Enable Game Menus and Local PvP are enabled.
   For native fallback controls clear Main Menu Class and Match Setup Menu
   Class on the placed actor if necessary. Existing custom setup WPBs can
   optionally add a CheckBox named RecordMatchCheckBox (default true);
   legacy layouts with a vertical-box parent of StartMatchButton receive
   an appended fallback checkbox; otherwise recording defaults on.
3. Start Game, choose two distinct roles and PvP/PvC/CvC, leave Record Match
   checked. Finish normally (timeout or KO). Output Log should show
   "Replay saved: Tank vs Ranged #N.rloopreplay" (roles as chosen). Result
   menu also displays the save outcome. No file is produced by aborted or
   disabled recordings; restarting discards the unfinished recording.
4. Exit Match, Back, Manage Replays. Library scans Saved/Replays on entry
   and Refresh, reads headers only and creates one native scrollable button
   per file. Entries display filename (no extension), original controllers,
   outcome, duration, HP and map ID. Missing/incompatible/malformed headers
   remain listed and deletable, Watch disabled. A valid header is not proof
   the whole stream is valid: Watch rereads and fully verifies before start.
5. Select the file and Watch. Existing three-second countdown holds tick
   zero; two replay controllers read recorded actions indexed by pre-step
   tick. No input/model/teacher decisions. The existing AArena advances and
   verifies every committed tick. Output Log "Replay verification PASS at
   tick N" and result "Replay verified" confirm exact terminal match.
   R restarts playback with the same seed and actions. Escape while watching
   or Exit Match at terminal returns to library. Blueprint PauseMatch and
   ResumeMatch use the same pause semantics as normal games. No rerecording.
6. Select a file, Delete, then Confirm deletion. Refresh and check the
   file is gone. Watch must reject a truncated/tampered tick stream or wrong
   map digest. Never modify a recording you want to keep.

## RL to UE smoke

With the unchanged default Core MapConfig and a level using that exact inline
MapConfig and ReplayMapId=default, run the rebuilt native Python module:

    python RL/tools/match.py --matchup tank_vs_ranged --a teacher --b chase_fire --games 1 --jitter-cm 0 --replay-every 1 --replay-map-id default

The default output is project Saved/Replays. If using a different checkout,
copy the .rloopreplay files to the game's Saved/Replays. Use the same build/
numerical compatibility contract; a mismatch rejects Watch or stops playback.
Previously generated test-map recordings need an exact matching ReplayMapId
and map content; do not edit the replay's hashes to force playback.

## Automation

Run RLOOP.Arena.ReplayLifecycle and RLOOP.Arena.MenuLayout from the Editor
Automation window (plus the existing RLOOP.Arena suite). ReplayLifecycle
creates an isolated map ID, verifies disabled/aborted recordings, saves one
completed match, replays with invalid local inputs (which are ignored),
checks pause/countdown, same seed and exact final-state digest, restarts and
deletes its own generated file. It uses the normal Saved/Replays repository
and an isolated ID, not a new map persistence format.
Headless CTest and Python suites remain independent.

## Known boundaries

File publication requires same-volume hard-link support (NTFS typically
supports it). Full replay verification is synchronous on Watch and at save;
large recordings may stall the UI. File list is header-only. No import UI,
source filters, modified-config labels, seek, speed control, or thumbnail
dependency added. The branch provides a PIE-testable vertical slice; map
catalog integration and map-reference guard must be implemented before
enabling map management. No packaged-runtime or UE Editor compile result is
claimed until those tests have actually run.
