# Playable match flow (UE5.6)

## Run the native fallback

1. Build the Development Editor target with the editor closed (new reflected classes and UMG module dependency require a full build rather than relying on Live Coding).
2. Open Content/Arena.umap. Select its BP_Arena actor. In Arena Menu enable Enable Game Menus; leave all Arena Menu class slots unset to use the native fallback layouts. Keep Local PvP enabled for automatic advancement. Retain the existing visual theme and camera settings.
3. Play in Editor or Standalone. Start Game opens setup; Manage Replays and Manage Maps open their native libraries (see [map library](map-library.md) and [replay guide](ue5-replay.md)); + New Map opens the fixed overhead 3D sandbox. Exit Game uses QuitGame (in PIE it ends the play session).
4. Choose a catalog map, mode and two different roles. PvP = both keyboard, PvC = Player0 keyboard and Player1 computer, CvC = both computer. Teacher selection is role-derived; computer slots also support compatible AI models. Start initializes the selected map and inline abilities, hides the menus and runs a three-second countdown. There is no built-in countdown label or pause hint. The HUD can read the remaining countdown from Arena.

## Generate editable Widget Blueprints (recommended)

1. Stop PIE, select the placed BP_Arena in Arena.umap, and expand Arena Menu in Details.
2. Click **Generate Menu Widget Blueprints**. The editor creates nine editable menu and row templates plus an empty `WBP_HUD` under `/Game/UI/Generated/PolishV2`. Existing assets stay intact.
3. The generator fills empty menu and row class slots on this actor. The empty HUD template is never assigned. For each slot already pointing at an older layout, choose the corresponding PolishV2 class to use the new layout. Follow the HUD steps below to keep the existing gameplay widget. Choose **Save All**.
4. In Designer, move, nest or style the controls and edit static text. Keep the bound names, compatible types and **Is Variable**. C++ connects the button events. For selector options, win/draw text, tool names and confirmation captions use **Class Defaults → Menu → Captions**. Data such as map names comes from the catalog.
5. Running the generator again checks the bindings and preserves existing layouts. If a binding fails, use Output Log to find the class, field and expected type, then correct the control and compile the WBP. Check Compiler Results for Blueprint errors.

### Templates and bindings

| WBP suffix | Native parent | Bound controls |
| --- | --- | --- |
| MainMenu | ArenaMainMenu | StartGameButton, ManageReplaysButton, ManageMapsButton, ExitGameButton |
| MatchSetup | ArenaMatchSetupMenu | Four selectors below, Player0ComputerComboBox, Player1ComputerComboBox, RecordMatchCheckBox, StartMatchButton, BackButton |
| ReplayLibrary | ArenaReplayMenu | Entries, WatchButton, DeleteButton, DeleteButtonText, RefreshButton, BackButton |
| MapLibrary | ArenaMapMenu | Entries, Details, NewMapButton, DeleteButton, DeleteButtonText, RefreshButton, BackButton |
| ReplayEntry and MapEntry | ArenaLibraryEntry | EntryButton, Thumbnail, EntryText, EntryDetailText |
| Sandbox | ArenaSandboxMenu | MapName, Width, Height, Tool, RandomCount, Status, ResizeButton, ResizeButtonText, ApplyRandomButton, SaveButton, CancelButton |
| HUD | ArenaHUD | Empty. No root, required controls or events. |
| PauseMenu | ArenaPauseMenu | ContinueButton, QuitButton |
| MatchResult | ArenaMatchResultMenu | ResultText, ReplaySaveText, RestartButton, ExitMatchButton |

Each setup selector has three independently editable controls in a horizontal row.

| Field | Previous button | Value TextBlock | Next button |
| --- | --- | --- | --- |
| Map | MapPrevButton | MapValueText | MapNextButton |
| Game Mode | ModePrevButton | ModeValueText | ModeNextButton |
| First role | Player0RolePrevButton | Player0RoleValueText | Player0RoleNextButton |
| Second role | Player1RolePrevButton | Player1RoleValueText | Player1RoleNextButton |

Selectors wrap in both directions. Map shows the name only and remembers the ID. With fewer than two maps the map arrows are disabled. The four complete selectors are needed at runtime. Older setup assets without them use the native setup until the new class is assigned. Computer controls remain optional ComboBoxString widgets, shown only for computer slots. RecordMatchCheckBox is optional and defaults to checked. Invalid setup choices such as duplicate roles or missing AI disable Start. The setup has no separate status or error labels. Catalog, preview and start failures go to Output Log.

Entries is an empty VerticalBox inside each library ScrollBox. Keep NewMapButton outside Entries. Arena inserts a row for each record using Replay Entry Class or Map Entry Class. Each row has a Thumbnail SizeBox and two independent TextBlocks. EntryText shows the replay filename stem or map name. EntryDetailText shows the outcome or map dimensions. Only built-in maps have a suffix. Map Details also shows any reason deletion is blocked.

Both libraries keep Delete visible. Replay also keeps Watch visible. With no selection these actions are disabled. An unavailable replay can be deleted but not watched. Map deletion requires a fresh eligibility check. The first click sets DeleteButtonText to `Confirm Deletion` by default. The next click deletes only the same record. Selecting a row again, refreshing, leaving the library or starting another action cancels confirmation and restores the Designer caption. General errors go to Output Log.

