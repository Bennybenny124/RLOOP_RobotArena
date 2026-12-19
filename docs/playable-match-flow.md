# Playable match flow prototype (UE5.6)

## Run the native fallback

1. Build the Development Editor target with the editor closed (new reflected classes and UMG module dependency require a full build rather than relying on Live Coding).
2. Open Content/Arena.umap. Select its BP_Arena actor. In Arena Menu enable Enable Game Menus; leave all Arena Menu class slots unset to use the native fallback layouts. Keep Local PvP enabled for automatic advancement. Retain the existing visual theme and camera settings.
3. Play in Editor or Standalone. Start Game opens setup; Manage Replays and Manage Maps open their native libraries (see [map library](map-library.md) and [replay guide](ue5-replay.md)); + New Map opens the fixed overhead 3D sandbox. Exit Game uses QuitGame (in PIE it ends the play session).
4. Choose a catalog map, mode and two different roles. PvP = both keyboard, PvC = Player0 keyboard and Player1 computer, CvC = both computer. Teacher selection is role-derived; computer slots also support compatible AI models. Start initializes the selected map and inline abilities, hides the menus and runs a three-second countdown. A native countdown indicator is provided (disable Arena Menu > Show Native Countdown if the BP HUD already displays it).

## Generate editable Widget Blueprints (recommended)

1. Stop PIE, select the placed BP_Arena in Arena.umap, and expand Arena Menu in Details.
2. Click **Generate Menu Widget Blueprints**. The editor builds ten editable WBP assets under `/Game/UI/Generated/Polish`. The separate folder preserves earlier generated and hand-edited layouts.
3. The selected actor gets compatible generated classes in its empty class slots. Existing classes and assets stay intact. For a previously configured actor, switch the desired slots to the new assets in **Arena Menu**, particularly Main Menu Class and Match Setup Menu Class. Use Save All to persist the assets and actor settings.
4. In Designer, move or style the controls and change static captions. Keep bound names and types as listed below, with Is Variable enabled. C++ connects their events. Avoid duplicate Event Graph handlers. To diagnose generation failures check Output Log and Compiler Results.

### Templates and bindings

| WBP suffix | Native parent | Bound controls |
| --- | --- | --- |
| MainMenu | ArenaMainMenu | StartGameButton, ManageReplaysButton, ManageMapsButton, ExitGameButton |
| MatchSetup | ArenaMatchSetupMenu | Four selectors below, Player0ComputerComboBox, Player1ComputerComboBox, RecordMatchCheckBox, StartMatchButton, BackButton |
| ReplayLibrary | ArenaReplayMenu | Entries, Status, WatchButton, DeleteButton, ConfirmDeleteButton, RefreshButton, BackButton |
| MapLibrary | ArenaMapMenu | Entries, Details, Status, NewMapButton, DeleteButton, ConfirmDeleteButton, RefreshButton, BackButton |
| ReplayEntry and MapEntry | ArenaLibraryEntry | EntryButton, Thumbnail, EntryText |
| Sandbox | ArenaSandboxMenu | MapName, Width, Height, Tool, RandomCount, Summary, Status, ResizeButton, ApplyRandomButton, SaveButton, CancelButton |
| MatchControls | ArenaMatchControls | Countdown. The static Hint is editable in Designer. |
| PauseMenu | ArenaPauseMenu | ContinueButton, QuitButton |
| MatchResult | ArenaMatchResultMenu | ResultText, RestartButton, ExitMatchButton |

Each setup selector has three independently editable controls in a horizontal row.

| Field | Previous button | Value TextBlock | Next button |
| --- | --- | --- | --- |
| Map | MapPrevButton | MapValueText | MapNextButton |
| Game Mode | ModePrevButton | ModeValueText | ModeNextButton |
| First role | Player0RolePrevButton | Player0RoleValueText | Player0RoleNextButton |
| Second role | Player1RolePrevButton | Player1RoleValueText | Player1RoleNextButton |

Selectors wrap in both directions. Map shows the name only and remembers the ID. With fewer than two maps the map arrows are disabled. The four complete selectors are needed at runtime. Older setup assets without them use the native setup until the new class is assigned. Computer controls remain optional ComboBoxString widgets, shown only for computer slots. RecordMatchCheckBox is optional and defaults to checked. Invalid setup choices such as duplicate roles or missing AI disable Start. The setup has no separate status or error labels. Catalog, preview and start failures go to Output Log.

Entries is an empty VerticalBox inside the library ScrollBox. C++ inserts one row per record using Replay Entry Class or Map Entry Class on the actor. EntryText is a multiline TextBlock and Thumbnail is a SizeBox that receives the generated geometry thumbnail. Map Details shows the selection. The replay library has no separate filename line below the list. Keep the NewMapButton outside Entries so it survives refreshes.

