// Command-line entry point.
//
// Milestone 1 exposes the move generator for testing and debugging:
//   nega perft  <depth> [fen] [moves m1 m2 ...]
//   nega divide <depth> [fen] [moves m1 m2 ...]
// The UCI protocol loop arrives in milestone 2.

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "movegen.hpp"
#include "perft.hpp"
#include "position.hpp"
#include "version.hpp"

namespace {

int usage() {
  std::cerr << "usage:\n"
               "  nega perft  <depth> [fen] [moves m1 m2 ...]\n"
               "  nega divide <depth> [fen] [moves m1 m2 ...]\n";
  return 2;
}

int run_perft(int argc, char** argv, bool split) {
  if (argc < 3) return usage();
  const int depth = std::atoi(argv[2]);
  if (depth < 1) return usage();

  nega::Position pos;
  int i = 3;
  if (i < argc && std::string_view(argv[i]) != "moves") {
    std::string err;
    if (!pos.set_fen(argv[i], &err)) {
      std::cerr << "invalid FEN: " << err << '\n';
      return 1;
    }
    ++i;
  }
  if (i < argc && std::string_view(argv[i]) == "moves") {
    for (++i; i < argc; ++i) {
      const nega::Move m = nega::parse_uci_move(pos, argv[i]);
      if (m == nega::Move::none()) {
        std::cerr << "illegal move: " << argv[i] << '\n';
        return 1;
      }
      pos.make_move(m);
    }
  }

  const auto start = std::chrono::steady_clock::now();
  const std::uint64_t nodes = split ? nega::divide(pos, depth, std::cout) : nega::perft(pos, depth);
  const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start);

  if (!split) std::cout << "Nodes searched: " << nodes << '\n';
  std::cerr << "time " << elapsed.count() << " s, " << std::uint64_t(nodes / elapsed.count())
            << " nps\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc >= 2) {
    const std::string_view cmd = argv[1];
    if (cmd == "perft") return run_perft(argc, argv, false);
    if (cmd == "divide") return run_perft(argc, argv, true);
    return usage();
  }
  std::cout << nega::engine_name() << ' ' << nega::engine_version() << '\n';
  return 0;
}
