# RL: Python bindings and training environment

`rloop_native` is a pybind11 module over the headless Core in `Source/RLOOP_RobotArena/`. It adds no gameplay rules and no observation code: every observation comes from the C++ `buildObservation` ([Observation v1](../docs/observation-v1.md)), and the Core keeps no random numbers and no reward. The pure-Python package `rloop_rl` builds on it with the training environment, reward v0, baseline opponents and the match runner (see [Training environment](#training-environment-rloop_rl) and [Match runner](#match-runner)); the DQN trainer is separate work. Unreal never compiles `RL/`.

## Build

The module is optional (`RLOOP_BUILD_PYTHON`, default OFF), so the default headless build and CI stay free of third-party libraries. It needs CMake 3.16+, a C++17 compiler, Python 3.8+ with NumPy (for the tests) and pybind11 2.13+. pybind11 is taken from an installed copy (`find_package`) or, if none is found, downloaded at the pinned tag v2.13.6 with FetchContent. Offline, pass `-DFETCHCONTENT_SOURCE_DIR_PYBIND11=<path to a pybind11 checkout>`.

Linux:

```sh
cmake -S . -B build-python -DCMAKE_BUILD_TYPE=Release -DRLOOP_BUILD_PYTHON=ON
cmake --build build-python --target rloop_native
export RLOOP_NATIVE_DIR=$PWD/build-python/python   # contains rloop_native.<tag>.so
```

Windows (MSVC, Developer PowerShell; use the Python you will train with, e.g. via `-DPython_EXECUTABLE=...`):

```powershell
cmake -S . -B build-python -DRLOOP_BUILD_PYTHON=ON
cmake --build build-python --config Release --target rloop_native
$env:RLOOP_NATIVE_DIR = "$PWD\build-python\python"  # contains rloop_native.<tag>.pyd
```

Put that directory on `PYTHONPATH` (or `sys.path`) and `import rloop_native`. The module name is `rloop_native` (not `rloop_core`) so it cannot clash with the `rloop_core` static library that MSVC writes as `rloop_core.lib`. Python tests and benchmark:

```sh
python -m pytest RL/tests
python RL/tools/bench_throughput.py --envs 48 --threads 1
```

## Usage

```python
import numpy as np, rloop_native as rn

config = rn.ArenaConfig()                              # Core defaults
config.map.robots[1].type = rn.RobotType.Ranged        # roles and spawns per episode
config.map.obstacles.append(rn.Obstacle(1, rn.ObstacleType.Movable, rn.Vec2(0, 0), rn.Vec2(40, 40)))

vec = rn.VecArena(n_envs=8, num_threads=4)
out = vec.reset_envs(range(8), seeds=range(8), configs=[config] * 8)   # no auto-reset anywhere
out = vec.step(np.zeros((8, 2), dtype=np.int64), repeat=6)             # actions [N, 2], each 0-17
finished = np.flatnonzero(out.done)                                    # Python resets finished envs
if finished.size:
    vec.reset_envs(finished, [100 + i for i in finished], [config] * finished.size)
```

Types: `Vec2`, `Obstacle` (`id`, `type`, `center`, `half_extent`), `RobotTypeConfig`, `RobotConfig`, `MapConfig`, `ArenaConfig` mirror the C++ structs with the same defaults, in `snake_case`. Hit points are integers in micro-HP (`rn.HP_SCALE` = 1,000,000 per HP), exactly as in the Core. `map.robots` (2 entries), `map.obstacles` and `robot_types` (3 entries) are live containers: indexing and `append` modify the config, and assigning a list replaces the contents (a robot list must have exactly 2 entries). The default map has five authored obstacles and `map.random_box_count = 3` additional movable 80 cm boxes sampled by Core on each reset. Clear or replace `map.obstacles` before constructing a custom layout; set `map.random_box_count = 0` to disable random boxes (including for empty or historical golden maps). Same config and seed reproduce the layout; a reset fails if all boxes cannot be placed without overlap. `copy.deepcopy(config)` gives an independent copy.

`Arena` is a single match: `reset(seed, config)` (raises `ValueError` with the Core's `last_error` for an invalid config), `step(a0, a1)` (returns the Core `StepResult`; an out-of-range action gives `StepStatus.InvalidAction`, as in C++), `observe(player)` (copies: probe `bool [2,25,25]`, vec `float32 [16]`), `state()`.

`VecArena(n_envs, num_threads=1)`:

- `reset_envs(indices, seeds, configs, controllers=None)` is atomic: every config and controller entry is validated first, and a bad one raises `ValueError` naming the env without touching any env. It also fills the observation buffers of the reset envs and zeroes their statistics. Duplicate or out-of-range indices raise `ValueError`. `controllers` chooses who acts for each player until the env's next reset (see [Native teachers](#native-teachers)).
- `step(actions, repeat=1)` takes an integer array `[n_envs, 2]`. It validates every action (0-17) of an externally controlled player and that every env was reset before stepping any env (`ValueError` / `RuntimeError`), so an error never leaves a partial step. Each action pair is held for up to `repeat` Core ticks and the loop stops early at a terminal result. Observations are built once after the last tick. The GIL is released while stepping, and envs are split over threads by a fixed contiguous partition, so results do not depend on `num_threads`. Stepping an already finished env changes nothing and reports `StepStatus.Terminal`.
- Both calls return the same `VecOutputs` object (also `vec.outputs`) whose attributes are read-only NumPy views of native buffers: no copy, overwritten by the next call (copy to keep a value):

| attribute | shape / dtype | meaning |
| --- | --- | --- |
| `probe` | `[N,2,2,25,25]` bool | env, player, channel, row, col |
| `vec` | `[N,2,16]` float32 | see `observation_spec()["vec_names"]` |
| `done`, `result`, `status`, `ticks` | `[N]` bool / int32 / int32 / int64 | finished flag, `MatchResult`, `StepStatus` of the last Core step in the call, absolute tick |
| `damage_dealt`, `damage_taken`, `healed` | `[N,2]` int64 | micro-HP accumulated over this call's ticks, by player |
| `attack_counts` | `[N,2,6]` int64 | attack events of this call by `AttackResult` (index 0 `None_` is never emitted) |

The statistics describe only the latest `step` (or are zero after a reset); the reward itself is defined by the Python environment. `observation_spec()` returns the observation version, shapes, dtypes, field names and fingerprint, and `action_spec()` the action version and encoding (`move_id * 2 + attack`, 18 values). Store the observation fingerprint and the `repeat` value with trained models.

### Native teachers

The rule-based teachers (C++ `Controller`s on the full `WorldStateV3`) can control players inside `VecArena`:

```python
out = vec.reset_envs([0, 1], seeds=[0, 1], configs=[config, config],
                     controllers=[[None, "teacher"], ["teacher", "teacher"]])
out = vec.step(np.array([[4, -1], [-1, -1]]), repeat=6)   # teacher entries are ignored
```

- `controllers` is `None` (every player external, as before) or one `[player0, player1]` pair per index, each `None` (actions from `step`) or `"teacher"`. A teacher is built from that env's config for the role of that player (Tank, Scout or Ranged teacher) and replaces any previous controller of the env; resetting with `None` returns the env to external control.
- A teacher decides every tick inside the native loop, from the state before the tick, exactly like the C++ `stepControllers`; there is no Python call. It therefore reacts every tick while an external player holds its action for `repeat` ticks. Its entries in the `step` actions are ignored and not validated. Each env owns its own teacher instances, so results stay independent of `num_threads`.
- `rn.Teacher(config, player)` is the same controller for a single `Arena`: call `teacher.action(arena.state())` before every `arena.step`. The tests use it to replay `VecArena` matches tick by tick.
- The teachers are owned by the teacher workstream. Their cost per tick is far above a Core tick (tens to hundreds of microseconds), so a teacher opponent dominates training throughput. Only the Tank and Ranged teacher paths are tested here; the Scout teacher is wired in but not yet tested through `VecArena`.

## Training environment (`rloop_rl`)

`RL/rloop_rl/` needs only NumPy and `rloop_native`. Put both `RL/` and the module directory on `PYTHONPATH` (the pytest `conftest.py` does this).

```python
from rloop_rl import TrainEnv, ScenarioSampler, ChaseFireOpponent, RandomOpponent, RewardWeights

env = TrainEnv(n_envs=64, sampler=ScenarioSampler("ranged_vs_tank"), opponent=ChaseFireOpponent(),
               weights=RewardWeights(), repeat=6, num_threads=4, seed=0)
probe, vec = env.reset()                      # learner observations: bool [N,2,25,25], float32 [N,16]
learner = RandomOpponent(1)                   # any object with act(probe, vec) -> int64 [N]
probe, vec, reward, done, info = env.step(learner.act(probe, vec))
next_probe, next_vec = info["terminal_probe"], info["terminal_vec"]   # s' of this transition
```

- `ScenarioSampler(matchup, jitter_cm=30.0, learner_side=None, base_config=None)` turns an episode seed into an `ArenaConfig` and the learner side. `matchup` is `<learner role>_vs_<opponent role>` (`tank`, `scout`, `ranged`; different roles). The map, role stats and spawns come from `base_config` (Core defaults if omitted). The learner side (player 0 or 1) is drawn from the seed unless fixed. With `jitter_cm > 0` the spawns move by one offset `(dx, dy)` (each uniform in `[-jitter_cm, jitter_cm]`), mirrored about x = 0: player 0 by `(dx, dy)`, player 1 by `(-dx, dy)`; this needs mirror-image base spawns. On the default map 30 cm is the largest safe value (the spawns are 35 cm from the movable boxes at (∓300, 0)). Use `jitter_cm=0` for evaluation.
- `TrainEnv` steps `n_envs` matches with `VecArena`. The learner controls the sampled side of each env; `opponent` acts on its own Observation v1 from the same snapshot. Each action is held for `repeat` ticks. Finished envs are reset in Python right after the step with the next episode seed of that env (derived from `(seed, env index, episode count)`), so the observation returned for a `done` env is the first one of its next episode. `info` contains `terminal_probe` / `terminal_vec` (the learner's observation at the end of the step for every env, before any reset: the next state of the transition), `reward_terms` (float64 `[N]` per term), `joint_actions` (`[N,2]` sent to the Core), `learner_side`, and `episodes`: one record per finished episode with `env`, `episode`, `seed`, `learner_side`, `result` (`win`/`loss`/`draw` for the learner), `return`, `ticks`, final `learner_hp_frac`, `opponent_hp_frac`, `phi_end`, learner `damage_dealt` / `damage_taken` (micro-HP) and `shots` (counts by `AttackResult`).
- A timeout is a real terminal state (`time_remaining` is part of the observation); do not bootstrap past `done`.
- `opponent` may also be `NativeTeacher()`: the native teacher of the opponent's role then controls it inside `VecArena` (see [Native teachers](#native-teachers)), also after every auto-reset. Its entries in `info["joint_actions"]` are the placeholder `-1`.
- Baseline opponents (observation-only, for testing the pipeline, not the rule-based teachers): `RandomOpponent(seed)`, `ConstantOpponent(action)`, `ChaseFireOpponent()` (moves in the 8-way direction closest to the opponent, fires when `dist_over_own_range <= 1`, ignores cover; on the default map it gets stuck behind the central fixed pillar).

### Reward v0

Computed by `compute_reward` from the integer statistics of each `step` call, for the learner side ("self"):

```
r = w_hp   * [Δ(self_hp / self_max) − Δ(opp_hp / opp_max)]      every step
  + w_term * {+1 win, −1 loss, 0 draw}                          terminal step
  − w_wasted_shot * (learner OutOfRange + Blocked shots)
  − w_time                                                      every step
```

`RewardWeights` defaults: `hp=0.5`, `terminal=1.0`, `wasted_shot=0.0`, `time=0.0`. HP changes are `healed − damage_taken` per player, so healing counts on both sides (the opponent's regeneration is negative for the learner). The HP terms of an episode add up to `w_hp * phi_end` with `phi_end = self_hp/self_max − opp_hp/opp_max` at the end, which always has the sign of the result; the episode total `w_term * sign(phi_end) + w_hp * phi_end` therefore orders outcomes like the win rules. The wasted-shot and time penalties are switches that default to 0: a wasted shot already costs cooldown and resets the shooter's regeneration timer, and kiting or stalling while ahead is a legitimate way to win on time. There is no role-specific shaping. The weights are provisional; store them with trained models.

### Match runner

`run_matches` plays policy `a` (first role of `matchup`) against `b` (second role) and needs no reward:

```python
from rloop_rl import ChaseFireOpponent, RandomOpponent, run_matches

report = run_matches(ChaseFireOpponent(), RandomOpponent(1), "ranged_vs_tank", seeds=range(100),
                     jitter_cm=30.0, repeat=6, num_threads=4)
report.summary["win_rate"], report.summary["win_rate_ci95"]
```

- Every seed is played twice, with `a` as player 0 and as player 1, using `ScenarioSampler` with a fixed side, so both matches of a seed share the same mirrored spawn offset. All `2 * len(seeds)` matches run in one `VecArena` without auto-reset; each policy acts on its own observation of the same snapshot, and finished matches are not advanced any more. Policies are also called for rows of finished matches (those actions are ignored), so a stochastic policy draws the same number of values regardless of match length.
- Evaluation protocol: fixed seeds `0..K-1` with the training spawn jitter (30 cm), so every seed starts differently. The Core does not use the seed yet, so with `jitter_cm=0` deterministic policies replay the same two matches for every seed; those two exact-spawn matches are reported separately as canonical games.
- `report.records`: one dict per match, ordered `(seed, a_side=0), (seed, a_side=1), ...`, with `seed`, `a_side`, `spawns` (player order), `result` (`win`/`loss`/`draw` for `a`), `end` (`ko` if a robot reached 0 HP, else `timeout`), `ticks`, `phi_end` (`a` minus `b` final HP fraction, as in `TrainEnv`), and per player `a` / `b`: `hp_frac`, `hp`, `damage_dealt`, `healed` (micro-HP) and `attacks` (counts by `AttackResult` name).
- `report.summary`: `matches`, `win`/`loss`/`draw`, `win_rate` (draws count as non-wins) with a 95% Wilson interval `win_rate_ci95`, the same counts `by_a_side`, `end` counts, `phi_end` mean/std/min/max, `mean_ticks`, and per player `mean_damage_dealt_hp`, `mean_hp_frac`, `fired` (`Hit + Reduced + OutOfRange + Blocked`), `hit_rate` (`(Hit + Reduced) / fired`) and `wasted_rate` (`(OutOfRange + Blocked) / fired`); the rates are `None` when nothing was fired.

Either player may be `NativeTeacher()`, so `run_matches(NativeTeacher(), NativeTeacher(), "ranged_vs_tank", ...)` measures the Ranged teacher against the Tank teacher.

Command line (policy specs `random[:seed]`, `constant:<action>`, `chase_fire`, `teacher`):

```sh
RLOOP_NATIVE_DIR=$PWD/build-python/python python RL/tools/match.py --matchup ranged_vs_tank \
    --a chase_fire --b random --games 100 --threads 4 --json match.json
```

It prints the summary of the evaluation matches (seeds `--seed-offset .. +--games-1`) and, unless `--jitter-cm 0`, the two canonical exact-spawn matches. `--json` writes the arguments, the observation schema version and fingerprint, settings, summary, every record and the canonical report.

## Verification

- `RL/tests/test_bindings.py` (pytest): spec/shape/dtype checks, invalid config and action rejection without partial stepping, atomic reset, determinism for `N=1` vs `N=8` and `num_threads` 1/3/4, equality with the single `Arena`, early stop at terminal, view semantics, and the golden values below.
- Golden values: `RL/tests/golden/episode_v1.txt` is a scripted episode and `observation_v1.golden` the expected observations and event totals. The C++ CTest `observation_golden` replays the episode on the Core, and the Python test replays it through `VecArena`; both compare against the same file. After an intentional Observation change, regenerate with `test_observation_golden <episode> <golden> --update` and review the diff.
- `RL/tests/test_reward.py`, `test_scenarios.py`, `test_opponents.py`, `test_env.py` (pytest): every reward term on hand-built statistics, side-swap symmetry, episode totals and per-step HP terms against an independent `rn.Arena` replay (KO win, KO loss, timeout win); 1,000 jittered default-map configs pass Core validation and stay mirrored; observations and terminal observations equal an independent `rn.Arena` replay on the default and an empty map with the learner on both sides; auto-reset; identical trajectories for the same seed with `num_threads` 1 and 3.
- `RL/tests/test_match_runner.py` (pytest): every match record (result, ticks, HP, damage, healing, attack counts) equals an independent `rn.Arena` replay with the same policies, covering KO wins and losses, a timeout win with healing and blocked shots on the default map; identical reports for repeated runs and `num_threads` 1 and 3; both sides per seed with mirrored spawns; empty-map sanity (chasing Tank beats an idle Ranged, idle vs idle draws); summary arithmetic and the Wilson interval; invalid specs; a CLI run writing JSON.
- `RL/tests/test_teacher_slots.py` and the teacher cases in `test_env.py` / `test_match_runner.py` (pytest): `VecArena` matches with Tank and Ranged teachers (teacher vs teacher, teacher vs external on either side, default and empty map) equal a tick-by-tick `rn.Arena` + `rn.Teacher` replay in observations, results, ticks and per-call statistics; mixed teacher/external batches are identical for `num_threads` 1 and 3; re-resetting replaces controllers; invalid controller entries are rejected without changing any env; `TrainEnv` and `run_matches` with `NativeTeacher` match the same replays.
- `RL/tools/bench_throughput.py`: ticks per second with `repeat=6`, all six role combinations, 10 movable + 10 fixed obstacles.

## Core reference

Use `CoreArena::step(ActionsV2)` (two discrete values, each 0-17), `WorldStateV3`, `EventV2` and `StepResultV3` as described in [Core simulation v2](../docs/core-simulation-v2.md). Headless callers configure `ArenaConfig.map` and `ArenaConfig.robotTypes`; default role stats live in `CoreRobotConfig.h` and are provisional. Unreal Data Assets are editor-side only; export/import of edited values for training is not yet implemented. Replay serialization and the DQN trainer remain separate work.
