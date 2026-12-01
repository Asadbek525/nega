#include "eval.hpp"

#include "bitboard.hpp"

namespace nega {

Score evaluate(const Position& pos) {
  Score white_minus_black = 0;
  for (int pt = PAWN; pt < KING; ++pt) {
    const PieceType t = PieceType(pt);
    white_minus_black +=
        kPieceValue[t] * (popcount(pos.pieces(WHITE, t)) - popcount(pos.pieces(BLACK, t)));
  }
  return pos.side_to_move() == WHITE ? white_minus_black : -white_minus_black;
}

}  // namespace nega
