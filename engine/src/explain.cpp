#include "explain.hpp"

#include <cstdio>
#include <string_view>

namespace nega {

namespace {

std::string format(const char* fmt, auto... args) {
  char buf[256];
  std::snprintf(buf, sizeof buf, fmt, args...);
  return buf;
}

std::string json_escape(std::string_view s) {
  std::string out;
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out;
}

}  // namespace

std::string explain_text(const Position& pos) {
  EvalTrace t;
  evaluate(pos, t);

  std::string out;
  out += "Position: " + pos.fen() + "\n";
  out += format("Phase:    %d/%d (%d%% middlegame, %d%% endgame)\n\n", t.phase, kMaxPhase,
                t.phase * 100 / kMaxPhase, 100 - t.phase * 100 / kMaxPhase);
  out += format("%-20s %15s %15s %8s %8s %8s\n", "Term", "White mg/eg", "Black mg/eg", "White",
                "Black", "Net");
  out += std::string(79, '-') + "\n";
  for (int term = 0; term < TERM_NB; ++term) {
    const ScorePair& w = t.raw[term][WHITE];
    const ScorePair& b = t.raw[term][BLACK];
    out += format("%-20s %15s %15s %8d %8d %+8d\n", kTermInfo[term].label,
                  format("%d/%d", w.mg, w.eg).c_str(), format("%d/%d", b.mg, b.eg).c_str(),
                  t.tapered[term][WHITE], t.tapered[term][BLACK], t.net(Term(term)));
  }
  out += std::string(79, '-') + "\n";
  out += format("%-70s %+8d\n", "Total (White's point of view)", t.white_pov);
  out += format(
      "%-70s %+8d\n",
      pos.side_to_move() == WHITE ? "Total (side to move: White)" : "Total (side to move: Black)",
      t.score);
  out +=
      "\nValues in centipawns. Each colour's column is from its own point of view;\n"
      "Net = White - Black, and the nets add up exactly to the total.\n";
  return out;
}

std::string explain_json(const Position& pos) {
  EvalTrace t;
  evaluate(pos, t);

  std::string out = "{\"fen\":\"" + json_escape(pos.fen()) + "\",\"side_to_move\":\"" +
                    (pos.side_to_move() == WHITE ? "white" : "black") + "\"";
  out += format(",\"phase\":%d,\"max_phase\":%d,\"score\":%d,\"score_white\":%d,\"terms\":[",
                t.phase, kMaxPhase, t.score, t.white_pov);
  for (int term = 0; term < TERM_NB; ++term) {
    if (term) out += ',';
    out += "{\"id\":\"" + json_escape(kTermInfo[term].id) + "\",\"label\":\"" +
           json_escape(kTermInfo[term].label) + "\"";
    for (Color c : {WHITE, BLACK}) {
      out += format(",\"%s\":{\"mg\":%d,\"eg\":%d,\"value\":%d}", c == WHITE ? "white" : "black",
                    t.raw[term][c].mg, t.raw[term][c].eg, t.tapered[term][c]);
    }
    out += format(",\"net\":%d}", t.net(Term(term)));
  }
  out += "]}";
  return out;
}

}  // namespace nega
