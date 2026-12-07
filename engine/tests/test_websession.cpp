#include <set>
#include <string>

#include "position.hpp"
#include "test_framework.hpp"
#include "websession.hpp"

using namespace nega;

namespace {

bool contains(const std::string& haystack, const std::string& needle) {
  return haystack.find(needle) != std::string::npos;
}

// Value of a top-level string field such as "bestmove":"e2e4".
std::string json_string(const std::string& json, const std::string& key) {
  const std::string needle = "\"" + key + "\":\"";
  const std::size_t p = json.find(needle);
  if (p == std::string::npos) return "";
  const std::size_t start = p + needle.size();
  return json.substr(start, json.find('"', start) - start);
}

std::string status_after(const char* fen, std::initializer_list<const char*> moves = {}) {
  WebSession s;
  if (!s.new_game(fen)) return "<bad fen>";
  for (const char* m : moves) {
    if (!s.play(m)) return std::string("<illegal ") + m + ">";
  }
  return json_string(s.state_json(), "status");
}

}  // namespace

TEST_CASE(websession_start_state) {
  WebSession s;
  const std::string state = s.state_json();
  CHECK(contains(state, "\"fen\":\"" + std::string(Position::kStartFen) + "\""));
  CHECK(contains(state, "\"turn\":\"white\""));
  CHECK(contains(state, "\"status\":\"ongoing\""));
  CHECK(contains(state, "\"in_check\":false"));
  CHECK(contains(state, "\"history\":[]"));
  CHECK(contains(state, "\"e2e4\""));
  CHECK(contains(state, "\"g1f3\""));
  CHECK(!contains(state, "\"e2e5\""));
}

TEST_CASE(websession_play_and_undo) {
  WebSession s;
  CHECK(s.play("e2e4"));
  CHECK(!s.play("e2e4"));  // no longer legal
  CHECK(!s.play("nonsense"));
  CHECK(s.play("g8f6"));
  CHECK(contains(s.state_json(),
                 "\"history\":[{\"uci\":\"e2e4\",\"san\":\"e4\"},"
                 "{\"uci\":\"g8f6\",\"san\":\"Nf6\"}]"));
  CHECK(s.undo());
  CHECK(s.undo());
  CHECK(!s.undo());
  CHECK_EQ(s.position().fen(), std::string(Position::kStartFen));
}

TEST_CASE(websession_new_game_rejects_bad_fen) {
  WebSession s;
  CHECK(s.play("d2d4"));
  CHECK(!s.new_game("not a fen"));
  CHECK(contains(s.state_json(), "\"san\":\"d4\""));  // old game kept
  CHECK(s.new_game("startpos"));
  CHECK(contains(s.state_json(), "\"history\":[]"));
  CHECK(s.new_game("8/8/8/8/8/k7/8/K6R w - - 0 1"));
  CHECK_EQ(s.position().fen(), std::string("8/8/8/8/8/k7/8/K6R w - - 0 1"));
}

TEST_CASE(websession_game_status) {
  const char* start = "startpos";
  CHECK_EQ(status_after(start, {"f2f3", "e7e5", "g2g4", "d8h4"}), std::string("checkmate"));
  CHECK_EQ(status_after("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"), std::string("stalemate"));
  CHECK_EQ(status_after(start, {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8"}),
           std::string("threefold"));
  // Twice is not yet a draw.
  CHECK_EQ(status_after(start, {"g1f3", "g8f6", "f3g1", "f6g8"}), std::string("ongoing"));
  CHECK_EQ(status_after("4k3/8/8/8/8/8/R7/4K3 w - - 100 80"), std::string("fifty_moves"));
  CHECK_EQ(status_after("4k3/8/8/8/8/8/8/2B1K3 w - - 0 1"), std::string("insufficient_material"));
  // Checkmate on the 100th ply still counts as checkmate.
  CHECK_EQ(status_after("7k/8/6K1/8/8/8/8/R7 w - - 99 80", {"a1a8"}), std::string("checkmate"));
}

TEST_CASE(websession_search_finds_mate_white_pov) {
  WebSession s;
  // White mates in one (Qxf7#).
  CHECK(s.new_game("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4"));
  WebSearchParams p;
  p.depth = 4;
  std::string json = s.search_json(p);
  CHECK_EQ(json_string(json, "bestmove"), std::string("h5f7"));
  CHECK_EQ(json_string(json, "bestmove_san"), std::string("Qxf7#"));
  CHECK(contains(json, "\"score\":{\"mate\":1}"));
  CHECK(contains(json, "\"pv_san\":[\"Qxf7#\"]"));

  // Black mates in one: the score is still from White's point of view.
  CHECK(s.new_game("startpos"));
  for (const char* m : {"f2f3", "e7e5", "g2g4"}) CHECK(s.play(m));
  json = s.search_json(p);
  CHECK_EQ(json_string(json, "bestmove"), std::string("d8h4"));
  CHECK(contains(json, "\"score\":{\"mate\":-1}"));
}

TEST_CASE(websession_search_reports_and_handles_game_over) {
  WebSession s;
  WebSearchParams p;
  p.depth = 3;
  int reports = 0;
  const std::string json = s.search_json(p, [&](const std::string& line) {
    ++reports;
    CHECK(contains(line, "\"depth\":"));
    CHECK(contains(line, "\"score\":{\"cp\":"));
    CHECK(!contains(line, "bestmove"));
  });
  CHECK_EQ(reports, 3);
  CHECK(!json_string(json, "bestmove").empty());

  CHECK(s.new_game("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"));  // stalemate
  CHECK(contains(s.search_json(p), "\"bestmove\":null"));
}

TEST_CASE(websession_noisy_search_stays_legal_and_sees_mates) {
  WebSession s;
  WebSearchParams p;
  p.depth = 2;
  p.noise_cp = 5000;  // noise far above any material swing

  // Mates are never blurred: even huge noise keeps Qxf7#.
  CHECK(s.new_game("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4"));
  for (std::uint64_t seed = 1; seed <= 5; ++seed) {
    p.seed = seed;
    CHECK_EQ(json_string(s.search_json(p), "bestmove"), std::string("h5f7"));
  }

  // Otherwise the noise changes the choice with the seed, and every choice
  // is legal.
  CHECK(s.new_game("startpos"));
  std::set<std::string> chosen;
  for (std::uint64_t seed = 1; seed <= 12; ++seed) {
    p.seed = seed;
    const std::string move = json_string(s.search_json(p), "bestmove");
    CHECK(contains(s.state_json(), "\"" + move + "\""));
    chosen.insert(move);
  }
  CHECK(chosen.size() >= 3);

  // Same seed, same move: the handicap is reproducible.
  p.seed = 7;
  CHECK_EQ(json_string(s.search_json(p), "bestmove"), json_string(s.search_json(p), "bestmove"));
}
