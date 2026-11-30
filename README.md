# Nega

**"Ask the engine why."**

*Nega (Uzbek: "why?") is a chess engine that explains its evaluation.*

A chess engine written from scratch in C++20 that doesn't just give you a number — it breaks
every evaluation down into named components (material, piece placement, mobility, king
safety, pawn structure, …) so you can see *why* a position is better.

> 🚧 Work in progress — currently building milestone 1 (board representation and move
> generation).

## Build

Requirements: a C++20 compiler (Clang or GCC) and CMake ≥ 3.20.

```bash
cmake -S engine -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Roadmap

1. Board representation + legal move generation (perft-verified) — *in progress*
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