In Sandbox, MapName and RandomCount are EditableTextBox controls. Width, Height and Tool are ComboBoxString controls. Keep HitSurface over the left 75% and ToolPanel over the right 25% of the viewport. The camera centers the grid in the left region. At runtime, the canvas slot of the transparent HitSurface follows the same boundary, including in older templates. ResizeButtonText changes from its Designer caption to Clear + Resize when resizing would clear edits. All other names ending in Button use Button, and dynamic text uses TextBlock.

An empty menu or row slot uses its native fallback. AArena owns the menu instances and retains the setup selections. The floor stays level-owned. Setup has no camera-dependent placement requirement.

## Blueprint HUD and terminal navigation

The shipped HUD shows both players’ current and maximum HP and a central countdown or match clock. Controller labels and cooldowns are omitted.

BP_Arena owns the gameplay HUD. Keep its existing WBP_HUD creation and update graph. The generated empty HUD is an optional template only. Arena never creates, attaches, hides, or removes a gameplay HUD. Reparenting is optional. If you used the earlier Get Match HUD node, replace it with the reference saved from your BP Create Widget output.

1. Store the existing widget as HUDRef. Create it only if Is Valid fails. If the widget already exists, use Is In Viewport before adding it. Keep the HUD below the pause menu (Z 90) and results (Z 100).
2. On BP_Arena's OnMatchStateChanged event, pass NewState to a local function. Guard HUDRef with Is Valid and branch with Switch on EArenaMatchState. Call Set Visibility on HUDRef (Target is Widget).
3. For a display-only HUD, use Not Hit-Testable (Self & All Children) in Countdown, Running, Paused and Finished. Use Collapsed in Idle, Stopped and Error. Move Finished to the hidden group if the results should replace the HUD. Toggle only the countdown label when entering and leaving Countdown.
4. Call the same function with Get Match State after creating or reattaching the widget. A restart can replace the match without changing state. Keep health and timer updates on the same HUDRef. Avoid Remove All Widgets because it also removes menus.

Arena provides these Blueprint calls and events.

- OnMatchStateChanged reports transitions. OnVisualSceneReady runs for each visual generation, including restarts without a state change. Read Get Match State to initialize visibility in either case.
- TryGetRobotPresentationState(0/1): CurrentHP and MaxHP. Guard return value; progress = CurrentHP / MaxHP (guard zero).
- GetRemainingTimeSeconds(): simulation remaining seconds, frozen during countdown/terminal.
- GetCountdownRemainingSeconds(): display ceil of remaining countdown only during Countdown.
- GetMatchResult(): Player0Win, Player1Win or Draw at terminal.
- At the result screen, Restart or R starts the countdown again. Live matches reuse the setup and reroll random boxes when enabled. Replay restarts reuse the original seed and recorded actions.
- ExitMatchToSetup(): result/error button stops match and returns to the retained setup; it does not exit the application. Do not invoke lifecycle mutation from OnMatchStateChanged or other Arena lifecycle callbacks. Button clicks after callbacks are safe.

Finished keeps the final snapshot and shows Player 1 Wins, Player 2 Wins or Draw above the gameplay HUD. ReplaySaveText shows Replay Saved only after successful publication. Recording or save failures retain the diagnostic. Replay verification success is logged. Restart and Exit Match use Game And UI input with the cursor enabled. Exit returns to setup for a live match and to the replay library for playback. Disabling Enable Game Menus restores the automatic Debug path.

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
- Check that exactly one HUD appears in live play and replay. Pause and finish with the final values visible. Restart and exit each mode and check for stale widgets or stale save messages.
- Generate all ten assets. Check Designer bindings and assignments, save, reopen, and generate again to confirm existing edits survive. Test native classes and generated templates. Verify both library entry classes, selection after refresh, delete confirmation, and sandbox resizing.
- Cycle every selector in both directions, including wraparound. Test a single map, two maps with the same displayed name, and a deleted selected map. Verify that invalid combinations disable Start without in-panel messages. Confirm the replay library shows no extra selection line.
- Debug: disable menus, auto-start and existing keyboard/controller/debug controls continue to work.
- Run Unreal Editor automation `RLOOP.Arena.MenuLayout`, `RLOOP.Arena.LibraryActions`, `RLOOP.Arena.DeleteConfirmation`, `RLOOP.Arena.SandboxCamera`, `RLOOP.Arena.ProductionMatchSetup`, `RLOOP.Arena.ProductionCountdown`, `RLOOP.Arena.MatchCameraFrame`, `RLOOP.Arena.MatchLifecycle` and `RLOOP.Arena.BlueprintPresentationAPI`. Headless Core is unchanged. Actual UMG rendering and packaged runtime should be tested locally.

## Result menu troubleshooting

The result menu is attached to the viewport only after the terminal Blueprint callback completes (Z-order 100), rather than pre-attached at startup. The Arena reattaches it if removed while Finished, and detaches it on restart or exit. Use Set Visibility on the BP-owned HUD reference only. Check Arena Menu > Enable Game Menus and leave Match Result Menu Class unset to isolate custom WBP layout problems. In Output Log search for "Arena result menu:" (state, result, widget class, inViewport). If no line appears, inspect GetMatchState / GetMatchResult on the active Arena: a visual death is not necessarily a committed Core result. If inViewport=1 but the menu is invisible, inspect custom layout visibility and other viewport layers. Use a full Development Editor rebuild after pulling.
