#pragma once

// The engine as the web app sees it: one game, driven by a handful of calls
// that each return a small JSON document.
//
// This class holds all of the logic behind the WebAssembly build;
// wasm_api.cpp is only a thin extern "C" layer over it. Keeping the logic
// here means it compiles natively and is covered by the ordinary unit
// tests, without a browser or Node.js.
//
// No threads: in the browser the whole engine runs inside a Web Worker, so
// a long synchronous search never blocks the page. (A threaded WASM build
// would need SharedArrayBuffer and cross-origin-isolation headers, which
// GitHub Pages cannot send.)

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "position.hpp"
#include "search.hpp"

namespace nega {

// How the game stands for the side to move.
enum class GameStatus {
  ONGOING,
  CHECKMATE,
  STALEMATE,
  THREEFOLD,
  FIFTY_MOVES,
  INSUFFICIENT_MATERIAL,
};

std::string_view to_string(GameStatus s);

// Game result of `pos` as a human would judge it at the board. `pos` is
// non-const only because legal-move generation plays moves and takes them
// back; it is unchanged on return.
GameStatus game_status(Position& pos);

struct WebSearchParams {
  int depth = kMaxPly - 1;       // maximum depth
  std::int64_t movetime_ms = 0;  // 0 = no time limit
  // Strength handicap for the easy levels: every root move is scored by
  // its own search and gets uniform random noise in [-noise_cp, +noise_cp]
  // before the best one is picked, so the engine makes plausible but
  // imperfect moves. Forced mates are never blurred. 0 = full strength.
  int noise_cp = 0;
  std::uint64_t seed = 1;  // for the noise; the UI passes a random seed
};

class WebSession {
 public:
  // Called with one JSON line per completed search iteration (see
  // search_json for the schema, minus "bestmove").
  using InfoSink = std::function<void(const std::string&)>;

  WebSession();

  // Starts a new game from `fen` ("startpos" or empty for the standard
  // position). Returns false and keeps the current game on a bad FEN.
  bool new_game(std::string_view fen);

  // Plays a legal move given in UCI notation. Returns false if illegal.
  bool play(std::string_view uci);

  // Takes back the last move. Returns false if there is none.
  bool undo();

  // The game as JSON:
  //   {"fen": str, "turn": "white"|"black", "status": str, "in_check": bool,
  //    "legal": [uci, ...], "history": [{"uci": str, "san": str}, ...]}
  // "status" is one of: ongoing, checkmate, stalemate, threefold,
  // fifty_moves, insufficient_material.
  std::string state_json();

  // Evaluation breakdown of the current position (explain_json schema).
  std::string explain_json() const;

  // Searches the current position and returns:
  //   {"bestmove": uci|null, "bestmove_san": str|null, "depth": int,
  //    "nodes": int, "time_ms": int, "score": {"cp": int}|{"mate": int},
  //    "pv": [uci, ...], "pv_san": [str, ...]}
  // Scores are from White's point of view (what an eval bar shows);
  // "mate" > 0 means White mates in that many moves.
  std::string search_json(const WebSearchParams& params, const InfoSink& info = {});

  const Position& position() const { return pos_; }

 private:
  SearchResult noisy_search(const WebSearchParams& params);
  std::string result_json(int depth, Score score, std::uint64_t nodes, std::int64_t time_ms,
                          const std::vector<Move>& pv) const;

  Position pos_;
  std::vector<Move> moves_;
  std::vector<std::string> sans_;
  Search search_;
};

}  // namespace nega
