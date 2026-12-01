"""Read game results from a fastchess PGN and turn them into statistics.

Only the tag section of each game is needed. fastchess plays every opening
twice with colours reversed and gives both games the same Round tag, so
games are paired by round.
"""

from __future__ import annotations

import re
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

from nega_stats import Pentanomial

_TAG = re.compile(r'^\[(\w+)\s+"(.*)"\]\s*$')
_POINTS = {"1-0": (1.0, 0.0), "0-1": (0.0, 1.0), "1/2-1/2": (0.5, 0.5)}


@dataclass(frozen=True)
class Game:
    round: str
    white: str
    black: str
    result: str  # "1-0", "0-1", "1/2-1/2" or "*"
    termination: str = ""

    def points_for(self, engine: str) -> float | None:
        """Points scored by `engine` in this game, or None if unfinished."""
        if self.result not in _POINTS:
            return None
        white, black = _POINTS[self.result]
        if engine == self.white:
            return white
        if engine == self.black:
            return black
        raise ValueError(f"{engine!r} did not play in this game")


def parse_games(text: str) -> list[Game]:
    games: list[Game] = []
    tags: dict[str, str] = {}

    def flush() -> None:
        if "White" in tags and "Black" in tags:
            games.append(
                Game(
                    round=tags.get("Round", "?"),
                    white=tags["White"],
                    black=tags["Black"],
                    result=tags.get("Result", "*"),
                    termination=tags.get("Termination", ""),
                )
            )
        tags.clear()

    for line in text.splitlines():
        m = _TAG.match(line)
        if m:
            if m.group(1) == "Event" and tags:
                flush()  # a new game starts
            tags[m.group(1)] = m.group(2)
    flush()
    return games


def read_games(path: Path) -> list[Game]:
    return parse_games(path.read_text(errors="replace"))


@dataclass
class MatchSummary:
    engine: str
    opponent: str
    wins: int = 0
    draws: int = 0
    losses: int = 0
    unfinished: int = 0
    penta: Pentanomial = field(default_factory=Pentanomial)
    unpaired_games: int = 0  # finished games whose partner game is missing
    terminations: Counter[str] = field(default_factory=Counter)

    @property
    def games(self) -> int:
        return self.wins + self.draws + self.losses

    @property
    def score(self) -> float:
        return (self.wins + 0.5 * self.draws) / self.games if self.games else 0.0


def summarize(games: list[Game], engine: str) -> MatchSummary:
    """Results of `engine` against its (single) opponent."""
    opponents = {g.black if g.white == engine else g.white for g in games}
    opponents.discard(engine)
    if len(opponents) != 1:
        raise ValueError(f"expected one opponent for {engine!r}, found {sorted(opponents)}")
    summary = MatchSummary(engine, opponents.pop())

    by_round: dict[str, list[float]] = {}
    for g in games:
        summary.terminations[g.termination or "unknown"] += 1
        points = g.points_for(engine)
        if points is None:
            summary.unfinished += 1
            continue
        if points == 1.0:
            summary.wins += 1
        elif points == 0.5:
            summary.draws += 1
        else:
            summary.losses += 1
        by_round.setdefault(g.round, []).append(points)

    pair_points = []
    for points in by_round.values():
        if len(points) == 2:
            pair_points.append(sum(points))
        else:
            summary.unpaired_games += len(points)
    summary.penta = Pentanomial.from_pair_points(pair_points)
    return summary


def detect_engine(games: list[Game], prefix: str = "test-") -> str:
    """Finds the engine under test by its name prefix."""
    names = {g.white for g in games} | {g.black for g in games}
    matches = sorted(n for n in names if n.startswith(prefix))
    if len(matches) != 1:
        raise ValueError(f"cannot tell which engine is under test among {sorted(names)}")
    return matches[0]
