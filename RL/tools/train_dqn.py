"""Trains a DQN agent against an opponent pool and evaluates it periodically.

Writes runs/<name>/config.json (resolved settings), metrics.jsonl (one JSON object per line:
"train" records every --log-interval decisions, "eval" records every --eval-interval
decisions and at the end), last.pt and best.pt ("best" = highest win rate against the
--eval-target opponent, ties broken by mean phi_end; with --eval-select, the highest weighted score
rate over the listed opponents). With --init-from the network starts from
the weights of a checkpoint and is also evaluated at decision 0. With --demos a share of every batch
comes from teacher demonstrations (collect_demos.py), with a large-margin loss on the demonstrations
the teacher won, optionally after --demo-pretrain updates on demonstrations only. Run with the module
on the path, e.g.

  RLOOP_NATIVE_DIR=<build>/python python RL/tools/train_dqn.py --name first_run --threads 4
"""
import argparse
import copy
import json
import os
import platform
import sys
import time

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np
import rloop_native as rn
import torch

from rloop_rl.replay_recording import add_replay_arguments, validate_replay_arguments, recording_from_args
from rloop_rl import (OpponentPool, RewardWeights, ScenarioSampler, TrainEnv, apply_role_stats, config_to_dict,
                      make_policy, parse_matchup, parse_role_stats, run_matches)
from rloop_rl.demos import DemoBuffer, check_demos, load_demos
from rloop_rl.mirror import mirror_actions, mirror_probe, mirror_vec
from rloop_rl.model_registry import sha256_file
from rloop_rl.policy_specs import checkpoint_info, checkpoint_warnings
from rloop_rl.dqn import (DQNLearner, LearnerConfig, NetworkConfig, QNetwork, QPolicy, ReplayBuffer, build_metadata,
                          epsilon_greedy, git_commit, linear_epsilon, load_checkpoint, save_checkpoint)

# ChaseFire is not a default opponent: its path-finding is not mirror-symmetric (see #61).
DEFAULT_OPPONENTS = "teacher=teacher,random=random:1,idle=constant:0"
DEFAULT_SCHEDULE = "0:teacher=1,random=1,idle=1;1000000:teacher=2,random=1,idle=1"


def parse_opponents(text):
    """'name=spec,name=spec' -> {name: spec} (order kept)."""
    out = {}
    for item in text.split(","):
        name, sep, spec = item.partition("=")
        if not sep or not name or not spec or name in out:
            raise ValueError(f"invalid --opponents entry {item!r}; expected unique name=spec")
        out[name] = spec
    return out


def parse_opponent_stats(items, opponent_specs):
    """['slow:cooldown_ms=2400', ...] -> {"slow": {"cooldown_ms": 2400}}; names must be opponents."""
    out = {}
    for item in items:
        name, sep, stats = item.partition(":")
        if not sep or name not in opponent_specs or name in out:
            raise ValueError(f"invalid --opponent-stats {item!r}; expected NAME:FIELD=VALUE,... once per opponent "
                             f"with NAME in {list(opponent_specs)}")
        out[name] = parse_role_stats(stats)
    return out


def opponent_config(base_config, opponent_role, stats):
    """``base_config``, or a copy with the opponent role's stats overridden."""
    if not stats:
        return base_config
    config = copy.deepcopy(base_config)
    apply_role_stats(config, opponent_role, stats)
    return config


def parse_schedule(text):
    """'0:a=1,b=1;1000000:a=2' -> [(0, {"a": 1.0, "b": 1.0}), (1000000, {"a": 2.0})]."""
    phases = []
    for item in text.split(";"):
        start, sep, weights = item.partition(":")
        if not sep:
            raise ValueError(f"invalid --schedule phase {item!r}; expected from_decision:name=weight,...")
        parsed = {}
        for pair in weights.split(","):
            name, sep, value = pair.partition("=")
            if not sep:
                raise ValueError(f"invalid --schedule weight {pair!r}")
            parsed[name] = float(value)
        phases.append((int(start), parsed))
    return phases


def parse_selection(text, opponents):
    """'a=0.5,b=0.25' -> {"a": 0.5, "b": 0.25}: positive weights of pool opponents."""
    out = {}
    for item in text.split(","):
        name, sep, value = item.partition("=")
        try:
            weight = float(value)
        except ValueError:
            weight = 0.0
        if not sep or name not in opponents or name in out or not weight > 0:
            raise ValueError(f"invalid --eval-select entry {item!r}; expected unique opponent=positive weight")
        out[name] = weight
    return out


