"""Builds policies from short text specs, for command-line tools."""
from typing import Optional, Union

from .opponents import ChaseFireOpponent, ConstantOpponent, NativeTeacher, RandomOpponent
from .policy import Policy

SPEC_HELP = "random[:<seed>], constant:<action 0-17>, chase_fire, teacher, dqn:<checkpoint.pt>, model:<registered name>"


def make_policy(spec: str, repeat: Optional[int] = None, device: str = "cpu") -> Union[Policy, NativeTeacher]:
    """'random', 'random:3', 'constant:0', 'chase_fire' -> a new policy instance;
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
