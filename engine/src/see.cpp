#include "see.hpp"

#include "bitboard.hpp"

namespace nega {

bool see_ge(const Position& pos, Move m, int threshold) {
  // Castling cannot capture, and the pieces involved cannot be captured on
  // the spot in a way this single-square model describes.
  if (m.is_castle()) return threshold <= 0;

  const Square from = m.from();
  const Square to = m.to();
  const Color us = pos.side_to_move();

  // What the move itself wins. A promotion also turns the pawn into the
  // promoted piece, and it is that piece which may be recaptured.
  PieceType moved = type_of(pos.piece_on(from));
  int gain = 0;
  if (m.is_en_passant()) {
    gain = kSeeValue[PAWN];
  } else if (m.is_capture()) {
    gain = kSeeValue[type_of(pos.piece_on(to))];
  }
  if (m.is_promotion()) {
    moved = m.promotion_type();
    gain += kSeeValue[moved] - kSeeValue[PAWN];
  }

  // `balance` is the running result from the point of view of the side
  // that is about to recapture, assuming the piece on `to` is lost.
  int balance = gain - threshold;
  if (balance < 0) return false;  // even if the piece is never recaptured
  balance = kSeeValue[moved] - balance;
  if (balance <= 0) return true;  // even if the piece is lost for nothing

  Bitboard occupied = (pos.pieces() ^ square_bb(from)) | square_bb(to);
  if (m.is_en_passant()) occupied ^= square_bb(to - pawn_push(us));

  const Bitboard diagonal = pos.pieces(BISHOP, QUEEN);
  const Bitboard straight = pos.pieces(ROOK, QUEEN);
  Bitboard attackers = pos.attackers_to(to, occupied);

  Color stm = us;
  bool result = true;  // does the side that made `m` come out on top?
  while (true) {
    stm = ~stm;
    attackers &= occupied;
    const Bitboard mine = attackers & pos.pieces(stm);
    if (!mine) break;  // nobody left to recapture
    result = !result;

    // Recapture with the least valuable attacker.
    PieceType pt = PAWN;
    while (!(mine & pos.pieces(pt))) pt = PieceType(pt + 1);

    if (pt == KING) {
      // The king may only capture if the square is no longer defended;
      // otherwise the capture is illegal and the exchange ended one move ago.
      return (attackers & ~pos.pieces(stm)) ? !result : result;
    }

    balance = kSeeValue[pt] - balance;
    if (balance < int(result)) break;  // this side can afford to stop here

    occupied ^= square_bb(lsb(mine & pos.pieces(pt)));
    // The capturing piece has left its line: whatever stood behind it now
    // attacks the square too.
    if (pt == PAWN || pt == BISHOP || pt == QUEEN) {
      attackers |= bishop_attacks(to, occupied) & diagonal;
    }
    if (pt == ROOK || pt == QUEEN) attackers |= rook_attacks(to, occupied) & straight;
  }
  return result;
}

}  // namespace nega
