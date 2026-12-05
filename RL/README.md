# RL: Python bindings for training

`rloop_native` is a pybind11 module over the headless Core in `Source/RLOOP_RobotArena/`. It adds no gameplay rules and no observation code: every observation comes from the C++ `buildObservation` ([Observation v1](../docs/observation-v1.md)), and the Core keeps no random numbers and no reward. Reward, the Python training environment and the DQN live in later work. Unreal never compiles `RL/`.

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

Types: `Vec2`, `Obstacle` (`id`, `type`, `center`, `half_extent`), `RobotTypeConfig`, `RobotConfig`, `MapConfig`, `ArenaConfig` mirror the C++ structs with the same defaults, in `snake_case`. Hit points are integers in micro-HP (`rn.HP_SCALE` = 1,000,000 per HP), exactly as in the Core. `map.robots` (2 entries), `map.obstacles` and `robot_types` (3 entries) are live containers: indexing and `append` modify the config, and assigning a list replaces the contents (a robot list must have exactly 2 entries). The default map now has five obstacles; clear or replace `map.obstacles` before constructing a custom layout. `copy.deepcopy(config)` gives an independent copy.

`Arena` is a single match: `reset(seed, config)` (raises `ValueError` with the Core's `last_error` for an invalid config), `step(a0, a1)` (returns the Core `StepResult`; an out-of-range action gives `StepStatus.InvalidAction`, as in C++), `observe(player)` (copies: probe `bool [2,25,25]`, vec `float32 [16]`), `state()`.

`VecArena(n_envs, num_threads=1)`:

- `reset_envs(indices, seeds, configs)` is atomic: every config is validated first, and a bad one raises `ValueError` naming the env without touching any env. It also fills the observation buffers of the reset envs and zeroes their statistics. Duplicate or out-of-range indices raise `ValueError`.
- `step(actions, repeat=1)` takes an integer array `[n_envs, 2]`. It validates every action (0-17) and that every env was reset before stepping any env (`ValueError` / `RuntimeError`), so an error never leaves a partial step. Each action pair is held for up to `repeat` Core ticks and the loop stops early at a terminal result. Observations are built once after the last tick. The GIL is released while stepping, and envs are split over threads by a fixed contiguous partition, so results do not depend on `num_threads`. Stepping an already finished env changes nothing and reports `StepStatus.Terminal`.
- Both calls return the same `VecOutputs` object (also `vec.outputs`) whose attributes are read-only NumPy views of native buffers: no copy, overwritten by the next call (copy to keep a value):

| attribute | shape / dtype | meaning |
| --- | --- | --- |
| `probe` | `[N,2,2,25,25]` bool | env, player, channel, row, col |
| `vec` | `[N,2,16]` float32 | see `observation_spec()["vec_names"]` |
| `done`, `result`, `status`, `ticks` | `[N]` bool / int32 / int32 / int64 | finished flag, `MatchResult`, `StepStatus` of the last Core step in the call, absolute tick |
| `damage_dealt`, `damage_taken`, `healed` | `[N,2]` int64 | micro-HP accumulated over this call's ticks, by player |
| `attack_counts` | `[N,2,6]` int64 | attack events of this call by `AttackResult` (index 0 `None_` is never emitted) |

The statistics describe only the latest `step` (or are zero after a reset); the reward itself is defined by the Python environment. `observation_spec()` returns the observation version, shapes, dtypes, field names and fingerprint, and `action_spec()` the action version and encoding (`move_id * 2 + attack`, 18 values). Store the observation fingerprint and the `repeat` value with trained models.

The opponent slot stays an ordinary row of the action array. The C++ `TankTeacherController` is available through the headless `Controller` interface, but is not exposed through `rloop_native` yet; Python still supplies both actions and `VecArena` has no native teacher integration.

## Verification

- `RL/tests/test_bindings.py` (pytest): spec/shape/dtype checks, invalid config and action rejection without partial stepping, atomic reset, determinism for `N=1` vs `N=8` and `num_threads` 1/3/4, equality with the single `Arena`, early stop at terminal, view semantics, and the golden values below.
- Golden values: `RL/tests/golden/episode_v1.txt` is a scripted episode and `observation_v1.golden` the expected observations and event totals. The C++ CTest `observation_golden` replays the episode on the Core, and the Python test replays it through `VecArena`; both compare against the same file. After an intentional Observation change, regenerate with `test_observation_golden <episode> <golden> --update` and review the diff.
- `RL/tools/bench_throughput.py`: ticks per second with `repeat=6`, all six role combinations, 10 movable + 10 fixed obstacles.

## Core reference

Use `CoreArena::step(ActionsV2)` (two discrete values, each 0-17), `WorldStateV3`, `EventV2` and `StepResultV3` as described in [Core simulation v2](../docs/core-simulation-v2.md). Headless callers configure `ArenaConfig.map` and `ArenaConfig.robotTypes`; default role stats live in `CoreRobotConfig.h` and are provisional. Unreal Data Assets are editor-side only; export/import of edited values for training is not yet implemented. Replay serialization and training remain separate work.
