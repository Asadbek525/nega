# Nega

**"Ask the engine why."**

*Nega (Uzbek: "why?") is a chess engine that explains its evaluation.*

A chess engine written from scratch in C++20 that doesn't just give you a number — it breaks
every evaluation down into named components (material, piece placement, mobility, king
safety, pawn structure, …) so you can see *why* a position is better.

> 🚧 Work in progress. Milestones 1–3 (perft-verified move generation, alpha-beta search,
> UCI, explainable evaluation) are complete; the web app with the "Why?" panel comes
> after the testing infrastructure.

## Features (so far)

- Bitboard board representation with magic bitboards for sliding pieces
- FEN parsing (with validation) and printing
- Fully legal move generation: castling, en passant, promotions, pins, checks
- Make/unmake with an undo stack and incremental Zobrist hashing
- Perft and `divide` from the command line; verified against 28 reference positions
- Negamax alpha-beta search with iterative deepening and quiescence search
- Transposition table, move ordering (TT move, MVV-LVA, killers, history)
- Time management for all common UCI time controls
- UCI protocol: works with chess GUIs (Cute Chess, Arena, …) and match runners
- Draw detection: threefold repetition, fifty-move rule, insufficient material
- Tapered hand-crafted evaluation: material, piece-square tables, pawn structure,
  mobility, king safety, bishop pair, rooks on open files
- **`explain` mode:** the evaluation broken down into named terms, as a table or JSON
- No third-party dependencies

## Board representation

### Squares and bitboards

Squares are numbered in **little-endian rank-file** order: `a1 = 0, b1 = 1, …, h1 = 7,
a2 = 8, …, h8 = 63`, so `square = rank * 8 + file`. A **bitboard** is a `uint64_t` in
which bit *n* is set when square *n* is part of the set.

The position stores:

| Field | Meaning |
|---|---|
| `by_type_[6]` | one bitboard per piece type (pawn … king), both colours together |
| `by_color_[2]` | all white pieces / all black pieces |
| `board_[64]` | mailbox: the piece on each square, for O(1) "what is on e4?" |
| `StateInfo` | castling rights, en passant square, 50-move clock, move number, captured piece, Zobrist key |

"White knights" is `by_type_[KNIGHT] & by_color_[WHITE]`. The 6 + 2 split (instead of 12
separate bitboards) makes colour-agnostic queries like "all rooks and queens" a single OR.

### Attack generation

- **Pawns, knights, kings:** 64-entry lookup tables built at start-up.
- **Bishops, rooks, queens:** *fancy magic bitboards*. For each square, the blockers that
  matter (its rays, minus the board edge) are multiplied by a "magic" number and shifted,
  producing an index into a table of precomputed attack sets. Magic numbers are found at
  start-up with a seeded random search (a few milliseconds) and validated in tests against
  a slow ray-walking reference.

### Move encoding

Each move fits in **16 bits**:

```
bits  0-5   from square
bits  6-11  to square
bits 12-15  flag: 0 quiet, 1 double push, 2/3 castle (king/queen side), 4 capture,
                  5 en passant, 8-11 promotion (N,B,R,Q), 12-15 promotion with capture
```

Bit 2 of the flag marks captures and bit 3 marks promotions, so `is_capture()` and
`is_promotion()` are single bit tests.

### Make / unmake and legality

`make_move` pushes the current `StateInfo` onto an undo stack, then updates the bitboards
(XOR in/out), the mailbox and the Zobrist key incrementally. `unmake_move` reverses the
piece movements and pops the saved state, which is cheaper than copying the whole position.

Legal moves are produced in two steps: generate **pseudo-legal** moves, then for each one
*make → is our king attacked? → unmake*. Castling legality (not out of, through or into
check) is checked during generation. This approach is simple and robust; pin/check masks
can make it faster later without changing the interface.

### Zobrist hashing

Every (piece, square) pair, each of the 16 castling-rights sets, each en passant file and
the side to move has a fixed pseudo-random 64-bit key; a position's hash is the XOR of the
keys present. Tests check that the incrementally updated key always equals a full
recomputation. The en passant square is only recorded when an enemy pawn can actually
capture there, so positions that FIDE rules treat as identical also hash identically —
otherwise repetition detection would miss repeats right after a double pawn push.

## Search

