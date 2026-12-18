# Playable match flow prototype (UE5.6)

## Run the native fallback

1. Build the Development Editor target with the editor closed (new reflected classes and UMG module dependency require a full build rather than relying on Live Coding).
2. Open Content/Arena.umap. Select its BP_Arena actor. In Arena Menu enable Enable Game Menus; leave Main Menu Class, Match Setup Menu Class and Match Result Menu Class unset to use the native fallback layout. Keep Local PvP enabled for automatic advancement. Retain the existing visual theme and camera settings.
3. Play in Editor or Standalone. Start Game opens setup; Manage Replays and Manage Maps open their native libraries (see [map library](map-library.md) and [replay guide](ue5-replay.md)); + New Map opens the fixed overhead 3D sandbox. Exit Game uses QuitGame (in PIE it ends the play session).
4. Choose a catalog map, mode and two different roles. PvP = both keyboard, PvC = Player0 keyboard and Player1 computer, CvC = both computer. Teacher selection is role-derived; computer slots also support compatible AI models. Start Match initializes the selected map and inline abilities, hides the menus and runs a three-second countdown. A native countdown indicator is provided (disable Arena Menu > Show Native Countdown if the BP HUD already displays it).

## Generate editable Widget Blueprints (recommended)

1. Stop PIE, select the placed BP_Arena in Arena.umap, and expand Arena Menu in Details.
2. Click Generate Menu Widget Blueprints. This editor-only action creates starter assets under /Game/UI/Generated: WBP_MainMenu, WBP_MatchSetup, WBP_MatchResult and WBP_PauseMenu. Each contains actual editable Designer controls with the required names, types and Is Variable flags. The runtime fallback uses the same layout builders.
3. Compatible generated classes are assigned to empty menu class slots on the selected actor. Existing assets and existing assigned classes are not overwritten. If a class was already assigned, keep it or manually choose the generated alternative. Use Save All to persist the new assets and actor settings.
4. Open the assets in Designer and change layout, styling or captions without renaming bound controls. No event wiring is necessary. If creation or compilation fails, inspect Output Log and Compiler Results. The generator does not run during PIE or packaged play. Existing native fallback remains available by leaving the corresponding class unset.

### Manual alternative / binding reference

Create Widget Blueprints via Pick Parent Class (All Classes if necessary). Choose ArenaMainMenu, ArenaMatchSetupMenu, ArenaMatchResultMenu or ArenaPauseMenu respectively. In Designer, give controls the following exact names (mark Is Variable). Required BindWidget controls must exist with compatible types; no graph bindings are needed.

| Parent | Type | Widget name |
| --- | --- | --- |
| ArenaMainMenu | Button | StartGameButton |
| ArenaMainMenu | Button | ManageReplaysButton |
| ArenaMainMenu | Button | ManageMapsButton |
| ArenaMainMenu | Button | ExitGameButton |
| ArenaMatchSetupMenu | ComboBox (String) | ModeComboBox |
| ArenaMatchSetupMenu | ComboBox (String) | Player0RoleComboBox |
| ArenaMatchSetupMenu | ComboBox (String) | Player1RoleComboBox |
| ArenaMatchSetupMenu | Button | StartMatchButton |
| ArenaMatchSetupMenu | Button | BackButton |
| ArenaMatchSetupMenu | TextBlock (optional) | ErrorText |
| ArenaMatchSetupMenu | TextBlock (optional) | Player0ControllerText |
| ArenaMatchSetupMenu | TextBlock (optional) | Player1ControllerText |
| ArenaMatchResultMenu | TextBlock | ResultText |
| ArenaMatchResultMenu | Button | RestartButton |
| ArenaMatchResultMenu | Button | ExitMatchButton |
| ArenaPauseMenu | Button | ContinueButton |
| ArenaPauseMenu | Button | QuitButton |

