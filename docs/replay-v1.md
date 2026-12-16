# ReplayV1 — Core configuration and digests (#75)

The canonical design is [spec §1.13](spec.md#113-replay-與模型交付). This slice defines the
in-memory values in `CoreReplay.h` and digest helpers in `CoreReplayHash.h`; it is not yet a file reader, recorder or
playback implementation. No gameplay rules or existing Action/State/Event schemas change.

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
uint64 seed and verify the tick-zero state. Digest encoding is defined below; attaching and validating the digests in
files remains codec work. Controller strings are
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
repository's normal headless CMake commands. JSONL parsing, malformed file bounds, recorder and playback verification are not covered by
this slice.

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