def selection_key(results, args):
    """Sort key of an evaluation for best.pt: (win rate, mean phi_end) against --eval-target, or
    with --eval-select the weighted means of the score rate (wins plus half the draws) and of
    phi_end over the listed opponents."""
    if args.eval_select is None:
        target = results[args.eval_target]
        return target["win_rate"], target["phi_end_mean"]
    total = sum(args.selection.values())
    score = sum(w * (results[n]["win"] + 0.5 * results[n]["draw"]) / results[n]["matches"]
                for n, w in args.selection.items()) / total
    phi = sum(w * results[n]["phi_end_mean"] for n, w in args.selection.items()) / total
    return score, phi


def parse_args(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = p.add_argument_group("run")
    g.add_argument("--name", required=True, help="run directory name under --runs-root")
    g.add_argument("--runs-root", default="runs")
    g.add_argument("--force", action="store_true", help="reuse an existing run directory (overwrites its files)")
    g.add_argument("--decisions", type=int, default=5_000_000, help="learner decisions to train (all envs)")
    g.add_argument("--seed", type=int, default=0, help="seeds the envs, NumPy and torch")
    g.add_argument("--device", default="auto", help="auto, cpu, cuda or cuda:<n>")
    g.add_argument("--threads", type=int, default=1, help="VecArena threads for training and evaluation")
    g.add_argument("--init-from", default=None, metavar="SPEC",
                   help="start from the weights of a checkpoint (dqn:<path> or model:<registered name>) "
                        "instead of a random network; the optimizer and the replay buffer start fresh")
    g = p.add_argument_group("environment")
    g.add_argument("--matchup", default="ranged_vs_tank")
    g.add_argument("--envs", type=int, default=64)
    g.add_argument("--repeat", type=int, default=6)
    g.add_argument("--jitter-cm", type=float, default=30.0,
                   help="spawn jitter for evaluation, and for training with --spawn fixed")
    g.add_argument("--spawn", choices=("fixed", "random", "mixed"), default="fixed",
                   help="training spawns: the map's mirrored spawns with --jitter-cm, both robots anywhere "
                        "clear of obstacles, or per episode random with --spawn-random-prob and fixed otherwise "
                        "(evaluation always uses the fixed spawns)")
    g.add_argument("--spawn-min-distance", type=float, default=300.0,
                   help="minimum distance in cm between the two robots with random spawns")
    g.add_argument("--spawn-random-prob", type=float, default=0.5,
                   help="share of the episodes with random spawns with --spawn mixed")
    g.add_argument("--max-ticks", type=int, default=None, help="override the Core default match length")
    g.add_argument("--random-box-count", type=int, default=None,
                   help="override the Core default number of seeded random boxes (0 disables them)")
    g.add_argument("--opponents", default=DEFAULT_OPPONENTS, help="name=policy spec,... (see match.py)")
    g.add_argument("--schedule", default=DEFAULT_SCHEDULE, help="from_decision:name=weight,...;... (env slot shares)")
    g.add_argument("--opponent-stats", action="append", default=[], metavar="NAME:FIELD=VALUE,...",
                   help="override the opponent role's stats in training and evaluation against opponent NAME "
                        "(repeatable, once per opponent); fields attack_damage (micro-HP) and cooldown_ms, "
                        "positive integers, e.g. slow:cooldown_ms=2400")
    g.add_argument("--w-hp", type=float, default=0.5)
    g.add_argument("--w-terminal", type=float, default=1.0)
    g.add_argument("--w-wasted-shot", type=float, default=0.0)
    g.add_argument("--w-time", type=float, default=0.0)
    g.add_argument("--w-draw", type=float, default=0.0,
                   help="penalty of a drawn episode (timeout with equal HP fractions or double KO); "
                        "0 <= w_draw < w_terminal keeps draws between wins and losses")
    g = p.add_argument_group("DQN")
    g.add_argument("--gamma", type=float, default=0.99)
    g.add_argument("--n-step", type=int, default=3)
    g.add_argument("--double", action=argparse.BooleanOptionalAction, default=True)
    g.add_argument("--dueling", action=argparse.BooleanOptionalAction, default=False)
    g.add_argument("--mirror", action=argparse.BooleanOptionalAction, default=False,
                   help="also store every transition mirrored about x = 0 (twice the transitions per decision)")
    g.add_argument("--lr", type=float, default=1e-4)
    g.add_argument("--huber-delta", type=float, default=1.0)
    g.add_argument("--grad-clip", type=float, default=10.0)
    g.add_argument("--target-update", type=int, default=2000, help="gradient steps between target syncs")
    g.add_argument("--batch-size", type=int, default=256)
    g.add_argument("--buffer-size", type=int, default=500_000)
    g.add_argument("--learning-starts", type=int, default=50_000, help="stored transitions before learning")
    g.add_argument("--updates-per-step", type=int, default=1, help="gradient steps per env step (n_envs decisions)")
    g.add_argument("--explore", choices=("uniform", "move"), default="uniform",
                   help="what an epsilon step draws: any action (uniform) or a random move that keeps the greedy "
                        "attack bit (move)")
    g.add_argument("--eps-start", type=float, default=1.0)
    g.add_argument("--eps-end", type=float, default=0.05)
    g.add_argument("--eps-decay", type=int, default=1_000_000, help="decisions of linear epsilon decay")
    g = p.add_argument_group("demonstrations")
    g.add_argument("--demos", default=None, metavar="DIR",
                   help="teacher demonstrations (directory written by collect_demos.py) mixed into every batch")
    g.add_argument("--demo-ratio", type=float, default=0.25, help="share of each batch drawn from the demonstrations")
    g.add_argument("--demo-margin", type=float, default=0.1,
                   help="margin of the large-margin loss: the teacher's action must lead every other by this")
    g.add_argument("--demo-margin-weight", type=float, default=1.0,
                   help="weight of the large-margin loss (on demonstrations from episodes the teacher won)")
    g.add_argument("--demo-pretrain", type=int, default=0,
                   help="gradient steps on demonstrations only before the first env step")
    g = p.add_argument_group("evaluation and logging")
    g.add_argument("--eval-interval", type=int, default=100_000)
    g.add_argument("--eval-target", default="teacher", help="opponent name that selects best.pt")
    g.add_argument("--eval-select", default=None, metavar="NAME=WEIGHT,...",
                   help="select best.pt by the weighted score rate over these opponents instead")
    g.add_argument("--eval-target-games", type=int, default=50, help="seeds (x2 sides) against the target")
    g.add_argument("--eval-games", type=int, default=20, help="seeds (x2 sides) against every other opponent")
    g.add_argument("--log-interval", type=int, default=10_000)
    add_replay_arguments(p, training=True)
    args = p.parse_args(argv)
    validate_replay_arguments(p, args)
    for name in ("decisions", "envs", "repeat", "n_step", "target_update", "batch_size", "buffer_size",
                 "updates_per_step", "eval_interval", "eval_target_games", "eval_games", "log_interval", "threads"):
        if getattr(args, name) < 1:
            p.error(f"--{name.replace('_', '-')} must be at least 1")
    if not 0.0 <= args.w_draw < args.w_terminal and args.w_draw != 0.0:
        p.error("--w-draw must be at least 0 and less than --w-terminal")
    if args.random_box_count is not None and args.random_box_count < 0:
        p.error("--random-box-count must be non-negative")
    if not args.spawn_min_distance >= 0:
        p.error("--spawn-min-distance must be non-negative")
    if not 0 <= args.spawn_random_prob <= 1:
        p.error("--spawn-random-prob must be in [0, 1]")
    try:
        args.opponent_specs = parse_opponents(args.opponents)
        args.phases = parse_schedule(args.schedule)
    except ValueError as error:
        p.error(str(error))
    if args.eval_target not in args.opponent_specs:
        p.error(f"--eval-target {args.eval_target!r} is not one of the opponents")
    try:
        args.role_stats = parse_opponent_stats(args.opponent_stats, args.opponent_specs)
    except ValueError as error:
        p.error(str(error))
    try:
        args.selection = None if args.eval_select is None else parse_selection(args.eval_select, args.opponent_specs)
    except ValueError as error:
        p.error(str(error))
    if not 0.0 < args.demo_ratio < 1.0:
        p.error("--demo-ratio must be in (0, 1)")
    if args.demo_margin < 0 or args.demo_margin_weight < 0 or args.demo_pretrain < 0:
        p.error("--demo-margin, --demo-margin-weight and --demo-pretrain must be non-negative")
    if args.demos is None and args.demo_pretrain:
        p.error("--demo-pretrain needs --demos")
    if args.init_from is not None:
        kind, _, arg = args.init_from.partition(":")
        if kind not in ("dqn", "model") or not arg:
            p.error(f"--init-from {args.init_from!r} must be dqn:<checkpoint.pt> or model:<registered name>")
    return args


def stored(mirror, probe, vec, actions, reward, done, next_probe, next_vec):
    """The replay buffer rows of one env step: the transitions, followed by their mirror images
    (observations and actions mirrored about x = 0, same rewards and ends) with --mirror."""
    if not mirror:
        return probe, vec, actions, reward, done, next_probe, next_vec
    return (np.concatenate([probe, mirror_probe(probe)]), np.concatenate([vec, mirror_vec(vec)]),
            np.concatenate([actions, mirror_actions(actions)]), np.concatenate([reward, reward]),
            np.concatenate([done, done]), np.concatenate([next_probe, mirror_probe(next_probe)]),
            np.concatenate([next_vec, mirror_vec(next_vec)]))


def resolve_device(name):
    if name == "auto":
        return torch.device("cuda" if torch.cuda.is_available() else "cpu")
    return torch.device(name)


class EpisodeStats:
    """Per-opponent training episode statistics since the last log."""

    def __init__(self):
        self.data = {}

    def add(self, record):
        d = self.data.setdefault(record["opponent"], {"episodes": 0, "return": 0.0, "phi_end": 0.0, "ticks": 0,
                                                      "win": 0, "loss": 0, "draw": 0})
        d["episodes"] += 1
        d["ticks"] += record["ticks"]
        d["return"] += record["return"]
        d["phi_end"] += record["phi_end"]
        d[record["result"]] += 1

    def summary(self):
        out = {}
        for name, d in self.data.items():
            n = d["episodes"]
            out[name] = {"episodes": n, "return_mean": d["return"] / n, "phi_end_mean": d["phi_end"] / n,
                         "ticks_mean": d["ticks"] / n, "win": d["win"], "loss": d["loss"], "draw": d["draw"], "win_rate": d["win"] / n}
        self.data = {}
        return out


def provenance(info):
    """The record of a checkpoint (checkpoint_info): spec, sha256, matchup, decisions and
    git_commit, plus the registry "model" fields or the "path"."""
    meta = info["metadata"]
    record = {"spec": info["spec"], "sha256": info["sha256"], "matchup": meta["matchup"],
              "decisions": meta["decisions"], "git_commit": meta["git_commit"]}
    record.update({"model": info["model"]} if "model" in info else {"path": info["path"]})
    return record


def initial_weights(spec, net_config, repeat, role, arena):
    """(state_dict, provenance) of the --init-from checkpoint. Raises ValueError unless it fits
    the current schemas, ``net_config`` and ``repeat``; prints a warning if it was trained for
    another role than ``role`` or in another arena."""
    info = checkpoint_info(spec)
    for warning in checkpoint_warnings(info, role, arena):
        print(f"warning: --init-from {warning}", file=sys.stderr, flush=True)
    network, _ = load_checkpoint(info["path"], repeat=repeat, network=net_config)
    return network.state_dict(), provenance(info)


def opponent_checkpoints(specs, opponent_role, arena):
    """Provenance of every DQN (dqn:) or registered (model:) opponent: {name: {"spec", "sha256",
    "matchup", "decisions", "git_commit"}, plus "path" for dqn: or the registry "model" fields}.
    Prints a warning for one trained for another role or in another arena."""
    out = {}
    for name, spec in specs.items():
        info = checkpoint_info(spec)
        if info is None:
            continue
        for warning in checkpoint_warnings(info, opponent_role, arena):
            print(f"warning: opponent {name}: {warning}", file=sys.stderr, flush=True)
        out[name] = provenance(info)
    return out


def evaluate(policy, args, base_config, device):
    """Greedy policy against every pool opponent (fresh instances, checkpoint opponents on
    ``device``); the target opponent also plays the canonical exact-spawn games."""
    opponent_role = parse_matchup(args.matchup)[1]
    common = dict(matchup=args.matchup, repeat=args.repeat, num_threads=args.threads,
                  replay_recording=recording_from_args(args, rn.ArenaConfig().map, evaluation=True))
    results = {}
    for name, spec in args.opponent_specs.items():
        games = args.eval_target_games if name == args.eval_target else args.eval_games
        report = run_matches(policy, make_policy(spec, args.repeat, device), seeds=range(games),
                             jitter_cm=args.jitter_cm,
                             base_config=opponent_config(base_config, opponent_role, args.role_stats.get(name)),
                             replay_identities=(args.name, spec), **common)
        s = report.summary
        results[name] = {"matches": s["matches"], "win": s["win"], "loss": s["loss"], "draw": s["draw"],
                         "win_rate": s["win_rate"], "win_rate_ci95": s["win_rate_ci95"],
                         "phi_end_mean": s["phi_end"]["mean"], "end": s["end"], "mean_ticks": s["mean_ticks"],
                         "by_a_side": s["by_a_side"]}
    canonical = run_matches(policy, make_policy(args.opponent_specs[args.eval_target], args.repeat, device),
                            seeds=[0], jitter_cm=0.0,
                            base_config=opponent_config(base_config, opponent_role, args.role_stats.get(args.eval_target)),
                            replay_identities=(args.name, args.opponent_specs[args.eval_target]), **common)
    results[args.eval_target]["canonical"] = [
        {k: r[k] for k in ("a_side", "result", "end", "ticks", "phi_end")} for r in canonical.records]
    return results


def main(argv=None):
    args = parse_args(argv)
    run_dir = os.path.join(args.runs_root, args.name)
    if os.path.exists(run_dir) and not args.force:
        raise SystemExit(f"{run_dir} exists; choose another --name or pass --force")
    base_config = rn.ArenaConfig()
    if args.max_ticks is not None:
        base_config.max_ticks = args.max_ticks
    if args.random_box_count is not None:
        base_config.map.random_box_count = args.random_box_count
    obs_spec = rn.observation_spec()
    net_config = NetworkConfig(probe_shape=tuple(obs_spec["probe_shape"]), vec_size=obs_spec["vec_shape"][0],
                               num_actions=rn.NUM_ACTIONS, dueling=args.dueling)
    init_state, init_from = None, None
    if args.init_from is not None:  # checked before the run directory is created
        try:
            init_state, init_from = initial_weights(args.init_from, net_config, args.repeat,
                                                    args.matchup.split("_vs_")[0], config_to_dict(base_config))
        except ValueError as error:
            raise SystemExit(f"--init-from {args.init_from}: {error}") from None
    demos, demo_info = None, None
    if args.demos is not None:  # checked before the run directory is created
        try:
            demos = load_demos(args.demos)
            check_demos(demos, args.matchup, args.repeat)
        except (OSError, ValueError) as error:
            raise SystemExit(f"--demos {args.demos}: {error}") from None
        demo_info = {"path": args.demos, "sha256": sha256_file(os.path.join(args.demos, "demos.npz")),
                     "decisions": demos.decisions, "episodes": demos.episodes, "seed": demos.meta.get("seed"),
                     "per_opponent": demos.meta.get("per_opponent"), "ratio": args.demo_ratio,
                     "margin": args.demo_margin, "margin_weight": args.demo_margin_weight,
                     "pretrain": args.demo_pretrain}
    os.makedirs(run_dir, exist_ok=True)
    device = resolve_device(args.device)

    torch.manual_seed(args.seed)
    rng_explore, rng_sample = (np.random.default_rng(s) for s in np.random.SeedSequence(args.seed).spawn(2))
    sampler = ScenarioSampler(args.matchup, jitter_cm=args.jitter_cm, base_config=base_config, spawn=args.spawn,
                              min_spawn_distance_cm=args.spawn_min_distance,
                              random_spawn_prob=args.spawn_random_prob)
    checkpoints = opponent_checkpoints(args.opponent_specs, args.matchup.split("_vs_")[1], config_to_dict(base_config))
    pool = OpponentPool({name: make_policy(spec, args.repeat, device) for name, spec in args.opponent_specs.items()},
                        args.phases)
    weights = RewardWeights(hp=args.w_hp, terminal=args.w_terminal, wasted_shot=args.w_wasted_shot, time=args.w_time,
                            draw=args.w_draw)
    env = TrainEnv(args.envs, sampler, pool, weights, repeat=args.repeat, num_threads=args.threads, seed=args.seed,
                   opponent_stats=args.role_stats,
                   replay_recording=recording_from_args(args, rn.ArenaConfig().map))

    learner_config = LearnerConfig(gamma=args.gamma, n_step=args.n_step, double=args.double, lr=args.lr,
                                   huber_delta=args.huber_delta, grad_clip=args.grad_clip,
                                   target_update=args.target_update, batch_size=args.batch_size,
                                   **({"demo_margin": args.demo_margin, "demo_margin_weight": args.demo_margin_weight}
                                      if demos is not None else {}))
    network = QNetwork(net_config)  # drawn either way, so the torch RNG stream does not depend on --init-from
    if init_state is not None:
        network.load_state_dict(init_state)
    learner = DQNLearner(network, learner_config, device)  # the target network starts as a copy
    policy = QPolicy(learner.online, device)
    # With --mirror the buffer has a second stream per env holding the mirrored transitions.
    buffer = ReplayBuffer(args.buffer_size, args.envs * (2 if args.mirror else 1), args.n_step, args.gamma,
                          net_config.probe_shape,
                          net_config.vec_size)
    demo_buffer = None if demos is None else DemoBuffer(demos, weights, args.n_step, args.gamma, args.mirror,
                                                        net_config.probe_shape)
    n_demo = 0 if demos is None else max(1, min(args.batch_size - 1, round(args.batch_size * args.demo_ratio)))

    def sample_batch():
        """A replay batch, or with --demos replay rows followed by demonstration rows (margin_mask
        0 for the replay rows)."""
        if demo_buffer is None:
            return buffer.sample(args.batch_size, rng_sample)
        own = buffer.sample(args.batch_size - n_demo, rng_sample)
        demo = demo_buffer.sample(n_demo, rng_sample)
        own["margin_mask"] = np.zeros(args.batch_size - n_demo, dtype=np.float32)
        return {k: np.concatenate([own[k], demo[k]]) for k in demo}

    commit = git_commit()

    config = {k: v for k, v in vars(args).items() if k not in ("opponent_specs", "phases", "selection", "role_stats")}
    config.update({
        "resolved": {
            "device": str(device), "opponent_pool": pool.describe(), "opponent_specs": args.opponent_specs,
            "network": net_config.to_dict(), "learner": learner_config.to_dict(), "reward_weights": weights.to_dict(),
            "opponent_checkpoints": checkpoints, "init_from": init_from, "arena": config_to_dict(base_config),
            "opponent_role_stats": args.role_stats, "buffer_bytes": buffer.nbytes, "demos": demo_info,
            "observation": {"schema_version": obs_spec["schema_version"], "fingerprint": obs_spec["fingerprint"]},
            "action_schema_version": rn.action_spec()["schema_version"], "git_commit": commit,
            "torch": torch.__version__, "numpy": np.__version__, "python": platform.python_version(),
        }
    })
    with open(os.path.join(run_dir, "config.json"), "w", encoding="utf-8") as f:
        json.dump(config, f, indent=1)

    def metadata():
        return build_metadata(net_config, matchup=args.matchup, repeat=args.repeat, reward_weights=weights.to_dict(),
                              gamma=args.gamma, n_step=args.n_step, decisions=env.decisions, commit=commit,
                              updates=learner.updates, mirror=args.mirror, opponent_pool=pool.describe(),
                              learner=learner_config.to_dict(), arena=config_to_dict(base_config),
                              opponent_checkpoints=checkpoints, **({"init_from": init_from} if init_from else {}),
                              **({"opponent_role_stats": args.role_stats} if args.role_stats else {}),
                              **({"demos": demo_info} if demo_info else {}))

    metrics = open(os.path.join(run_dir, "metrics.jsonl"), "w", encoding="utf-8")

    def log(record):
        metrics.write(json.dumps(record) + "\n")
        metrics.flush()

    stats = EpisodeStats()
    losses, qs, norms, margins = [], [], [], []
    best_key = None
    start = last_log_time = time.perf_counter()
    last_log_decisions = 0
    next_log, next_eval = args.log_interval, args.eval_interval
    last_eval_at = -1

    def run_eval():
        nonlocal best_key, last_eval_at
        t0 = time.perf_counter()
        results = evaluate(policy, args, base_config, device)
        key = selection_key(results, args)
        is_best = best_key is None or key > best_key
        save_checkpoint(os.path.join(run_dir, "last.pt"), learner.online, metadata())
        if is_best:
            best_key = key
            save_checkpoint(os.path.join(run_dir, "best.pt"), learner.online, metadata())
        last_eval_at = env.decisions
        record = {"kind": "eval", "decisions": env.decisions, "updates": learner.updates, "best": is_best,
                  "seconds": time.perf_counter() - t0, "elapsed": time.perf_counter() - start, "opponents": results}
        if args.eval_select is not None:
            record["selection"] = {"score": key[0], "phi_end_mean": key[1]}
        log(record)
        summary = "  ".join(f"{n} {r['win']}/{r['loss']}/{r['draw']} phi {r['phi_end_mean']:+.3f}"
                            for n, r in results.items())
        print(f"[eval {env.decisions}] {summary}{'  (best)' if is_best else ''}", flush=True)

    probe, vec = env.reset()
    if init_from is not None:
        run_eval()  # the starting point, also a best.pt candidate
    if args.demo_pretrain:
        t0 = time.perf_counter()
        out = [learner.update(demo_buffer.sample(args.batch_size, rng_sample)) for _ in range(args.demo_pretrain)]
        log({"kind": "pretrain", "decisions": 0, "updates": learner.updates, "seconds": time.perf_counter() - t0,
             "loss_mean": float(np.mean([o["loss"] for o in out])),
             "margin_loss_mean": float(np.mean([o.get("margin_loss", 0.0) for o in out])),
             "q_mean": float(np.mean([o["q_mean"] for o in out]))})
        print(f"[pretrain] {args.demo_pretrain} updates on demonstrations in {time.perf_counter() - t0:.0f} s",
              flush=True)
        run_eval()
    while env.decisions < args.decisions:
        epsilon = linear_epsilon(env.decisions, args.eps_start, args.eps_end, args.eps_decay)
        actions = epsilon_greedy(policy.act(probe, vec), epsilon, rng_explore, rn.NUM_ACTIONS, mode=args.explore)
        next_probe, next_vec, reward, done, info = env.step(actions)
        buffer.add(*stored(args.mirror, probe, vec, actions, reward, done, info["terminal_probe"], info["terminal_vec"]))
        for record in info["episodes"]:
            stats.add(record)
        if buffer.size >= args.learning_starts:
            for _ in range(args.updates_per_step):
                out = learner.update(sample_batch())
                losses.append(out["loss"])
                if "margin_loss" in out:
                    margins.append(out["margin_loss"])
                qs.append(out["q_mean"])
                norms.append(out["grad_norm"])
        probe, vec = next_probe, next_vec

        if env.decisions >= next_log or env.decisions >= args.decisions:
            now = time.perf_counter()
            log({"kind": "train", "decisions": env.decisions, "updates": learner.updates, "epsilon": epsilon,
                 "phase": env.phase, "buffer_size": buffer.size, "target_syncs": learner.target_syncs,
                 "loss_mean": float(np.mean(losses)) if losses else None,
                 "q_mean": float(np.mean(qs)) if qs else None,
                 "grad_norm_mean": float(np.mean(norms)) if norms else None,
                 **({"margin_loss_mean": float(np.mean(margins)) if margins else None} if demos is not None else {}),
                 "decisions_per_sec": (env.decisions - last_log_decisions) / max(now - last_log_time, 1e-9),
                 "elapsed": now - start, "opponents": stats.summary()})
            losses, qs, norms, margins = [], [], [], []
            last_log_time, last_log_decisions = now, env.decisions
            while next_log <= env.decisions:
                next_log += args.log_interval
        if env.decisions >= next_eval:
            run_eval()
            while next_eval <= env.decisions:
                next_eval += args.eval_interval
    if last_eval_at != env.decisions:
        run_eval()
    metrics.close()
    print(f"done: {env.decisions} decisions, {learner.updates} updates in {time.perf_counter() - start:.0f} s; "
          f"outputs in {run_dir}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
