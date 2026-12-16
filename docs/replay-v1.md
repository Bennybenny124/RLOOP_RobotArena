# ReplayV1 — Core configuration foundation (#75)

The canonical design is [spec §1.13](spec.md#113-replay-與模型交付). This slice defines the
in-memory values in `CoreReplay.h`; it is not yet a file reader, recorder or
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
uint64 seed and verify the tick-zero state. Digest encoding and the numeric
compatibility contract remain codec work; the digest strings in the in-memory
types are placeholders until that implementation. Controller strings are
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
repository's normal headless CMake commands. JSONL parsing, digests,
malformed file bounds, recorder and playback verification are not covered by
this slice.
