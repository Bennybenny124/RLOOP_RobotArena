# ReplayV1 — Core configuration and digests (#75)

The canonical design is [spec §1.13](spec.md#113-replay-與模型交付). This slice defines the
in-memory values in `CoreReplay.h` and digest helpers in `CoreReplayHash.h`, plus the stream codec in `CoreReplayCodec.h`. The Core recorder and verifier are in `CoreReplaySession.h`; UE5 and RL integration are separate. No gameplay rules or existing Action/State/Event schemas change.

## Resolved configuration

`ReplayConfigV1` stores every current ArenaConfig field except the immutable
authored geometry (width, height and ordered obstacles). It explicitly includes
the two actual RobotConfig values (role and spawn) and randomBoxCount, even if
they equal the base MapConfig defaults. All role stats are captured, including
unused roles. No sampler parameters or RNG implementation are needed at playback.

`captureReplayConfig(originalMap, resolved, out)` refuses changed authored
geometry, including a different obstacle order. It does not mutate the original
map and leaves out unchanged on failure. A changed geometry requires a new map
reference. `resolveReplayConfig(verifiedMap, recorded)` copies the original map
and applies the complete per-match configuration. Neither helper validates a
map ID/hash or replaces CoreArena reset validation.

The full codec must verify the original map digest (including map defaults),
reconstruct the resolved config, verify its digest, reset with the recorded
uint64 seed and verify the tick-zero state. Digest encoding is defined below; the stream codec checks digest syntax, while actual map/config/state verification uses the replay verifier. Controller strings are
descriptive only; the role and spawn are stored exactly once in ReplayConfigV1.

## Versions and validation

Replay format version and Core compatibility version are separate: changes in
simulation semantics can break replay without changing state/action/event
layouts. `replayVersionsSupported` checks all five version identifiers, but
does not validate content. The new Core compatibility version starts at 1.
Future changes to any ArenaConfig field must update capture, reconstruction,
canonical serialization, compatibility review and regression tests together.

## Test

`ctest --test-dir build -R replay_config --output-on-failure` exercises
resolved settings, changed geometry rejection, tick-zero random-box generation
at the maximum uint64 seed, and version mismatches. Build first with the
repository's normal headless CMake commands. JSONL parsing and malformed file bounds are covered by replay_codec below; recorder and playback verification are covered by replay_session below.

## Canonical digest encoding v1

All digests are SHA-256, represented by 64 lowercase hex characters. They hash
canonical **binary values**, not JSON text, so JSON formatting, property order,
locale and number spelling do not affect a digest. These bytes are not a
second replay file format. Each digest starts with its ASCII domain followed
by one NUL byte (no length prefix). All numbers are fixed width, big-endian:
u32/u64 unsigned, i32/i64 two's complement, f64 exact IEEE-754 binary64 bits.
Both signed zeros are preserved; nonfinite values and unknown enums fail
with an empty digest. Variable arrays start with a u32 count; fixed-size
arrays do not. Array order is preserved, including authored/live obstacles
and events. Vec2 = x then y (both f64). IDs are u32. No struct padding,
native memory layout or JSON serialization is hashed.

Field order (notation below is normative for V1):

- **Obstacle:** id u32, type u32 (Fixed=0, Movable=1), center Vec2, halfExtent Vec2.
- **Map:** width f64, height f64, two slot RobotConfig values (role u32, spawn
  Vec2), randomBoxCount i32, obstacle array. Domain `rloop.map.v1`.
  Includes original map defaults; Map ID is resolved separately, not part
  of the digest. The same content can have the same digest under different IDs.
- **Resolved config:** full Map encoding without its domain (including actual
  roles, spawns and randomBoxCount), tickRateHz u32, maxTicks u64, three
  RobotTypeConfig values in Tank/Scout/Ranged order (maxHp i64, attackDamage
  i64, cooldownMs u32, attackRange f64, moveSpeed f64, regenPerSecond i64,
  halfExtent f64), pushSpeedMultiplier f64, boxSpeedCap f64,
  outOfCombatDelayMs u32. Domain `rloop.config.v1`.
- **WorldStateV3:** seed u64, tick u64, tickRateHz u32, maxTicks u64, width
  f64, height f64, two RobotStateV3 values (position Vec2, velocity Vec2,
  role u32, hp i64, maxHp i64, halfExtent f64, cooldownTicks u64,
  quietTicks u64, regenRemainder i64), live obstacle array, result u32.
  Domain `rloop.state.v1`. Applies to tick zero and each committed tick.
- **Events:** u32 count then each EventV2 (kind u32, player u32, from Vec2,
  to Vec2, result u32, resultCode u32, actualDamage i64, healed i64,
  obstacleId u32). Domain `rloop.events.v1`. Full ordered events remain in
  the replay; this digest is a helper for exact event verification.

Role codes Tank=0, Scout=1, Ranged=2. Result codes NotStarted=0, Running=1,
Player0Win=2, Player1Win=3, Draw=4. Event kind codes Moved=0, MatchEnded=1,
ObstacleMoved=2, Attack=3, Healed=4, MovementLimited=5. Attack result codes
None=0, OnCooldown=1, OutOfRange=2, Blocked=3, Reduced=4, Hit=5.

### Numerical compatibility

V1 uses **exact** digests, not epsilon comparison or rounding. Replay files
must round-trip finite doubles including negative zero and all 64-bit
integers losslessly. Identical digest inputs match regardless of locale or
host byte order. This is not a claim that different compilers/architectures,
floating-point modes or RNG/library implementations generate identical
states. Use the project's strict floating-point build settings and a
compatible Core build; a state/event mismatch is a replay verification
failure, even if visually imperceptible. Cross-platform compatibility is
only established for tested build pairs. A digest is not authentication;
semantic validation and input bounds still belong to the codec/Core.

`ctest --test-dir build -R replay_hash --output-on-failure` checks standard
SHA-256 vectors, independent Python struct.pack/hashlib golden digests,
field sensitivity, order, invalid values, signed zero and same-seed
config reconstruction/stepping. The golden default config/map fixtures
must be explicitly updated if defaults change (the digest format itself
need not change solely because balance defaults change).

## JSONL wire format

One UTF-8 JSON object per line, no BOM, comments, blank lines or trailing records.
Writer emits LF; reader also accepts CRLF and a missing final LF on a complete
last object. Object key order is immaterial; duplicate, missing and unknown
keys reject in V1. Arrays are ordered. All 64-bit integers (seed, ticks,
max_ticks, HP quantities) are canonical base-10 JSON strings; 32-bit integers
and enum codes are JSON integers. No leading zero, plus sign or negative zero
for integers. Finite binary64 values are JSON numbers written with max_digits10
in the classic locale (including negative zero). Strings use JSON escaping
and valid UTF-8; metadata strings are at most 1024 bytes and contain no control
characters. Enum codes are those in the digest contract.

Header keys: format ("rloop_replay"), format_version, core_version,
action_version, event_version, state_version, map ({id, sha256}), seed,
config, controllers, config_sha256, initial_state_sha256, result.

Config keys: tick_rate_hz, max_ticks, robot_types (three entries in role order:
max_hp, attack_damage, cooldown_ms, attack_range, move_speed, regen_per_second,
half_extent), push_speed_multiplier, box_speed_cap, out_of_combat_delay_ms,
robots (two objects with role and spawn [x,y]), random_box_count.
Controllers: two objects {kind, model_id, identity}; kind is nonempty,
the other strings may be empty and do not affect playback.
Result: {ticks, outcome, final_hp, max_hp}, HP arrays in player order,
outcome must be terminal.

Each following tick has {tick, actions, events, state_sha256}. Tick numbering
is 1..result.ticks, actions are two integers 0..17. Event objects contain
kind, player, from [x,y], to [x,y], result, result_code, actual_damage,
healed, obstacle_id (all fields required, even when zero/default).

Limits: 256 KiB per line excluding LF, 256 MiB input/output including line
terminators, 1,000,000 recorded ticks, 1024 events per tick, JSON nesting
depth at most 16. Reader does not reserve memory from untrusted tick count.
Header-only reading checks the first line only; full stream reading checks
exact tick count, ordering, shape, version, valid numeric ranges and digest
syntax. It does not verify simulation outcomes or resolve maps. The
writer validates header and tick structure but does not simulate, and may
leave a partial stream on I/O/size errors; repository must use atomic
publication of only successfully written, verified recordings. Use streams
with ordinary (non-throwing) error flags. Run replay_codec in CTest for
round-trip, signed-zero, uint64, metadata-only and malformed-file checks.

## Core recording and verification

ReplayRecorder is opt-in, and owns a recording, not an arena. After a successful
reset, begin(mapId, originalMap, resolvedConfig, controllers, initialSnapshot)
captures the exact config, computes both digests, and verifies tick zero with
one independent reset. Only recording-enabled matches pay this cost. Append
the actual submitted action pair and successful StepResultV3 once per
committed tick. It computes the state digest and copies ordered events.
Invalid/duplicate/extra steps invalidate the recording; cancel discards it.
Only a normally terminal step makes takeCompleted succeed. The owner must
cancel on stop, abort or error and never record playback. Structural and size
limits apply; writeReplay may reject a recording that exceeds file limits.
The recorder trusts the caller to supply the actual committed pair; full
headless verification detects divergence. It does not write files.

prepareReplay validates the header, map identity, map digest and reconstructed
config digest without changing the live arena. The caller resets its existing
CoreArena with that config and original seed and calls verifyReplayInitial.
For each recorded pair, call CoreArena::step once, then verifyReplayStep with
the returned committed result. The helper checks the tick, seed, exact ordered
events and state digest, and requires Running before the last tick and the
recorded terminal result/HP on the last tick. The owner must stop on a mismatch
and must not advance or consume an action during countdown/pause. It owns
the cursor and must not call step beyond the recorded length.
verifyReplay is the headless convenience that drives the same CoreArena API
and rejects missing or extra ticks, invalid reset, premature terminal, and
mismatches. No AI, Teacher, Python or second simulation implementation is used.
The UE5 adapter must use its existing arena and per-step helpers.

Run replay_session in CTest for a real completed match with non-default role
stats, spawns and random boxes, max uint64 seed, stream round-trip, altered
map/config/seed/action/event/state/result, incomplete/extra ticks, duplicate
append and cancellation. Bindings, training selection and UE5 integration are separate.

## File publication

`CoreReplayFiles.h` provides shared source/ordered-role filename generation and
`saveReplayFile`. It verifies the completed recording before writing, scans the
output directory (ASCII case-insensitive), uses max existing suffix + 1, writes
and closes a private staging file, then atomically publishes it by a same-volume
hard link that cannot replace an existing file. Collisions trigger a rescan.
Filesystems without hard-link support fail explicitly; no overwrite fallback.
Staging directories are cleaned on normal return; interrupted writes may leave
hidden staging directories which are not replay entries. This guarantees atomic
visibility, not power-loss durability. Use binary streams on Windows.
The full UE5 repository and reference index are separate (#76).

## UE5 integration

See [UE5 Replay verification](ue5-replay.md) for the inline-map adapter, native
library, Record Match setting, existing countdown/pause/restart flow and
Editor verification. The full map catalog and reference deletion guard are
not implemented on this branch.
