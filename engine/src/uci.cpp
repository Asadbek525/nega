#include "uci.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <vector>

#include "explain.hpp"
#include "movegen.hpp"
#include "perft.hpp"
#include "version.hpp"

namespace nega {

namespace {

constexpr int kMinHashMb = 1;
constexpr int kMaxHashMb = 1024;
constexpr int kMaxMoveOverheadMs = 5000;

std::string lowercase(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return s;
}

}  // namespace

std::string uci_score(Score s) {
  return is_mate_score(s) ? "mate " + std::to_string(mate_in_moves(s)) : "cp " + std::to_string(s);
}

UciEngine::UciEngine(Sink sink) : sink_(std::move(sink)) {}

UciEngine::~UciEngine() {
  stop_search();
}

void UciEngine::send(const std::string& line) {
  std::lock_guard<std::mutex> lock(sink_mutex_);
  sink_(line);
}

void UciEngine::loop(std::istream& in) {
  std::string line;
  while (std::getline(in, line)) {
    if (!handle(line)) return;
  }
  if (infinite_ || pondering_.load()) stop_search();
  wait_for_search();
}

bool UciEngine::handle(const std::string& line) {
  std::istringstream args(line);
  std::string cmd;
  if (!(args >> cmd)) return true;  // blank line

  if (cmd == "uci") {
    cmd_uci();
  } else if (cmd == "isready") {
    send("readyok");
  } else if (cmd == "ucinewgame") {
    stop_search();
    search_.clear();
  } else if (cmd == "setoption") {
    stop_search();
    cmd_setoption(args);
  } else if (cmd == "position") {
    stop_search();
    cmd_position(args);
  } else if (cmd == "go") {
    stop_search();
    cmd_go(args);
  } else if (cmd == "stop") {
    stop_search();
  } else if (cmd == "ponderhit") {
    // The opponent played the move we were pondering on: the search simply
    // carries on, now under the clock.
    pondering_.store(false);
  } else if (cmd == "quit") {
    stop_search();
    return false;
  } else if (cmd == "d") {
    // Non-standard debugging commands, as in many engines.
    std::istringstream board(pos_.pretty());
    for (std::string l; std::getline(board, l);) send(l);
  } else if (cmd == "explain") {
    // Non-standard: the evaluation breakdown of the current position, as a
    // table followed by one "json {...}" line for the web UI.
    std::istringstream table(explain_text(pos_));
    for (std::string l; std::getline(table, l);) send(l);
    send("json " + explain_json(pos_));
  } else if (cmd == "perft") {
    stop_search();
    cmd_perft(args);
  } else {
    send("info string unknown command: " + cmd);
  }
  return true;
}

void UciEngine::cmd_uci() {
  send("id name " + std::string(engine_name()) + ' ' + std::string(engine_version()));
  send("id author Qarshiyev Asadbek");
  send("option name Hash type spin default " + std::to_string(TranspositionTable::kDefaultMb) +
       " min " + std::to_string(kMinHashMb) + " max " + std::to_string(kMaxHashMb));
  send("option name Clear Hash type button");
  send("option name Threads type spin default 1 min 1 max " + std::to_string(Search::kMaxThreads));
  send("option name Move Overhead type spin default 30 min 0 max " +
       std::to_string(kMaxMoveOverheadMs));
  // Announces that "go ponder" is understood; the GUI decides whether to
  // use it, so the value itself changes nothing in the engine.
  send("option name Ponder type check default false");
  send("uciok");
}

// setoption name <id> [value <x>]; option names may contain spaces.
void UciEngine::cmd_setoption(std::istringstream& args) {
  std::string token, name, value;
  args >> token;  // "name"
  while (args >> token && token != "value") name += (name.empty() ? "" : " ") + token;
  while (args >> token) value += (value.empty() ? "" : " ") + token;
  name = lowercase(name);

  try {
    if (name == "hash") {
      search_.set_hash_size(std::size_t(std::clamp(std::stoi(value), kMinHashMb, kMaxHashMb)));
    } else if (name == "clear hash") {
      search_.clear();
    } else if (name == "threads") {
      search_.set_threads(std::stoi(value));
    } else if (name == "move overhead") {
      move_overhead_ms_ = std::clamp(std::stoi(value), 0, kMaxMoveOverheadMs);
    } else if (name == "ponder") {
      // Nothing to do: see cmd_uci.
    } else {
      send("info string unknown option: " + name);
    }
  } catch (const std::exception&) {
    send("info string invalid value for option " + name + ": " + value);
  }
}

// position (startpos | fen <fen>) [moves <m1> <m2> ...]
void UciEngine::cmd_position(std::istringstream& args) {
  std::string token;
  args >> token;

  Position next;
  if (token == "fen") {
    std::string fen;
    while (args >> token && token != "moves") fen += token + ' ';
    std::string error;
    if (!next.set_fen(fen, &error)) {
      send("info string invalid FEN: " + error);
      return;
    }
  } else if (token == "startpos") {
    args >> token;  // "moves", if present
  } else {
    send("info string expected 'startpos' or 'fen'");
    return;
  }

  if (token == "moves") {
    while (args >> token) {
      const Move m = parse_uci_move(next, token);
      if (m == Move::none()) {
        send("info string illegal move: " + token);
        return;
      }
      next.make_move(m);
    }
  }
  pos_ = next;
}

void UciEngine::cmd_go(std::istringstream& args) {
  SearchLimits limits;
  limits.move_overhead_ms = move_overhead_ms_;

  std::string token;
  while (args >> token) {
    auto next_int = [&]() -> std::int64_t {
      std::int64_t v = 0;
      args >> v;
      return v;
    };
    if (token == "wtime")
      limits.clock.time_ms[WHITE] = next_int();
    else if (token == "btime")
      limits.clock.time_ms[BLACK] = next_int();
    else if (token == "winc")
      limits.clock.inc_ms[WHITE] = next_int();
    else if (token == "binc")
      limits.clock.inc_ms[BLACK] = next_int();
    else if (token == "movestogo")
      limits.clock.movestogo = int(next_int());
    else if (token == "movetime")
      limits.clock.movetime_ms = next_int();
    else if (token == "depth")
      limits.depth = int(std::clamp<std::int64_t>(next_int(), 1, kMaxPly - 1));
    else if (token == "nodes")
      limits.nodes = std::uint64_t(std::max<std::int64_t>(next_int(), 1));
    else if (token == "infinite")
      limits.infinite = true;
    else if (token == "ponder")
      limits.pondering = &pondering_;
  }

  infinite_ = limits.infinite;
  stop_.store(false);
  pondering_.store(limits.pondering != nullptr);
  search_thread_ = std::thread([this, limits, pos = pos_] {
    const SearchResult result =
        search_.run(pos, limits, [this](const SearchReport& r) { report(r); }, &stop_);

    // UCI forbids sending bestmove during "go infinite" before "stop", and
    // while pondering before "ponderhit" or "stop", even if the search has
    // nothing left to do (a forced mate, the maximum depth).
    while ((limits.infinite || pondering_.load()) && !stop_.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    std::string line = "bestmove " + result.best.to_uci();
    if (result.pv.size() >= 2) line += " ponder " + result.pv[1].to_uci();
    send(line);
  });
}

void UciEngine::report(const SearchReport& r) {
  const std::int64_t nps =
      std::int64_t(r.nodes * 1000 / std::uint64_t(std::max<std::int64_t>(r.time_ms, 1)));
  std::string line = "info depth " + std::to_string(r.depth) + " seldepth " +
                     std::to_string(r.seldepth) + " score " + uci_score(r.score) + " nodes " +
                     std::to_string(r.nodes) + " nps " + std::to_string(nps) + " hashfull " +
                     std::to_string(r.hashfull) + " time " + std::to_string(r.time_ms) + " pv";
  for (Move m : r.pv) line += ' ' + m.to_uci();
  send(line);
}

void UciEngine::cmd_perft(std::istringstream& args) {
  int depth = 0;
  if (!(args >> depth) || depth < 1) {
    send("info string usage: perft <depth>");
    return;
  }
  std::ostringstream out;
  divide(pos_, depth, out);
  std::istringstream lines(out.str());
  for (std::string l; std::getline(lines, l);) send(l);
}

void UciEngine::stop_search() {
  stop_.store(true);
  wait_for_search();
}

void UciEngine::wait_for_search() {
  if (search_thread_.joinable()) search_thread_.join();
}

}  // namespace nega