The search finds the best move by looking ahead; the [evaluation](#evaluation) scores the
positions it reaches.

| Technique | What it does |
|---|---|
| **Negamax alpha-beta** | Scores are always from the side to move's point of view, so one function serves both colours: `score = -search(child, -beta, -alpha)`. The `(alpha, beta)` window skips moves that cannot change the result. |
| **Iterative deepening** | Search depth 1, 2, 3, … until time runs out; play the move from the last *completed* iteration. Earlier iterations fill the TT and the move-ordering tables, so the total cost is barely more than the final iteration alone. |
| **Quiescence search** | At the nominal depth, keep searching captures and queen promotions until the position is quiet, with "stand pat" (the static score) as a lower bound. This removes the *horizon effect* (e.g. grabbing a defended pawn with the queen because the recapture lies one ply too deep). |
| **Transposition table** | 16-byte entries (full 64-bit key, best move, score, depth, bound, generation) in a power-of-two table; default 16 MB (`Hash` option). Mate scores are stored relative to the node, so mate distances stay correct when a position is reached via a different path. |
| **Move ordering** | TT move → captures by MVV-LVA → two killer moves per ply → quiet moves by history score → under-promotions. Picked lazily (one selection-sort step at a time). |
| **Mate and draw scores** | Mate found *n* plies from the root scores `31000 − n`, so shorter mates are preferred and reported as UCI `score mate N`. Repetitions, the fifty-move rule and insufficient material score 0. |
| **Time management** | From the clock: a *soft* limit (`remaining / movestogo + ¾ increment`, assuming 30 moves in sudden death), after half of which no new iteration starts, and a *hard* limit (3× soft, at most half the clock) that aborts the search mid-iteration. |

Move ordering matters enormously: before MVV-LVA, quiescence search alone needed 16.2M
nodes to finish depth 1 in the "Kiwipete" test position; with it, 2,324.

Pruning techniques such as null-move pruning, late-move reductions and PVS are deliberately
left out for now: milestone 4 adds an SPRT testing framework, and each technique will be
added and measured (Elo gain with error bars) one at a time.

## Evaluation

The evaluation is hand-crafted and *tapered*: every term has a middlegame and an endgame
value, blended by the game phase (24 with all pieces on the board, 0 with only kings and
pawns; knights and bishops count 1, rooks 2, queens 4):

```
tapered = (mg × phase + eg × (24 − phase)) / 24
```

| Term | What it measures |
|---|---|
| Material | piece values (PeSTO) |
| Piece placement | piece-square tables (PeSTO): e.g. knights belong in the centre, kings hide in the middlegame and centralise in the endgame |
| Doubled / isolated pawns | penalties per extra pawn on a file, and per pawn with no friendly pawn on a neighbouring file |
| Passed pawns | bonus by rank for pawns no enemy pawn can stop, mostly in the endgame |
| Mobility | safe squares (not own-occupied, not attacked by enemy pawns) per knight, bishop, rook and queen, relative to a typical count |
| King safety | pawn shield in front of a castled king, and enemy attacks on the squares around it; the danger grows quadratically with the number of attacks |
| Bishop pair | bonus for keeping both bishops |
| Rooks on open files | bonus for rooks on files without pawns (or without own pawns) |

Material values and piece-square tables are
[PeSTO's](https://www.chessprogramming.org/PeSTO%27s_Evaluation_Function) (by Ronald
Friederich), checked value by value against the Chess Programming Wiki. The other weights
are hand-picked starting values, to be tuned in milestone 7.

## Explain mode

Most engines return a single number. Nega can also say **why**:

```text
$ ./build/nega explain "2r3k1/5pp1/7p/3P4/8/6P1/5PKP/3R4 w - - 0 35"
Position: 2r3k1/5pp1/7p/3P4/8/6P1/5PKP/3R4 w - - 0 35
Phase:    4/24 (16% middlegame, 84% endgame)

Term                     White mg/eg     Black mg/eg    White    Black      Net
-------------------------------------------------------------------------------
Material                     805/888         723/794      874      782      +92
Piece placement                82/-9          75/-27        6      -10      +16
Doubled pawns                    0/0             0/0        0        0       +0
Isolated pawns               -12/-15             0/0      -14        0      -14
Passed pawns                   20/35             0/0       32        0      +32
Mobility                        6/12            8/16       11       14       -3
King safety                    -16/0            30/0       -2        5       -7
Bishop pair                      0/0             0/0        0        0       +0
Rooks on open files              0/0           25/10        0       12      -12
-------------------------------------------------------------------------------
Total (White's point of view)                                              +104
Total (side to move: White)                                                +104
```

White is a pawn up, and that pawn is a passed d-pawn (+32), but it is also isolated
(−14). Black's rook holds the open c-file (−12 for White) and Black's king is better
sheltered (−7 for White).

**How it works.** The evaluation never computes "a score" directly. Every term is
accumulated separately for each colour as a (middlegame, endgame) pair, each pair is
tapered on its own, and the final score is defined as the sum of those tapered terms. So
the breakdown is not a reconstruction: it is the same code and the same numbers the search
uses, and the terms add up to the total *exactly*. (Summing first and tapering once would
round differently, and the parts would be off by a centipawn or two.) Tests check the exact
sum and colour symmetry (a mirrored position must evaluate identically) on ~800 positions.

**Formats.** In UCI mode the non-standard command `explain` prints the table for the
current position, followed by a single line `json {...}` for the web UI;
`nega explain [fen] --json` prints only the JSON:

```json
{"fen": "...", "side_to_move": "white", "phase": 4, "max_phase": 24,
 "score": 104, "score_white": 104,
 "terms": [{"id": "material", "label": "Material",
            "white": {"mg": 805, "eg": 888, "value": 874},
            "black": {"mg": 723, "eg": 794, "value": 782},
            "net": 92}, ...]}
```

`value` is a colour's tapered contribution from its own point of view, `net` is White's
value minus Black's, and the nets sum to `score_white`. `score` is from the side to move's
point of view, like UCI scores.

## Build

Requirements: a C++20 compiler (Clang or GCC) and CMake ≥ 3.20.

```bash
cmake -S engine -B build
cmake --build build -j
```

## Usage

Run `./build/nega` with no arguments and it speaks the
[UCI protocol](https://www.wbec-ridderkerk.nl/html/UCIProtocol.html) on stdin/stdout: add
it to any UCI chess GUI as an engine, or talk to it directly:

```text
$ ./build/nega
uci
id name Nega 0.2.0
...
uciok
position fen 6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1
go movetime 1000
info depth 1 seldepth 1 score mate 1 nodes 35 nps 35000 hashfull 0 time 0 pv a1a8
bestmove a1a8
```

Supported: `uci`, `isready`, `ucinewgame`, `setoption`, `position startpos|fen … [moves …]`,
`go` (`wtime btime winc binc movestogo movetime depth nodes infinite`), `stop`, `quit`.
Options: `Hash` (MB, default 16), `Clear Hash`, `Move Overhead` (ms reserved for GUI/network
lag, default 30). Non-standard commands: `explain` (see [Explain mode](#explain-mode)),
`d` (print the board) and `perft <depth>`.

The move generator is also exposed directly on the command line:

```bash
./build/nega perft 5                       # start position
./build/nega divide 3 "<fen>"              # per-move node counts
./build/nega divide 2 "<fen>" moves e1g1   # after playing moves from the FEN
./build/nega explain "<fen>" [--json]      # evaluation breakdown
```

`divide` prints the node count under each root move. When a total disagrees with a
reference engine, comparing the two outputs pinpoints the faulty move.

## Testing

```bash
ctest --test-dir build --output-on-failure   # unit tests + perft suite + mate suite
./build/tests/nega_perft_suite --deep        # adds the 100M+ node depths
./build/tests/nega_selfplay --games 100 --tc 1000+10   # self-play match
```

The perft suite covers the six positions from the
[chessprogramming.org Perft Results](https://www.chessprogramming.org/Perft_Results) page
(start position up to depth 6, "Kiwipete" up to depth 5, …) and the Peter Ellis Jones
edge-case collection (en passant pins, castling through check, under-promotion, …).
**All counts match.** On an Apple Silicon laptop the deep suite runs 640M nodes in about
8 s (~80M nodes/s, with bulk counting at the leaves).

The **mate suite** has 16 positions from mate in 1 to mate in 4, including positions where
the side to move is getting mated. The engine must report the exact `score mate N` and play
a move that keeps the forced mate. The expected distances are not taken on trust: each is
re-proven by a separate brute-force solver (no alpha-beta, no TT, no move ordering).

The **self-play harness** plays two engine instances against each other through UCI under a
real clock, acting as arbiter: every move must be legal and nobody may lose on time. Games
end by checkmate, stalemate, repetition, the fifty-move rule or insufficient material.
A 100-game run at 1 s + 10 ms per game finished with **0 illegal moves and 0 time
losses** (24 decisive games, 76 draws; measured with the milestone 2 material-only
evaluation).

The engine has also been run as a separate process under
[fastchess](https://github.com/Disservin/fastchess) (milestone 2 build): 200 games of Nega vs. Nega at
2 s + 0.02 s from 20 opening positions ended with **0 time forfeits, 0 illegal moves and
0 engine warnings** (57 mates, 143 draws). The same match reported "Elo +19 ± 21" between
two *identical* engines, which shows how noisy small matches are — the reason milestone 4
uses SPRT instead of eyeballing results.

**Effect of the evaluation (milestone 3).** Version 0.3.0 (full evaluation) against 0.2.0
(material only), 100 games at 2 s + 0.02 s under fastchess: **+88 =12 −0, about
+478 ± 99 Elo**, with every game ending normally (no time forfeits or illegal moves).

CI (GitHub Actions) builds with GCC and Clang on Linux and Apple Clang on macOS with
`-Werror`; runs the unit tests, perft suite, mate suite and a short self-play match; runs
the tests again under AddressSanitizer + UndefinedBehaviorSanitizer and under
ThreadSanitizer (the search runs on its own thread); and checks `clang-format`.

## Roadmap

1. Board representation + legal move generation (perft-verified) — **done**
2. Search + UCI protocol — **done**
3. Evaluation + `explain` mode — **done**
4. Testing infrastructure (SPRT, Elo estimation)
5. Web app (WebAssembly) with a "Why?" panel
6. Lichess BOT account
7. (Optional) Eval tuning / NNUE experiment

## AI assistance

This project is built with AI assistance (Claude Code). I make the design decisions and
review all of the code.

## License

[MIT](LICENSE)
