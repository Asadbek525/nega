// Perft regression suite: runs the move generator on positions with published
// node counts and fails if any count differs.
//
//   nega_perft_suite          standard depths (a few seconds in Release)
//   nega_perft_suite --deep   additionally runs the expensive deep depths
//
// Sources:
//   - Positions 1-6: chessprogramming.org "Perft Results"
//   - Edge cases: the TalkChess perft collection by Peter Ellis Jones, which
//     isolates en passant pins, castling through check, under-promotions,
//     discovered checks and similar classic move-generator bugs.

#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "perft.hpp"
#include "position.hpp"

namespace {

struct Expectation {
  Expectation(int d, std::uint64_t n, bool is_deep = false) : depth(d), nodes(n), deep(is_deep) {}
  int depth;
  std::uint64_t nodes;
  bool deep;  // only run with --deep
};

struct PerftCase {
  const char* name;
  const char* fen;
  std::vector<Expectation> expected;
};

// clang-format off
const std::vector<PerftCase> kCases = {
    // ---- chessprogramming.org "Perft Results" ------------------------------
    {"startpos", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     {{1, 20}, {2, 400}, {3, 8902}, {4, 197281}, {5, 4865609}, {6, 119060324, true}}},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
     {{1, 48}, {2, 2039}, {3, 97862}, {4, 4085603}, {5, 193690690, true}}},
    {"position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
     {{1, 14}, {2, 191}, {3, 2812}, {4, 43238}, {5, 674624}, {6, 11030083}}},
    {"position4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
     {{1, 6}, {2, 264}, {3, 9467}, {4, 422333}, {5, 15833292}}},
    {"position4-mirrored", "r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
     {{1, 6}, {2, 264}, {3, 9467}, {4, 422333}, {5, 15833292}}},
    {"position5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
     {{1, 44}, {2, 1486}, {3, 62379}, {4, 2103487}, {5, 89941194, true}}},
    {"position6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
     {{1, 46}, {2, 2079}, {3, 89890}, {4, 3894594}, {5, 164075551, true}}},

    // ---- Edge cases (Peter Ellis Jones collection) -------------------------
    {"castling-under-attack", "r6r/1b2k1bq/8/8/7B/8/8/R3K2R b KQ - 3 2", {{1, 8}}},
    {"ep-evasion", "8/8/8/2k5/2pP4/8/B7/4K3 b - d3 0 3", {{1, 8}}},
    {"early-knight", "r1bqkbnr/pppppppp/n7/8/8/P7/1PPPPPPP/RNBQKBNR w KQkq - 2 2", {{1, 19}}},
    {"queen-check", "r3k2r/p1pp1pb1/bn2Qnp1/2qPN3/1p2P3/2N5/PPPBBPPP/R3K2R b KQkq - 3 2", {{1, 5}}},
    {"castled-queen", "2kr3r/p1ppqpb1/bn2Qnp1/3PN3/1p2P3/2N5/PPPBBPPP/R3K2R b KQ - 3 2", {{1, 44}}},
    {"promo-check", "rnb2k1r/pp1Pbppp/2p5/q7/2B5/8/PPPQNnPP/RNB1K2R w KQ - 3 9", {{1, 39}}},
    {"pawn-race", "2r5/3pk3/8/2P5/8/2K5/8/8 w - - 5 4", {{1, 9}}},
    {"ep-discovered-check", "3k4/3p4/8/K1P4r/8/8/8/8 b - - 0 1", {{6, 1134888}}},
    {"ep-bishop-pin", "8/8/4k3/8/2p5/8/B2P2K1/8 w - - 0 1", {{6, 1015133}}},
    {"ep-capture-check", "8/8/1k6/2b5/2pP4/8/5K2/8 b - d3 0 1", {{6, 1440467}}},
    {"short-castle-check", "5k2/8/8/8/8/8/8/4K2R w K - 0 1", {{6, 661072}}},
    {"long-castle-check", "3k4/8/8/8/8/8/8/R3K3 w Q - 0 1", {{6, 803711}}},
    {"castle-rights", "r3k2r/1b4bq/8/8/8/8/7B/R3K2R w KQkq - 0 1", {{4, 1274206}}},
    {"castling-prevented", "r3k2r/8/3Q4/8/8/5q2/8/R3K2R b KQkq - 0 1", {{4, 1720476}}},
    {"promote-out-of-check", "2K2r2/4P3/8/8/8/8/8/3k4 w - - 0 1", {{6, 3821001}}},
    {"discovered-check", "8/8/1P2K3/8/2n5/1q6/8/5k2 b - - 0 1", {{5, 1004658}}},
    {"promote-to-give-check", "4k3/1P6/8/8/8/8/K7/8 w - - 0 1", {{6, 217342}}},
    {"under-promote-to-check", "8/P1k5/K7/8/8/8/8/8 w - - 0 1", {{6, 92683}}},
    {"self-stalemate", "K1k5/8/P7/8/8/8/8/8 w - - 0 1", {{6, 2217}}},
    {"stalemate-checkmate", "8/k1P5/8/1K6/8/8/8/8 w - - 0 1", {{7, 567584}}},
    {"stalemate-checkmate-2", "8/8/2k5/5q2/5n2/8/5K2/8 b - - 0 1", {{4, 23527}}},
};
// clang-format on

}  // namespace

int main(int argc, char** argv) {
  const bool deep = argc > 1 && std::strcmp(argv[1], "--deep") == 0;

  int failures = 0;
  std::uint64_t total_nodes = 0;
  const auto suite_start = std::chrono::steady_clock::now();

  for (const PerftCase& c : kCases) {
    nega::Position pos;
    std::string err;
    if (!pos.set_fen(c.fen, &err)) {
      std::cout << "[FAIL] " << c.name << ": bad FEN (" << err << ")\n";
      ++failures;
      continue;
    }
    for (const Expectation& e : c.expected) {
      if (e.deep && !deep) continue;
      const auto start = std::chrono::steady_clock::now();
      const std::uint64_t nodes = nega::perft(pos, e.depth);
      const double secs =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      total_nodes += nodes;

      const bool ok = nodes == e.nodes;
      if (!ok) ++failures;
      std::cout << (ok ? "[ OK ] " : "[FAIL] ") << std::left << std::setw(24) << c.name << " d"
                << e.depth << std::right << std::setw(12) << nodes;
      if (!ok) std::cout << "  expected " << e.nodes;
      std::cout << "  (" << std::fixed << std::setprecision(2) << secs << " s)\n";
    }
  }

  const double secs =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - suite_start).count();
  std::cout << "\n"
            << total_nodes << " nodes in " << std::setprecision(2) << secs << " s ("
            << std::uint64_t(total_nodes / secs) << " nps). "
            << (failures ? std::to_string(failures) + " FAILED" : "All perft counts match.")
            << '\n';
  return failures == 0 ? 0 : 1;
}
