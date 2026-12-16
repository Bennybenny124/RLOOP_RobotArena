import tempfile
import unittest
from pathlib import Path

import numpy as np
import rloop_native as rn
from rloop_rl import ConstantOpponent, NativeTeacher, ReplayRecording, ScenarioSampler, TrainEnv, run_matches


class ReplayRecordingTest(unittest.TestCase):
    def test_training_sampling(self):
        c = rn.ArenaConfig()
        c.max_ticks = 3
        original = rn.ArenaConfig().map
        with tempfile.TemporaryDirectory() as directory:
            replay = ReplayRecording(directory, "test-map", original, every=2, identity="test-run")
            sampler = ScenarioSampler("tank_vs_ranged", base_config=c, spawn="random")
            env = TrainEnv(2, sampler, NativeTeacher(), repeat=3, num_threads=2, replay_recording=replay)
            env.reset()
            for _ in range(2):
                _, _, _, done, info = env.step(np.zeros(2, dtype=np.int64))
                self.assertTrue(np.all(done))
                self.assertIn("replay_path", info["episodes"][0])
                self.assertNotIn("replay_path", info["episodes"][1])
            files = list(Path(directory).glob("*.rloopreplay"))
            self.assertEqual(len(files), 2)
            for path in files:
                self.assertTrue(path.name.startswith("(RL Training) "))
                rn.verify_replay_file(str(path), "test-map", original)

    def test_evaluation_sampling(self):
        c = rn.ArenaConfig()
        c.max_ticks = 3
        original = rn.ArenaConfig().map
        with tempfile.TemporaryDirectory() as directory:
            replay = ReplayRecording(directory, "test-map", original, every=2)
            report = run_matches(ConstantOpponent(), NativeTeacher(), "tank_vs_ranged", [12, 13],
                                 repeat=2, base_config=c, replay_recording=replay)
            self.assertEqual(["replay_path" in r for r in report.records], [True, False, True, False])
            files = list(Path(directory).glob("*.rloopreplay"))
            self.assertEqual(len(files), 2)
            for path in files:
                self.assertTrue(path.name.startswith("(RL Evaluation) "))
                rn.verify_replay_file(str(path), "test-map", original)
