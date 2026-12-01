#include <string>
#include <vector>

#include "eval.hpp"
#include "explain.hpp"
#include "position.hpp"
#include "test_framework.hpp"
#include "uci.hpp"

using namespace nega;

namespace {

// Extracts every integer that follows `"key":` in a flat JSON string.
std::vector<int> json_ints(const std::string& json, const std::string& key) {
  std::vector<int> out;
  const std::string needle = "\"" + key + "\":";
  for (std::size_t p = json.find(needle); p != std::string::npos; p = json.find(needle, p + 1)) {
    out.push_back(std::stoi(json.substr(p + needle.size())));
  }
  return out;
}

const char* kFens[] = {
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 b - - 0 1",
    "6k1/5ppp/8/6Q1/8/8/8/4KR2 b - - 0 1",
};

}  // namespace

TEST_CASE(explain_json_nets_sum_to_score) {
  for (const char* fen : kFens) {
    Position pos;
    CHECK(pos.set_fen(fen));
    const std::string json = explain_json(pos);
    const std::vector<int> nets = json_ints(json, "net");
    CHECK_EQ(int(nets.size()), int(TERM_NB));
    int sum = 0;
    for (int n : nets) sum += n;
    CHECK_EQ(json_ints(json, "score_white").at(0), sum);
    CHECK_EQ(json_ints(json, "score").at(0), evaluate(pos));
    CHECK(json.find("\"fen\":\"" + pos.fen() + "\"") != std::string::npos);
    CHECK(json.front() == '{' && json.back() == '}');
    CHECK(json.find('\n') == std::string::npos);  // one line
  }
}

TEST_CASE(explain_json_lists_every_term_in_order) {
  const std::string json = explain_json(Position{});
  std::size_t last = 0;
  for (int term = 0; term < TERM_NB; ++term) {
    const std::size_t p = json.find(std::string("\"id\":\"") + kTermInfo[term].id + "\"");
    CHECK(p != std::string::npos);
    CHECK(p > last);
    last = p;
  }
  CHECK(json.find("\"side_to_move\":\"white\"") != std::string::npos);
}

TEST_CASE(explain_text_shows_terms_and_total) {
  Position pos;
  CHECK(pos.set_fen(kFens[3]));
  const std::string text = explain_text(pos);
  for (const TermInfo& info : kTermInfo) CHECK(text.find(info.label) != std::string::npos);
  CHECK(text.find("side to move: Black") != std::string::npos);
  CHECK(text.find(std::to_string(evaluate(pos))) != std::string::npos);
}

TEST_CASE(uci_explain_command) {
  std::vector<std::string> lines;
  UciEngine engine([&](const std::string& l) { lines.push_back(l); });
  engine.handle("position startpos moves e2e4");
  engine.handle("explain");
  CHECK(!lines.empty());
  CHECK(lines.front().rfind("Position: ", 0) == 0);
  CHECK(lines.back().rfind("json {", 0) == 0);
  CHECK(lines.back().find("\"side_to_move\":\"black\"") != std::string::npos);
}
