#pragma once

// Standard Algebraic Notation (SAN): the move notation humans read, e.g.
// "Nf3", "exd5", "O-O", "Rae1", "e8=Q+", "Qh7#". UCI's "g1f3" is what
// engines exchange; SAN is what the web UI shows in the move list and the
// engine's best line.

#include <string>
#include <vector>

#include "position.hpp"
#include "types.hpp"

namespace nega {

// SAN of a legal move `m` in `pos`. Takes the position by non-const
// reference because it plays the move to decide the check/mate suffix and
// tries rival moves for disambiguation; the position is unchanged on return.
std::string move_to_san(Position& pos, Move m);

// SAN of every move of a line (e.g. a principal variation) played from `pos`.
// Stops early at the first move that is not legal.
std::vector<std::string> line_to_san(Position pos, const std::vector<Move>& line);

}  // namespace nega
