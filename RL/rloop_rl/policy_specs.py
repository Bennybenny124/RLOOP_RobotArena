"""Builds policies from short text specs, for command-line tools."""
from typing import Any, Dict, List, Optional, Union

from .opponents import ChaseFireOpponent, ConstantOpponent, GuardOpponent, NativeTeacher, RandomOpponent
from .policy import Policy
from .scenarios import arena_differences

SPEC_HELP = "random[:<seed>], constant:<action 0-17>, chase_fire, guard, teacher, dqn:<checkpoint.pt>, model:<registered name>"


def make_policy(spec: str, repeat: Optional[int] = None, device: str = "cpu") -> Union[Policy, NativeTeacher]:
    """'random', 'random:3', 'constant:0', 'chase_fire', 'guard' -> a new policy instance;
    'teacher' -> NativeTeacher (the native teacher of the player's role);
    'dqn:<path>' -> greedy QPolicy of a DQN checkpoint on ``device`` (needs torch);
    'model:<name>' -> the same for a model in the registry (RL/models.json), downloaded from
    Hugging Face and checked against its sha256. With ``repeat``, a checkpoint trained with
    another repeat is rejected."""
    name, _, arg = spec.partition(":")
    try:
        if name == "random":
            return RandomOpponent(int(arg) if arg else 0)
        if name == "constant" and arg:
            return ConstantOpponent(int(arg))
        if name == "chase_fire" and not arg:
            return ChaseFireOpponent()
        if name == "guard" and not arg:
            return GuardOpponent()
        if name == "teacher" and not arg:
            return NativeTeacher()
        if name == "dqn" and arg:
            from .dqn import load_policy  # torch is imported only for DQN policies
            return load_policy(arg, device=device, repeat=repeat)
        if name == "model" and arg:
            from .model_registry import resolve
            path = resolve(arg)  # registry and download errors come before the torch import
            from .dqn import load_policy
            return load_policy(path, device=device, repeat=repeat)
    except ValueError as error:
        raise ValueError(f"invalid policy spec {spec!r}: {error}") from None
    raise ValueError(f"invalid policy spec {spec!r}; expected one of: {SPEC_HELP}")


def checkpoint_info(spec: str) -> Optional[Dict[str, Any]]:
    """For a 'dqn:<path>' or 'model:<name>' spec: {"spec", "path", "sha256", "metadata"} of its
    checkpoint (loaded and checked like make_policy does; needs torch), plus "model" (name,
    repo, revision) for a registered model. None for every other spec."""
    name, _, arg = spec.partition(":")
    extra: Dict[str, Any] = {}
    if name == "dqn" and arg:
        path = arg
    elif name == "model" and arg:
        from .model_registry import load_registry, resolve
        entry = load_registry().get(arg)
        path = resolve(arg)
        extra["model"] = {"name": arg, "repo": entry["repo"], "revision": entry["revision"]}
    else:
        return None
    from .dqn import load_checkpoint
    from .model_registry import sha256_file
    _, metadata = load_checkpoint(path)
    return {"spec": spec, "path": path, "sha256": sha256_file(path), "metadata": metadata, **extra}


def checkpoint_warnings(info: Dict[str, Any], role: str, arena: Dict[str, Any], max_fields: int = 8) -> List[str]:
    """Warnings for a checkpoint (checkpoint_info) about to play ``role`` ('tank', 'scout' or
    'ranged') in the arena ``arena`` (config_to_dict): trained for another role, no recorded
    arena, or a recorded arena that differs. The arena is only recorded, never checked on load."""
    meta, spec = info["metadata"], info["spec"]
    out = []
    trained_role = str(meta.get("matchup", "")).split("_vs_")[0]
    if trained_role != role:
        out.append(f"{spec} was trained as {trained_role} ({meta.get('matchup')}) but plays {role}")
    recorded = meta.get("arena")
    if recorded is None:
        out.append(f"{spec} records no arena config; it may have been trained with other role stats or map")
    else:
        diffs = arena_differences(recorded, arena)
        if diffs:
            more = f"; ... ({len(diffs) - max_fields} more)" if len(diffs) > max_fields else ""
            out.append(f"{spec} was trained in another arena (checkpoint != now): " + "; ".join(diffs[:max_fields]) + more)
    return out
