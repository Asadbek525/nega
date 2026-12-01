# Nega

**"Ask the engine why."**

*Nega (Uzbek: "why?") is a chess engine that explains its evaluation.*

A chess engine written from scratch in C++20 that doesn't just give you a number — it breaks
every evaluation down into named components (material, piece placement, mobility, king
safety, pawn structure, …) so you can see *why* a position is better.

> 🚧 Work in progress. Milestone 1 (board representation and perft-verified legal move
> generation) is complete; search and UCI come next.

## Features (so far)

- Bitboard board representation with magic bitboards for sliding pieces
- FEN parsing (with validation) and printing
- Fully legal move generation: castling, en passant, promotions, pins, checks
- Make/unmake with an undo stack and incremental Zobrist hashing
- Perft and `divide` from the command line; verified against 28 reference positions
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

## Build

Requirements: a C++20 compiler (Clang or GCC) and CMake ≥ 3.20.

```bash
cmake -S engine -B build
cmake --build build -j
```

## Usage

Milestone 1 exposes the move generator on the command line (the UCI protocol arrives in
milestone 2):

```bash
./build/nega perft 5                       # start position
./build/nega divide 3 "<fen>"              # per-move node counts
./build/nega divide 2 "<fen>" moves e1g1   # after playing moves from the FEN
```

`divide` prints the node count under each root move. When a total disagrees with a
reference engine, comparing the two outputs pinpoints the faulty move.

## Testing

```bash
ctest --test-dir build --output-on-failure   # unit tests + perft suite
./build/tests/nega_perft_suite --deep        # adds the 100M+ node depths
```

The perft suite covers the six positions from the
[chessprogramming.org Perft Results](https://www.chessprogramming.org/Perft_Results) page
(start position up to depth 6, "Kiwipete" up to depth 5, …) and the Peter Ellis Jones
edge-case collection (en passant pins, castling through check, under-promotion, …).
**All counts match.** On an Apple Silicon laptop the deep suite runs 640M nodes in about
8 s (~80M nodes/s, with bulk counting at the leaves).

CI (GitHub Actions) builds with GCC and Clang on Linux and Apple Clang on macOS with
`-Werror`, runs the unit tests and perft suite, runs everything again under
AddressSanitizer + UndefinedBehaviorSanitizer, and checks `clang-format`.

## Roadmap

1. Board representation + legal move generation (perft-verified) — **done**
2. Search + UCI protocol
3. Evaluation + `explain` mode
4. Testing infrastructure (SPRT, Elo estimation)
5. Web app (WebAssembly) with a "Why?" panel
6. Lichess BOT account
7. (Optional) Eval tuning / NNUE experiment

## AI assistance

This project is built with AI assistance (Claude Code). I make the design decisions and
review all of the code.

## License

[MIT](LICENSE)