In Sandbox, MapName and RandomCount are EditableTextBox controls. Width, Height and Tool are ComboBoxString controls. Keep HitSurface aligned with the left 70% of the viewport for the projected grid and mouse input. The resize confirmation uses the first TextBlock child of ResizeButton. All other names ending in Button use Button, and dynamic text uses TextBlock.

Each class slot can be left empty for the corresponding native fallback. AArena owns the menu instances and retains the setup selections. The floor stays level-owned. Setup has no camera-dependent placement requirement.

## Blueprint HUD and terminal navigation

Use a BP HUD or existing BP_Arena to create your own gameplay HP/time widget. AArena owns and automatically displays the result menu; do not create a duplicate result widget or bind the two result buttons yourself. The following are Blueprint-callable or Blueprint-pure on Arena:

- OnMatchStateChanged (event on BP_Arena): Countdown shows HUD and optional countdown; Running hides countdown text; Finished retains HP/time and native C++ shows the result menu; Stopped hides HUD. Runtime errors show the native result/error menu; failed setup remains editable.
- TryGetRobotPresentationState(0/1): CurrentHP and MaxHP. Guard return value; progress = CurrentHP / MaxHP (guard zero).
- GetRemainingTimeSeconds(): simulation remaining seconds, frozen during countdown/terminal.
- GetCountdownRemainingSeconds(): display ceil of remaining countdown only during Countdown.
- GetMatchResult(): Player0Win, Player1Win or Draw at terminal.
- RestartMatch(): result button (or existing R key) restarts last successfully captured setup, including new random boxes when configured, and runs countdown again.
- ExitMatchToSetup(): result/error button stops match and returns to the retained setup; it does not exit the application. Do not invoke lifecycle mutation from OnMatchStateChanged or other Arena lifecycle callbacks. Button clicks after callbacks are safe.

The terminal state leaves the scene/snapshot available and automatically displays Player 0 Wins / Player 1 Wins / Draw, Restart and Exit Match above the gameplay HUD, and enables the cursor using Game And UI input mode. The result menu is hidden on restart or exit; R remains supported. Restart uses the captured setup; Exit Match returns to the setup with previous selections. The menu uses UI Only; live play uses Game Only. Production camera permissions and pause UI are implemented (see below). Recording, map/replay libraries and learned models are integrated separately; see their current guides. Legacy debug can be restored by disabling Enable Game Menus; direct StartMatch/StartMatchWithConfig remain immediate.

## Production camera, setup preview and pause

Only Sandbox uses an orthographic camera and UI safe-area framing. All other
Arena-managed cameras are perspective. Fixed views do not depend on viewport
aspect or UI overlap. The main menu and both libraries use the first built-in
catalog map (currently Default Arena) as an authored geometry-only background.
Setup previews the chosen map and two selected roles without choosing a seed
or generating random boxes. Changing a role only replaces that slot.

### Author the main menu camera

Select the BP_Arena instance in Arena.umap, expand Arena Camera, and assign a
level CameraActor to Main Menu Camera. Compose its perspective angle and FOV
on the camera itself. Keep Auto Activate for Player off. No fallback camera
is created when the reference is missing; Arena logs a warning.

BP_Arena's OnMenuCameraActivated event receives the actual active camera.
GetActiveMenuCamera returns it while the menu background is active. Use an
event/timeline or Blueprint Tick to orbit it later; check the returned
camera is valid. C++ sets the initial perspective mode and ViewTarget but
does not write its location/rotation every frame. No orbit is built in.
The library backgrounds reuse the same profile.

### Author the setup and match camera

Assign a second level CameraActor to Arena Camera > Match Camera. Its world
transform and lens settings define the reference for 1300 x 1100 cm.
Arena uses a transient runtime camera for the scaled view, leaving the
level reference unchanged. Missing references log a warning.
Match Camera Size Response controls uniform dolly about the world origin:

    ratio = max(width / 1300, height / 1100)
    scale = max(0.1, 1 + (ratio - 1) * response)
    location = reference location * scale

0 locks the reference position; 1 scales proportionally. Rotation and FOV
are constant. To use a different formula, override the Blueprint-native
function CalculateMatchCameraTransform(WidthCm, HeightCm) in BP_Arena.
It is evaluated on camera initialization/reset and size changes, not every
frame. Setup and fixed gameplay use the same configuration. No mandatory
screen safe area or UI obstruction avoidance; composition is art-owned.

### Navigation and pause

