#pragma once

// Static evaluation.
//
// Milestone 2 placeholder: material only. The search only needs *some*
// score to work with, and keeping this trivial makes search bugs easier to
// spot. Milestone 3 replaces the body with a tapered, explainable
// evaluation; the interface stays the same.

#include "position.hpp"
#include "types.hpp"

namespace nega {

// Scores are in centipawns.
using Score = int;

// Material values in centipawns, indexed by PieceType. The king has no
// material value: it can never be captured.
inline constexpr Score kPieceValue[PIECE_TYPE_NB] = {100, 320, 330, 500, 900, 0};

// Static evaluation from the point of view of the side to move: positive
// means the side to move is better. Negamax relies on this convention.
Score evaluate(const Position& pos);

}  // namespace nega
