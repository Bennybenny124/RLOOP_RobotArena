# Playable match flow prototype (UE5.6)

## Run the native fallback

1. Build the Development Editor target with the editor closed (new reflected classes and UMG module dependency require a full build rather than relying on Live Coding).
2. Open Content/Arena.umap. Select its BP_Arena actor. In Arena Menu enable Enable Game Menus; leave Main Menu Class, Match Setup Menu Class and Match Result Menu Class unset to use the native fallback layout. Keep Local PvP enabled for automatic advancement. Retain the existing visual theme and camera settings.
3. Play in Editor or Standalone. Start Game opens setup; Manage Replays and Manage Maps open their native libraries (see [map library](map-library.md) and [replay guide](ue5-replay.md)); + New Map opens the fixed overhead 3D sandbox. Exit Game uses QuitGame (in PIE it ends the play session).
4. Choose a catalog map, mode and two different roles. PvP = both keyboard, PvC = Player0 keyboard and Player1 computer, CvC = both computer. Teacher selection is role-derived; computer slots also support compatible AI models. Start Match initializes the selected map and inline abilities, hides the menus and runs a three-second countdown. A native countdown indicator is provided (disable Arena Menu > Show Native Countdown if the BP HUD already displays it).

## Generate editable Widget Blueprints (recommended)

1. Stop PIE, select the placed BP_Arena in Arena.umap, and expand Arena Menu in Details.
2. Click Generate Menu Widget Blueprints. This editor-only action creates starter assets under /Game/UI/Generated: WBP_MainMenu, WBP_MatchSetup and WBP_MatchResult. Each contains actual editable Designer controls with the required names, types and Is Variable flags. The runtime fallback uses the same layout builders.
3. Compatible generated classes are assigned to empty menu class slots on the selected actor. Existing assets and existing assigned classes are not overwritten. If a class was already assigned, keep it or manually choose the generated alternative. Use Save All to persist the new assets and actor settings.
4. Open the assets in Designer and change layout, styling or captions without renaming bound controls. No event wiring is necessary. If creation or compilation fails, inspect Output Log and Compiler Results. The generator does not run during PIE or packaged play. Existing native fallback remains available by leaving the corresponding class unset.

### Manual alternative / binding reference

Create Widget Blueprints via Pick Parent Class (All Classes if necessary). Choose ArenaMainMenu, ArenaMatchSetupMenu and ArenaMatchResultMenu respectively. In Designer, give controls the following exact names (mark Is Variable). Required BindWidget controls must exist with compatible types; no graph bindings are needed.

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

Set button captions by placing Text children; C++ populates dropdown options, validates selection, disables Start on duplicate roles, manages menu visibility, disables placeholders and wires click handlers. Do not add duplicate OnClicked or OnSelectionChanged graph handlers. In the placed BP_Arena (or Class Defaults) set Arena Menu > Main Menu Class, Match Setup Menu Class and Match Result Menu Class to your three Widget Blueprints. Do not manually create/add the same widgets to the viewport. AArena retains the widgets for the session, so returning to setup preserves selection. The floor remains level-owned. Native setup reserves the right 30% for controls; old custom setup WBP assets are preserved but not used unless Use Custom Setup Layout With Preview is enabled on AArena. Before enabling it, move the custom controls into the right 30% safe area.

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

Start Game renders authored geometry and both selected roles before starting.
Changing the map replaces preview geometry, changing one role replaces only
that robot, and changing a controller or recording preference does not
rebuild the scene. No Core match, model inference, random-box placement or
match seed is created by preview. Start uses the authoritative reset and
rebuilds the actual scene. Drop animations are not included yet.

The native setup and sandbox use the same fixed orthographic left safe area
with the maximum 1700 x 1500 cm outside-wall footprint. PvP and PvC running
and countdown use the centered fixed overhead profile (84% screen width,
72% height); both reset to it before the 3-second resume countdown. PvC
uses the existing P0 human policy; no fog of war/follow camera in this slice.
CvC and replay may navigate during countdown, running and pause, regardless
of recorded live controllers. The initial spectator view is overhead.
Camera framing depends on viewport size, not selected map. Cross-page
transitions and reset are cuts for now.

- Esc during a production running match pauses; Esc again or Continue
  resumes. In PIE, Editor may intercept Esc to end the session; use
  Standalone for the keyboard test or invoke PauseMatch/ResumeMatch in BP.
- Paused controls: Continue and Exit match. Exit discards unfinished
  recordings; live returns to setup, playback returns to replay library.
- Free camera: WASD pan/move; 1 resets overhead; 2 selects perspective;
  Q/E zoom out/in in overhead or descend/ascend in perspective; arrows
  or hold RMB and move mouse to look in perspective. Spectator Speed Cm
  is editable on Arena. Click/focus the game viewport if UI captured keys.
- No camera controls during running/countdown with a human participant.
  Core inputs are unchanged. Resume of human games holds the same snapshot
  for three seconds; CvC/replay resume directly without changing camera.
  Debug direct starts retain the previous debug camera and controls.

## Validation checklist

- Native and custom menus: start at main menu without a snapshot; exit works; both libraries accessible; Back returns to main.
- All modes: correct controller mapping, PvC human always slot 0, reject same role, change selections repeatedly, start once.
- Countdown: tick zero, HP and match clock unchanged through GO; no old delta or input advances the GO frame; R restarts only at Finished in production; inline Debug retains R during Running.
- Preview: switch maps and roles, check no random boxes and no camera shift, back clears preview; test setup panel at 16:9 and 4:3.
- Camera: try controls in all modes, pause/continue human games, verify fixed framing before countdown and unchanged tick/HP, spectator position retained on CvC/replay resume.
- Result: terminal snapshot remains available; result menu appears automatically with correct winner/draw. Restart button and R reset and count down; Exit Match clears scene and preserves choices. Start another match and verify no duplicate menus.
- Generator: create three assets with one click, check Designer names and class assignments, Save All, reopen and test. Click again and confirm no existing layout/class is overwritten.
- Debug: disable menus, auto-start and existing keyboard/controller/debug controls continue to work.
- Run Unreal Editor automation `RLOOP.Arena.MenuLayout`, `RLOOP.Arena.ProductionMatchSetup`, `RLOOP.Arena.ProductionCountdown`, `RLOOP.Arena.MatchCameraFrame`, `RLOOP.Arena.MatchLifecycle` and `RLOOP.Arena.BlueprintPresentationAPI`. Headless Core is unchanged. Actual UMG rendering and packaged runtime should be tested locally.

## Result menu troubleshooting

The result menu is attached to the viewport only after the terminal Blueprint callback completes (Z-order 100), rather than pre-attached at startup. The Arena reattaches it if removed while Finished, and detaches it on restart or exit. Avoid Remove All Widgets in HUD graphs; remove only the HUD instance you own. Check Arena Menu > Enable Game Menus and leave Match Result Menu Class unset to isolate custom WBP layout problems. In Output Log search for "Arena result menu:" (state, result, widget class, inViewport). If no line appears, inspect GetMatchState / GetMatchResult on the active Arena: a visual death is not necessarily a committed Core result. If inViewport=1 but the menu is invisible, inspect custom layout visibility and other viewport layers. Use a full Development Editor rebuild after pulling.
