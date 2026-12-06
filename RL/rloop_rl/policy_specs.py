"""Builds policies from short text specs, for command-line tools."""
from .opponents import ChaseFireOpponent, ConstantOpponent, RandomOpponent
from .policy import Policy

SPEC_HELP = "random[:<seed>], constant:<action 0-17>, chase_fire"


def make_policy(spec: str) -> Policy:
    """'random', 'random:3', 'constant:0' or 'chase_fire' -> a new policy instance."""
    name, _, arg = spec.partition(":")
    try:
        if name == "random":
            return RandomOpponent(int(arg) if arg else 0)
        if name == "constant" and arg:
            return ConstantOpponent(int(arg))
        if name == "chase_fire" and not arg:
            return ChaseFireOpponent()
    except ValueError as error:
        raise ValueError(f"invalid policy spec {spec!r}: {error}") from None
    raise ValueError(f"invalid policy spec {spec!r}; expected one of: {SPEC_HELP}")
