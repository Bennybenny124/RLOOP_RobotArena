"""Opt-in formal ReplayV1 recording; no effect on training RNG or rewards."""
import copy
import os
from pathlib import Path

from .opponents import NativeTeacher


class ReplayRecording:
    """Record ordinal 0 and every Nth episode/match thereafter (N=1: all).

    original_map is the immutable map definition BEFORE episode overrides.
    The caller must supply its stable map ID. The native codec verifies the
    geometry and all resolved values. Selection does not consume any RNG.
    """

    def __init__(self, directory, map_id, original_map, every=1, identity=""):
        if not isinstance(every, int) or isinstance(every, bool) or every < 1:
            raise ValueError("replay every must be a positive integer")
        if not isinstance(map_id, str) or not map_id.strip():
            raise ValueError("replay map_id must be nonempty")
        if not os.fspath(directory):
            raise ValueError("replay directory must be nonempty")
        self.directory = os.fspath(directory)
        self.map_id = map_id
        self.original_map = copy.deepcopy(original_map)
        self.every = every
        self.identity = identity

    def selected(self, ordinal):
        return ordinal % self.every == 0

    def begin(self, vec, index, controllers):
        vec.begin_replay(int(index), self.map_id, self.original_map, controllers)

    def save(self, vec, index, source):
        path = vec.save_completed_replay(int(index), self.directory, source, self.map_id, self.original_map)
        if not path:
            raise RuntimeError("selected replay did not complete")
        return path


def policy_metadata(policy, identity=""):
    """Identity is descriptive, not a dependency or a claim of a published UE model."""
    kind = "teacher" if isinstance(policy, NativeTeacher) else "policy"
    return [kind, "", identity or type(policy).__name__]


def add_replay_arguments(parser, training=False):
    parser.add_argument("--replay-dir", default=str(Path(__file__).resolve().parents[2] / "Saved" / "Replays"),
                        help="formal ReplayV1 output directory")
    parser.add_argument("--replay-map-id", default=None,
                        help="stable ID of the immutable base map (required when recording)")
    parser.add_argument("--replay-every", type=int, default=0,
                        help="0: off; 1: all; N: every Nth " + ("training episode" if training else "evaluation match"))
    if training:
        parser.add_argument("--eval-replay-every", type=int, default=0,
                            help="0: off; 1: all; N: every Nth periodic evaluation match")


def validate_replay_arguments(parser, args):
    values = [args.replay_every, getattr(args, "eval_replay_every", 0)]
    if any(v < 0 for v in values):
        parser.error("replay intervals must be nonnegative")
    if any(values) and (not args.replay_map_id or not args.replay_map_id.strip()):
        parser.error("--replay-map-id is required when recording replays")


def recording_from_args(args, original_map, evaluation=False):
    every = getattr(args, "eval_replay_every", 0) if evaluation else args.replay_every
    if every == 0:
        return None
    return ReplayRecording(args.replay_dir, args.replay_map_id, original_map, every, getattr(args, "name", ""))
