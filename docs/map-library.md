# Local map catalog (schema v1)

The editor and the [Win64 Shipping game](../README.md#windows-shipping-build)
share the Git-tracked `Maps/Maps.json` beside the Play folder. Creating or
deleting a map in either changes that file. Only one process may write at a
time. Development packages keep their own loose NonUFS copy.
The file contains built-in and user-created maps, distinguished by
`builtIn`. The checked-in `default` entry matches the original Core MapConfig
(including obstacle order) so existing compatible default-map ReplayV1
recordings retain their digest. User-created maps have new lowercase GUID IDs.
No in-place update or overwrite API is provided.

## Format

`schemaVersion: 1`, `maps: [...]`. Each map contains a stable lowercase
`id`, display `name`, Boolean `builtIn`, `widthCm`, `heightCm`,
two `spawnPositions` as [x,y] arrays, `randomBoxCount`, and ordered
`obstacles` (integer id, Boolean movable, center and halfExtent vectors).
Controller choices, actual match roles, models, seeds, random-box positions
and robot ability settings are not stored. The repository reconstructs
FArenaMapConfig for existing callers, with canonical Ranged/Scout base roles
for the existing ReplayV1 original-map digest only; Match Setup overrides them.

The repository calculates the existing Core replayMapSha256, validates
authored geometry through Core with randomBoxCount temporarily zero, and
enforces the existing 100 cm visual grid, 80 cm box and presenter tile budget.
No match seed or random positions are chosen while listing maps. Actual reset
can still reject a seed-dependent random layout. The permanent floor must
cover the supported map dimensions.

List/read fails closed on malformed, unsupported, duplicate-ID, unknown v1
fields or missing catalogs rather than replacing them. Create and guarded Delete reload,
validate and replace the complete file via a same-directory temporary file
and filesystem rename; failed writes do not remove the previous catalog.
Single game-thread writer only; do not edit the file concurrently with the
game or run two writers. The application protects built-ins and immutable
identity, not arbitrary external edits to this Git-tracked file. Never change
an existing map's geometry/ID manually; create another entry instead.
The catalog and its directory must be writable to create or delete maps.
Back up any custom maps in an older package before replacing it. The game
does not import old copies. Review changes before committing the shared
catalog and leave replay files and temporary files untracked.

## Native menus and replay integration

Manage Maps shows a scrollable list of names, dimensions in cm and thumbnails
of walls and fixed cover. Only built-in names include a [Built-in] suffix.
Delete remains visible but disabled without a deletable selection.
The selected map's Details includes any reason deletion is blocked. Click
Delete once to change its label to `Confirm Deletion`. Click the same button
again to confirm after a fresh repository and reference check. Selecting a
row or refreshing cancels a pending deletion. The trailing + New Map button
opens the NEW MAP sandbox.

CreateMap accepts a complete draft and writes a new immutable entry. The active map and all
built-in maps are protected. The repository scans ReplayV1 headers in
the current runtime's Saved/Replays by ID, even if their geometry digest no
longer matches. Other users' or installations' replays are outside this check.
An invalid/unreadable header or directory enumeration failure blocks custom
deletion; remove the problem replay explicitly if it is no longer needed.
No cascade deletion, no unguarded delete API.

Start Game lists every map from the same catalog, with stable IDs behind the
display options. Its request carries MapId and AArena resolves the geometry
on Start (legacy direct Debug StartMatchWithConfig still uses inline config).
Recording captures that ID and the original Core digest; Watch resolves the
header's ID rather than the last selected map, verifies digest/config/actions,
and uses the existing match lifecycle. Replay rows use the same thumbnail
helper only for exact ID/digest matches. Map load errors do not silently fall
back to inline geometry. The map selector shows the name between two arrow buttons. After a catalog
refresh, selection follows the stable ID even when two maps share a name.
See the [setup and library binding guide](playable-match-flow.md) for
custom WBP layouts and the native fallback.

Map validation and the single-file rewrite both use Core's existing hash;
the emitted JSON is reread before replacement to reject precision loss.
## Sandbox mode

Production catalog geometry is limited to 900–1500 cm wide and 700–1300 cm
high, in 100 cm steps. These bounds apply to catalog loads and creates,
not headless Core or inline Debug. A map already outside the bounds must
be corrected by making a new identity; never alter a referenced map's
geometry or digest. The default map stays unchanged.

Manage Maps > + New Map opens a fresh empty 1300 x 1100 cm draft with
three random boxes and centered-cell spawn markers. The same level, permanent
floor and visual theme are used. The right-hand scrollable toolbar reserves
25% of the viewport. A separate fixed orthographic camera frames the global
maximum including the outside 100 cm walls within the left safe region.
It adjusts only on viewport-size changes, not draft changes; entry/exit
uses a camera cut and restores the previous view target on exit. The level
floor must cover at least 1500 x 1300 cm (1700 x 1500 cm with perimeter).
No map stores a camera transform. The safe area is exclusive to Sandbox;
other modes use authored perspective cameras or stock DefaultPawn navigation.
See [match flow](playable-match-flow.md#production-camera-setup-preview-and-pause).

- Apply size uses 100 cm increments. If obstacles or moved spawns exist, press
  Clear + Resize on the same button to clear them and reset spawn points.
- Fixed Cover draws one rectangular Core obstacle per drag. Release on the
  grid to commit a rectangle or outside it to cancel. The outline indicates
  validity. Each selected cell gets one 100 cm tile instance.
- Movable Box places one 80 cm box at the clicked cell center.
- P1 Spawn and P2 Spawn move the blue and red 50 cm markers for slots 0 and 1.
- Eraser removes the entire obstacle under the pointer.
  The perimeter is automatic and cannot be erased.
- Random Boxes (Not Previewed) accepts an integer. Apply it or save the map.
  No randomly generated objects or seed during editing.
- Save new map: validates geometry, count, grid, non-overlap, free area,
  name and applied size; writes a new GUID to the tracked JSON catalog.
  Invalid edits preserve the previous valid draft. Random placement can
  still fail for a particular seed at match start. Cancel discards the draft.
  Existing maps are never opened for editing.

The draft reuses FArenaMapRepository::ValidateDraft. Core validation uses
a temporary zero-random configuration only; the active match is not reset
or stepped. FArenaPresenter::BuildMapPreview shares the wall/cover path
without robot actors, with a separate preview instance and no live scene
callbacks. Slate draws the grid, markers, obstacle outlines and drag
selection (also available in packaged builds). Rebuild only after committed
geometry edits; cleanup on exit/EndPlay preserves the level floor. If
assets are missing, a preview error is shown and geometry outlines remain.
The gameplay setup preview reuses BuildMapPreview and SetPreviewRobot,
with unchanged map geometry retained on role switches. Map and robot previews
appear immediately. Starting a match places random boxes from the initial
simulation state and begins the [countdown](playable-match-flow.md)
without a drop animation.

### Manual acceptance

- Enter and cancel; no catalog write, match snapshot or controller tick.
- Resize minimum/maximum, odd/even grids, confirm clearing, and resize the
  window: all walls fit the left safe area and pointer/outline alignment
  holds. Check actual floor coverage and art.
- Drag both directions, overlap a spawn/cover (reject), release outside,
  click place a box, move a spawn, erase the whole fixed rectangle.
- Save, return to list, start a match on the new map, record/watch replay,
  verify deletion blocked until its replay is deleted, relaunch and reload.
- Repeat in standalone/packaged Win64; verify writable catalog, UI mouse
  capture, projection, camera restoration and no stale preview actors.


Run `RLOOP.Arena.MapRepository` in UE5 Editor Automation. It uses a temporary
catalog, tests round-trip and uncertain-header deletion protection, verifies the default map hash
against Core and rejects invalid/corrupt data without overwriting the file.
Run RLOOP.Arena.PlayDataPaths, RLOOP.Arena.SandboxDraft, RLOOP.Arena.SandboxCamera, RLOOP.Arena.SnapshotPresenter, RLOOP.Arena.ReplayLifecycle and RLOOP.Arena.MenuLayout as well. ReplayLifecycle uses an isolated catalog and replay directory and checks selection, cross-map playback, actual reference protection and deletion after the last replay is removed. Packaged write permissions and UE5 compilation still require local verification.
