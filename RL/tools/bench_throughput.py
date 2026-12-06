"""Throughput of VecArena: Core ticks per second per core.

Uses all six distinct role combinations, 10 movable + 10 fixed obstacles, repeat=6 and random
actions; finished envs are reset between steps (that cost is included). Run with the module on
the path, e.g.  RLOOP_NATIVE_DIR=<build>/python python RL/tools/bench_throughput.py
"""
import argparse
import itertools
import os
import sys
import time

if os.environ.get("RLOOP_NATIVE_DIR"):
    sys.path.insert(0, os.environ["RLOOP_NATIVE_DIR"])
import numpy as np
import rloop_native as rn


def make_config(first, second):
    config = rn.ArenaConfig()
    config.map.obstacles.clear()
    config.map.robots = [rn.RobotConfig(rn.Vec2(-390, 0), first), rn.RobotConfig(rn.Vec2(390, 0), second)]
    for i in range(10):
        x = -550.0 + i * 1100.0 / 9.0
        config.map.obstacles.append(rn.Obstacle(i + 1, rn.ObstacleType.Fixed, rn.Vec2(x, 420), rn.Vec2(30, 30)))
        config.map.obstacles.append(rn.Obstacle(i + 11, rn.ObstacleType.Movable, rn.Vec2(x, -420), rn.Vec2(30, 30)))
    return config


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--envs", type=int, default=48)
    parser.add_argument("--threads", type=int, default=1)
    parser.add_argument("--repeat", type=int, default=6)
    parser.add_argument("--seconds", type=float, default=5.0)
    args = parser.parse_args()
    roles = [rn.RobotType.Tank, rn.RobotType.Scout, rn.RobotType.Ranged]
    combos = list(itertools.permutations(roles, 2))  # the six distinct-role combinations
    configs = [make_config(*combos[i % len(combos)]) for i in range(args.envs)]
    rng = np.random.default_rng(0)
    vec = rn.VecArena(args.envs, args.threads)
    out = vec.reset_envs(range(args.envs), range(args.envs), configs)
    seed = args.envs
    total_ticks, start = 0, time.perf_counter()
    while time.perf_counter() - start < args.seconds:
        before = out.ticks.copy()
        out = vec.step(rng.integers(0, 18, size=(args.envs, 2)), repeat=args.repeat)
        total_ticks += int((out.ticks - before).sum())
        finished = np.flatnonzero(out.done)
        if finished.size:
            vec.reset_envs(finished, [seed + k for k in range(finished.size)], [configs[i] for i in finished])
            seed += finished.size
    elapsed = time.perf_counter() - start
    rate = total_ticks / elapsed
    print(f"envs={args.envs} threads={args.threads} repeat={args.repeat}: {rate:,.0f} ticks/s total, {rate / args.threads:,.0f} ticks/s/thread")


if __name__ == "__main__":
    main()
