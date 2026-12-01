#!/usr/bin/env python3
"""Generate a balanced opening book for engine matches, using Stockfish.

    python3 tools/make_book.py --count 2000 -o tools/books/nega-8ply.epd

Each opening is built move by move from the start position: at every ply
Stockfish lists its best few moves (MultiPV) and one of those within a
small margin of the best is picked at random. The result looks like real
opening play rather than random moves, but varies a lot. After the last ply
the position is searched more deeply and kept only if it is close to equal,
so neither engine starts with a decisive advantage, and duplicates are
dropped.

Every opening has its own random seed and Stockfish's hash is cleared
before it, so the same arguments and Stockfish version reproduce the same
book, however many worker processes are used.
"""

from __future__ import annotations

import argparse
import os
import random
import shutil
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from uci_engine import UciEngine

_engine: UciEngine | None = None
_settings: argparse.Namespace | None = None


def _init_worker(settings: argparse.Namespace) -> None:
    global _engine, _settings
    _settings = settings
    _engine = UciEngine(
        [settings.stockfish], {"Threads": 1, "Hash": 16, "MultiPV": settings.multipv}
    )


def _make_opening(index: int) -> tuple[int, str | None, int | None]:
    """Builds opening number `index`; returns (index, epd, eval) or a None
    epd when the opening was discarded."""
    assert _engine is not None and _settings is not None
    s, engine = _settings, _engine
    rng = random.Random(f"{s.seed}:{index}")
    engine.new_game()
    engine.set_option("MultiPV", s.multipv)
    moves: list[str] = []
    for _ in range(s.plies):
        engine.set_position(moves=moves)
        _, lines = engine.go_depth(s.pick_depth)
        if not lines:
            return index, None, None  # game over before the opening ended
        best = lines[0].score_cp
        choices = [line.moves[0] for line in lines if line.score_cp >= best - s.pick_margin]
        moves.append(rng.choice(choices))

    engine.set_option("MultiPV", 1)
    engine.set_position(moves=moves)
    _, lines = engine.go_depth(s.eval_depth)
    if not lines or abs(lines[0].score_cp) > s.max_eval:
        return index, None, None
    fen = engine.fen()
    epd = " ".join(fen.split()[:4])  # board, side, castling, en passant
    return index, epd, lines[0].score_cp


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("-o", "--output", type=Path, required=True)
    parser.add_argument("--count", type=int, default=2000, help="openings to produce")
    parser.add_argument("--plies", type=int, default=8, help="length of each opening")
    parser.add_argument("--multipv", type=int, default=4, help="candidate moves per ply")
    parser.add_argument("--pick-margin", type=int, default=40, help="cp below best still allowed")
    parser.add_argument("--pick-depth", type=int, default=8)
    parser.add_argument("--eval-depth", type=int, default=14)
    parser.add_argument("--max-eval", type=int, default=50, help="max |cp| of the final position")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    parser.add_argument("--stockfish", default=shutil.which("stockfish"))
    args = parser.parse_args()
    if not args.stockfish:
        sys.exit("error: stockfish not found on PATH; pass --stockfish")

    seen: set[str] = set()
    book: list[str] = []
    evals: list[int] = []
    attempts = 0
    next_index = 0
    with ProcessPoolExecutor(args.jobs, initializer=_init_worker, initargs=(args,)) as pool:
        while len(book) < args.count:
            # Work in batches and keep results in index order, so the book
            # does not depend on which worker finished first.
            batch = range(next_index, next_index + 4 * args.jobs * 8)
            next_index = batch.stop
            for _, epd, score in sorted(pool.map(_make_opening, batch)):
                attempts += 1
                if epd is None or epd in seen:
                    continue
                seen.add(epd)
                book.append(epd)
                assert score is not None
                evals.append(score)
                if len(book) == args.count:
                    break
            print(f"\r{len(book)}/{args.count} openings ({attempts} tried)", end="", file=sys.stderr)
    print(file=sys.stderr)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text("\n".join(book) + "\n")
    mean = sum(evals) / len(evals)
    print(
        f"wrote {len(book)} openings to {args.output} "
        f"(kept {len(book)}/{attempts}, mean eval {mean:+.1f} cp for the side to move)"
    )


if __name__ == "__main__":
    main()
