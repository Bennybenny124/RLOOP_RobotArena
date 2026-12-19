# RL: Python bindings and training environment

`rloop_native` is a pybind11 module over the headless Core in `Source/RLOOP_RobotArena/`. It adds no gameplay rules and no observation code: every observation comes from the C++ `buildObservation` ([Observation v1](../docs/observation-v1.md)), and the Core keeps no reward. Its only random draw, the layout of the random boxes (`map.random_box_count`), comes from the seed passed to `reset`, so seeds are chosen in Python. The pure-Python package `rloop_rl` builds on it with the training environment, reward v0, baseline opponents, the opponent pool and the match runner (see [Training environment](#training-environment-rloop_rl) and [Match runner](#match-runner)); its subpackage `rloop_rl.dqn` adds a PyTorch DQN trainer (see [DQN training](#dqn-training)). Unreal never compiles `RL/`.

## Build

The module is optional (`RLOOP_BUILD_PYTHON`, default OFF), so the default headless build and the Headless Core workflow stay free of third-party libraries. It needs CMake 3.16+, a C++17 compiler, Python 3.8+ with NumPy (for the tests) and pybind11 2.13+. pybind11 is taken from an installed copy (`find_package`) or, if none is found, downloaded at the pinned tag v2.13.6 with FetchContent. Offline, pass `-DFETCHCONTENT_SOURCE_DIR_PYBIND11=<path to a pybind11 checkout>`.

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

Put that directory on `PYTHONPATH` (or `sys.path`) and `import rloop_native`. The module name is `rloop_native` (not `rloop_core`) so it cannot clash with the `rloop_core` static library that MSVC writes as `rloop_core.lib`. Python tests and benchmark (`pip install -r RL/requirements.txt`; see [DQN training](#dqn-training) for installing PyTorch):

```sh
python -m pytest RL/tests
python RL/tools/bench_throughput.py --envs 48 --threads 1
```

CI: the "Python RL tests" workflow (`.github/workflows/python-rl.yml`) runs on pull requests and pushes to `main`. On Ubuntu with Python 3.12 it installs only NumPy and pytest, builds `rloop_native` (pybind11 from the pinned FetchContent tag), and runs `python -m pytest RL/tests -rs`; the torch-dependent DQN test files are reported as skipped. Windows is not covered.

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

`RL/rloop_rl/` needs only NumPy and `rloop_native`, except the `rloop_rl.dqn` subpackage, which also needs PyTorch and is not imported by `rloop_rl` itself. Put both `RL/` and the module directory on `PYTHONPATH` (the pytest `conftest.py` does this).

```python
from rloop_rl import TrainEnv, ScenarioSampler, ChaseFireOpponent, RandomOpponent, RewardWeights

env = TrainEnv(n_envs=64, sampler=ScenarioSampler("ranged_vs_tank"), opponent=ChaseFireOpponent(),
               weights=RewardWeights(), repeat=6, num_threads=4, seed=0)
probe, vec = env.reset()                      # learner observations: bool [N,2,25,25], float32 [N,16]
learner = RandomOpponent(1)                   # any object with act(probe, vec) -> int64 [N]
probe, vec, reward, done, info = env.step(learner.act(probe, vec))
next_probe, next_vec = info["terminal_probe"], info["terminal_vec"]   # s' of this transition
```

- `config_to_dict(config)` returns every `ArenaConfig` field as JSON-friendly values (role stats, map, obstacles, random box count, match length), for run configs and model metadata.
- `ScenarioSampler(matchup, jitter_cm=30.0, learner_side=None, base_config=None, spawn="fixed", min_spawn_distance_cm=300.0, random_spawn_prob=0.5)` turns an episode seed into an `ArenaConfig` and the learner side. `matchup` is `<learner role>_vs_<opponent role>` (`tank`, `scout`, `ranged`; different roles). The map, role stats and spawns come from `base_config` (Core defaults if omitted). The learner side (player 0 or 1) is drawn from the seed unless fixed. With `jitter_cm > 0` the spawns move by one offset `(dx, dy)` (each uniform in `[-jitter_cm, jitter_cm]`), mirrored about x = 0: player 0 by `(dx, dy)`, player 1 by `(-dx, dy)`; this needs mirror-image base spawns. On the default map 30 cm is the largest safe value (the spawns are 35 cm from the movable boxes at (∓300, 0)). Use `jitter_cm=0` for evaluation. With `spawn="random"` (default `"fixed"`) the base spawns and the jitter are ignored: both robots are placed uniformly inside the arena, at least 1 cm clear of every authored obstacle and at least `min_spawn_distance_cm` (default 300) apart, by rejection sampling from the seed (`ValueError` after 10,000 failed attempts); the Core keeps its seeded random boxes clear of the spawns. With `spawn="mixed"` each episode draws random spawns with probability `random_spawn_prob` and the jittered base spawns otherwise (the draw follows the learner side, so `"fixed"` and `"random"` sample exactly as without the mode).
- `TrainEnv` steps `n_envs` matches with `VecArena`. The learner controls the sampled side of each env; `opponent` acts on its own Observation v1 from the same snapshot. Each action is held for `repeat` ticks. Finished envs are reset in Python right after the step with the next episode seed of that env (derived from `(seed, env index, episode count)`), so the observation returned for a `done` env is the first one of its next episode. `info` contains `terminal_probe` / `terminal_vec` (the learner's observation at the end of the step for every env, before any reset: the next state of the transition), `reward_terms` (float64 `[N]` per term), `joint_actions` (`[N,2]` sent to the Core), `learner_side`, `opponent` (str `[N]`, the name of each env's opponent during the step), and `episodes`: one record per finished episode with `env`, `episode`, `seed`, `learner_side`, `opponent`, `result` (`win`/`loss`/`draw` for the learner), `return`, `ticks`, final `learner_hp_frac`, `opponent_hp_frac`, `phi_end`, learner `damage_dealt` / `damage_taken` (micro-HP) and `shots` (counts by `AttackResult`).
- A timeout is a real terminal state (`time_remaining` is part of the observation); do not bootstrap past `done`.
- `opponent` may also be `NativeTeacher()`: the native teacher of the opponent's role then controls it inside `VecArena` (see [Native teachers](#native-teachers)), also after every auto-reset. Its entries in `info["joint_actions"]` are the placeholder `-1`.
- `opponent` may also be an `OpponentPool` (see [Opponent pool](#opponent-pool)). A single opponent behaves as a one-entry pool named `opponent`.
- Baseline opponents (observation-only, for testing the pipeline, not the rule-based teachers): `RandomOpponent(seed)`, `ConstantOpponent(action)`, `ChaseFireOpponent()` (moves in the 8-way direction closest to the opponent, fires when `dist_over_own_range <= 1`, ignores cover; on the default map it gets stuck behind the central fixed pillar). ChaseFire is not used for training or evaluation any more: its path-finding is not mirror-symmetric, so it gets stuck far more often from one spawn side than from the other (#60, #61).

### Opponent pool

```python
from rloop_rl import OpponentPool, NativeTeacher, RandomOpponent, ConstantOpponent

pool = OpponentPool(
    {"teacher": NativeTeacher(), "random": RandomOpponent(1), "idle": ConstantOpponent(0)},
    [(0, {"teacher": 1, "random": 1, "idle": 1}),
     (1_000_000, {"teacher": 2, "random": 1, "idle": 1})])
env = TrainEnv(64, ScenarioSampler("ranged_vs_tank"), pool, num_threads=4)
```

- `opponents` maps names to a policy or `NativeTeacher()`; their order is the opponent index order. `schedule` is a list of `(from_decision, weights)` phases: the first starts at 0, later ones at strictly increasing learner-decision counts; missing names weigh 0 and weights are normalized.
- Opponents are allocated by **env slot**, not by episode. Each phase turns its weights into env counts by the largest-remainder method (left-over slots go to the largest remainders, ties to the earlier opponent; e.g. 50/20/15/15 % of 64 envs is 32/13/10/9). Since every env produces one transition per step whatever its episode length, the weights are the shares of collected transitions; per-episode weights would let long matches (an idle opponent can last 600 decisions, the Tank teacher ends one in about 55) dominate the buffer.
- Slots are interleaved: slot i goes to the opponent with the largest deficit `count * (i + 1) / n_envs − assigned`, so every prefix of the env indices holds each opponent in proportion. This spreads the expensive teacher envs over `VecArena`'s contiguous thread partition.
- `TrainEnv` counts learner decisions since `reset()` (`env.decisions`, `n_envs` per step; `env.phase` is the active phase). An env takes the opponent of its slot in the active phase whenever it resets, so a phase change applies to each env at its next reset. Each Python opponent is called once per step on its own rows only; teacher rows get their controllers at reset. Results stay deterministic and independent of `num_threads`. A stateful opponent such as `RandomOpponent` draws only for its own rows, so its values differ from a single-opponent run with the same seed.

### Reward v0

Computed by `compute_reward` from the integer statistics of each `step` call, for the learner side ("self"):

```
r = w_hp   * [Δ(self_hp / self_max) − Δ(opp_hp / opp_max)]      every step
  + w_term * {+1 win, −1 loss, 0 draw}                          terminal step
  − w_wasted_shot * (learner OutOfRange + Blocked shots)
  − w_time                                                      every step
  − w_draw   * {1 draw, 0 otherwise}                            terminal step
```

`RewardWeights` defaults: `hp=0.5`, `terminal=1.0`, `wasted_shot=0.0`, `time=0.0`, `draw=0.0`. HP changes are `healed − damage_taken` per player, so healing counts on both sides (the opponent's regeneration is negative for the learner). The HP terms of an episode add up to `w_hp * phi_end` with `phi_end = self_hp/self_max − opp_hp/opp_max` at the end, which always has the sign of the result; the episode total `w_term * sign(phi_end) + w_hp * phi_end` therefore orders outcomes like the win rules. The wasted-shot, time and draw penalties are switches that default to 0: a wasted shot already costs cooldown and resets the shooter's regeneration timer, and kiting or stalling while ahead is a legitimate way to win on time. The draw penalty applies to both sides of a draw (a timeout with equal HP fractions or a double KO) and pushes them to take a lead before the time runs out; `train_dqn.py` requires `0 <= w_draw < w_term`, so a draw still ends between every win and every loss. There is no role-specific shaping. The weights are provisional; store them with trained models.

### Match runner

`run_matches` plays policy `a` (first role of `matchup`) against `b` (second role) and needs no reward:

```python
from rloop_rl import ChaseFireOpponent, RandomOpponent, run_matches

report = run_matches(ChaseFireOpponent(), RandomOpponent(1), "ranged_vs_tank", seeds=range(100),
                     jitter_cm=30.0, repeat=6, num_threads=4)
report.summary["win_rate"], report.summary["win_rate_ci95"]
```

- Every seed is played twice, with `a` as player 0 and as player 1, using `ScenarioSampler` with a fixed side, so both matches of a seed share the same mirrored spawn offset. All `2 * len(seeds)` matches run in one `VecArena` without auto-reset; each policy acts on its own observation of the same snapshot, and finished matches are not advanced any more. Policies are also called for rows of finished matches (those actions are ignored), so a stochastic policy draws the same number of values regardless of match length.
- Evaluation protocol: fixed seeds `0..K-1` with the training spawn jitter (30 cm). The seed also sets the Core's random box layout, so every seed differs in spawn offset and boxes, and both matches of a seed share the same layout. The two exact-spawn matches of seed 0 (`jitter_cm=0`, with seed 0's random boxes) are reported separately as canonical games.
- `report.records`: one dict per match, ordered `(seed, a_side=0), (seed, a_side=1), ...`, with `seed`, `a_side`, `spawns` (player order), `result` (`win`/`loss`/`draw` for `a`), `end` (`ko` if a robot reached 0 HP, else `timeout`), `ticks`, `phi_end` (`a` minus `b` final HP fraction, as in `TrainEnv`), and per player `a` / `b`: `hp_frac`, `hp`, `damage_dealt`, `healed` (micro-HP) and `attacks` (counts by `AttackResult` name).
- `run_matches(..., record_actions=True)` adds `actions` to every record: one `[player 0, player 1]` action pair per decision the match lasted (`ceil(ticks / repeat)` rows), `-1` for a native teacher player. That is enough to replay the match exactly, including against a Random opponent whose numbers are drawn for the whole batch (see [Match traces](#match-traces)).
- `report.summary`: `matches`, `win`/`loss`/`draw`, `win_rate` (draws count as non-wins) with a 95% Wilson interval `win_rate_ci95`, the same counts `by_a_side`, `end` counts, `phi_end` mean/std/min/max, `mean_ticks`, and per player `mean_damage_dealt_hp`, `mean_hp_frac`, `fired` (`Hit + Reduced + OutOfRange + Blocked`), `hit_rate` (`(Hit + Reduced) / fired`) and `wasted_rate` (`(OutOfRange + Blocked) / fired`); the rates are `None` when nothing was fired.

Either player may be `NativeTeacher()`, so `run_matches(NativeTeacher(), NativeTeacher(), "ranged_vs_tank", ...)` measures the Ranged teacher against the Tank teacher.

Command line (policy specs `random[:seed]`, `constant:<action>`, `chase_fire`, `guard` (stays put and fires only when the opponent is within its range and not behind fixed cover, so unlike `constant:1` it regenerates between engagements), `teacher`, `dqn:<checkpoint.pt>`, `model:<registered name>`; see [Checkpoints](#checkpoints) and [Sharing models](#sharing-models)):

```sh
RLOOP_NATIVE_DIR=$PWD/build-python/python python RL/tools/match.py --matchup ranged_vs_tank \
    --a chase_fire --b random --games 100 --threads 4 --json match.json
```

It prints the summary of the evaluation matches (seeds `--seed-offset .. +--games-1`) and, unless `--jitter-cm 0`, the two canonical exact-spawn matches. `--json` writes the arguments, the observation schema version and fingerprint, settings, summary, every record and the canonical report.

### Match traces

`VecArena` reports no positions, so per-tick analysis replays recorded matches on a single `rn.Arena`. `rloop_rl.trace.trace_match(record, matchup, jitter_cm, repeat, base_config)` takes a record from `run_matches(..., record_actions=True)` (same matchup, jitter, repeat and base config), applies the recorded actions (native teachers decide every tick through `rn.Teacher`, as in `VecArena`) and checks the result, end, ticks, final HP, damage, healing and attack counts against the record; a difference raises `TraceMismatch`. A trace (`format` `rloop_trace`, `format_version` 1; an analysis output, not the replay format of `docs/spec.md` §1.13) holds the match facts and episode arena config, then per tick, indexed by player (`a_side` says which player is `a`):

- `position`, `velocity` (cm, cm/s), `hp` (micro-HP), `cooldown_ticks`, `los` (`los_multiplier` of each player's observation) and `boxes` (movable box centres, order of `movable_boxes`): `T + 1` rows, row 0 after reset and row `t` after tick `t`;
- `actions`: the `T` applied actions, teachers included; `attacks`: every attack event with `tick`, `player`, `result`, `damage`, `from` and `to`.

`save_trace` / `load_trace` write and read gzip JSON (`.json.gz`). `trace_metrics(trace)` gives per-match diagnostics for both players: `stuck_share` (ticks in runs of at least 30 consecutive ticks in which a move action was chosen but the robot moved less than 1 cm per tick), `los_share` (`los_multiplier > 0`), `in_range_los_share` (line of sight and the opponent within the player's own attack range), `shots` by result, `first_hit_tick`, `hp_frac_end`, and the `mean_distance`; shares are over the states before each tick.

```sh
export RLOOP_NATIVE_DIR=$PWD/build-python/python
.venv/bin/python RL/tools/trace_match.py --matchup tank_vs_ranged --a model:tank_vs_ranged_v1 --b teacher \
    --seeds 1000-1099 --threads 4 --side 0 --select loss --limit 5 --out runs/traces/tank_v1_vs_teacher
.venv/bin/python RL/tools/analyze_matches.py runs/traces/tank_v1_vs_teacher --out runs/traces/tank_v1_vs_teacher/analysis
```

`trace_match.py` plays all seeds like `match.py` (both sides, mirrored jitter) with actions recorded, then traces the matches selected by `--side` (side of `a`) and `--select` (`all`, `win`, `loss`, `draw` for `a`, or `ko`, `timeout`), at most `--limit`. It writes `<seed>_side<s>_<result>_<end>.json.gz`, a PNG per match (map with cover, boxes at start (dashed) and end, both paths shaded from light to dark over time, shots by result, start and end or KO position; HP of both, distance and `a`'s line of sight over time) and `index.json` (arguments, summary of all matches, traced files); `--no-plot` skips the plots. `analyze_matches.py` reads trace directories or files and writes `summary.json` (per-match metrics, means per group: all, each side of `a`, each side and result), `summary.md` (the group table, also printed), `heatmaps.png` (where `a` and `b` spent their ticks, per side of `a`) and a check of the random boxes at reset (how many start left and right of the mirror axis). Trace all matches (`--select all --no-plot`) before comparing groups. Plots need matplotlib (in `RL/requirements.txt`, not installed in CI; plot tests are skipped without it).

## DQN training

`rloop_rl.dqn` is a hand-written PyTorch DQN and `RL/tools/train_dqn.py` its command line. Only this subpackage and its tests need PyTorch; tests that need it are skipped when it is not installed.

### Install

Use a virtual environment with the same Python version that `rloop_native` was built for. Install PyTorch first, choosing the build for your hardware with the selector on pytorch.org: a CUDA build needs an NVIDIA driver whose CUDA version (top right of `nvidia-smi`) is at least the CUDA version of the wheel; the CPU build is enough for the tests and smoke runs. Then install the rest:

```sh
python3 -m venv .venv
.venv/bin/pip install torch --index-url https://download.pytorch.org/whl/<cuXYZ or cpu>
.venv/bin/pip install -r RL/requirements.txt
.venv/bin/python -c "import torch; print(torch.__version__, torch.cuda.is_available())"
```

`RL/requirements.txt` lists `numpy`, `pytest`, `torch` without a CUDA variant, and `huggingface_hub` (needed only to download or upload [shared models](#sharing-models)). On WSL2 the GPU driver is the Windows one; after updating it, restart WSL (`wsl --shutdown`) before using CUDA. `.venv/` and `runs/` are ignored by Git; keep checkpoints out of the repository.

### Algorithm and defaults

| part | default (option) |
| --- | --- |
| network | probe CNN: 3x3 conv 32 → conv 64 stride 2 → conv 64 stride 2 → 256; vec MLP 128 → 128; concatenation → 256 → 18 Q-values; ReLU. Dueling head off (`--dueling`) |
| target | Double DQN (`--no-double` for the vanilla max), n-step returns with n = 3 (`--n-step`), γ = 0.99 (`--gamma`) |
| optimization | Huber loss (δ = 1), Adam lr 1e-4, global gradient-norm clip 10, batch 256, hard target sync every 2,000 gradient steps |
| replay | uniform, 500,000 transitions (`--buffer-size`; about 230 MB with packed probes), learning starts after 50,000 stored transitions, one gradient step per env step (64 decisions) |
| collection | 64 envs on the Core default arena (including its seeded random boxes, a new layout every episode), `repeat` 6, spawn jitter 30 cm, ε-greedy with ε linear from 1.0 to 0.05 over the first 1,000,000 learner decisions; `--explore uniform` (default) draws any action, `--explore move` a random move that keeps the greedy attack bit |
| reward | reward v0 (`--w-hp 0.5 --w-terminal 1 --w-wasted-shot 0 --w-time 0 --w-draw 0`) |

`ReplayBuffer` assembles n-step transitions per env from `(obs, action, reward, done, info["terminal_*"])`: `reward = Σ γ^j r` over the window and `discount = γ^n`, or `discount = 0` when the episode ends inside the window. Every episode end, including a timeout, is terminal and never bootstrapped, and windows never cross an auto-reset. Probes are stored with `np.packbits`; the next observation is stored separately. Observation v1 already contains both robots' velocities, so frames are not stacked. Prioritized replay is not implemented. Offline ONNX export for registered releases is documented below.

Mirror augmentation (`--mirror`, off by default): the default arena is mirror-symmetric about x = 0 and Observation v1 is in world coordinates, so a situation on one spawn side and its mirror image on the other are different inputs to the network. With `--mirror`, every transition is also stored mirrored (`rloop_rl.mirror`: probe columns reversed, `self_vx`, `opp_vx` and `rel_x` negated, move directions NE↔NW, E↔W, SE↔SW swapped, attack bit, rewards and ends unchanged) in a second buffer stream per env, so n-step windows stay per stream. The mirror image of a transition is a transition of the mirrored world: a world stepped next to its mirror image gives exactly the mirrored observations and the same results (`test_mirror.py`). The random boxes of one seed are not mirrored, but their layout is balanced across seeds (#50), so mirrored transitions stay within the training distribution. Each decision then stores two transitions: to keep the buffer covering the same number of decisions and learning to start at the same decision, double `--buffer-size` and `--learning-starts`. Acting, evaluation and checkpoints are unchanged; `mirror` is recorded in `config.json` and the checkpoint metadata.

### Command line

```sh
export RLOOP_NATIVE_DIR=$PWD/build-python/python
.venv/bin/python RL/tools/train_dqn.py --name first_run --threads 4            # ranged_vs_tank, 5M decisions
.venv/bin/python RL/tools/train_dqn.py --name smoke --device cpu --decisions 1024 --envs 8 \
    --buffer-size 2000 --learning-starts 256 --batch-size 32 --eval-interval 512 \
    --eval-target-games 2 --eval-games 1                                       # quick check
```

Every setting above is an option (`--help`). Other options: `--matchup`, `--decisions`, `--seed` (seeds the envs, NumPy and torch), `--device` (`auto` picks CUDA when available), `--threads` (VecArena threads for training and evaluation), `--max-ticks` (override the Core match length), `--random-box-count` (override the Core's number of seeded random boxes; 0 disables them), `--spawn random` (training episodes start with both robots anywhere clear of obstacles and at least `--spawn-min-distance` cm apart, default 300) or `--spawn mixed` (random spawns in a `--spawn-random-prob` share of the episodes, default 0.5, the jittered fixed spawns otherwise); evaluation always uses the fixed spawns with `--jitter-cm`, `--opponent-stats NAME:FIELD=VALUE,...` (repeatable, once per opponent: overrides the opponent role's `attack_damage` in micro-HP or `cooldown_ms` in every training env and evaluation match against opponent `NAME`, e.g. a weaker copy of the teacher for a curriculum; recorded as `opponent_role_stats` in `config.json` and the checkpoint metadata), `--runs-root`, `--force` (reuse an existing run directory).

The opponent pool is given as policy specs and a schedule of env-slot shares (see [Opponent pool](#opponent-pool)). The defaults are:

```
--opponents teacher=teacher,random=random:1,idle=constant:0
--schedule  "0:teacher=1,random=1,idle=1;1000000:teacher=2,random=1,idle=1"
```

With 64 envs this is 22/21/21 env slots in phase 1 and 32/16/16 from 1M decisions. Before #61 the defaults also held ChaseFire (25% in phase 1, 20% in phase 2); `ranged_vs_tank_v1` was trained with them.

Phase 1 covers the ε decay: the weak opponents let the learner reach wins and the terminal +1 early and keep collection fast (a teacher env costs far more than a Python-opponent env). Phase 2 shifts toward the Tank teacher, the evaluation target, but keeps every opponent.

A frozen agent can join the pool as `dqn:<checkpoint.pt>` or as a registered `model:<name>` (see [Sharing models](#sharing-models)). Such opponents run on the training `--device`, a checkpoint trained with another `--repeat` is rejected, and their provenance is recorded (see [Outputs](#outputs)). A warning is printed on stderr when one was trained for another role than the opponent role of `--matchup`, records no arena config, or was trained in an arena that differs from this run's base config (role stats, map, random box count, match length); training still proceeds. The first `tank_vs_ranged` agent was trained against the frozen `ranged_vs_tank_v1` agent this way:

```sh
.venv/bin/python RL/tools/train_dqn.py --name tank_vs_ranged_v1 --matchup tank_vs_ranged --threads 4 \
    --opponents "ranged_v1=model:ranged_vs_tank_v1,teacher=teacher,chase_fire=chase_fire,random=random:1,idle=constant:0" \
    --schedule "0:ranged_v1=0.2,teacher=0.2,chase_fire=0.2,random=0.2,idle=0.2;1000000:ranged_v1=0.5,teacher=0.2,chase_fire=0.1,random=0.1,idle=0.1" \
    --eval-target ranged_v1
```

Here `teacher` is the Ranged teacher: a teacher slot always plays the opponent's role.

Exploration mode (`--explore`, default `uniform`): with `move`, an ε step replaces only the move of the greedy action and keeps its attack bit, so exploration never fires a shot the policy did not choose nor holds back one it chose. It draws the same random numbers as `uniform`. For a role with a long cooldown, uniform exploration fires about half of its random steps; a shot out of range spends the whole cooldown, so collected episodes then fall far below the greedy policy (the Scout's greedy win rate of 26/40 against a Tank teacher with a 1,200 ms cooldown dropped to 6/40 with uniform ε = 0.05 and stayed at 23/40 with `move`). `explore` is recorded in `config.json`.

Initial weights (`--init-from`, off by default): `--init-from dqn:<checkpoint.pt>` or `--init-from model:<name>` starts the online network from the weights of that checkpoint instead of a random network, for example to train a released agent further against new opponents. The checkpoint is resolved like a pool opponent (a `model:` checkpoint is downloaded and checked against its sha256) and must fit the current observation and action schemas, the network architecture (`--dueling`) and `--repeat`, or the run stops before its directory is created. A warning is printed when it was trained for another role than the learner role of `--matchup`, records no arena, or was trained in another arena. Only the weights are loaded: the target network starts as a copy of them, while the Adam optimizer, the replay buffer (`--learning-starts` applies as usual) and the ε schedule start fresh. The loaded network is also evaluated once at decision 0, before any training; that evaluation is logged and takes part in the `best.pt` selection, so `best.pt` stays at decision 0 when training never beats the starting point on the evaluation target. Resuming an interrupted run (optimizer state, buffer, decision counter) is not supported.

### Teacher demonstrations

`RL/tools/collect_demos.py` records the native teacher of the learner role (the first role of `--matchup`) against the opponents of `--opponents` (same policy specs and `--opponent-stats` as `train_dqn.py`), and `train_dqn.py --demos DIR` mixes these demonstrations into training in the manner of DQfD (Hester et al., 2018):

```sh
.venv/bin/python RL/tools/collect_demos.py --name scout_teacher --matchup scout_vs_tank --decisions 300000 \
    --opponents idle=constant:0,guard=guard,low=teacher,mid=teacher \
    --opponent-stats low:cooldown_ms=2100 --opponent-stats mid:cooldown_ms=1200 \
    --shares idle=0.1,guard=0.3,low=0.35,mid=0.25 --spawn mixed --spawn-min-distance 100
.venv/bin/python RL/tools/train_dqn.py --name with_demos --matchup scout_vs_tank --mirror \
    --demos runs/demos/scout_teacher --demo-pretrain 20000 ...
```

- Collection plays single `rn.Arena` matches. The teacher decides only every `--repeat` ticks (default 6) and holds its action in between, as a learner's decision is repeated, so every recorded action is one the network can take; the opponent plays as in `TrainEnv` (a native teacher every tick, a Python policy every `--repeat` ticks from its own observation). `--shares` splits `--decisions` between the opponents (largest remainder); episodes of an opponent are played until its share is reached. Episode k of the i-th opponent uses seed `episode_seed(--seed, i, k)` (default base 100000) with the sampler's side and `--spawn` settings. The output is `<runs-root>/demos/<name>/demos.npz` (learner observations, actions and per-decision reward terms) and `meta.json` (settings, schemas, the teacher's results per opponent).
- The reward is not fixed at collection: each decision stores the unweighted terms of reward v0 (`hp`, `terminal`, `wasted_shot`, `time`, `draw`), and a training run weights them with its own `--w-*` options.
- `--demos` refuses a set recorded for another matchup, `--repeat`, observation or action schema, before the run directory is created. The demonstrations become fixed n-step transitions (same n-step returns and episode-end handling as the replay buffer, mirror images with `--mirror`) in a separate buffer that is never overwritten. Each batch takes `round(--batch-size × --demo-ratio)` rows (default 0.25) from it and the rest from the replay buffer.
- Large-margin loss: on demonstration rows from episodes the teacher won, the loss adds `--demo-margin-weight` (default 1) × [max_a (Q(s, a) + `--demo-margin` × (a ≠ a_E)) − Q(s, a_E)], which pushes the teacher's action a_E ahead of every other action by the margin (default 0.1, about the value of one Scout hit with `w_hp` 0.5; DQfD's 0.8 is larger than most Q-value differences here). Lost and drawn demonstrations still feed the TD loss.
- `--demo-pretrain N` (default 0) runs N gradient steps on demonstrations only before the first env step, then evaluates (logged as a `pretrain` record followed by an evaluation at decision 0, which takes part in the `best.pt` selection).
- The set's path, sha256, size, per-opponent summary and the options are recorded as `demos` in `config.json` and the checkpoint metadata; train records then also hold `margin_loss_mean`.
- With `--repeat 6` the Scout teacher stays strong against slower Tanks but not against the default Tank teacher (seeds 1000-1024, both sides: 48/1/1 against a teacher with a 2.1 s cooldown, 42/8/0 at 1.2 s, 46/3/1 against `guard`, but 3/47/0 against the default teacher, which it plays at 23/26/1 when it decides every tick).

### Outputs

`runs/<name>/`:

- `config.json`: every option plus the resolved pool, network, learner and reward settings, `opponent_checkpoints` (for each `dqn:` or `model:` opponent: `spec`, `sha256` of the checkpoint, its `matchup`, `decisions` and `git_commit`, plus `path` for `dqn:` or the registry `model` name, repo and revision for `model:`), `init_from` (the same record for the `--init-from` checkpoint, or `null`), the base arena config (`arena`, from `config_to_dict`: role stats, map, obstacles, random box count, match length), observation schema version and fingerprint, action schema version, git commit, device and library versions.
- `metrics.jsonl`, one JSON object per line:
  - `"kind": "train"` every `--log-interval` decisions (10,000): `decisions`, `updates`, `epsilon`, pool `phase`, `buffer_size`, `target_syncs`, mean `loss`, `q_mean`, `grad_norm_mean` since the last record, `decisions_per_sec`, `elapsed`, and per opponent the training episodes finished since the last record (`episodes`, `return_mean`, `phi_end_mean`, `ticks_mean`, `win`/`loss`/`draw`, `win_rate`).
  - `"kind": "eval"` every `--eval-interval` decisions (100,000), at the end and, with `--init-from`, at decision 0: the greedy policy (ε = 0) through `run_matches` against fresh instances of every pool opponent, with the training jitter. The `--eval-target` opponent (default `teacher`) plays `--eval-target-games` seeds (50) × both sides plus the two canonical exact-spawn games of seed 0, with seed 0's random boxes (`canonical`); every other opponent plays `--eval-games` seeds (20) × both sides. Each opponent entry holds `matches`, `win`/`loss`/`draw`, `win_rate` with `win_rate_ci95`, `phi_end_mean`, `end`, `mean_ticks` and `by_a_side`; `best` marks a new best checkpoint.
- `last.pt`: written at every evaluation. `best.pt`: the checkpoint with the highest win rate against the evaluation target, ties broken by mean `phi_end`. With `--eval-select NAME=WEIGHT,...` (pool opponents with positive weights), it is instead the checkpoint with the highest weighted mean score rate (wins plus half the draws) over those opponents, ties broken by their weighted mean `phi_end`; each eval record then also holds `selection` (`score`, `phi_end_mean`). The opponents are evaluated as usual (`--eval-games` seeds, or `--eval-target-games` for the target), so the option adds no matches.

### Checkpoints

A checkpoint is `torch.save({"metadata": ..., "model": state_dict})`. The metadata holds `format` / `format_version`, `observation` (schema version and fingerprint), `action` (schema version and action count), `repeat`, `matchup`, `reward_weights`, `gamma`, `n_step`, `network` (the `NetworkConfig`), `decisions` trained and `git_commit` (`-dirty` if tracked files differed). Checkpoints written by `train_dqn.py` also hold `updates`, the `opponent_pool`, the `learner` settings, `opponent_checkpoints` (as in `config.json`), with `--init-from` the `init_from` record (as in `config.json`; `decisions` still counts only this run), and the base `arena` config. The arena config is recorded, not checked on load: Observation v1 does not change with role stats or random boxes, so a checkpoint trained on other balance or layouts still loads. `match.py` and `train_dqn.py` instead print a `warning:` line on stderr when a checkpoint player or opponent records no arena or one that differs from the arena it now plays in (the Core defaults for `match.py`, the base config for `train_dqn.py`), listing the differing fields (`rloop_rl.arena_differences`), and when it plays a role other than the one it was trained for.

`load_checkpoint(path, device="cpu", repeat=None, network=None)` loads with `weights_only=True` and raises `CheckpointError` (a `ValueError`) if the observation schema version or fingerprint, the action schema version or count, or the network's input/output sizes differ from the loaded `rloop_native`; if `repeat` or `network` is given and differs; or if the weights do not fit the stored network exactly.

```python
from rloop_rl import make_policy, run_matches
from rloop_rl.dqn import load_policy

policy = load_policy("runs/first_run/best.pt", device="cpu", repeat=6)   # greedy QPolicy
report = run_matches(policy, make_policy("teacher"), "ranged_vs_tank", seeds=range(50))
```

The match CLI accepts `dqn:<checkpoint.pt>` and rejects a checkpoint trained with another `--repeat`:

```sh
.venv/bin/python RL/tools/match.py --matchup ranged_vs_tank --a dqn:runs/first_run/best.pt --b teacher --games 50
```

A checkpoint plays the role it was trained for; pass it as the player of that role (`--a` for the first role of `--matchup`).

## Sharing models

Released agents are stored in the private Hugging Face model repo `ycchiu226/rloop-robotarena-agents` and listed in `RL/models.json`, which is in Git. Weights never enter the Git repository.

### Names and layout

- A released model is named `<learner>_vs_<opponent>_v<N>` with roles `tank`, `scout` or `ranged` (regex `^(tank|scout|ranged)_vs_(tank|scout|ranged)_v[1-9][0-9]*$`), for example `ranged_vs_tank_v1`. The matchup in the name must equal the checkpoint's `matchup`. `N` counts the released generations of that matchup; names are immutable, so new weights always get a new `N`.
- A training run meant for release uses the release name as its `--name` (`runs/<name>/`). Experiments use `exp_<anything>` and cannot be uploaded.
- In the Hugging Face repo, a model lives in `<matchup>/<name>/`: `best.pt`, `config.json`, `metrics.jsonl`, `eval/*.json` (held-out `match.py --json` results) and a generated model card `README.md` (training facts from the checkpoint metadata, including whether mirror augmentation was used and, for a run started with `--init-from`, the source checkpoint; the training opponent schedule; the evaluation at selection and the held-out results). The upload commit is tagged `<name>`.
- Each registry entry holds `repo`, `revision` (the 40-hex upload commit; tags can move, commits cannot), `path` (`<matchup>/<name>/best.pt`), `sha256` of `best.pt`, `matchup`, `decisions` and `git_commit` (the clean commit the agent was trained from). `RL/models.json` has `schema_version` 1.
- Finished leagues are archived outside the registry in `leagues/<pair>/<league>/` (for example `leagues/ranged_tank/league3/`): the whole league output directory as written by `league.py` (every generation's run directory with `best.pt`, `last.pt`, `config.json`, `metrics.jsonl` and traces, `models/`, `cross_play/`, `league.json`, `report.md`) plus its log `leagues/<pair>/<league>.log`. Archived generations have no release name and cannot be loaded with `model:<name>`; download one by its path at the pinned revision and use it as `dqn:<path>`.
- The eight generations of the league `league5` are released instead of archived: `ranged_vs_tank_v11`–`v14` are its Ranged generations 1, 3, 5 and 7, `tank_vs_ranged_v11`–`v14` its Tank generations 2, 4, 6 and 8 (v4–v10 are unused). `league5` repeats the `league3` settings with `--gamma 0.995 --explore move --w-draw 0.5` added to the training arguments of every generation, and was trained on `b3bc374`.

### Setup

The repo is private: downloading and uploading need a Hugging Face account with access to it. Log in once per machine; the token is stored in `~/.cache/huggingface/token`, outside the repository (the `HF_TOKEN` environment variable also works). Never put a token in the repository.

```sh
.venv/bin/pip install -r RL/requirements.txt    # includes huggingface_hub
.venv/bin/hf auth login                          # paste a fine-grained token; answer n to the git credential question
.venv/bin/hf auth whoami
```

### Using a registered model

`model:<name>` works wherever a policy spec is accepted (`match.py --a/--b`, `train_dqn.py --opponents`, `make_policy`). It downloads `best.pt` at the pinned revision into the Hugging Face cache (`~/.cache/huggingface/hub`, reused afterwards), checks its sha256 against the registry and then loads it like `dqn:<path>`, with the same metadata checks:

```sh
.venv/bin/python RL/tools/match.py --matchup ranged_vs_tank --a model:ranged_vs_tank_v1 --b teacher --games 50
```

`rloop_rl.model_registry` also offers `load_registry()`, `resolve(name)` (local path of the verified file) and the naming helpers; it needs no torch, and `huggingface_hub` only when a file is downloaded.

### Uploading a run

```sh
.venv/bin/python RL/tools/match.py --matchup ranged_vs_tank --a dqn:runs/ranged_vs_tank_v1/best.pt --b teacher \
    --games 100 --seed-offset 1000 --threads 4 --json runs/ranged_vs_tank_v1/heldout_best_vs_teacher.json
.venv/bin/python RL/tools/upload_model.py --run runs/ranged_vs_tank_v1 \
    --eval runs/ranged_vs_tank_v1/heldout_best_vs_teacher.json --dry-run      # check and list the files
.venv/bin/python RL/tools/upload_model.py --run runs/ranged_vs_tank_v1 \
    --eval runs/ranged_vs_tank_v1/heldout_best_vs_teacher.json
```

`upload_model.py` refuses a run whose directory name breaks the naming rule, is already in the registry or already in the repo (file or tag), lacks `best.pt`, `config.json` or `metrics.jsonl`, whose checkpoint does not load or has another matchup, or whose `git_commit` is `-dirty` or `unknown`. It then creates the repo if needed (private), uploads the files in one commit, writes the registry entry and tags the commit. Commit the `RL/models.json` change in a PR.

## Cross-play matrix and ratings

`RL/tools/cross_play.py` plays every entry of the first role of `--matchup` (default `tank_vs_ranged`: Tank rows) against every entry of the second role (Ranged columns) with `run_matches`, on the same held-out seeds (`--seeds`, default 1000–1099), each seed once from each side with the mirrored spawn jitter: 200 matches per pair by default. The entries of a role are:

- the registered models trained for that role against the other one (`RL/models.json`; `--registry` picks another file), downloaded and checked like `model:<name>`;
- the role's native teacher and `random:1`. `constant:0` (idle) is left out: it only loses and says nothing about strength.

`--include SPEC` adds an entry: `model:<name>` joins its role, `<role>=dqn:<path>` a checkpoint, a built-in spec both roles. `--exclude SPEC` removes one from both roles.

Entries on the tool's default exclusion list are left out unless `--include` names them; excluded entries and their reasons are listed in the outputs. Both are left out because their play depends strongly on the spawn side, which would distort the ratings of the other role (all ratings are fitted jointly):
- `tank_vs_ranged_v1` was trained before mirror augmentation, plays two very different strategies on the two spawn sides (#50) and was superseded by `tank_vs_ranged_v2`. `ranged_vs_tank_v1` also predates mirror augmentation but stays in: its side gap is moderate and it is the starting point of the Ranged line.
- ChaseFire (`chase_fire`): its path-finding is not mirror-symmetric, so it gets stuck far more often from one spawn side than from the other (32% against 69% of the ticks against `ranged_vs_tank_v3`, #60). It is no longer used as a training opponent either.

```sh
export RLOOP_NATIVE_DIR=$PWD/build-python/python
.venv/bin/python RL/tools/cross_play.py --threads 4 --out runs/cross_play/all
```

Each pair's result is cached as `runs/cross_play/cache/<key>.json` (`--cache`), so adding a model only plays the new pairs. The key is the sha256 of everything that decides the result:
- both players' identities: the checkpoint sha256, or the spec of a built-in policy;
- the matchup, seeds, jitter, repeat and the Core default arena config;
- the inference device and the torch version. DQN inference always runs on the CPU, like `match.py`: on a GPU, rounding differences can flip the greedy action where two Q-values are nearly equal (one match in 200 differed for `tank_vs_ranged_v2` against `ranged_vs_tank_v2`);
- the git object ids at `HEAD` of the code that decides a match: `Source/RLOOP_RobotArena` (Core and native teachers), `RL/bindings`, and the match runner, scenarios, built-in opponents, reward outcome and DQN network and policy modules.

If any of that code differs from `HEAD`, a warning is printed and the cache is neither read nor written. Rebuild `rloop_native` after pulling Core changes: the key follows the sources, not the compiled module.

Outputs in `--out`:
- `matrix.json` / `matrix.md`: per pair W/L/D, win rate of the row entry, mean `phi_end`, end types, mean ticks, results per side of the row entry and per-seed scores.
- `ratings.json` / `ratings.md`: Bradley–Terry ratings per role (`rloop_rl.rating`, NumPy only).
  - Model: P(row i beats column j) = σ(r_i − c_j), with a draw counted as half a win.
  - A weak Gaussian prior (standard deviation 3 log-odds units, about 520 Elo) keeps perfect records finite and anchors the mean of all entries.
  - Ratings are shown on the Elo scale (400 / ln 10 per unit, mean 1500), with 95% intervals by bootstrap over seeds (`--bootstrap`, 1,000 replicates). Both matches of a seed are resampled together, with the same draw for every pair.
  - Ratings compare entries of the same role only: the offset between the two roles also absorbs the balance of the roles themselves.

## League

`RL/tools/league.py` automates alternating training of the two roles of `--matchup` (default `tank_vs_ranged`) for `--generations` generations (default 4). Generation 0 is the latest registered model of each role (`--start ROLE=model:<name>|dqn:<path>` overrides it). With `--start ROLE=scratch`, generation 0 of that role is its native teacher, and the role's first generation trains from a random network (no `--init-from`) for `--scratch-decisions` (`N` for every role or `ROLE=N`, repeatable; default `--decisions`) with `--scratch-train-args` instead of `--train-args` when given; its pool follows the floors alone, since it has no results yet. `--role-train-args ROLE=ARGS` (once per role) appends options to every generation of that role, after `--train-args` or `--scratch-train-args`; `train_dqn.py` takes the last value of a repeated option, so the role's values win (for example `--role-train-args scout="--w-wasted-shot 0.01"` with `--w-wasted-shot 0.002` in `--train-args`). To leave the registered models out of the matrix and the pool, pass `--registry` a file with no models (`{"schema_version": 1, "models": {}}`). Options for every generation, such as `--spawn random` or reward weights, go through `--train-args`; each generation records the options it used (`train_args` in `league.json`). Generation 1 trains the role whose generation-0 model was trained from the older commit (`--first-role` overrides it); then the roles alternate. Each generation is one `train_dqn.py` run:
- fine-tuned from the previous generation of its role (`--init-from`), unless it is the first generation of a role started from scratch;
- with the recipe of the manual rounds: `--mirror`, a 1,000,000-transition buffer, learning from 100,000 transitions, seed 0, `--decisions` (default 5,000,000) over `--envs` (default 64) envs;
- with `best.pt` selected against the newest generation of the other role (`--eval-target`) and the older agents of that role (`--eval-select`, below);
- against an opponent pool set by prioritized fictitious self-play (`rloop_rl.league`, no torch).

The opponent pool of a generation is built from the latest cross-play matrix:
- The candidates are the other role's entries of the matrix: its registered models (minus the cross-play default exclusions), generation 0 and every league generation of that role, the teacher and `random:1`; plus idle (`constant:0`).
- The learner's starting point has a score rate p against each candidate in the matrix (a draw counts half). That candidate gets the weight (1 − p)², so opponents it still loses to get more of the pool. Idle is not in the matrix and gets no weight.
- Floors keep fixed minimum shares per kind of candidate, split evenly among the candidates of that kind: 0.3 for the newest generation of the other role, 0.15 for the other agents of that role together (registered models and older generations: history, `--history-floor`), 0.1 for the teacher, 0.05 each for random and idle. The other 0.35 is split by the normalized weights; if every weight is 0, it follows the floors instead.
- The history floor guards against forgetting. The score rates are those of the starting point, so without it an opponent the starting point beats gets almost no share, however much the learner forgets it during the generation. In the first league run (#64, without the floor), generation 4 kept only 1 of 64 env slots for `tank_vs_ranged_v3` and fell from 163/36/1 (generation 2) to 86/80/34 against it.
- Shares become env slots by the largest-remainder method, and candidates without a slot are left out. The trainer gets the slots as a one-phase `--schedule`, so it reproduces them exactly.

`best.pt` of a generation is selected by the weighted score rate (`--eval-select`) with weight 0.5 for the newest opponent and 0.5 shared evenly by the history agents in the pool (`--select-history-weight`), so a checkpoint that beats the newest opponent by forgetting older ones is not preferred. Without history agents in the pool, or with `--select-history-weight 0`, it is the win rate against the newest opponent. `--history-floor 0 --select-history-weight 0` reproduces the settings of that first run.

```sh
export RLOOP_NATIVE_DIR=$PWD/build-python/python
nohup .venv/bin/python RL/tools/league.py --name league1 --threads 4 > runs/league1.log 2>&1 &
```

Before each generation and after the last, `cross_play.py` runs in-process over the registered models plus every generation so far (`--seeds`, default 1000–1099; pairs that have been played before come from the cross-play cache, `--cache`). After each generation, `trace_match.py` and `analyze_matches.py` trace and analyze the new generation's matches against the newest opponent on the same seeds.

The league refuses to start with uncommitted changes to tracked files, so every generation records a clean training commit. Its state is saved after every generation: rerunning the same `--name` resumes after the last completed generation (a larger `--generations` extends the league), and other settings are refused. Nothing is uploaded: a generation worth keeping is released with `upload_model.py` from its run directory. `--train-args`, `--scratch-train-args` and `--role-train-args` pass extra `train_dqn.py` options (all are part of the settings; each generation records the options it was given). `--gen-decisions GEN=N` (repeatable) sets the decisions of single generations; it is not part of the settings, so it can be given when a league is extended, and the report lists the generations it changed.

Outputs in `<--root>/<--name>/` (default `runs/league/<name>/`):
- `gen_<NN>_<role>/`: the training run (`config.json`, `metrics.jsonl`, checkpoints), its `traces/` and `traces/analysis/summary.md`; `gen_<NN>_<role>.log` is the output of the training and trace tools.
- `models/<name>_g<NN>_<role>.pt`: a copy of each generation's `best.pt`; the file name is its label in the matrices.
- `cross_play/after_gen_<NN>/`: matrix and ratings after generation NN.
- `league.json`: settings, generation 0, and per generation its init source, eval target, `eval_select`, pool (p, floor, PFSP weight, share and env slots of every candidate), the evaluation of `best.pt` against the target and its selection score, checkpoint sha256, git commit and duration; the ratings after every generation.
- `report.md`: a generations table and the rating history of each role.

### Archived leagues

`RL/league_archives.json` (`schema_version` 1) records the archived leagues. Each entry holds `repo`, `revision` (the 40-hex upload commit), `path` and `log` in the Hugging Face repo, `matchup`, and per generation its `gen`, `label`, `role`, `decisions`, `init_from`, `path` of `best.pt` inside the archive, its `sha256`, the `git_commit` it was trained from and `equivalent_commit`, a commit in this repository's history with the same `RL/` and Core sources. They differ when the training branch was rebased before merging: `league3` was trained on the commits `0489ee6` (generations 1–6) and `ad20ddd` (generations 7–8) of a local branch that was later rebased; the rebased commits `d0f35da` and `81f09c3` differ from them only in Unreal presentation files.

## Verification

- `RL/tests/test_bindings.py` (pytest): spec/shape/dtype checks, invalid config and action rejection without partial stepping, atomic reset, determinism for `N=1` vs `N=8` and `num_threads` 1/3/4, equality with the single `Arena`, early stop at terminal, view semantics, and the golden values below.
- Golden values: `RL/tests/golden/episode_v1.txt` is a scripted episode and `observation_v1.golden` the expected observations and event totals. The C++ CTest `observation_golden` replays the episode on the Core, and the Python test replays it through `VecArena`; both compare against the same file. After an intentional Observation change, regenerate with `test_observation_golden <episode> <golden> --update` and review the diff.
- `RL/tests/test_reward.py`, `test_scenarios.py`, `test_opponents.py`, `test_env.py` (pytest): every reward term on hand-built statistics, the draw penalty only on finished draws (both sides, double KO included), side-swap symmetry, episode totals and per-step HP terms against an independent `rn.Arena` replay (KO win, KO loss, timeout win); 1,000 jittered default-map configs pass Core validation and stay mirrored; 500 random-spawn configs pass Core validation, start the robots at the sampled spawns, stay inside the arena, clear of the authored obstacles and at least 300 cm apart, vary per seed and repeat for the same seed; fixed spawns are unchanged by the option, which is validated; mixed spawns over 1,000 seeds are about half random and half jittered, pass Core validation, repeat for the same seed, follow `random_spawn_prob` 0 and 1, and need mirrored base spawns; `arena_differences` field paths; observations and terminal observations equal an independent `rn.Arena` replay on the default and an empty map with the learner on both sides; auto-reset; identical trajectories for the same seed with `num_threads` 1 and 3. `guard` stays put, fires only within its range with line of sight, almost never wastes a shot against the Scout teacher and heals between engagements, while `constant:1` wastes most shots and never heals.
- `RL/tests/test_match_runner.py` (pytest): every match record (result, ticks, HP, damage, healing, attack counts) equals an independent `rn.Arena` replay with the same policies, covering KO wins and losses, a timeout win with healing and blocked shots on the default map; identical reports for repeated runs and `num_threads` 1 and 3; both sides per seed with mirrored spawns; empty-map sanity (chasing Tank beats an idle Ranged, idle vs idle draws); summary arithmetic and the Wilson interval; invalid specs; a CLI run writing JSON.
- `RL/tests/test_teacher_slots.py` and the teacher cases in `test_env.py` / `test_match_runner.py` (pytest): `VecArena` matches with Tank and Ranged teachers (teacher vs teacher, teacher vs external on either side, default and empty map) equal a tick-by-tick `rn.Arena` + `rn.Teacher` replay in observations, results, ticks and per-call statistics; mixed teacher/external batches are identical for `num_threads` 1 and 3; re-resetting replaces controllers; invalid controller entries are rejected without changing any env; `TrainEnv` and `run_matches` with `NativeTeacher` match the same replays.
- `RL/tests/test_opponent_pool.py` (pytest): largest-remainder counts and tie-breaking, interleaving keeps every prefix proportional, default-schedule slots, invalid pools rejected; a phase switch takes effect at each env's next reset; a mixed Tank teacher / ChaseFire / Random / idle pool with a phase switch equals an `rn.Arena` (+ `rn.Teacher`) replay and is identical for `num_threads` 1 and 3; episode records and `info` name the opponent; a single opponent equals a one-entry pool.
- `RL/tests/test_dqn_buffer.py`, `test_dqn_learner.py`, `test_dqn_checkpoint.py`, `test_train_dqn.py` (pytest, skipped without torch): exact packbits round trip; hand-computed n-step returns and bootstrap masks (full window, episode ending inside the window, timeout, auto-reset boundary) and a multi-env per-episode reference; ring wrap-around; `--explore move` keeps the greedy attack bit, explores every move and draws the same randomness as `uniform`, and an unknown mode is refused; Double DQN and vanilla targets and the Huber loss against hand-computed values on a toy network; gradient clipping; target sync schedule; ε schedule; save → load gives identical Q-values (with and without dueling) and every mismatched metadata field is rejected; `--spawn random` and `--spawn mixed` with `--spawn-random-prob` are recorded by smoke runs; `--opponent-stats` is parsed and rejected when invalid, the evaluation plays each opponent (and the target's canonical games) with its own overridden stats without touching the base config, a smoke run records it, and `TrainEnv` applies it to that opponent's envs only, also after auto-resets; `--w-draw` is validated against `--w-terminal`; the large-margin loss against hand-computed values, only on masked rows and only with a positive weight; the demonstration options are validated, and a smoke run collects demonstrations with `collect_demos.py`, pretrains on them, records them in `config.json` and the checkpoint and logs the margin loss, while a set of another matchup is refused before the run directory is created; a CPU smoke run of 1,024 decisions records `--w-draw` in `config.json` and the checkpoint's reward weights, writes `config.json`, `metrics.jsonl`, `last.pt` and `best.pt`, evaluates, and its checkpoint plays through `match.py --a dqn:<path> --b teacher`; a `tank_vs_ranged` smoke run with a frozen `dqn:` opponent records its provenance in `config.json` and the checkpoints, and with `--eval-select` logs the weighted selection score of every evaluation; the selection key against hand-computed values and invalid `--eval-select` entries; with `--init-from`, a run without gradient updates saves exactly the source weights, evaluates at decision 0, records `init_from` and only warns about a role mismatch, while a dueling, repeat or unreadable checkpoint is rejected before the run directory is created; role and arena warnings of `checkpoint_warnings` and `match.py`.
- `RL/tests/test_model_registry.py` (pytest, no network): name rules, registry validation (bad names, revisions, hashes, paths, missing and unknown fields), `resolve` with a fake downloader (pinned revision, sha256 mismatch, unknown name, download errors), `model:<name>` end to end with a fake download (skipped without torch), and `upload_model.py` against a fake Hugging Face API: upload set, model card (including the mirror augmentation and initial-weights rows), tag and registry entry, `--dry-run`, and every refusal.
- `RL/tests/test_demos.py` (pytest; one case skipped without torch): a demonstration episode (against a teacher with a longer cooldown, `guard` and an idle opponent) replays step by step in `TrainEnv` with identical observations, rewards and episode end, and its HP terms sum to `phi_end`; decisions are split by shares, collection repeats for the same seed and survives saving and loading; sets of another matchup or repeat are refused; the n-step transitions equal those the replay buffer stores; `DemoBuffer` samples mirror images (observations and actions) and masks exactly the episodes the teacher won.
- `RL/tests/test_mirror.py` and the mirror cases in `test_train_dqn.py` (pytest; the latter skipped without torch): the probe, vec and action mapping by hand and mirroring twice; worlds stepped next to their mirror image (default map with random moves and box pushing, and a map without fixed cover with ChaseFire on both sides up to a KO) give exactly the mirrored observations, box positions and results at every tick; with `--mirror` the second buffer streams hold exactly the mirrored n-step transitions; a smoke run with `--mirror --explore move` records both options.
- `RL/tests/test_cross_play.py` (pytest, no torch): the Bradley–Terry fit recovers known ratings from expected scores, sums to zero, treats all draws like an even split, stays finite for perfect records and does not depend on the order of entries; bootstrap intervals contain the estimate; entry selection (role filter, default exclusion of `tank_vs_ranged_v1` with its reason, `--include`/`--exclude`, invalid includes); cache keys change with every input; a CLI run with built-in policies writes the matrix and ratings, a second run is served entirely from the cache with identical output, and uncommitted match code bypasses the cache.
- `RL/tests/test_league.py` (pytest; the real run skipped without torch): PFSP shares against hand-computed values (floors, the history floor split over the history agents, squared losses, candidates without a score rate with and without the history floor, a learner that never drops a point) and invalid floors; score rates of row and column learners; pool options leave out candidates without a slot; pool candidates from the matrix entries, refusing a matrix without the newest opponent; with fake trainer, cross-play and trace tools, the default history floor and `--eval-select` weights over three generations, and with the first run's settings four generations alternate roles, chain `--init-from` and eval targets, pass the recipe and the exact PFSP pool (a registered model as a history opponent, dropped when it gets no slot), extend the cross-play includes and record state and report; with `--start ROLE=scratch` for both roles, the first generation of each role has no `--init-from`, trains for `--scratch-decisions` against the other role's teacher with a floors-only pool, and later generations chain as usual; per-role `--scratch-decisions` and `--scratch-train-args` apply to the scratch generations only and are recorded per generation and in the report, `--role-train-args` follows every generation of its role after the other options, is recorded in the settings, per generation and in the report, must match on resume, is left out of the settings when not given, and refuses unknown or repeated roles and bad quoting, and a resumed league refuses other training options but takes `--gen-decisions` for its new generations; resuming after an interrupted generation, extending a finished league and refusing other settings; refusal with uncommitted changes; generation 0 from the registry and the first role from commit ancestry; a real two-generation CPU run with tiny settings.
- `RL/tests/test_league_archives.py` (pytest, no network): `RL/league_archives.json` field names and formats (revision, paths, sha256, commits), generations numbered from 1 with alternating roles of the matchup and labels `<league>_g<NN>_<role>`, and every `equivalent_commit` is in the local history when Git is available.
- `RL/tests/test_trace.py`, `test_trace_tools.py` (pytest; plot tests skipped without matplotlib, the DQN case without torch): recorded actions replay every match (Random, ChaseFire, Tank and Ranged teachers, teacher vs teacher, DQN) to the same record; trace array shapes, applied actions and damage agree with the record; tampered or truncated actions raise `TraceMismatch`; file round trip and version check; stuck runs and every metric on a hand-made trace; `trace_match.py` selection by side and result, index and plots; `analyze_matches.py` groups and the random box check.
- `RL/tools/bench_throughput.py`: ticks per second with `repeat=6`, all six role combinations, 10 movable + 10 fixed obstacles.

## Core reference

Use `CoreArena::step(ActionsV2)` (two discrete values, each 0-17), `WorldStateV3`, `EventV2` and `StepResultV3` as described in [Core simulation v2](../docs/core-simulation-v2.md). Headless callers configure `ArenaConfig.map` and `ArenaConfig.robotTypes`; default role stats live in `CoreRobotConfig.h` and are provisional. Unreal Data Assets are editor-side only; export/import of edited values for training is not yet implemented. Replay serialization remains separate work.

## Local ONNX export for UE5

For registered local checkpoints, the offline `RL/tools/export_onnx.py` tool exports the fixed ObservationV1/ActionV2 ABI without the native binding, checks SHA-256, and compares PyTorch with ONNX Runtime on synthetic inputs. See [model export and management guide](../Models/README.md#export-and-publish-rl-team) for dependencies, all CLI parameters, fixed ABI, publishing and troubleshooting. The game uses Native ORT and reads the ONNX/JSON directly; no UAsset or catalog generation. It does not download models or change training behavior. Name the local checkpoint after the release (e.g. `tank_vs_ranged_v3.pt`); the CLI infers its ID. Use `--publish` to create the ONNX and JSON release pair under `Models/<matchup>/`. Follow the [model release and Git LFS conventions](../Models/README.md).

## Formal replay recording (ReplayV1)

The native VecArena optionally records actual committed actions (including
native Teacher actions and every tick within repeat), ordered events and state
digests using the shared Core recorder. After reset and before stepping, call
`vec.begin_replay(index, map_id, original_map, controllers)`, where controllers
is two [kind, model_id, identity] string triples in slot order. Once terminal,
call `vec.save_completed_replay(index, directory, "training" or "evaluation",
map_id, original_map)` before resetting; it returns the published path, or an
empty string if no completed recording. Reset discards untaken or incomplete
recordings. Recording errors raise; no partial replay is published. Unselected
envs do not allocate a recorder. `rn.verify_replay_file(path, map_id, original_map)`
reopens and verifies the file, raising on mismatch. The caller must supply the
immutable base map, not the episode's sampled MapConfig. See
[ReplayV1](../docs/replay-v1.md) for file format and filesystem requirements.


### Training and evaluation selection

Recording is off by default. Enable via ReplayRecording(directory, map_id,
original_map, every=N) on TrainEnv or run_matches; N=1 records all, N>1
records ordinal 0 and every Nth episode/match. Training ordinal is
episode_count * n_envs + env_index; evaluation ordinal is the index in
(seed, side) order within each run_matches call. No extra RNG is consumed.
TrainEnv saves selected terminal episodes before auto-reset, and run_matches
saves selected terminal matches before returning. Records include replay_path
only for saved matches. Unfinished training episodes at shutdown are discarded.
A recording error raises rather than silently publishing an invalid file.

CLI: train_dqn.py --replay-every N enables training; --eval-replay-every N
enables periodic evaluations independently. match.py --replay-every N
enables evaluation. Both accept --replay-dir (default project Saved/Replays)
and require --replay-map-id when enabled. For UE5 playback use the matching immutable ID in Maps/Maps.json
(built-in default: default), and the original MapConfig must match the catalog entry's
ReplayV1 digest exactly. For custom authored geometry use the Python
API with its actual original MapConfig and corresponding stable ID. An
episode's random boxes, spawn or stats are recorded as resolved overrides.
A generated file is Core-verifiable now; UE playback requires the matching
catalog Map ID/content. The UE5 catalog stores definitions once, not in each replay.

Example (replace MAP_ID with the actual immutable map's ID):

    python RL/tools/match.py --matchup tank_vs_ranged --a teacher --b chase_fire --games 2 --replay-every 1 --replay-map-id MAP_ID

Training/evaluation identity strings are descriptive run/policy identities,
not requirements to load a model. No game playback dependency on Python.
The old analysis trace and DQN ReplayBuffer behavior is unchanged.
