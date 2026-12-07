# Observation v1

Observation v1 is the only input an agent sees. It is produced by one deterministic, side-effect-free C++ function, `buildObservation(state, config, player, out)` in `CoreObservation.h/.cpp` (also `CoreArena::observe(player, out)`). Python training, UE5 inference and tests must obtain observations only through it; no other implementation exists or is allowed. The Core stays headless: no UE, Python or third-party dependencies, no RNG, no reward.

Schema version: 1 (`ObservationV1::schemaVersion`). `observationSpec()` returns the version, probe shape and spacing, vector size, ordered field names and a 64-bit FNV-1a fingerprint of those, for model metadata. Any change to the layout, field order, field definitions or normalization bumps the version. Current fingerprint: `0x99fe5f23592883b4`.

"self" is the observed player's robot and "opp" the other one. Computation is in `double`, converted to `float` at the end. Normalization uses only constants from `ArenaConfig` (no running statistics), so UE5 inference matches training.

## Inputs and failure

- `state`: a `WorldStateV3` snapshot. A terminal state is valid; it is the final observation.
- `config`: the `ArenaConfig` of the match (`robotTypes`, `tickRateHz`, `maxTicks`, `outOfCombatDelayMs`).
- Returns `false` and leaves `out` untouched for a not-started state, a player index above 1 or a robot type outside `config.robotTypes`.
- A zero denominator (for example `moveSpeed == 0`, which the config validation allows, or `outOfCombatDelayMs == 0`) yields 0 for that field.

## Probe

`probe` is `std::array<bool, 1250>`, one byte per cell, shape 2 x 25 x 25 with `index = channel*625 + row*25 + col`. Sampling point of column `i`, row `j` (`i, j` in -12..12, array index `i+12`, `j+12`) is `self.position + (50*i, 50*j)` cm. World +X is increasing column and world +Y is increasing row; nothing is flipped or rotated. `(0,0)` is the robot's own position (continuous, not snapped to a world grid). The probe extent (12.5 m x 12.5 m) nearly covers the 13 m x 11 m default arena; changing it bumps the schema version.

- Channel 0, movable cover: 1 if the point lies inside or on the boundary of any movable obstacle in the snapshot.
- Channel 1, fixed cover: 1 if the point lies outside the arena (`|x| > width/2` or `|y| > height/2`; the arena boundary counts as inside) or inside/on the boundary of any fixed obstacle.
- Robots are not drawn. Obstacles that moved are reflected because the live positions in the snapshot are used.

## Vector (16 floats)

| # | Name | Definition |
| --- | --- | --- |
| 0 | self_hp | `hp / maxHp` |
| 1 | self_cooldown | `cooldownTicks / ceil(cooldownMs * Hz / 1000)` (0 = ready) |
| 2 | self_recovery_wait | `max(0, 1 - quietTicks / ceil(outOfCombatDelayMs * Hz / 1000))` (1 = just fired or hit, 0 = recovering) |
| 3, 4 | self_vx, self_vy | `velocity / self moveSpeed` |
| 5 | opp_hp | as `self_hp` for the opponent |
| 6 | opp_cooldown | as `self_cooldown` for the opponent |
| 7 | opp_recovery_wait | as `self_recovery_wait` for the opponent |
| 8, 9 | opp_vx, opp_vy | `velocity / opp moveSpeed` |
| 10, 11 | rel_x, rel_y | `(opp.position - self.position) / self attackRange` |
| 12 | dist_over_own_range | `distance / self attackRange` |
| 13 | dist_over_opp_range | `distance / opp attackRange` |
| 14 | los_multiplier | `damageMultiplier(computeLineOfSight(self center, opp center))`; same value for both players |
| 15 | time_remaining | `(maxTicks - tick) / maxTicks` |

Expected ranges with the default configuration:

- Fields 0, 1, 2, 5, 6, 7, 14 and 15 are in [0, 1].
- Velocity fields are in about [-1, 1] (up to floating-point rounding). They are the realized velocity of the last tick (State V3): 0 when fully blocked, full intended tangent speed when sliding directly against an outer wall or fixed cover (before any push slowdown or dynamic contact limits), the constrained tangent at dynamic contacts, and the post-slowdown value when pushing a box.
- `dist_over_own_range` is at most about 5.7 (Tank), 8.5 (Scout) and 2.6 (Ranged), from the arena diagonal of about 1700 cm; `dist_over_opp_range` follows the same bound with the opponent's range. These bounds depend on the arena size and ranges in `ArenaConfig`.
- `rel_x`, `rel_y` are signed and bounded by the same distances.

## Line of sight

`los_multiplier` uses the shared `computeLineOfSight` and `damageMultiplier` in `CoreCombat`, the same geometry as `evaluateAttack`: closed segment/box intersection (tangency counts as cover), fixed cover gives 0, otherwise `0.25^n` for `n` movable covers. It ignores range. It is evaluated from the snapshot passed in ("if both robots stood still"), while combat evaluates after movement within the next tick; this difference is intentional. It is an observation-side approximation; actual damage keeps the integer micro-HP division.

## Not in the observation

Attack result codes and damage values stay in the step events, for reward computation in Python. Possible later additions (schema bump): own previous action, absolute arena position, frame stacking.

## Verification

`tests/test_observation.cpp` (CTest `observation`) covers every vector field for all role pairs and both player indices against an independent oracle, mirrored scenarios, probe alignment and boundaries against a brute-force oracle, `los_multiplier` against `evaluateAttack`, velocity cases (free, blocked, sliding, pushing), purity, determinism, invalid inputs, and a terminal state.
