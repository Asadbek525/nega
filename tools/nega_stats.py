"""Match statistics: Elo difference, error bars, LOS and SPRT.

Everything here is pure arithmetic on game results, so it can be unit-tested
and re-run on any PGN. Only the standard library is used.

Pentanomial results
-------------------
Engine matches play every opening twice, once with each colour. The two games
form a *pair*, and a pair can end in five ways for the engine under test:

    LL (0 points), LD (0.5), DD or WL (1), WD (1.5), WW (2)

Treating the pair, not the single game, as the unit of measurement removes
most of the noise that comes from the opening itself (an opening that favours
White gives each engine one good game and one bad one). The variance of the
pair score is what the error bars and the SPRT use. Scores below are
normalised to [0, 1]: a pair worth 1.5 points is 0.75.

Elo
---
Logistic Elo maps an expected score s to a rating difference:

    elo = -400 * log10(1/s - 1)

so 50 % is 0 Elo, 64 % is about +100 and 76 % is about +200.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from statistics import NormalDist

# Normalised pair scores of the five pentanomial outcomes, worst first.
PAIR_SCORES = (0.0, 0.25, 0.5, 0.75, 1.0)

# 800 / ln(10): the slope of the logistic Elo curve at 50 %, scaled so that
# normalised Elo is in the same "units" as logistic Elo near equality.
_NELO_SCALE = 800.0 / math.log(10.0)


@dataclass(frozen=True)
class Pentanomial:
    """Counts of game pairs by outcome for the engine under test."""

    ll: int = 0  # lost both games
    ld: int = 0  # one loss, one draw
    dd_wl: int = 0  # two draws, or one win and one loss
    wd: int = 0  # one win, one draw
    ww: int = 0  # won both games

    @property
    def counts(self) -> tuple[int, int, int, int, int]:
        return (self.ll, self.ld, self.dd_wl, self.wd, self.ww)

    @property
    def pairs(self) -> int:
        return sum(self.counts)

    @staticmethod
    def from_pair_points(points: list[float]) -> Pentanomial:
        """Builds the counts from per-pair point totals (0, 0.5, ..., 2)."""
        buckets = [0] * 5
        for p in points:
            index = round(p * 2)
            if not 0 <= index <= 4 or abs(p * 2 - index) > 1e-9:
                raise ValueError(f"invalid pair score {p}")
            buckets[index] += 1
        return Pentanomial(*buckets)


@dataclass(frozen=True)
class Estimate:
    """A point estimate with a symmetric-in-score confidence interval."""

    value: float
    low: float
    high: float

    @property
    def margin(self) -> float:
        """Half the width of the interval (the "±" figure)."""
        return (self.high - self.low) / 2.0


def score_to_elo(score: float) -> float:
    if score <= 0.0:
        return -math.inf
    if score >= 1.0:
        return math.inf
    return -400.0 * math.log10(1.0 / score - 1.0)


def elo_to_score(elo: float) -> float:
    return 1.0 / (1.0 + 10.0 ** (-elo / 400.0))


def pair_mean_and_variance(penta: Pentanomial) -> tuple[float, float]:
    """Mean and variance of the normalised pair score."""
    n = penta.pairs
    if n == 0:
        raise ValueError("no complete pairs")
    mean = sum(c * x for c, x in zip(penta.counts, PAIR_SCORES)) / n
    var = sum(c * (x - mean) ** 2 for c, x in zip(penta.counts, PAIR_SCORES)) / n
    return mean, var


def _z(confidence: float) -> float:
    """Two-sided normal quantile, e.g. 1.96 for 95 %."""
    return NormalDist().inv_cdf(0.5 + confidence / 2.0)


def score_interval(penta: Pentanomial, confidence: float = 0.95) -> Estimate:
    """Expected score with a normal-approximation confidence interval."""
    mean, var = pair_mean_and_variance(penta)
    stderr = math.sqrt(var / penta.pairs)
    delta = _z(confidence) * stderr
    return Estimate(mean, mean - delta, mean + delta)


def elo_interval(penta: Pentanomial, confidence: float = 0.95) -> Estimate:
    """Logistic Elo difference. The interval is computed on the score and
    then mapped through the Elo curve, so it is not symmetric in Elo; the
    reported margin is half its width."""
    s = score_interval(penta, confidence)
    return Estimate(score_to_elo(s.value), score_to_elo(s.low), score_to_elo(s.high))


def nelo_interval(penta: Pentanomial, confidence: float = 0.95) -> Estimate:
    """Normalised Elo: the score advantage divided by its own standard
    deviation (per game), scaled to look like Elo near 50 %. Unlike
    logistic Elo it does not depend on how drawish the match was, which
    makes results at different time controls comparable."""
    mean, var = pair_mean_and_variance(penta)
    if var == 0.0:
        inf = math.copysign(math.inf, mean - 0.5) if mean != 0.5 else 0.0
        return Estimate(inf, inf, inf)
    per_game_sigma = math.sqrt(2.0 * var)
    value = (mean - 0.5) / per_game_sigma * _NELO_SCALE
    delta = _z(confidence) * math.sqrt(var / penta.pairs) / per_game_sigma * _NELO_SCALE
    return Estimate(value, value - delta, value + delta)


def los(penta: Pentanomial) -> float:
    """Likelihood of superiority: the probability that the engine under
    test is really stronger, given these results (normal approximation)."""
    mean, var = pair_mean_and_variance(penta)
    if var == 0.0:
        return 1.0 if mean > 0.5 else 0.0 if mean < 0.5 else 0.5
    return NormalDist().cdf((mean - 0.5) / math.sqrt(var / penta.pairs))


# --- SPRT -------------------------------------------------------------------
#
# A sequential probability ratio test decides between two hypotheses while
# the games are still being played:
#
#   H0: the change is worth elo0 (typically 0: no gain)
#   H1: the change is worth elo1 (the smallest gain worth accepting)
#
# After every pair it compares how likely the results are under H1 versus
# H0, as a log-likelihood ratio (LLR). The test stops as soon as the LLR
# leaves the interval (ln(beta/(1-alpha)), ln((1-beta)/alpha)). Alpha is
# the chance of accepting a change that is really worth elo0, beta the
# chance of rejecting one that is really worth elo1. On average this needs
# far fewer games than a fixed-length match of the same reliability.
#
# The result distribution is not known, only its five observed
# frequencies. The *generalised* SPRT therefore asks, for each hypothesis,
# "what is the most likely pentanomial distribution whose expected score is
# exactly s0 (or s1)?" and compares those two distributions.


def sprt_bounds(alpha: float = 0.05, beta: float = 0.05) -> tuple[float, float]:
    """LLR thresholds (lower, upper): below accepts H0, above accepts H1."""
    if not (0.0 < alpha < 1.0 and 0.0 < beta < 1.0 and alpha + beta < 1.0):
        raise ValueError("alpha and beta must be in (0, 1) with alpha + beta < 1")
    return math.log(beta / (1.0 - alpha)), math.log((1.0 - beta) / alpha)


def _regularised_frequencies(penta: Pentanomial) -> tuple[float, list[float]]:
    # An outcome that has not happened yet must not get probability zero, or
    # the log-likelihood is undefined. Like fastchess, count it as 0.001.
    counts = [c if c > 0 else 1e-3 for c in penta.counts]
    total = sum(counts)
    return total, [c / total for c in counts]


def _constrained_mle(freqs: list[float], s: float) -> list[float]:
    """Maximum-likelihood distribution over PAIR_SCORES with mean exactly s,
    given observed frequencies. By Lagrange multipliers the answer has the
    form p_i = f_i / (1 + theta * (x_i - s)), where theta solves
        sum_i f_i * (x_i - s) / (1 + theta * (x_i - s)) = 0.
    That function decreases in theta, so bisection finds the root.
    (Van den Bergh, "Comparing the approximations for the generalized log
    likelihood ratio of a multinomial distribution".)"""
    xs = PAIR_SCORES
    lo = -1.0 / (xs[-1] - s)  # keeps every denominator positive
    hi = -1.0 / (xs[0] - s)

    def g(theta: float) -> float:
        return sum(f * (x - s) / (1.0 + theta * (x - s)) for f, x in zip(freqs, xs))

    for _ in range(200):
        mid = (lo + hi) / 2.0
        if g(mid) > 0.0:
            lo = mid
        else:
            hi = mid
    theta = (lo + hi) / 2.0
    return [f / (1.0 + theta * (x - s)) for f, x in zip(freqs, xs)]


def sprt_llr(penta: Pentanomial, elo0: float, elo1: float) -> float:
    """Generalised SPRT log-likelihood ratio for logistic Elo bounds."""
    if elo0 >= elo1:
        raise ValueError("elo0 must be less than elo1")
    total, freqs = _regularised_frequencies(penta)
    p0 = _constrained_mle(freqs, elo_to_score(elo0))
    p1 = _constrained_mle(freqs, elo_to_score(elo1))
    return total * sum(f * (math.log(a) - math.log(b)) for f, a, b in zip(freqs, p1, p0))


def sprt_llr_normal(penta: Pentanomial, elo0: float, elo1: float) -> float:
    """The same LLR under a normal approximation, which is easier to read:
    with N pairs, observed mean m and variance v,

        LLR = N * (s1 - s0) * (2m - s0 - s1) / (2v)

    It is positive when m is closer to s1 than to s0 and grows linearly with
    the number of pairs. Close to sprt_llr() once a few hundred games are in.
    """
    mean, var = pair_mean_and_variance(penta)
    s0, s1 = elo_to_score(elo0), elo_to_score(elo1)
    if var == 0.0:
        return math.copysign(math.inf, 2 * mean - s0 - s1)
    return penta.pairs * (s1 - s0) * (2.0 * mean - s0 - s1) / (2.0 * var)


def sprt_decision(llr: float, alpha: float = 0.05, beta: float = 0.05) -> str | None:
    """'H1' (accept the change), 'H0' (reject it) or None (keep playing)."""
    lower, upper = sprt_bounds(alpha, beta)
    if llr >= upper:
        return "H1"
    if llr <= lower:
        return "H0"
    return None


# --- Rating against fixed anchors -------------------------------------------


@dataclass(frozen=True)
class AnchorResult:
    """Games against one opponent of known rating."""

    rating: float
    wins: int
    draws: int
    losses: int

    @property
    def games(self) -> int:
        return self.wins + self.draws + self.losses

    @property
    def points(self) -> float:
        return self.wins + 0.5 * self.draws


def rating_from_anchors(results: list[AnchorResult], confidence: float = 0.95) -> Estimate:
    """Maximum-likelihood rating R from games against rated opponents.

    The expected score against an opponent rated r is E(R) = 1/(1+10^((r-R)/400)).
    The likelihood is maximised where total points equal total expected
    points, sum(points_i) = sum(n_i * E_i(R)); the right-hand side grows with
    R, so bisection finds it. The error bar uses the observed per-game score
    variance (draws make it smaller than the binomial one) divided by the
    slope of expected points with respect to R.
    """
    results = [r for r in results if r.games > 0]
    if not results:
        raise ValueError("no games")
    total_points = sum(r.points for r in results)
    total_games = sum(r.games for r in results)
    if total_points <= 0.0 or total_points >= total_games:
        raise ValueError("cannot estimate a rating from a 0 % or 100 % score")

    def expected_points(rating: float) -> float:
        return sum(r.games * elo_to_score(rating - r.rating) for r in results)

    lo = min(r.rating for r in results) - 2000.0
    hi = max(r.rating for r in results) + 2000.0
    for _ in range(200):
        mid = (lo + hi) / 2.0
        if expected_points(mid) < total_points:
            lo = mid
        else:
            hi = mid
    rating = (lo + hi) / 2.0

    k = math.log(10.0) / 400.0
    slope = 0.0  # d(expected points)/dR
    variance = 0.0  # variance of total points
    for r in results:
        e = elo_to_score(rating - r.rating)
        slope += r.games * e * (1.0 - e) * k
        mean = r.points / r.games
        per_game_var = (r.wins + 0.25 * r.draws) / r.games - mean * mean
        variance += r.games * per_game_var
    delta = _z(confidence) * math.sqrt(variance) / slope
    return Estimate(rating, rating - delta, rating + delta)
