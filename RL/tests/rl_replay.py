"""Test helpers: run a TrainEnv while recording every env's episode, then replay each episode
on an independent single rn.Arena to check observations, HP and rewards."""
import numpy as np
import rloop_native as rn


def empty_map_config(max_ticks=None):
    config = rn.ArenaConfig()
    config.map.random_box_count = 0
    config.map.obstacles.clear()
    if max_ticks is not None:
        config.max_ticks = max_ticks
    return config


def historical_balance_config(config=None):
    """Pin the previously measured balance for tests with fixed matchup outcomes."""
    if config is None:
        config = rn.ArenaConfig()
    config.map.random_box_count = 0
    for role, (hp, damage, cooldown, reach, speed, regen, extent) in zip(config.robot_types, [
            (200, 25, 600, 300, 240, 10, 25),
            (120, 35, 1800, 300, 420, 15, 25),
            (120, 10, 350, 650, 200, 5, 25)]):
        role.max_hp = hp * rn.HP_SCALE
        role.attack_damage = damage * rn.HP_SCALE
        role.cooldown_ms = cooldown
        role.attack_range = reach
        role.move_speed = speed
        role.regen_per_second = regen * rn.HP_SCALE
        role.half_extent = extent
    return config


def run_recorded(env, learner, n_episodes):
    """Steps env with `learner` until n_episodes finished. Returns per-env lists of finished
    episodes: dict(record, joint_actions [T,2], rewards [T], terminal_probe/vec [T,...],
    initial probe/vec, learner_side [T], opponent [T], start_decisions)."""
    probe, vec = env.reset()
    current = [_fresh(probe[i], vec[i], env.decisions) for i in range(env.n_envs)]
    finished = []
    while len(finished) < n_episodes:
        probe, vec, reward, done, info = env.step(learner.act(probe, vec))
        for i in range(env.n_envs):
            c = current[i]
            c["joint_actions"].append(info["joint_actions"][i].copy())
            c["rewards"].append(reward[i])
            c["terminal_probe"].append(info["terminal_probe"][i].copy())
            c["terminal_vec"].append(info["terminal_vec"][i].copy())
            c["learner_side"].append(int(info["learner_side"][i]))
            c["opponent"].append(str(info["opponent"][i]))
        for record in info["episodes"]:
            i = record["env"]
            current[i]["record"] = record
            finished.append(current[i])
            current[i] = _fresh(probe[i], vec[i], env.decisions)
    return finished


def _fresh(probe, vec, decisions):
    return {"joint_actions": [], "rewards": [], "terminal_probe": [], "terminal_vec": [],
            "learner_side": [], "opponent": [], "initial_probe": probe.copy(), "initial_vec": vec.copy(),
            "start_decisions": decisions}


def replay(episode, sampler, repeat, native_opponent=False):
    """Replays one recorded episode on rn.Arena. Returns per-step (probe, vec, hp [2]) of the
    learner side and the final state. With native_opponent, the opponent is an rn.Teacher
    asked every tick from the pre-tick state instead of the recorded opponent action."""
    record = episode["record"]
    scenario = sampler.sample(record["seed"])
    side = scenario.learner_side
    arena = rn.Arena()
    arena.reset(record["seed"], scenario.config)
    teacher = rn.Teacher(scenario.config, 1 - side) if native_opponent else None
    steps = []
    initial = arena.observe(side)
    for joint in episode["joint_actions"]:
        actions = [int(joint[0]), int(joint[1])]
        for _ in range(repeat):
            if teacher is not None:
                actions[1 - side] = teacher.action(arena.state())
            arena.step(*actions)
            if arena.is_terminal():
                break
        probe, vec = arena.observe(side)
        robots = arena.state().robots
        steps.append((probe, vec, np.array([robots[0].hp, robots[1].hp], dtype=np.int64)))
    return side, initial, steps, arena.state()
