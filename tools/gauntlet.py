#!/usr/bin/env python3
"""Estimate Nega's rating by playing strength-limited Stockfish.

    python3 tools/gauntlet.py --levels 1500 1800 2100 --games 200

Stockfish's UCI_LimitStrength / UCI_Elo options make it play at a requested
rating. Nega plays a match against each level and its rating is the single
value that best explains all the results together (maximum likelihood, see
nega_stats.rating_from_anchors), with a confidence interval.

Caveat: Stockfish calibrates UCI_Elo against a rating list at its own time
control and hardware. At other time controls the anchors are approximate,
so the result is an estimate on Stockfish's scale, not an official rating.
"""

from __future__ import annotations

import argparse
import json
import random
import shutil
import sys
from pathlib import Path

import build_engine
import fastchess_runner as fc
import nega_stats as stats
from pgn_results import Game, read_games, summarize


def level_name(elo: int) -> str:
    return f"sf-{elo}"


def results_by_level(games: list[Game], nega: str, levels: list[int]) -> list[stats.AnchorResult]:
    results = []
    for level in levels:
        name = level_name(level)
        subset = [g for g in games if name in (g.white, g.black)]
        if not subset:
            continue
        s = summarize(subset, nega)
        results.append(stats.AnchorResult(level, s.wins, s.draws, s.losses))
    return results


def abnormal_endings(games: list[Game], nega: str) -> dict[str, int]:
    """Counts games that did not end normally (time forfeit, crash, ...),
    keyed by "<termination> by <loser>", so a Nega bug is told apart from an
    opponent's problem."""
    counts: dict[str, int] = {}
    for g in games:
        if g.termination in ("normal", "") or nega not in (g.white, g.black):
            continue
        points = g.points_for(nega)
        loser = "unknown" if points is None else nega if points == 0.0 else "stockfish"
        key = f"{g.termination} by {loser}"
        counts[key] = counts.get(key, 0) + 1
    return counts


def report(results: list[stats.AnchorResult], confidence: float) -> tuple[str, dict]:
    lines = [f"  {'opponent':<10} {'games':>6} {'+':>5} {'=':>5} {'-':>5} {'score':>7} {'perf':>7}"]
    rows = []
    for r in results:
        score = r.points / r.games
        perf = r.rating + stats.score_to_elo(score)
        perf_text = f"{perf:7.0f}" if abs(perf) != float("inf") else f"{'n/a':>7}"
        lines.append(
            f"  {level_name(int(r.rating)):<10} {r.games:>6} {r.wins:>5} {r.draws:>5} "
            f"{r.losses:>5} {100 * score:6.1f}% {perf_text}"
        )
        rows.append({"level": r.rating, "wins": r.wins, "draws": r.draws, "losses": r.losses})
    data: dict = {"levels": rows, "confidence": confidence}
    try:
        est = stats.rating_from_anchors(results, confidence)
    except ValueError as e:
        lines.append(f"  rating: cannot be estimated ({e}); adjust --levels")
        return "\n".join(lines), data
    pct = int(round(confidence * 100))
    lines.append(
        f"  Estimated rating: {est.value:.0f} ± {est.margin:.0f} "
        f"({pct} %: {est.low:.0f} .. {est.high:.0f}) on Stockfish's UCI_Elo scale"
    )
    data.update(rating=est.value, rating_low=est.low, rating_high=est.high)
    return "\n".join(lines), data


def main() -> None:
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--engine", default="HEAD", help="Nega revision, or WORKTREE (default HEAD)")
    parser.add_argument("--levels", type=int, nargs="+", default=[1500, 1800, 2100])
    parser.add_argument("--games", type=int, default=200, help="games per level")
    parser.add_argument("--tc", default="10+0.1", help="seconds+increment")
    parser.add_argument("--hash", type=int, default=16)
    parser.add_argument("--concurrency", type=int, default=fc.default_jobs())
    parser.add_argument("--book", type=Path, default=fc.DEFAULT_BOOK)
    parser.add_argument("--seed", type=int)
    parser.add_argument("--confidence", type=float, default=0.95)
    parser.add_argument("--stockfish", default=shutil.which("stockfish"))
    parser.add_argument("--sf-move-overhead", type=int, default=100, help="ms, Stockfish only")
    parser.add_argument("--fastchess")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--analyze", type=Path, metavar="PGN", help="only analyse an existing PGN")
    args = parser.parse_args()

    if args.analyze:
        games = read_games(args.analyze)
        nega = next(n for g in games for n in (g.white, g.black) if n.startswith("nega-"))
        levels = sorted({int(n[3:]) for g in games for n in (g.white, g.black) if n.startswith("sf-")})
        print(report(results_by_level(games, nega, levels), args.confidence)[0])
        return

    if not args.stockfish:
        sys.exit("error: stockfish not found on PATH; pass --stockfish")
    fastchess = fc.find_fastchess(args.fastchess)
    nega = build_engine.build(args.engine)
    nega_name = f"nega-{nega.label}"
    seed = args.seed if args.seed is not None else random.randrange(1, 2**31)
    run_dir = fc.new_run_dir(f"gauntlet-{nega.label}", args.out)

    command = [fastchess, "-engine", f"cmd={nega.path}", f"name={nega_name}"]
    for level in args.levels:
        command += [
            "-engine", f"cmd={args.stockfish}", f"name={level_name(level)}",
            "option.UCI_LimitStrength=true", f"option.UCI_Elo={level}", "option.Threads=1",
            # Stockfish's default 10 ms overhead is not enough with many games
            # in parallel: it lost a few games on time by 1-40 ms. Free wins
            # for Nega would inflate its rating.
            f"option.Move Overhead={args.sf_move_overhead}",
        ]  # fmt: skip
    command += [
        "-each", "proto=uci", f"tc={args.tc}", f"option.Hash={args.hash}",
        "-tournament", "gauntlet", "-seeds", "1",
        *fc.common_args(book=args.book.resolve(), rounds=(args.games + 1) // 2,
                        concurrency=args.concurrency, seed=seed),
    ]  # fmt: skip

    print(f"{nega_name} vs Stockfish {args.levels}: {args.games} games each, tc {args.tc}, seed {seed}")
    print(f"run directory: {run_dir}", flush=True)
    code = fc.run(command, run_dir, echo=False)

    pgn = run_dir / "games.pgn"
    if not pgn.exists():
        sys.exit(f"error: fastchess exited with code {code} and wrote no games; see {run_dir}")
    games = read_games(pgn)
    abnormal = abnormal_endings(games, nega_name)
    text, data = report(results_by_level(games, nega_name, args.levels), args.confidence)
    print()
    print(text)
    if abnormal:
        print(f"  WARNING: abnormal game endings, by the engine that lost: {abnormal} (see {pgn})")
    data.update(engine={"ref": nega.ref, "sha": nega.sha}, tc=args.tc, seed=seed,
                book=args.book.name, abnormal_endings=abnormal)  # fmt: skip
    (run_dir / "report.txt").write_text(text + "\n")
    (run_dir / "report.json").write_text(json.dumps(data, indent=2) + "\n")


if __name__ == "__main__":
    main()
