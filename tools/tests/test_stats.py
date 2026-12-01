import math
import unittest

import nega_stats as s
from nega_stats import AnchorResult, Pentanomial


class EloCurve(unittest.TestCase):
    def test_known_points(self):
        self.assertEqual(s.score_to_elo(0.5), 0.0)
        self.assertAlmostEqual(s.score_to_elo(0.75), 190.85, places=2)
        self.assertAlmostEqual(s.score_to_elo(0.25), -190.85, places=2)
        self.assertEqual(s.score_to_elo(1.0), math.inf)
        self.assertEqual(s.score_to_elo(0.0), -math.inf)

    def test_round_trip(self):
        for elo in (-400, -50, 0, 7.5, 120, 800):
            self.assertAlmostEqual(s.score_to_elo(s.elo_to_score(elo)), elo, places=9)


class PentanomialCounts(unittest.TestCase):
    def test_from_pair_points(self):
        p = Pentanomial.from_pair_points([0, 0.5, 1, 1, 1.5, 2, 2, 2])
        self.assertEqual(p.counts, (1, 1, 2, 1, 3))
        self.assertEqual(p.pairs, 8)

    def test_rejects_impossible_pair_score(self):
        with self.assertRaises(ValueError):
            Pentanomial.from_pair_points([2.5])
        with self.assertRaises(ValueError):
            Pentanomial.from_pair_points([0.3])

    def test_mean_and_variance(self):
        mean, var = s.pair_mean_and_variance(Pentanomial(0, 0, 1, 0, 1))
        self.assertAlmostEqual(mean, 0.75)
        self.assertAlmostEqual(var, 0.0625)


class AgreesWithFastchess(unittest.TestCase):
    """Reference numbers printed by fastchess 1.8.3-alpha for a real
    100-game match (Nega 0.3.0 vs 0.2.0): Ptnml(0-2) [0, 0, 0, 12, 38],
    "Elo: 477.99 +/- 99.34, nElo: 1012.42 +/- 68.10, LOS: 100.00 %"."""

    penta = Pentanomial(0, 0, 0, 12, 38)

    def test_elo(self):
        e = s.elo_interval(self.penta)
        self.assertAlmostEqual(e.value, 477.99, places=2)
        self.assertAlmostEqual(e.margin, 99.34, places=2)

    def test_nelo(self):
        e = s.nelo_interval(self.penta)
        self.assertAlmostEqual(e.value, 1012.42, places=2)
        self.assertAlmostEqual(e.margin, 68.10, places=2)

    def test_los(self):
        self.assertGreater(s.los(self.penta), 0.9999)


class Sprt(unittest.TestCase):
    def test_bounds(self):
        lower, upper = s.sprt_bounds(0.05, 0.05)
        self.assertAlmostEqual(lower, -2.944, places=3)
        self.assertAlmostEqual(upper, 2.944, places=3)
        with self.assertRaises(ValueError):
            s.sprt_bounds(0.6, 0.5)

    def test_llr_matches_fastchess_test_suite(self):
        # From fastchess's own unit tests (app/tests/sprt_test.cpp,
        # "logistic pentanomial 1/2"); its WL and DD counts are merged here.
        cases = [
            (Pentanomial(223, 9863, 20279 + 1000, 10037, 246), 0.5, 2.5, -3.07),
            (Pentanomial(871, 26175, 55003 + 980, 26678, 821), 0.0, 2.0, -4.98),
        ]
        for penta, elo0, elo1, expected in cases:
            with self.subTest(penta=penta):
                self.assertAlmostEqual(s.sprt_llr(penta, elo0, elo1), expected, delta=0.02)

    def test_normal_approximation_is_close(self):
        penta = Pentanomial(30, 120, 300, 140, 40)
        exact = s.sprt_llr(penta, 0, 10)
        approx = s.sprt_llr_normal(penta, 0, 10)
        self.assertAlmostEqual(exact, approx, delta=0.05 * abs(exact) + 0.05)

    def test_llr_sign_follows_the_evidence(self):
        good = Pentanomial(5, 20, 50, 40, 15)  # clearly better than 50 %
        bad = Pentanomial(15, 40, 50, 20, 5)
        self.assertGreater(s.sprt_llr(good, 0, 10), 0)
        self.assertLess(s.sprt_llr(bad, 0, 10), 0)

    def test_llr_grows_with_more_of_the_same_results(self):
        small = Pentanomial(5, 20, 50, 40, 15)
        large = Pentanomial(*(4 * c for c in small.counts))
        self.assertAlmostEqual(s.sprt_llr(large, 0, 10), 4 * s.sprt_llr(small, 0, 10), delta=0.01)

    def test_decision(self):
        self.assertEqual(s.sprt_decision(3.0), "H1")
        self.assertEqual(s.sprt_decision(-3.0), "H0")
        self.assertIsNone(s.sprt_decision(1.0))


class Intervals(unittest.TestCase):
    def test_even_match_is_centred_on_zero(self):
        penta = Pentanomial(10, 30, 60, 30, 10)
        e = s.elo_interval(penta)
        self.assertAlmostEqual(e.value, 0.0, places=9)
        self.assertAlmostEqual(-e.low, e.high, places=9)
        self.assertAlmostEqual(s.los(penta), 0.5)

    def test_more_games_shrink_the_interval(self):
        small = Pentanomial(10, 30, 60, 35, 12)
        large = Pentanomial(*(4 * c for c in small.counts))
        self.assertAlmostEqual(
            s.elo_interval(large).margin * 2, s.elo_interval(small).margin, delta=0.5
        )

    def test_higher_confidence_widens_the_interval(self):
        penta = Pentanomial(10, 30, 60, 35, 12)
        self.assertGreater(
            s.elo_interval(penta, 0.99).margin, s.elo_interval(penta, 0.95).margin
        )


class AnchorRating(unittest.TestCase):
    def test_even_score_gives_the_anchor_rating(self):
        e = s.rating_from_anchors([AnchorResult(1500, 30, 40, 30)])
        self.assertAlmostEqual(e.value, 1500, places=6)

    def test_symmetric_anchors(self):
        # 76/100 against 1600 and 24/100 against 2000: 50 % overall against
        # opponents placed symmetrically around 1800, so exactly 1800.
        results = [AnchorResult(1600, 76, 0, 24), AnchorResult(2000, 24, 0, 76)]
        self.assertAlmostEqual(s.rating_from_anchors(results).value, 1800, delta=1e-6)

    def test_recovers_a_known_rating(self):
        # A 75 % score against a single 1600 opponent is 1600 + 190.85.
        e = s.rating_from_anchors([AnchorResult(1600, 70, 10, 20)])
        self.assertAlmostEqual(e.value, 1600 + s.score_to_elo(0.75), delta=1e-6)

    def test_error_bar_shrinks_with_games(self):
        few = s.rating_from_anchors([AnchorResult(1800, 6, 8, 6)])
        many = s.rating_from_anchors([AnchorResult(1800, 60, 80, 60)])
        self.assertLess(many.margin, few.margin)

    def test_perfect_score_is_rejected(self):
        with self.assertRaises(ValueError):
            s.rating_from_anchors([AnchorResult(1500, 10, 0, 0)])


if __name__ == "__main__":
    unittest.main()
