#pragma once

// UCI (Universal Chess Interface) front end: the text protocol GUIs such as
// Cute Chess, Arena or fastchess, and the lichess-bot bridge, use to talk
// to engines.
//
// Threading: the search runs on its own thread so that the command loop
// keeps reading input while it thinks; "stop" sets an atomic flag that the
// search polls. The search core itself is single-threaded and synchronous
// (see search.hpp), which keeps the WebAssembly build simple later.

#include <atomic>
#include <cstdint>
#include <functional>
#include <istream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include "position.hpp"
#include "search.hpp"

namespace nega {

class UciEngine {
 public:
  // Every line of output goes through `sink` (stdout in the real engine,
  // a buffer in tests). Calls are serialised by a mutex, since the search
  // thread and the command loop both write.
  using Sink = std::function<void(const std::string&)>;

  explicit UciEngine(Sink sink);
  ~UciEngine();

  UciEngine(const UciEngine&) = delete;
  UciEngine& operator=(const UciEngine&) = delete;

  // Handles one command line. Returns false after "quit".
  bool handle(const std::string& line);

  // Reads commands until "quit" or end of input. On end of input a running
  // finite search is allowed to finish (handy for piped input); an infinite
  // one is stopped.
  void loop(std::istream& in);

  // Blocks until the current search (if any) has printed its bestmove.
  void wait_for_search();

 private:
  void cmd_uci();
  void cmd_setoption(std::istringstream& args);
  void cmd_position(std::istringstream& args);
  void cmd_go(std::istringstream& args);
  void cmd_perft(std::istringstream& args);
  void stop_search();

  void send(const std::string& line);
  void report(const SearchReport& r);

  Sink sink_;
  std::mutex sink_mutex_;

  Position pos_;
  Search search_;
  std::thread search_thread_;
  std::atomic<bool> stop_{false};
  // True between "go ponder" and "ponderhit" (or "stop").
  std::atomic<bool> pondering_{false};
  bool infinite_ = false;
  std::int64_t move_overhead_ms_ = 30;
};

// Formats a score the UCI way: "cp 35" or "mate -3".
std::string uci_score(Score s);

}  // namespace nega
