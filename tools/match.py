#!/usr/bin/env python3
"""Test a change: play two versions of Nega against each other and report
the Elo difference with error bars, optionally as an SPRT.

    # Is the working tree better than HEAD? Stop as soon as an SPRT decides.
    python3 tools/match.py --sprt

    # Fixed-length match between two revisions.
    python3 tools/match.py --test v0.3.0 --base v0.2.0 --games 400

    # Re-analyse the games of an earlier run.
    python3 tools/match.py --analyze matches/<run>/games.pgn

Both versions are built in Release mode from git (see build_engine.py) and
play paired games from a balanced opening book, each opening once with each
colour. Results are computed from the PGN by nega_stats.py; fastchess's own
summary is printed next to them as a cross-check. Everything a run produces
(PGN, logs, report.json) goes to matches/<timestamp>-<name>/.
"""

from __future__ import annotations

import argparse
import json
import random
import sys
from pathlib import Path

import build_engine
import fastchess_runner as fc
import nega_stats as stats
from pgn_results import MatchSummary, detect_engine, read_games, summarize

# Terminations that indicate an engine bug rather than a chess result.
_BAD_TERMINATIONS = ("time forfeit", "illegal move", "abandoned", "stall", "disconnect", "crash")


def engine_name(role: str, build: build_engine.EngineBuild) -> str:
    return f"{role}-{build.label}"


def option_args(options: list[str]) -> list[str]:
    """fastchess arguments for UCI options given as NAME=VALUE, e.g.
    ["Threads=4"] -> ["option.Threads=4"]. Option names may contain spaces."""
    args = []
    for option in options:
        name, sep, value = option.partition("=")
        if not sep or not name.strip() or not value.strip():
            raise ValueError(f"expected NAME=VALUE, got {option!r}")
        args.append(f"option.{name.strip()}={value.strip()}")
    return args


def report(
    summary: MatchSummary,
    *,
    confidence: float,
    sprt: tuple[float, float] | None,
    alpha: float,
    beta: float,
) -> tuple[str, dict]:
    """Human-readable report and the same numbers as a dict."""
    out: list[str] = []
    data: dict = {
        "engine": summary.engine,
        "opponent": summary.opponent,
        "games": summary.games,
        "wins": summary.wins,
        "draws": summary.draws,
        "losses": summary.losses,
        "score": summary.score,
        "pentanomial": list(summary.penta.counts),
        "confidence": confidence,
    }
    pct = int(round(confidence * 100))
    out.append(f"{summary.engine} vs {summary.opponent}")
    out.append(
        f"  Games      {summary.games}:  +{summary.wins} ={summary.draws} -{summary.losses}"
        f"   score {100 * summary.score:.1f} %"
    )
    out.append(
        f"  Pairs      {summary.penta.pairs}:  [LL LD DD/WL WD WW] = {list(summary.penta.counts)}"
    )

    if summary.penta.pairs >= 2:
        elo = stats.elo_interval(summary.penta, confidence)
        nelo = stats.nelo_interval(summary.penta, confidence)
        los = stats.los(summary.penta)
        out.append(
            f"  Elo        {elo.value:+.1f} ± {elo.margin:.1f}  ({pct} %: {elo.low:+.1f} .. {elo.high:+.1f})"
        )
        out.append(f"  nElo       {nelo.value:+.1f} ± {nelo.margin:.1f}")
        out.append(f"  LOS        {100 * los:.1f} %  (probability that {summary.engine} is stronger)")
        data.update(
            elo=elo.value, elo_low=elo.low, elo_high=elo.high,
            nelo=nelo.value, nelo_margin=nelo.margin, los=los,
        )  # fmt: skip
    else:
        out.append("  (not enough complete pairs for error bars)")

    if sprt is not None:
        elo0, elo1 = sprt
        lower, upper = stats.sprt_bounds(alpha, beta)
        llr = stats.sprt_llr(summary.penta, elo0, elo1) if summary.penta.pairs else 0.0
        decision = stats.sprt_decision(llr, alpha, beta)
        # What H1 means depends on the bounds: [0, 5] asks "is it a gain?",
        # [-5, 0] asks "is it at least not a loss?" (for refactors and fixes).
        verdict = {
            "H1": f"H1 accepted: closer to {elo1:+g} Elo than to {elo0:+g}"
            + (" (an improvement)" if elo0 >= 0 else " (no regression)" if elo1 <= 0 else ""),
            "H0": f"H0 accepted: closer to {elo0:+g} Elo than to {elo1:+g}"
            + (" (not an improvement)" if elo0 >= 0 else " (a regression)" if elo1 <= 0 else ""),
            None: "inconclusive (no decision yet)",
        }[decision]
        out.append(
            f"  SPRT       [{elo0:g}, {elo1:g}] alpha={alpha:g} beta={beta:g}:  "
            f"LLR {llr:+.2f} ({lower:+.2f}, {upper:+.2f})  ->  {verdict}"
        )
        data.update(sprt={"elo0": elo0, "elo1": elo1, "alpha": alpha, "beta": beta,
                          "llr": llr, "lower": lower, "upper": upper, "decision": decision})  # fmt: skip

    bad = {t: n for t, n in summary.terminations.items() if any(b in t.lower() for b in _BAD_TERMINATIONS)}
    if summary.unfinished:
        bad["unfinished"] = summary.unfinished
    if bad:
        out.append(f"  WARNING    abnormal game endings: {bad}")
    data["terminations"] = dict(summary.terminations)
    return "\n".join(out), data


def parse_tc(text: str) -> str:
    base, _, inc = text.partition("+")
    try:
        float(base)
        float(inc or 0)
    except ValueError:
        raise argparse.ArgumentTypeError("time control must look like 8+0.08 (seconds)")
    return text


