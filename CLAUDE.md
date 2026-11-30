# CLAUDE.md — Nega chess engine

## What this project is
A chess engine written from scratch in C++, playable in the browser via WebAssembly, with a
distinctive feature: **explainable evaluation** — the engine can break any position's score into
named components (material, piece placement, mobility, king safety, pawn structure, …) and show
them to the user. Stockfish only gives a number; this engine explains it.

Primary goal: a polished, finished portfolio project on GitHub. Quality, clarity and a working
live demo matter more than raw playing strength.

Engine name: **Nega** (Uzbek for "why?" — the engine answers *why* a position is better).
Always present the name together with its meaning (README title/tagline, About section,
Lichess bot profile) so the origin is clear to non-Uzbek readers.

## How we work (important)
- The user wants to understand every part of this project and be able to discuss it in
  interviews. Work **one milestone at a time**. Do not jump ahead to later milestones.
- Before writing significant code, briefly explain the plan and the key design decision(s).
  After finishing, summarise what was built and why. **Explain in Uzbek** when talking to the
  user; code, comments, commit messages and README stay in English.
- Small, focused commits with meaningful messages (Conventional Commits style:
  `feat(movegen): add castling`, `test(perft): add kiwipete suite`).
- Every feature comes with tests. Never mark a milestone done while tests fail.
- Keep `README.md` up to date as features land.
- The README must state honestly that the project was built with AI assistance (Claude Code),
  with the user making design decisions and reviewing all code.

## Stack and layout
```
engine/          C++20 engine (CMake). No third-party deps in the engine core.
  src/           board, movegen, search, eval, uci, explain
  tests/         unit tests + perft suite
web/             TypeScript + Vite front end; engine compiled to WASM with Emscripten
tools/           Python 3 tooling: match runner / SPRT, Elo estimation, eval tuning, lichess bot
.github/workflows/  CI: build + unit tests + perft on every push; deploy web/ to GitHub Pages
```
- C++: C++20, `-O3` for release builds, warnings on (`-Wall -Wextra -Wpedantic`), clang-format.
- Engine speaks the **UCI protocol** so it works in Arena, Cute Chess, fastchess, lichess-bot.
- Extra UCI command `explain` (non-standard, documented in README): prints the evaluation
  breakdown of the current position, plus a JSON form consumed by the web UI.

## Milestones

### 1. Board + move generation
- Bitboard representation, FEN parsing/printing, make/unmake move, Zobrist hashing.
- Fully legal move generation incl. castling, en passant, promotions.
- **Perft suite must match known node counts exactly**, e.g.
  - Start position: d1 20, d2 400, d3 8,902, d4 197,281, d5 4,865,609
  - "Kiwipete" `r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1`:
    d1 48, d2 2,039, d3 97,862, d4 4,085,603
  - Add the other standard perft positions (chessprogramming.org "Perft Results").
- CI runs unit tests + perft on every push.
- Done when: all perft positions pass, CI green, README describes the board representation.

### 2. Search + UCI
- Negamax alpha-beta, iterative deepening, quiescence search, transposition table,
  move ordering (TT move, MVV-LVA, killers, history), time management, UCI loop.
- Done when: engine plays full games in Cute Chess / fastchess without illegal moves or
  time losses, and finds mates in standard mate-in-N test positions.

### 3. Evaluation + explain mode
- Tapered (middlegame/endgame) hand-crafted evaluation: material, piece-square tables,
  mobility, king safety, pawn structure (doubled/isolated/passed), bishop pair, rook on
  open file.
- Evaluation is built so every term is tracked separately → `explain` command outputs the
  breakdown (text + JSON).
- Done when: `explain` works on any FEN and the terms sum exactly to the final score.

### 4. Testing infrastructure (Python)
- `tools/` scripts to run matches between engine versions (fastchess or cutechess-cli),
  SPRT for accepting changes, Elo estimation vs. limited-strength Stockfish levels.
- Done when: one command tests a change and reports Elo difference with error bars.

### 5. Web app
- Compile engine to WASM (Emscripten), run it in a Web Worker.
- TypeScript UI: play vs engine, difficulty levels, eval bar, best-line display, and an
  **"Why?" panel** showing the explain breakdown for the current position.
- Deploy to GitHub Pages via CI. Done when: live demo link works on desktop and mobile.

### 6. Lichess bot
- Run the engine as an official Lichess BOT account (lichess-bot bridge).
- Add the bot's rating to the README. Engines must only ever play on clearly labelled BOT
  accounts — never assist a human account.

### 7. (Optional) Tuning
- Texel-style tuning of eval weights in Python; later, a small NNUE experiment.

## README must include
Title + tagline: `# Nega` / **"Ask the engine why."** — followed by the line
*Nega (Uzbek: "why?") is a chess engine that explains its evaluation.* Then: one-line pitch, demo GIF, live demo link, feature list, how the explain mode works (with an
example), architecture overview, build/run instructions, test/strength results, roadmap,
AI-assistance note, license (MIT).
