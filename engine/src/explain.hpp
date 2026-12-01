#pragma once

// "Why?" — human- and machine-readable breakdowns of the static evaluation.
//
// Both formats are produced from an EvalTrace, i.e. from the very numbers
// the search uses, never from a separate re-implementation.

#include <string>

#include "eval.hpp"
#include "position.hpp"

namespace nega {

// Multi-line table: every term per colour (raw middlegame/endgame values and
// the tapered result), the net value, the phase and the total.
std::string explain_text(const Position& pos);

// Single-line JSON object for the web UI. Schema:
//   {"fen": str, "side_to_move": "white"|"black", "phase": int,
//    "max_phase": 24, "score": int (side to move), "score_white": int,
//    "terms": [{"id": str, "label": str,
//               "white": {"mg": int, "eg": int, "value": int},
//               "black": {"mg": int, "eg": int, "value": int},
//               "net": int}, ...]}
// "value" is the tapered contribution for that colour (from its own point
// of view), "net" = white.value - black.value, and the nets sum exactly to
// "score_white".
std::string explain_json(const Position& pos);

}  // namespace nega
