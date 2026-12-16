import json
import tempfile
import unittest
from pathlib import Path

import numpy as np
import rloop_native as rn


class ReplayNativeTest(unittest.TestCase):
    def test_teacher_repeat_and_reset(self):
        config = rn.ArenaConfig()
        config.max_ticks = 7
        original = rn.ArenaConfig().map
        vec = rn.VecArena(2, 2)
        vec.reset_envs([0, 1], [42, 43], [config, config], [["teacher", None], [None, None]])
        vec.begin_replay(0, "test-map", original, [["teacher", "", ""], ["external", "", ""]])
        actions = np.array([[-1, 0], [0, 0]], dtype=np.int64)
        vec.step(actions, repeat=4)
        vec.step(actions, repeat=4)
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(vec.save_completed_replay(1, directory, "training", "test-map", original), "")
            path = Path(vec.save_completed_replay(0, directory, "training", "test-map", original))
            self.assertEqual(path.name, "(RL Training) Ranged vs Scout #1.rloopreplay")
            rn.verify_replay_file(str(path), "test-map", original)
            records = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines()]
            self.assertEqual(len(records), 8)
            self.assertEqual(records[0]["seed"], "42")
            self.assertEqual([int(r["tick"]) for r in records[1:]], list(range(1, 8)))
            self.assertTrue(all(0 <= r["actions"][0] <= 17 for r in records[1:]))
            self.assertEqual(vec.save_completed_replay(0, directory, "training", "test-map", original), "")
            vec.reset_envs([0], [44], [config])
            vec.begin_replay(0, "test-map", original, [["external", "", ""], ["external", "", ""]])
            vec.step(np.zeros((2, 2), dtype=np.int64))
            vec.reset_envs([0], [45], [config])
            self.assertEqual(vec.save_completed_replay(0, directory, "training", "test-map", original), "")
            self.assertEqual(len(list(Path(directory).glob("*.rloopreplay"))), 1)
