#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "test_framework.hpp"
#include "uci.hpp"

using namespace nega;

namespace {

// Collects engine output thread-safely (the search thread writes too).
struct Capture {
  std::mutex mutex;
  std::vector<std::string> lines;

  UciEngine::Sink sink() {
    return [this](const std::string& l) {
      std::lock_guard<std::mutex> lock(mutex);
      lines.push_back(l);
    };
  }
  std::vector<std::string> snapshot() {
    std::lock_guard<std::mutex> lock(mutex);
    return lines;
  }
  bool any_starts_with(const std::string& prefix) {
    for (const auto& l : snapshot())
      if (l.rfind(prefix, 0) == 0) return true;
    return false;
  }
  bool any_contains(const std::string& text) {
    for (const auto& l : snapshot())
      if (l.find(text) != std::string::npos) return true;
    return false;
  }
  std::string last() {
    auto s = snapshot();
    return s.empty() ? "" : s.back();
  }
};

}  // namespace

TEST_CASE(uci_handshake) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("uci");
  CHECK(out.any_starts_with("id name Nega"));
  CHECK(out.any_starts_with("id author "));
  CHECK(out.any_starts_with("option name Hash type spin"));
  CHECK_EQ(out.last(), std::string("uciok"));
  engine.handle("isready");
  CHECK_EQ(out.last(), std::string("readyok"));
}

TEST_CASE(uci_position_startpos_with_moves) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("position startpos moves e2e4 e7e5 g1f3");
  engine.handle("d");
  CHECK(out.any_contains("rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2"));
}

TEST_CASE(uci_position_fen_with_moves) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("position fen 4k3/8/8/8/8/8/4P3/4K3 w - - 0 1 moves e2e4 e8d7");
  engine.handle("d");
  CHECK(out.any_contains("8/3k4/8/8/4P3/8/8/4K3 w - - 1 2"));
}

TEST_CASE(uci_rejects_bad_position_and_keeps_old_one) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("position fen not/a/fen w - - 0 1");
  CHECK(out.any_starts_with("info string invalid FEN"));
  engine.handle("position startpos moves e2e5");
  CHECK(out.any_starts_with("info string illegal move: e2e5"));
  engine.handle("d");
  CHECK(out.any_contains(std::string(Position::kStartFen)));
}

TEST_CASE(uci_go_depth_reports_and_returns_bestmove) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("position fen 6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1");
  engine.handle("go depth 4");
  engine.wait_for_search();
  CHECK(out.any_contains("score mate 1"));
  CHECK(out.any_starts_with("info depth 1 "));
  CHECK_EQ(out.last(), std::string("bestmove a1a8"));
}

TEST_CASE(uci_go_infinite_waits_for_stop) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("position fen 6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1");
  engine.handle("go infinite");
  // Even with the mate found at once, bestmove must wait for "stop".
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(!out.any_starts_with("bestmove"));
  engine.handle("stop");
  CHECK(out.any_starts_with("bestmove a1a8"));
}

TEST_CASE(uci_go_with_clock_finishes_in_time) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("position startpos");
  const auto t0 = std::chrono::steady_clock::now();
  engine.handle("go wtime 1000 btime 1000");
  engine.wait_for_search();
  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
          .count();
  CHECK(out.any_starts_with("bestmove "));
  CHECK(ms < 600);  // hard limit is at most half the clock
}

TEST_CASE(uci_bestmove_0000_when_no_legal_moves) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("position fen k7/2Q5/1K6/8/8/8/8/8 b - - 0 1");  // stalemate
  engine.handle("go depth 3");
  engine.wait_for_search();
  CHECK_EQ(out.last(), std::string("bestmove 0000"));
}

TEST_CASE(uci_setoption_and_unknown_commands) {
  Capture out;
  UciEngine engine(out.sink());
  engine.handle("setoption name Hash value 1");
  engine.handle("setoption name Move Overhead value 100");
  engine.handle("setoption name Clear Hash");
  CHECK(!out.any_starts_with("info string"));
  engine.handle("setoption name Hash value lots");
  CHECK(out.any_starts_with("info string invalid value"));
  engine.handle("setoption name Bogus value 1");
  CHECK(out.any_starts_with("info string unknown option"));
  engine.handle("xyzzy");
  CHECK(out.any_starts_with("info string unknown command"));
  CHECK(!engine.handle("quit"));
}

TEST_CASE(uci_score_format) {
  CHECK_EQ(uci_score(35), std::string("cp 35"));
  CHECK_EQ(uci_score(-120), std::string("cp -120"));
  CHECK_EQ(uci_score(kMateScore - 5), std::string("mate 3"));
  CHECK_EQ(uci_score(-(kMateScore - 4)), std::string("mate -2"));
}