def main() -> None:
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--test", default=build_engine.WORKTREE,
                        help="version under test: git revision or WORKTREE (default)")
    parser.add_argument("--base", default="HEAD", help="baseline git revision (default HEAD)")
    length = parser.add_mutually_exclusive_group()
    length.add_argument("--games", type=int, help="play a fixed number of games (default 400)")
    length.add_argument("--sprt", nargs="*", type=float, metavar=("ELO0", "ELO1"),
                        help="run an SPRT with logistic Elo bounds (default 0 10)")
    parser.add_argument("--alpha", type=float, default=0.05)
    parser.add_argument("--beta", type=float, default=0.05)
    parser.add_argument("--max-games", type=int, default=20000, help="SPRT game cap")
    parser.add_argument("--tc", type=parse_tc, default="8+0.08", help="seconds+increment")
    parser.add_argument("--hash", type=int, default=16, help="hash size in MB per engine")
    parser.add_argument("--test-option", action="append", default=[], metavar="NAME=VALUE",
                        help="UCI option for the version under test only (repeatable), "
                             "e.g. --test-option Threads=4")
    parser.add_argument("--base-option", action="append", default=[], metavar="NAME=VALUE",
                        help="UCI option for the baseline only (repeatable)")
    parser.add_argument("--concurrency", type=int, default=fc.default_jobs())
    parser.add_argument("--book", type=Path, default=fc.DEFAULT_BOOK)
    parser.add_argument("--seed", type=int, help="opening order seed (default: random)")
    parser.add_argument("--confidence", type=float, default=0.95)
    parser.add_argument("--out", type=Path, help="run directory (default matches/<timestamp>-...)")
    parser.add_argument("--fastchess", help="fastchess binary (default $FASTCHESS or PATH)")
    parser.add_argument("--analyze", type=Path, metavar="PGN", help="only analyse an existing PGN")
    parser.add_argument("--engine", help="with --analyze: engine to report on (default: the test-* one)")
    args = parser.parse_args()

    sprt: tuple[float, float] | None = None
    if args.sprt is not None:
        if len(args.sprt) not in (0, 2):
            parser.error("--sprt takes no values or exactly two (ELO0 ELO1)")
        sprt = (args.sprt[0], args.sprt[1]) if args.sprt else (0.0, 10.0)
        if sprt[0] >= sprt[1]:
            parser.error("--sprt needs ELO0 < ELO1")

    if args.analyze:
        games = read_games(args.analyze)
        engine = args.engine or detect_engine(games)
        text, _ = report(summarize(games, engine), confidence=args.confidence,
                         sprt=sprt, alpha=args.alpha, beta=args.beta)  # fmt: skip
        print(text)
        return

    try:
        test_options = option_args(args.test_option)
        base_options = option_args(args.base_option)
    except ValueError as e:
        parser.error(str(e))

    fastchess = fc.find_fastchess(args.fastchess)
    if not args.book.exists():
        sys.exit(f"error: opening book {args.book} not found (see tools/make_book.py)")

    print(f"building {args.test} and {args.base} ...", flush=True)
    test = build_engine.build(args.test)
    base = build_engine.build(args.base)
    test_name, base_name = engine_name("test", test), engine_name("base", base)

    seed = args.seed if args.seed is not None else random.randrange(1, 2**31)
    if sprt is not None:
        rounds = args.max_games // 2
    else:
        rounds = ((args.games or 400) + 1) // 2  # each round is a pair of games
    run_dir = fc.new_run_dir(f"{test.label}-vs-{base.label}", args.out)

    command = [
        fastchess,
        "-engine", f"cmd={test.path}", f"name={test_name}", *test_options,
        "-engine", f"cmd={base.path}", f"name={base_name}", *base_options,
        "-each", "proto=uci", f"tc={args.tc}", f"option.Hash={args.hash}",
        *fc.common_args(book=args.book.resolve(), rounds=rounds,
                        concurrency=args.concurrency, seed=seed),
    ]  # fmt: skip
    if sprt is not None:
        command += ["-sprt", f"elo0={sprt[0]}", f"elo1={sprt[1]}",
                    f"alpha={args.alpha}", f"beta={args.beta}", "model=logistic"]  # fmt: skip

    mode = f"SPRT [{sprt[0]:g}, {sprt[1]:g}]" if sprt else f"{2 * rounds} games"
    print(f"{test_name} vs {base_name}: {mode}, tc {args.tc}, "
          f"concurrency {args.concurrency}, book {args.book.name}, seed {seed}")  # fmt: skip
    print(f"run directory: {run_dir}", flush=True)
    code = fc.run(command, run_dir)

    pgn = run_dir / "games.pgn"
    if not pgn.exists():
        sys.exit(f"error: fastchess exited with code {code} and wrote no games; see {run_dir}")
    summary = summarize(read_games(pgn), test_name)
    text, data = report(summary, confidence=args.confidence, sprt=sprt,
                        alpha=args.alpha, beta=args.beta)  # fmt: skip
    print()
    print(text)
    cross = fc.fastchess_summary(run_dir)
    if cross:
        print("\nfastchess's own summary (cross-check):")
        for line in cross:
            print(f"  {line}")

    data.update(
        test={"ref": test.ref, "sha": test.sha, "name": test_name},
        base={"ref": base.ref, "sha": base.sha, "name": base_name},
        tc=args.tc, hash=args.hash, book=args.book.name, seed=seed, fastchess_exit_code=code,
    )  # fmt: skip
    (run_dir / "report.txt").write_text(text + "\n")
    (run_dir / "report.json").write_text(json.dumps(data, indent=2) + "\n")
    if code != 0:
        sys.exit(f"fastchess exited with code {code}; see {run_dir / 'fastchess.out'}")


if __name__ == "__main__":
    main()
