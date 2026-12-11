import unittest
from pathlib import Path

import build_engine


class WorktreeBuildDirTest(unittest.TestCase):
    def test_every_checkout_gets_its_own_build_directory(self):
        a = build_engine.worktree_build_dir(Path("/home/me/nega"))
        b = build_engine.worktree_build_dir(Path("/home/me/nega-copy"))
        self.assertNotEqual(a, b)
        self.assertEqual(a, build_engine.worktree_build_dir(Path("/home/me/nega")))


if __name__ == "__main__":
    unittest.main()
