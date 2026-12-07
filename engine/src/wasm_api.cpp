// WebAssembly entry points (Emscripten build only).
//
// A thin extern "C" layer over WebSession: every function forwards to it
// and returns either an int status or a JSON string. All game logic lives
// in websession.cpp, where the native unit tests cover it.
//
// Returned strings point into a static buffer that stays valid until the
// next call; the JavaScript side (cwrap with return type "string") copies
// them immediately.

#include <emscripten/emscripten.h>

#include <cstdint>
#include <string>

#include "version.hpp"
#include "websession.hpp"

namespace {

nega::WebSession& session() {
  static nega::WebSession s;
  return s;
}

const char* hold(std::string s) {
  static std::string buffer;
  buffer = std::move(s);
  return buffer.c_str();
}

}  // namespace

// Forwards one search-iteration report to JavaScript while the (synchronous)
// search is still running. The worker sets Module.onInfo to post it to the
// page, which is what keeps the eval bar and best line live.
EM_JS(void, nega_emit_info, (const char* json), {
  if (Module.onInfo) Module.onInfo(UTF8ToString(json));
});

extern "C" {

EMSCRIPTEN_KEEPALIVE const char* nega_version() {
  return hold(std::string(nega::engine_name()) + ' ' + std::string(nega::engine_version()));
}

// 1 on success, 0 on an invalid FEN (the current game is kept).
EMSCRIPTEN_KEEPALIVE int nega_new_game(const char* fen) {
  return session().new_game(fen) ? 1 : 0;
}

// 1 if the UCI move was legal and has been played, else 0.
EMSCRIPTEN_KEEPALIVE int nega_play(const char* uci) {
  return session().play(uci) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int nega_undo() {
  return session().undo() ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE const char* nega_state() {
  return hold(session().state_json());
}

EMSCRIPTEN_KEEPALIVE const char* nega_explain() {
  return hold(session().explain_json());
}

// Searches the current position. `seed` arrives as a double because
// JavaScript numbers cannot carry a full 64-bit integer.
EMSCRIPTEN_KEEPALIVE const char* nega_search(int depth, int movetime_ms, int noise_cp,
                                             double seed) {
  nega::WebSearchParams params;
  params.depth = depth > 0 ? depth : params.depth;
  params.movetime_ms = movetime_ms;
  params.noise_cp = noise_cp;
  params.seed = std::uint64_t(seed);
  return hold(
      session().search_json(params, [](const std::string& line) { nega_emit_info(line.c_str()); }));
}

}  // extern "C"
