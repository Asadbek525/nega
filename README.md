# Nega

**"Ask the engine why."**

*Nega (Uzbek: "why?") is a chess engine that explains its evaluation.*

A chess engine written from scratch in C++20 that doesn't just give you a number — it breaks
every evaluation down into named components (material, piece placement, mobility, king
safety, pawn structure, …) so you can see *why* a position is better.

**[▶ Play Nega in your browser](https://asadbek525.github.io/nega/)**: the C++ engine,
compiled to WebAssembly, with an eval bar, the engine's best line and a **"Why?" panel**
that explains every evaluation.

![Playing Nega in the browser: after 1.e4 d5 2.Nf3 dxe4 the "Why?" panel explains that Black is better mainly thanks to extra material](docs/demo.gif)

**[♟ Challenge Nega on Lichess](https://lichess.org/@/NegaBot)**: the same engine plays as
the BOT account **NegaBot**.

> 🚧 Work in progress. Milestones 1–5 (perft-verified move generation, alpha-beta search,
> UCI, explainable evaluation, SPRT testing infrastructure, web app) are built. Milestone 6,
> the Lichess bot, is live; its rating will be added once it has played enough rated games.

## Features (so far)

- Bitboard board representation with magic bitboards for sliding pieces
- FEN parsing (with validation) and printing
- Fully legal move generation: castling, en passant, promotions, pins, checks
- Make/unmake with an undo stack and incremental Zobrist hashing
- Perft and `divide` from the command line; verified against 28 reference positions
- Negamax alpha-beta search with iterative deepening, principal variation search,
  aspiration windows and quiescence search
- Selectivity: null-move pruning, late-move reductions, futility and late-move pruning,
  check extensions, static exchange evaluation; each one measured with an SPRT
- Transposition table, move ordering (TT move, MVV-LVA, killers, history, continuation
  history)
- Multi-threaded search (lazy SMP) on a lock-free transposition table
- Time management for all common UCI time controls; pondering (thinking on the
  opponent's time)
- UCI protocol: works with chess GUIs (Cute Chess, Arena, …) and match runners
- Draw detection: threefold repetition, fifty-move rule, insufficient material
- Tapered hand-crafted evaluation: material, piece-square tables, pawn structure,
  mobility, king safety, bishop pair, rooks on open files
- **`explain` mode:** the evaluation broken down into named terms, as a table or JSON
- Standard Algebraic Notation (SAN) for moves and principal variations
- **Web app:** the engine compiled to WebAssembly and running in a Web Worker; play it at
  six levels, with an eval bar, the best line, and a "Why?" panel that turns the
  evaluation breakdown into a plain-English explanation
- **Lichess bot:** plays as [NegaBot](https://lichess.org/@/NegaBot) through the lichess-bot
  bridge, with an offline end-to-end test of the whole setup
- Strength testing in Python: one command plays two versions against each other and
  reports the Elo difference with error bars, or runs an SPRT; rating estimate against
  strength-limited Stockfish
- No third-party dependencies in the engine; the Python tools use only the standard library

## Architecture

```
engine/            C++20, no dependencies
  src/             board, movegen, search, eval, explain, notation (SAN), UCI loop,
                   websession (the API behind the web app), wasm_api (Emscripten glue)
  tests/           unit tests, perft suite, mate suite, self-play, WASM smoke test
web/               TypeScript + Vite, no runtime dependencies
  src/engine/      Web Worker hosting the WASM engine, promise-based client
  src/ui/          board, eval bar, move list, "Why?" panel
tools/             Python: match runner with SPRT and Elo error bars, rating gauntlet,
                   Lichess bot launcher and its configuration
.github/workflows/ CI on every push; GitHub Pages deployment of web/
```

The same engine core is built three ways: as the UCI executable (`nega`), as the unit-test
binaries, and with Emscripten as `nega.wasm` for the browser.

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
| **Move ordering** | TT move → captures that do not lose material, by MVV-LVA → two killer moves per ply → quiet moves by history score → losing captures → under-promotions. Picked lazily (one selection-sort step at a time). A quiet move's history score has three parts: how often it caused a cutoff anywhere in the tree, how often as the reply to the opponent's last move, and how often as the follow-up to our own move before that (*continuation history*). |
| **Mate and draw scores** | Mate found *n* plies from the root scores `31000 − n`, so shorter mates are preferred and reported as UCI `score mate N`. Repetitions, the fifty-move rule and insufficient material score 0. |
| **Time management** | From the clock: a *soft* limit (`remaining / movestogo + ¾ increment`, assuming 30 moves in sudden death), after half of which no new iteration starts, and a *hard* limit (3× soft, at most half the clock) that aborts the search mid-iteration. The soft limit is stretched to 160 % while the best move keeps changing and shrinks to 70 % once it has been the same for five iterations. |
| **Pondering** | After `go ponder` the engine searches the position it expects after the opponent's reply, ignoring the clock. On `ponderhit` the limits apply, counted from the start of that search: time spent on a correctly predicted reply is time saved. |

Move ordering matters enormously: before MVV-LVA, quiescence search alone needed 16.2M
nodes to finish depth 1 in the "Kiwipete" test position; with it, 2,324.

### Selectivity: searching less to see more

A plain alpha-beta search looks at every move to the same depth. Strong engines do not:
they spend their nodes on the moves that matter and cut the rest short. Every technique
below trades a small risk of missing something for a large gain in depth.

| Technique | What it does |
|---|---|
| **Principal variation search** | The first move of a node gets the full `(alpha, beta)` window. Every later move is first asked only "can you beat alpha?" with the empty window `(alpha, alpha + 1)`, which is much cheaper to answer, and searched again with the full window only if the answer is yes. Nodes searched with an empty window are *non-PV nodes*; the riskier pruning below is limited to them. |
| **Aspiration windows** | From depth 5 the root itself starts with a window of ±25 cp around the previous iteration's score. If the score falls outside, the search is repeated with that side of the window doubled. |
| **Null-move pruning** | "If I could pass and still be above beta, my position is good enough": the opponent gets a free move and the result is searched `3 + depth/4` plies shallower. Still ≥ beta → cut the node. Skipped in check, right after another null move, and without pieces (in pawn endgames passing really can be the best "move": zugzwang). |
| **Late-move reductions** | Quiet moves after the third are searched `0.75 + ln(depth) · ln(move number) / 2.25` plies shallower, one less at PV nodes and for killer moves, adjusted by the move's history score. A reduced move that beats alpha anyway is searched again at full depth. |
| **Reverse futility pruning** | At depth ≤ 6: static evaluation ≥ beta + 80 cp per remaining ply → return it. |
| **Futility pruning** | At depth ≤ 6: quiet moves are skipped while static evaluation + 100 + 90 cp per ply is still below alpha. |
| **Late-move pruning** | At depth ≤ 4 only the first `4 + depth²` moves are searched. |
| **Check extension** | A position in check is searched one ply deeper: there are few replies, and forcing lines are where tactics hide. |
| **Static exchange evaluation** | `see_ge(move, threshold)` plays out the captures on one square (least valuable attacker first, x-ray attackers joining in) without searching. Used to order losing captures behind quiet moves, to skip them in quiescence, and at depth ≤ 6 to skip moves that lose more than 50 cp (quiet) or 90 cp (captures) per remaining ply. |
| **Internal iterative reduction** | A node at depth ≥ 4 with no TT move is searched one ply shallower: its move ordering is poor, and the shallower search fills in the TT move for the next iteration. |
| **TT in quiescence** | Quiescence positions are stored and probed too; any stored result is at least as deep as a quiescence search. |

No move that gives check is ever skipped by futility or late-move pruning, and nothing is
pruned while the side to move is being mated. The mate suite (forced mates up to four moves,
which must be found at the exact distance) runs with all of it switched on.

### Several threads: lazy SMP

With `Threads` above 1, every extra thread runs the same iterative deepening on its own
copy of the position, with its own killer and history tables. The threads do not divide
the tree between them. The only thing they share is the transposition table: each one
finds there what the others have already worked out, and because no two threads visit the
tree in quite the same order (half of them also start one ply deeper), together they cover
more of it. The main thread alone watches the clock, reports, and stops the others when
it is done.

Sharing a table between threads without locks needs care. Each 16-byte slot is two atomic
64-bit words: the packed entry, and the position's key XOR that entry. If two threads
write a slot at the same moment, a reader may get one word from each; then the XOR no
longer yields the key it asked for and the entry is treated as a miss. A lock on every
probe would cost more than the table saves. CI runs the tests under ThreadSanitizer.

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

## Web app

[asadbek525.github.io/nega](https://asadbek525.github.io/nega/): play against the engine
in the browser; nothing is installed and no server is involved.

- **Play** as White, Black or a random colour at six levels; undo, flip the board.
  Moves by click or drag, on desktop and phones.
- **Eval bar and best line.** On your turn the engine analyses the position in the
  background, and the bar and the line update after every completed search depth.
- **"Why?" panel.** The engine's evaluation of the current position, split into its terms
  (material, piece placement, mobility, king safety, pawn structure, bishop pair, rooks on
  open files). A summary says who is better and why, e.g. *"White is better by 3.46 pawns,
  mainly thanks to extra material (3.34)"*; every term has a bar and expands to its
  middlegame/endgame values for both colours.
- `?fen=<FEN>` in the URL starts from any position.

**How it works.**

```
 page (TypeScript)                          Web Worker
 ┌───────────────────────────┐  postMessage  ┌──────────────────────────────┐
 │ board, eval bar, best     │ ────────────► │ nega.wasm  (Emscripten build │
 │ line, "Why?" panel        │ ◄──────────── │ of the C++ engine)           │
 │ owns the game: FEN+moves  │  JSON replies │ WebSession: state, search,   │
 └───────────────────────────┘  + live info  │ explain                      │
                                             └──────────────────────────────┘
```

- **No threads in WebAssembly.** The native engine searches on a second thread; a
  threaded WASM build would need `SharedArrayBuffer`, which requires cross-origin isolation
  headers GitHub Pages cannot send. Instead the whole engine runs inside a Web Worker, so
  a long synchronous search never blocks the page. A search cannot be interrupted from
  outside, so the page cancels one by terminating the worker and starting a fresh one
  (about 100 KB of WebAssembly, cached).
- **Logic in C++, testable natively.** `WebSession` (game state, legal moves in UCI and
  SAN, game-end detection, search with live iteration reports, explain) returns JSON and
  is covered by the ordinary unit tests; `wasm_api.cpp` is a thin `extern "C"` layer over
  it. The browser has no chess rules of its own: legal moves, check and game end all come
  from the perft-verified move generator.
- **The page owns the game.** It sends the start FEN and the full move list with every
  request; the worker brings its session in line with the fewest undo/play steps, so the
  transposition table survives from one move to the next.
- **Levels.** The three strong levels play at full strength with 0.5–3 s per move. The
  three easy ones search 1–3 plies, score every root move with its own search and add
  seeded random noise (±60 to ±300 centipawns) before picking the best, so they make
  plausible mistakes instead of random moves. Forced mates are never blurred.

Speed: on an Apple Silicon laptop the WebAssembly build searches about 2.7 million nodes
per second (Node.js, the same V8 engine as Chrome), close to 80 % of the native build's
3.5 million, measured on "Kiwipete" to depth 6.

## Build

Requirements: a C++20 compiler (Clang or GCC) and CMake ≥ 3.20.

```bash
cmake -S engine -B build
cmake --build build -j
```

**Web app.** Additionally needs [Emscripten](https://emscripten.org/docs/getting_started/downloads.html)
(CI uses 7.0.3) and Node.js ≥ 20:

```bash
cd web
npm install
npm run build:wasm   # engine -> src/wasm/nega.{js,wasm} (finds emsdk via $EMSDK or ~/emsdk)
npm run dev          # http://localhost:5173
npm run build        # static site in web/dist
```

## Usage

Run `./build/nega` with no arguments and it speaks the
[UCI protocol](https://www.wbec-ridderkerk.nl/html/UCIProtocol.html) on stdin/stdout: add
it to any UCI chess GUI as an engine, or talk to it directly:

```text
$ ./build/nega
uci
id name Nega 0.4.0
...
uciok
position fen 6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1
go movetime 1000
info depth 1 seldepth 1 score mate 1 nodes 35 nps 35000 hashfull 0 time 0 pv a1a8
bestmove a1a8
```

Supported: `uci`, `isready`, `ucinewgame`, `setoption`, `position startpos|fen … [moves …]`,
`go` (`wtime btime winc binc movestogo movetime depth nodes infinite ponder`), `ponderhit`,
`stop`, `quit`. Options: `Hash` (MB, default 16), `Clear Hash`, `Threads` (default 1),
`Ponder`, `Move Overhead` (ms reserved for GUI/network lag, default 30). Non-standard commands: `explain` (see [Explain mode](#explain-mode)),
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

**Web app.** The engine API behind it (`WebSession`) is unit-tested natively: game state,
SAN, every game-end rule, undo, search scores from White's point of view, and the
handicapped levels (legal, reproducible per seed, never blind to a mate). A Node.js smoke
test (`engine/tests/wasm_smoke.mjs`) loads the real `nega.wasm` and drives it through the
same calls as the browser. The TypeScript side has Vitest tests (`npm test` in `web/`)
for the board helpers, worker syncing, the engine client (request routing, live reports,
cancellation), undo, scores and levels, and the plain-English summaries.

CI (GitHub Actions) builds with GCC and Clang on Linux and Apple Clang on macOS with
`-Werror`; runs the unit tests, perft suite, mate suite and a short self-play match; runs
the tests again under AddressSanitizer + UndefinedBehaviorSanitizer and under
ThreadSanitizer (the search threads share a lock-free transposition table); builds the WebAssembly engine and
smoke-tests it in Node.js; type-checks, tests and builds the web app; runs the Python
tools' unit tests; plays a whole game through lichess-bot against a mocked lichess.org
(see [Lichess bot](#lichess-bot)); and checks `clang-format`. Every push to `main` deploys the web app to
GitHub Pages.

## Measuring strength (`tools/`)

Unit tests show that the code does what it was written to do; they cannot show that a
change makes the engine *play better*. That needs games — many of them, because chess
results are noisy. The tools in `tools/` (Python 3, standard library only) make that a
single command:

```bash
python3 tools/match.py --sprt                     # working tree vs HEAD, until an SPRT decides
python3 tools/match.py --test v0.3.0 --base v0.2.0 --games 400
python3 tools/gauntlet.py --levels 2000 2300 2600 # rating vs strength-limited Stockfish
```

| Script | What it does |
|---|---|
| `match.py` | Builds two versions, plays them against each other with [fastchess](https://github.com/Disservin/fastchess), reports Elo ± error bars, nElo, LOS and the SPRT verdict |
| `gauntlet.py` | Plays Stockfish at several `UCI_Elo` levels and fits one rating to all results |
| `build_engine.py` | Builds any git revision (tag, branch, commit, or `WORKTREE` for uncommitted edits) in Release mode via `git archive`, cached by commit hash |
| `make_book.py` | Generates the balanced opening book `tools/books/nega-8ply.epd` with Stockfish |
| `nega_stats.py` | The statistics: Elo, confidence intervals, LOS, SPRT log-likelihood ratio, anchored rating |
| `lichess_bot.py` | Sets up, checks and runs the [Lichess bot](#lichess-bot) |

Requirements: Python ≥ 3.10, CMake, `fastchess` on `PATH` (or `$FASTCHESS`), and `stockfish`
for the gauntlet and the book generator. Every run writes its PGN, logs and a
`report.json` to the git-ignored `matches/` directory.

**How a change is tested.**

- *Paired openings.* Every opening from the book is played twice, once with each colour.
  The two games form a pair with five possible outcomes for the engine under test (0, ½,
  1, 1½ or 2 points — the *pentanomial* distribution). Measuring the variance of pair
  scores instead of single games cancels most of the luck of the opening, so error bars
  are honest and narrower.
- *Elo with error bars.* The mean score s becomes a rating difference with
  `Elo = −400 · log10(1/s − 1)`; the 95 % interval is computed on the score from the pair
  variance and mapped through the same curve. nElo (normalised Elo) divides the score
  advantage by its own standard deviation, so it does not depend on the draw rate.
- *SPRT.* A fixed-length match wastes games: clear results are known early, close ones
  need thousands. A sequential probability ratio test compares two hypotheses after every
  pair — H0 "the change is worth `elo0`" and H1 "it is worth `elo1`" — and stops as soon as
  the evidence is strong enough for either, with error rates α and β (default 5 % each).
  It uses the *generalised* log-likelihood ratio: for each hypothesis, the most likely
  pentanomial distribution with exactly that expected score, found by a one-dimensional
  root search.
- *Cross-checked.* The statistics are computed from the PGN by `nega_stats.py`, not copied
  from fastchess, and printed next to fastchess's own summary; the unit tests check them
  against numbers fastchess reported and against fastchess's own SPRT test cases.
- *Opening book.* 2000 positions after 8 plies, each move picked at random among
  Stockfish's best moves (within 40 cp of the best), kept only if a depth-14 search scores
  the final position within ±50 cp. Seeds are per opening, so the book is reproducible.

**Results.** All runs on an Apple Silicon laptop, 12 games in parallel, Hash 16 MB.

| Test | Games | Result | Elo (95 %) | SPRT |
|---|---|---|---|---|
| v0.3.0 vs v0.2.0 (evaluation added), 8 s + 0.08 s | 208 | +180 =28 −0 | **+457 ± 70** | [0, 10]: **H1 accepted** after 7 minutes |
| HEAD vs HEAD (null test), 4 s + 0.04 s | 3367 | +1014 =1342 −1011 | **+0.4 ± 7.7** | [0, 10]: **H0 accepted** |
| Quiescence draw fix vs previous commit, 4 s + 0.04 s | 340 | +115 =126 −99 | +16.4 ± 25.3 | [−20, 0] (non-regression): **H1 accepted** |

The null test is the sanity check of the whole pipeline: two identical engines must come
out equal, and an SPRT must reject the "improvement". Both did. The last row is the first
real use: fastchess had warned that Nega's PV sometimes continued past a threefold
repetition, because quiescence search (which searches quiet check evasions) did not detect
draws. The fix was tested for *non-regression* — bounds [−20, 0] ask "is it at least not a
loss?" — and the warnings dropped from 3 to 0 in that match. In every match the LLR,
Elo and error bars from `nega_stats.py` matched fastchess's own figures.

**Rating estimate (v0.3.0).** 100 games against each of three strength-limited Stockfish 19
levels at 10 s + 0.1 s, all 300 games ending normally:

| Opponent (`UCI_Elo`) | Result | Score | Performance |
|---|---|---|---|
| 2000 | +75 =13 −12 | 81.5 % | 2258 |
| 2300 | +63 =12 −25 | 69.0 % | 2439 |
| 2600 | +27 =21 −52 | 37.5 % | 2511 |

Maximum-likelihood fit over all three: **about 2430 ± 49** on Stockfish's `UCI_Elo` scale.
Take the absolute number with a grain of salt: Stockfish calibrates `UCI_Elo` at its own
time control and hardware, not at 10 s + 0.1 s on this laptop. The figure is most useful for tracking progress between Nega versions. (A first run had Stockfish lose 7 games
on time by a few milliseconds with 12 games in parallel; the gauntlet now gives it 100 ms
of move overhead, and reports abnormal endings by the engine that lost.)

## Lichess bot

Nega plays on [Lichess](https://lichess.org) as the BOT account
**[NegaBot](https://lichess.org/@/NegaBot)**: challenge it to a game of standard chess, 1 to
15 minutes, casual or rated. The engine itself knows
nothing about Lichess: [lichess-bot](https://github.com/lichess-bot-devs/lichess-bot), the
bridge maintained by the Lichess community, sits in between and speaks UCI to it.

```
lichess.org  <── Bot API (HTTPS) ──>  lichess-bot  <── UCI (stdin/stdout) ──>  nega
challenges, moves, clocks, chat       Python           position … / go wtime … btime …
```

```bash
python3 tools/lichess_bot.py setup    # fetch lichess-bot, install it, build Nega into it
python3 tools/lichess_bot.py check    # play a whole game against a mocked lichess.org
python3 tools/lichess_bot.py run      # go online and play
```

`setup` does not vendor lichess-bot into this repository. It checks out one **pinned
commit** into the build cache (`~/.cache/nega`), creates a virtual environment for its
dependencies and copies a Release build of Nega (`HEAD` by default, any revision with
`--engine`) into it. `run` starts lichess-bot with
[`tools/lichess/config.yml`](tools/lichess/config.yml), the one file that defines how the
bot behaves:

| Setting | Choice | Why |
|---|---|---|
| Games | Standard chess, 1 to 15 minutes with up to 10 s increment, casual and rated, against humans and bots | Nega has no Chess960 castling; long games would block the single game slot |
| Concurrency | One game at a time | Every game gets the engine's full attention, so the rating measures the engine, not the load |
| Threads | Four, with 256 MB of hash | The server has eight slow cores; see [lazy SMP](#several-threads-lazy-smp) |
| Moves | No opening book, no tablebases, no online move sources | Every move is the result of Nega's own search |
| Pondering | On | Nega thinks on the opponent's time about the reply it expects |
| Resigning | Never; a draw is offered or accepted only after ten moves at exactly 0.00 with at most ten pieces left | Games are played out |
| Idle time | After fifteen idle minutes, challenges a bot rated within 300 points to a rated game (3+2 to 10+5) | This is how the account gets a rating |

**A game on demand.** Waiting fifteen minutes for the bot to find an opponent is too slow
when a new version has just been deployed, so one command starts a game at once:

```bash
python3 tools/lichess_challenge.py                # a bot rated within 100 points, rated 5+3
python3 tools/lichess_challenge.py --tc 3+2 --casual --open
python3 tools/lichess_challenge.py --dry-run      # only list who would be asked
```

It looks through the bots that are online, keeps those with an established rating close to
NegaBot's at that speed, and challenges them one after another until one accepts
(withdrawing every challenge that gets no answer). It only starts the game: the moves are
played by the running bot, and it refuses to send anything unless the account is a BOT
account, online and free.

**The token.** Lichess identifies the bot by an API token with the `bot:play` scope. It is
read from the `LICHESS_BOT_TOKEN` environment variable, or from the file
`~/.config/nega/lichess-token`, and is never written to this repository; a unit test
checks that the committed configuration contains none.

**Where it runs.** On a small Linux server, as a systemd user unit
([`nega-bot.service`](tools/lichess/nega-bot.service)), deployed with one command:

```bash
DEPLOY_HOST=user@server tools/lichess/deploy.sh    # optional argument: a git revision
```

Nothing is compiled or installed on the server; it needs only Python, rsync and systemd.
CI builds a static `x86-64-v2` Linux binary of the engine for every commit and keeps it as
an artifact. The deploy script first runs `check` on the revision, then downloads that
binary, fetches lichess-bot's Python dependencies for the server's Python version, and
copies everything over. The unit stops with SIGINT, which lichess-bot treats like Ctrl-C:
it finishes the game in progress before it exits, so a deployment never forfeits a game.

The server is a 2009 Xeon (E5540). One thread searches about 1 million nodes per second
there, seven times fewer than on the laptop used for the measurements above; the four
search threads make up for part of that.

**How it is tested.** `check` runs the real lichess-bot main loop with the real Nega binary
and the real `config.yml`. Only lichess.org is replaced, by the mock that lichess-bot
uses for its own tests. A scripted opponent plays random legal moves and keeps the clocks;
Nega must win by checkmate without an illegal move and without running out of time. The
same run validates the configuration with lichess-bot's own checks. It needs no token and
no network, takes about 20 seconds, and runs in CI on every push.

**Fair play.** The engine only ever plays on an account that Lichess labels as a BOT. It
is never used to assist a human account.

The bot's rating will be added here once the account has played enough rated games.

## Roadmap

1. Board representation + legal move generation (perft-verified) — **done**
2. Search + UCI protocol — **done**
3. Evaluation + `explain` mode — **done**
4. Testing infrastructure (SPRT, Elo estimation) — **done**
5. Web app (WebAssembly) with a "Why?" panel — **done** ([live demo](https://asadbek525.github.io/nega/))
6. Lichess BOT account — **live** as [NegaBot](https://lichess.org/@/NegaBot); rating to be added
7. (Optional) Eval tuning / NNUE experiment

## Credits

- Piece-square tables and material values: [PeSTO](https://www.chessprogramming.org/PeSTO%27s_Evaluation_Function)
  by Ronald Friederich.
- Chess pieces in the web app: the "cburnett" set by Colin M.L. Burnett, via
  [lichess-org/lila](https://github.com/lichess-org/lila), used under its BSD-style
  license (see `web/public/pieces/LICENSE.md`).

## AI assistance

This project is built with AI assistance (Claude Code). I make the design decisions and
review all of the code.

## License

[MIT](LICENSE)