Set button captions by placing Text children; C++ populates dropdown options, validates selection, disables Start on duplicate roles, manages menu visibility, disables placeholders and wires click handlers. Do not add duplicate OnClicked or OnSelectionChanged graph handlers. In the placed BP_Arena (or Class Defaults) assign Arena Menu > Main Menu Class, Match Setup Menu Class, Match Result Menu Class and Pause Menu Class to your Widget Blueprints. Do not manually create/add the same widgets to the viewport. AArena retains the widgets for the session, so returning to setup preserves selection. The floor remains level-owned. Custom setup layouts are used normally, with no camera-dependent placement requirement. Only the sandbox uses a safe-area calculation.

## Blueprint HUD and terminal navigation

Use a BP HUD or existing BP_Arena to create your own gameplay HP/time widget. AArena owns and automatically displays the result menu; do not create a duplicate result widget or bind the two result buttons yourself. The following are Blueprint-callable or Blueprint-pure on Arena:

- OnMatchStateChanged (event on BP_Arena): Countdown shows HUD and optional countdown; Running hides countdown text; Finished retains HP/time and native C++ shows the result menu; Stopped hides HUD. Runtime errors show the native result/error menu; failed setup remains editable.
- TryGetRobotPresentationState(0/1): CurrentHP and MaxHP. Guard return value; progress = CurrentHP / MaxHP (guard zero).
- GetRemainingTimeSeconds(): simulation remaining seconds, frozen during countdown/terminal.
- GetCountdownRemainingSeconds(): display ceil of remaining countdown only during Countdown.
- GetMatchResult(): Player0Win, Player1Win or Draw at terminal.
- RestartMatch(): result button (or existing R key) restarts last successfully captured setup, including new random boxes when configured, and runs countdown again.
- ExitMatchToSetup(): result/error button stops match and returns to the retained setup; it does not exit the application. Do not invoke lifecycle mutation from OnMatchStateChanged or other Arena lifecycle callbacks. Button clicks after callbacks are safe.

The terminal state leaves the scene/snapshot available and automatically displays Player 0 Wins / Player 1 Wins / Draw, Restart and Exit Match above the gameplay HUD, and enables the cursor using Game And UI input mode. The result menu is hidden on restart or exit; R remains supported. Restart uses the captured setup; Exit Match returns to the setup with previous selections. The menu uses UI Only; live play uses Game Only. Production camera permissions and pause UI are implemented (see below). Recording, map/replay libraries and learned models are integrated separately; see their current guides. Add optional ComboBoxString MapComboBox to custom setup WBP assets (vertical-panel fallback or native setup if absent). Legacy debug can be restored by disabling Enable Game Menus; direct StartMatch/StartMatchWithConfig remain immediate.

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
- Generator: create four assets with one click, check Designer names and class assignments, Save All, reopen and test. Click again and confirm no existing layout/class is overwritten.
- Debug: disable menus, auto-start and existing keyboard/controller/debug controls continue to work.
- Run Unreal Editor automation `RLOOP.Arena.MenuLayout`, `RLOOP.Arena.ProductionMatchSetup`, `RLOOP.Arena.ProductionCountdown`, `RLOOP.Arena.MatchCameraFrame`, `RLOOP.Arena.MatchLifecycle` and `RLOOP.Arena.BlueprintPresentationAPI`. Headless Core is unchanged. Actual UMG rendering and packaged runtime should be tested locally.

## Result menu troubleshooting

The result menu is attached to the viewport only after the terminal Blueprint callback completes (Z-order 100), rather than pre-attached at startup. The Arena reattaches it if removed while Finished, and detaches it on restart or exit. Avoid Remove All Widgets in HUD graphs; remove only the HUD instance you own. Check Arena Menu > Enable Game Menus and leave Match Result Menu Class unset to isolate custom WBP layout problems. In Output Log search for "Arena result menu:" (state, result, widget class, inViewport). If no line appears, inspect GetMatchState / GetMatchResult on the active Arena: a visual death is not necessarily a committed Core result. If inViewport=1 but the menu is invisible, inspect custom layout visibility and other viewport layers. Use a full Development Editor rebuild after pulling.
