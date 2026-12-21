from pathlib import Path
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from align_music import RATE, compare


class MusicAlignment(unittest.TestCase):
    def test_loop_boundary(self):
        track = np.random.default_rng(7).normal(0, 1000, RATE * 3)
        capture = np.tile(track, 2)[RATE * 3 - 100:][:RATE * 2]
        rows = list(compare(track, capture, 1))
        self.assertEqual([row["source_s"] for row in rows], [2.975, 0.975])
        self.assertEqual([row["correlation"] for row in rows], [1, 1])

    def test_reject_silence(self):
        with self.assertRaises(ValueError):
            list(compare(np.ones(RATE), np.zeros(RATE), 1))


if __name__ == "__main__":
    unittest.main()
