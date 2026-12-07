"""Builds policies from short text specs, for command-line tools."""
from typing import Union

from .opponents import ChaseFireOpponent, ConstantOpponent, NativeTeacher, RandomOpponent
from .policy import Policy

SPEC_HELP = "random[:<seed>], constant:<action 0-17>, chase_fire, teacher"


def make_policy(spec: str) -> Union[Policy, NativeTeacher]:
    """'random', 'random:3', 'constant:0', 'chase_fire' -> a new policy instance;
    'teacher' -> NativeTeacher (the native teacher of the player's role)."""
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
    except ValueError as error:
        raise ValueError(f"invalid policy spec {spec!r}: {error}") from None
    raise ValueError(f"invalid policy spec {spec!r}; expected one of: {SPEC_HELP}")
