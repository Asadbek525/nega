// Self-play harness: two independent UciEngine instances play complete games
// against each other under a real clock, driven purely through UCI commands,
// exactly as a GUI would drive them. The harness acts as the arbiter:
//
//   - every bestmove must be legal in the current position
//   - no engine may run out of time (time is measured on the wall clock,
//     from sending "go" to receiving "bestmove")
//   - games end by checkmate, stalemate, threefold repetition, the
//     fifty-move rule, insufficient material, or a ply cap (adjudicated draw)
//
// Usage: nega_selfplay [--games N] [--tc <base_ms>+<inc_ms>]
// Exits non-zero on any illegal move, time loss or unresponsive engine.

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "movegen.hpp"
#include "position.hpp"
#include "uci.hpp"

using namespace nega;

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kMaxPlies = 400;

// Short opening lines so that the (deterministic) engines play different
// games; each is played twice with colours reversed.
const char* kOpenings[] = {
    "e2e4 e7e5", "d2d4 d7d5", "c2c4 e7e5", "g1f3 d7d5", "e2e4 c7c5",
    "d2d4 g8f6", "e2e4 e7e6", "b2b3 e7e5", "f2f4 d7d5", "e2e4 d7d6",
};

// One engine plus a mailbox for its output.
class Player {
 public:
  Player() : engine_([this](const std::string& line) { receive(line); }) {}

  void send(const std::string& cmd) { engine_.handle(cmd); }

  // Waits for the next "bestmove" line; nullopt on timeout.
  std::optional<std::string> wait_bestmove(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!cv_.wait_for(lock, timeout, [this] { return bestmove_.has_value(); })) return {};
    std::string m = *bestmove_;
    bestmove_.reset();
    return m;
  }

  int last_depth() {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_depth_;
  }

 private:
  void receive(const std::string& line) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (line.rfind("bestmove ", 0) == 0) {
      const auto end = line.find(' ', 9);
      bestmove_ = line.substr(9, end == std::string::npos ? std::string::npos : end - 9);
      cv_.notify_all();
    } else if (line.rfind("info depth ", 0) == 0) {
      last_depth_ = std::atoi(line.c_str() + 11);
    }
  }

  std::mutex mutex_;
  std::condition_variable cv_;
  std::optional<std::string> bestmove_;
  int last_depth_ = 0;
  UciEngine engine_;  // last: constructed after the mailbox it writes to
};

struct Stats {
  int white_wins = 0, black_wins = 0, draws = 0;
  int errors = 0;
  long total_depth = 0, moves = 0;
  std::int64_t min_clock_left = INT64_MAX;
};

// Plays one game; returns false on an arbiter error.
bool play_game(const char* opening, bool swap, std::int64_t base_ms, std::int64_t inc_ms,
               Stats& stats, int game_no) {
  Player a, b;
  Player* players[COLOR_NB] = {swap ? &b : &a, swap ? &a : &b};
  for (Player* p : {&a, &b}) {
    p->send("uci");
    p->send("ucinewgame");
    p->send("isready");
  }

  Position pos;
  std::string moves;
  for (const char* p = opening; *p;) {
    std::string m;
    while (*p && *p != ' ') m += *p++;
    while (*p == ' ') ++p;
    pos.make_move(parse_uci_move(pos, m));
    moves += ' ' + m;
  }

  std::int64_t clock[COLOR_NB] = {base_ms, base_ms};
  std::string result, reason;

  for (int ply = 0;; ++ply) {
    MoveList legal;
    generate_legal(pos, legal);
    if (legal.empty()) {
      if (pos.in_check()) {
        result = pos.side_to_move() == WHITE ? "0-1" : "1-0";
        reason = "checkmate";
      } else {
        result = "1/2-1/2";
        reason = "stalemate";
      }
      break;
    }
    if (pos.is_repetition(0))
      result = "1/2-1/2", reason = "threefold repetition";
    else if (pos.is_fifty_move_draw())
      result = "1/2-1/2", reason = "fifty-move rule";
    else if (pos.has_insufficient_material())
      result = "1/2-1/2", reason = "insufficient material";
    else if (ply >= kMaxPlies)
      result = "1/2-1/2", reason = "ply limit (adjudicated)";
    if (!result.empty()) break;

    const Color us = pos.side_to_move();
    Player& p = *players[us];
    p.send("position startpos moves" + moves);
    const auto t0 = Clock::now();
    p.send("go wtime " + std::to_string(clock[WHITE]) + " btime " + std::to_string(clock[BLACK]) +
           " winc " + std::to_string(inc_ms) + " binc " + std::to_string(inc_ms));
    const auto reply = p.wait_bestmove(std::chrono::milliseconds(clock[us] + 5000));
    const std::int64_t used =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();

    if (!reply) {
      std::cout << "game " << game_no << ": ERROR engine did not answer\n";
      return false;
    }
    clock[us] -= used;
    if (clock[us] < 0) {
      std::cout << "game " << game_no << ": ERROR " << (us == WHITE ? "white" : "black")
                << " lost on time (" << used << " ms used) after" << moves << '\n';
      return false;
    }
    stats.min_clock_left = std::min(stats.min_clock_left, clock[us]);
    clock[us] += inc_ms;

    const Move m = parse_uci_move(pos, *reply);
    if (m == Move::none()) {
      std::cout << "game " << game_no << ": ERROR illegal move '" << *reply << "' after" << moves
                << '\n';
      return false;
    }
    stats.total_depth += p.last_depth();
    ++stats.moves;
    pos.make_move(m);
    moves += ' ' + *reply;
  }

  if (result == "1-0")
    ++stats.white_wins;
  else if (result == "0-1")
    ++stats.black_wins;
  else
    ++stats.draws;
  std::cout << "game " << game_no << ": " << result << " (" << reason << ", " << pos.ply()
            << " plies) opening " << opening << '\n';
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  int games = 20;
  std::int64_t base_ms = 2000, inc_ms = 20;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--games" && i + 1 < argc) {
      games = std::atoi(argv[++i]);
    } else if (arg == "--tc" && i + 1 < argc) {
      const std::string tc = argv[++i];
      const auto plus = tc.find('+');
      base_ms = std::atoll(tc.substr(0, plus).c_str());
      inc_ms = plus == std::string::npos ? 0 : std::atoll(tc.substr(plus + 1).c_str());
    } else {
      std::cerr << "usage: nega_selfplay [--games N] [--tc base_ms+inc_ms]\n";
      return 2;
    }
  }

  std::cout << "Self-play: " << games << " games at " << base_ms << "+" << inc_ms << " ms\n";
  Stats stats;
  const int n_openings = int(sizeof(kOpenings) / sizeof(kOpenings[0]));
  for (int g = 0; g < games; ++g) {
    if (!play_game(kOpenings[(g / 2) % n_openings], g % 2 == 1, base_ms, inc_ms, stats, g + 1)) {
      ++stats.errors;
    }
  }

  std::cout << "\n+" << stats.white_wins << " =" << stats.draws << " -" << stats.black_wins
            << " (white wins / draws / black wins), " << stats.errors << " error(s)\n"
            << "average depth " << (stats.moves ? double(stats.total_depth) / stats.moves : 0.0)
            << ", lowest clock after a move " << stats.min_clock_left << " ms\n";
  return stats.errors ? 1 : 0;
}
