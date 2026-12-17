# Local map catalog (schema v1)

The game uses one small, Git-tracked JSON file at `Maps/Maps.json` under the
project directory. The build stages it as a loose NonUFS file, not a cooked
asset. The file contains built-in and user-created maps, distinguished by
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
A packaged copy must be writable to create/delete maps; a newly extracted
playtest has its own catalog copy. Commit desired source-catalog changes to
Git explicitly; do not commit local replay files or catalog temporary files.

## Native menus and replay integration

Manage Maps opens a native scrollable library from the main menu, with map
name/type, dimensions, random count and a walls/fixed-cover-only thumbnail.
Selecting a row reveals Delete and its eligibility reason; actual deletion
requires confirmation and a fresh repository/reference check. The trailing
+ New Map slot is inactive until the sandbox editor is implemented. AArena's
CreateMap accepts a complete draft for that editor. The active map and all
built-in maps are protected. The repository itself scans ReplayV1 headers
in Saved/Replays by ID, even if their geometry digest no longer matches.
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
back to inline geometry. Existing custom WBP setup assets can bind optional
MapComboBox; a vertical parent of StartMatchButton can receive the fallback
combo, otherwise the entire native setup menu is used until the asset is
updated.

Map validation and the single-file rewrite both use Core's existing hash;
the emitted JSON is reread before replacement to reject precision loss.
No sandbox UI, camera policy, drop animations or preview changes are included.

Run `RLOOP.Arena.MapRepository` in UE5 Editor Automation. It uses a temporary
catalog, tests round-trip and uncertain-header deletion protection, verifies the default map hash
against Core and rejects invalid/corrupt data without overwriting the file.
Run RLOOP.Arena.ReplayLifecycle and RLOOP.Arena.MenuLayout as well. ReplayLifecycle uses an isolated catalog and replay directory and checks selection, cross-map playback, actual reference protection and deletion after the last replay is removed. Packaged write permissions and UE5 compilation still require local verification.
