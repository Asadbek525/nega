#pragma once

// Static exchange evaluation (SEE): the material outcome of a capture
// sequence on one square, worked out without searching.
//
// After "QxP" the pawn may have been defended, the queen may get recaptured,
// that piece may be recaptured in turn, and so on. SEE plays this exchange
// out on the target square only, each side always capturing with its least
// valuable attacker and stopping as soon as going on would lose material.
// X-ray attackers (a rook behind a rook, a bishop behind a pawn) join in as
// the pieces in front of them leave.
//
// It ignores pins and everything happening elsewhere on the board, so it is
// an estimate. The search uses it to tell winning captures from losing ones
// before spending any nodes on them.

#include "position.hpp"
#include "types.hpp"

namespace nega {

// Exchange values in centipawns, indexed by PieceType. Deliberately round
// numbers: the question is "who comes out ahead", not by exactly how much.
inline constexpr int kSeeValue[PIECE_TYPE_NB] = {100, 320, 330, 500, 900, 20000};

// True if playing `m` wins at least `threshold` centipawns in the exchange
// on its target square: see_ge(pos, m, 0) means "does not lose material".
// `m` must be pseudo-legal in `pos`.
bool see_ge(const Position& pos, Move m, int threshold);

}  // namespace nega