PvP/PvC have the fixed oblique camera during countdown and running.
CvC/replay retain free spectator navigation as previously agreed, starting
at the same oblique transform. Paused human matches unlock navigation.
Press P during Running to pause; P again or Continue resumes.
A dedicated PauseMenu appears at the bottom only while Paused. Quit exits
the match (not the application), discards unfinished recordings and returns
to setup or replay library. Generate Menu Widget Blueprints creates
WBP_PauseMenu, with ContinueButton and QuitButton, without overwriting
existing assets. Assign Pause Menu Class and edit it in Designer.

All free navigation uses the engine's unmodified ADefaultPawn movement
and look bindings. No alternate orthographic view, 1/2 presets, custom
WASD or mouse handlers. Click/focus the viewport to capture mouse input
as in normal UE navigation; while paused, Game And UI allows the buttons.
Human Continue destroys the observer, restores the match camera and
holds the existing snapshot for three seconds. CvC/replay Continue retains
the same possessed observer and view with no new countdown.

### GameMode and Pawn ownership

Project DefaultEngine.ini selects RloopArenaGameMode, whose default pawn
is a bare APawn (no visible mesh, movement component or movement bindings).
The player controller retains this inert pawn for fixed views. Arena spawns
and possesses a stock ADefaultPawn only in free-view states, hides its mesh
and disables its collision, and uses it as the actual ViewTarget. Returning
to a fixed view re-possesses the inert pawn and destroys the flying pawn.
No unpossessed flying sphere should be left behind. The old possessed
DefaultPawn is removed defensively if an older level override still uses it.

Open World Settings > GameMode Override in Arena.umap and set None
(project default) or RloopArenaGameMode. Binary level overrides are not
changed by the source implementation. PIE/Standalone must verify actual
possessions, default engine input bindings, mouse capture and absence of
stray pawns. Debug mode uses a level-authored perspective camera; Arena does not override its ViewTarget.

## Validation checklist

- Native and custom menus: start at main menu without a snapshot; exit works; both libraries accessible; Back returns to main.
- All modes: correct controller mapping, PvC human always slot 0, reject same role, change selections repeatedly, start once.
- Countdown: tick zero, HP and match clock unchanged through GO; no old delta or input advances the GO frame; R restarts only at Finished in production; inline Debug retains R during Running.
- Preview: switch maps and roles, check no random boxes, same-size maps retain the camera, size changes follow the authored dolly rule; Back restores the first built-in background.
- Camera: verify all non-sandbox managed views are perspective; edit menu actor/transform, match transform/FOV/response; P pause and Continue/Quit; check fixed view before human resume countdown, unchanged tick/HP, CvC/replay retain view. Inspect World Outliner and possession on repeated pause/continue and quit: no flying pawn in fixed states; exactly one hidden DefaultPawn in free states.
- Result: terminal snapshot remains available; result menu appears automatically with correct winner/draw. Restart button and R reset and count down; Exit Match clears scene and preserves choices. Start another match and verify no duplicate menus.
- Generate all ten assets. Check Designer bindings and assignments, save, reopen, and generate again to confirm existing edits survive. Test native classes and generated templates. Verify both library entry classes, selection after refresh, delete confirmation, and sandbox resizing.
- Cycle every selector in both directions, including wraparound. Test a single map, two maps with the same displayed name, and a deleted selected map. Verify that invalid combinations disable Start without in-panel messages. Confirm the replay library shows no extra selection line.
- Debug: disable menus, auto-start and existing keyboard/controller/debug controls continue to work.
- Run Unreal Editor automation `RLOOP.Arena.MenuLayout`, `RLOOP.Arena.ProductionMatchSetup`, `RLOOP.Arena.ProductionCountdown`, `RLOOP.Arena.MatchCameraFrame`, `RLOOP.Arena.MatchLifecycle` and `RLOOP.Arena.BlueprintPresentationAPI`. Headless Core is unchanged. Actual UMG rendering and packaged runtime should be tested locally.

## Result menu troubleshooting

The result menu is attached to the viewport only after the terminal Blueprint callback completes (Z-order 100), rather than pre-attached at startup. The Arena reattaches it if removed while Finished, and detaches it on restart or exit. Avoid Remove All Widgets in HUD graphs; remove only the HUD instance you own. Check Arena Menu > Enable Game Menus and leave Match Result Menu Class unset to isolate custom WBP layout problems. In Output Log search for "Arena result menu:" (state, result, widget class, inViewport). If no line appears, inspect GetMatchState / GetMatchResult on the active Arena: a visual death is not necessarily a committed Core result. If inViewport=1 but the menu is invisible, inspect custom layout visibility and other viewport layers. Use a full Development Editor rebuild after pulling.
