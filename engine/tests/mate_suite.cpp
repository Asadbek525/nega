// Mate-in-N suite: the engine must find the forced mate, report the exact
// distance ("score mate N") and play a move that keeps the mate.
//
// The expected distances are not taken on trust: each one is re-proven by
// a tiny brute-force solver below that uses no alpha-beta, no TT and no
// move ordering, so a bug in the search cannot hide behind a bug in the
// test data.

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

#include "movegen.hpp"
#include "position.hpp"
#include "search.hpp"

using namespace nega;

namespace {

// True if the side to move can force checkmate within `n` of its moves.
bool mates_in(Position& pos, int n) {
  MoveList ours;
  generate_legal(pos, ours);
  for (Move m : ours) {
    pos.make_move(m);
    MoveList replies;
    generate_legal(pos, replies);
    bool forced;
    if (replies.empty()) {
      forced = pos.in_check();  // checkmate (stalemate does not count)
    } else if (n == 1) {
      forced = false;
    } else {
      forced = true;
      for (Move r : replies) {
        pos.make_move(r);
        const bool still = mates_in(pos, n - 1);
        pos.unmake_move(r);
        if (!still) {
          forced = false;
          break;
        }
      }
    }
    pos.unmake_move(m);
    if (forced) return true;
  }
  return false;
}

// True if every move of the side to move allows mate within `n` moves.
bool mated_in(Position& pos, int n) {
  MoveList ours;
  generate_legal(pos, ours);
  if (ours.empty()) return false;
  for (Move m : ours) {
    pos.make_move(m);
    const bool lost = mates_in(pos, n);
    pos.unmake_move(m);
    if (!lost) return false;
  }
  return true;
}

// True if, after the side to move plays `m`, mate in n-1 more moves is
// still forced (or `m` is mate itself when n == 1).
bool keeps_mate(Position& pos, Move m, int n) {
  pos.make_move(m);
  MoveList replies;
  generate_legal(pos, replies);
  bool ok = true;
  if (replies.empty()) {
    ok = pos.in_check();
  } else if (n == 1) {
    ok = false;
  } else {
    for (Move r : replies) {
      pos.make_move(r);
      ok = mates_in(pos, n - 1);
      pos.unmake_move(r);
      if (!ok) break;
    }
  }
  pos.unmake_move(m);
  return ok;
}

struct MateCase {
  const char* fen;
  int mate;  // positive: side to move mates in N; negative: gets mated in N
};

const MateCase kCases[] = {
    // Mate in 1
    {"6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", 1},                                    // back-rank mate
    {"r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", 1},  // scholar's
    {"4k3/8/4K3/8/8/8/8/7R w - - 0 1", 1},
    {"6rk/6pp/8/6N1/8/8/8/6K1 w - - 0 1", 1},  // smothered mate
    // Mate in 2
    {"7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", 2},                            // rook ladder
    {"r1b2k1r/ppp1bppp/8/1B1Q4/5q2/2P5/PPP2PPP/R3R1K1 w - - 1 1", 2},  // queen sacrifice
    {"6k1/pp4p1/2p5/2bp4/8/P5Pb/1P3rrP/2BRRN1K b - - 0 1", 2},
    {"5k2/8/5K2/8/8/8/8/6Q1 w - - 0 1", 2},
    {"7k/8/5K2/8/8/8/8/6R1 w - - 0 1", 2},
    // Mate in 3
    {"r5rk/5p1p/5R2/4B3/8/8/7P/7K w - - 0 1", 3},
    {"1k5r/pP3ppp/3p2b1/1BN1n3/1Q2P3/P1B5/KP3P1P/7q w - - 1 1", 3},
    {"2r3k1/p4p2/3Rp2p/1p2P1pK/8/1P4P1/P3Q2P/1q6 b - - 0 1", 3},
    {"3r1r1k/1p3p1p/p2p4/4n1NN/6bQ/1BPq4/P3p1PP/1R5K w - - 0 1", 3},
    // Mate in 4
    {"r1bk3r/pppq1ppp/5n2/4N1N1/2Bp4/Bn6/P4PPP/4R1K1 w - - 1 1", 4},
    // Side to move gets mated
    {"k7/8/1K6/8/8/8/8/7R b - - 0 1", -1},
    {"8/8/8/8/8/2k5/8/K1q5 w - - 0 1", -1},
};

}  // namespace

int main() {
  int failures = 0;
  const auto t0 = std::chrono::steady_clock::now();

  for (const MateCase& c : kCases) {
    Position pos;
    std::string err;
    if (!pos.set_fen(c.fen, &err)) {
      std::cout << "[FAIL] bad FEN " << c.fen << " (" << err << ")\n";
      ++failures;
      continue;
    }

    // 1. Re-prove the expected distance by brute force.
    const int n = std::abs(c.mate);
    const bool proven = c.mate > 0 ? mates_in(pos, n) && (n == 1 || !mates_in(pos, n - 1))
                                   : mated_in(pos, n) && (n == 1 || !mated_in(pos, n - 1));

    // 2. The engine must find it.
    Search search;
    SearchLimits limits;
    limits.depth = 2 * n + 4;
    const SearchResult r = search.run(pos, limits);
    const int reported = is_mate_score(r.score) ? mate_in_moves(r.score) : 0;
    const bool move_ok = c.mate < 0 || keeps_mate(pos, r.best, n);

    const bool ok = proven && reported == c.mate && move_ok;
    failures += !ok;
    std::cout << (ok ? "[ OK ] " : "[FAIL] ") << "mate " << c.mate << "  engine: mate " << reported
              << " " << r.best.to_uci() << " (depth " << r.depth << ", " << r.nodes << " nodes)"
              << (proven ? "" : "  <-- expected distance not proven") << "  " << c.fen << '\n';
  }

  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::cout << '\n'
            << (failures ? std::to_string(failures) + " mate position(s) FAILED"
                         : std::string("All mate positions solved"))
            << " in " << secs << " s.\n";
  return failures ? 1 : 0;
}
