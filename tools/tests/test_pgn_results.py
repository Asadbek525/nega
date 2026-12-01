import unittest

from pgn_results import detect_engine, parse_games, summarize

PGN = """\
[Event "Fastchess Tournament"]
[Round "1"]
[White "test-A"]
[Black "base-B"]
[Result "1-0"]
[Termination "normal"]

1. e4 e5 1-0

[Event "Fastchess Tournament"]
[Round "1"]
[White "base-B"]
[Black "test-A"]
[Result "1/2-1/2"]
[Termination "normal"]

1. e4 e5 1/2-1/2

[Event "Fastchess Tournament"]
[Round "2"]
[White "base-B"]
[Black "test-A"]
[Result "1-0"]
[Termination "time forfeit"]

1. d4 1-0

[Event "Fastchess Tournament"]
[Round "2"]
[White "test-A"]
[Black "base-B"]
[Result "1-0"]
[Termination "normal"]

1. d4 1-0

[Event "Fastchess Tournament"]
[Round "3"]
[White "test-A"]
[Black "base-B"]
[Result "0-1"]
[Termination "normal"]

1. c4 0-1

[Event "Fastchess Tournament"]
[Round "3"]
[White "base-B"]
[Black "test-A"]
[Result "*"]
[Termination "abandoned"]

1. c4 *
"""


class ParseAndSummarize(unittest.TestCase):
    def setUp(self):
        self.games = parse_games(PGN)

    def test_parses_every_game(self):
        self.assertEqual(len(self.games), 6)
        self.assertEqual(self.games[2].termination, "time forfeit")
        self.assertEqual(self.games[0].points_for("test-A"), 1.0)
        self.assertEqual(self.games[0].points_for("base-B"), 0.0)
        self.assertIsNone(self.games[5].points_for("test-A"))

    def test_detects_engine_under_test(self):
        self.assertEqual(detect_engine(self.games), "test-A")

    def test_summary(self):
        s = summarize(self.games, "test-A")
        self.assertEqual(s.opponent, "base-B")
        self.assertEqual((s.wins, s.draws, s.losses, s.unfinished), (2, 1, 2, 1))
        # Round 1: 1.5 points (WD), round 2: 1 point (WL); round 3 has an
        # unfinished game, so its finished game cannot be paired.
        self.assertEqual(s.penta.counts, (0, 0, 1, 1, 0))
        self.assertEqual(s.unpaired_games, 1)
        self.assertEqual(s.terminations["time forfeit"], 1)
        self.assertAlmostEqual(s.score, 2.5 / 5)

    def test_summary_from_the_other_side_is_mirrored(self):
        s = summarize(self.games, "base-B")
        self.assertEqual((s.wins, s.draws, s.losses), (2, 1, 2))
        self.assertEqual(s.penta.counts, (0, 1, 1, 0, 0))


if __name__ == "__main__":
    unittest.main()
