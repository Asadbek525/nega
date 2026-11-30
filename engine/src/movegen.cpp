#include "movegen.hpp"

namespace nega {

namespace {

// Adds the four promotion moves (queen first) for a pawn reaching the last rank.
void add_promotions(MoveList& list, Square from, Square to, bool capture) {
  const int base = capture ? Move::PROMO_CAPTURE_KNIGHT : Move::PROMO_KNIGHT;
  for (int i = 3; i >= 0; --i) list.push(Move(from, to, Move::Flag(base + i)));
}

void generate_pawn_moves(const Position& pos, MoveList& list) {
  const Color us = pos.side_to_move();
  const Color them = ~us;
  const int push = pawn_push(us);
  const Bitboard empty = ~pos.pieces();
  const Bitboard enemies = pos.pieces(them);
  const Bitboard last_rank = us == WHITE ? RANK_8_BB : RANK_1_BB;
  const Bitboard third_rank = us == WHITE ? rank_bb(2) : rank_bb(5);
  const Bitboard pawns = pos.pieces(us, PAWN);

  // Pushes, computed set-wise for all pawns at once.
  const Bitboard single = pawn_push_bb(pawns, us) & empty;
  const Bitboard dbl = pawn_push_bb(single & third_rank, us) & empty;

  for (Bitboard b = single & ~last_rank; b;) {
    const Square to = pop_lsb(b);
    list.push(Move(to - push, to));
  }
  for (Bitboard b = single & last_rank; b;) {
    const Square to = pop_lsb(b);
    add_promotions(list, to - push, to, false);
  }
  for (Bitboard b = dbl; b;) {
    const Square to = pop_lsb(b);
    list.push(Move(to - 2 * push, to, Move::DOUBLE_PUSH));
  }

  // Captures, per pawn via the attack table.
  for (Bitboard b = pawns; b;) {
    const Square from = pop_lsb(b);
    for (Bitboard t = pawn_attacks(us, from) & enemies; t;) {
      const Square to = pop_lsb(t);
      if (square_bb(to) & last_rank)
        add_promotions(list, from, to, true);
      else
        list.push(Move(from, to, Move::CAPTURE));
    }
  }

  // En passant: our pawns that attack the ep square are exactly the pawns an
  // enemy pawn standing on that square would attack.
  if (pos.ep_square() != NO_SQUARE) {
    const Square ep = pos.ep_square();
    for (Bitboard b = pawn_attacks(them, ep) & pawns; b;) {
      list.push(Move(pop_lsb(b), ep, Move::EP_CAPTURE));
    }
  }
}

void generate_piece_moves(const Position& pos, MoveList& list, PieceType pt) {
  const Color us = pos.side_to_move();
  const Bitboard occ = pos.pieces();
  const Bitboard enemies = pos.pieces(~us);
  const Bitboard targets = ~pos.pieces(us);

  for (Bitboard b = pos.pieces(us, pt); b;) {
    const Square from = pop_lsb(b);
    for (Bitboard t = attacks_bb(pt, from, occ) & targets; t;) {
      const Square to = pop_lsb(t);
      list.push(Move(from, to, (square_bb(to) & enemies) ? Move::CAPTURE : Move::QUIET));
    }
  }
}

// Castling requires: the right is still available, the squares between king
// and rook are empty, and the king is not in check and does not pass through
// or land on an attacked square. (Whether the rook passes an attacked square
// does not matter, which is why b1/b8 only need to be empty.)
void generate_castling(const Position& pos, MoveList& list) {
  const Color us = pos.side_to_move();
  const Color them = ~us;
  const Bitboard occ = pos.pieces();

  struct Rule {
    CastlingRights right;
    Square king_from, king_to;
    Bitboard must_be_empty;
    Square pass_through;  // square between king_from and king_to
    Move::Flag flag;
  };
  const Rule rules[2][2] = {
      {{WHITE_OO, E1, G1, square_bb(F1) | square_bb(G1), F1, Move::KING_CASTLE},
       {WHITE_OOO, E1, C1, square_bb(B1) | square_bb(C1) | square_bb(D1), D1, Move::QUEEN_CASTLE}},
      {{BLACK_OO, E8, G8, square_bb(F8) | square_bb(G8), F8, Move::KING_CASTLE},
       {BLACK_OOO, E8, C8, square_bb(B8) | square_bb(C8) | square_bb(D8), D8, Move::QUEEN_CASTLE}},
  };

  for (const Rule& r : rules[us]) {
    if (!pos.can_castle(r.right) || (occ & r.must_be_empty)) continue;
    if (pos.is_attacked(r.king_from, them) || pos.is_attacked(r.pass_through, them) ||
        pos.is_attacked(r.king_to, them)) {
      continue;
    }
    list.push(Move(r.king_from, r.king_to, r.flag));
  }
}

}  // namespace

void generate_pseudo_legal(const Position& pos, MoveList& list) {
  generate_pawn_moves(pos, list);
  generate_piece_moves(pos, list, KNIGHT);
  generate_piece_moves(pos, list, BISHOP);
  generate_piece_moves(pos, list, ROOK);
  generate_piece_moves(pos, list, QUEEN);
  generate_piece_moves(pos, list, KING);
  generate_castling(pos, list);
}

bool last_move_was_illegal(const Position& pos) {
  const Color moved = ~pos.side_to_move();
  return pos.is_attacked(pos.king_square(moved), pos.side_to_move());
}

void generate_legal(Position& pos, MoveList& list) {
  MoveList pseudo;
  generate_pseudo_legal(pos, pseudo);
  list.clear();
  for (Move m : pseudo) {
    pos.make_move(m);
    if (!last_move_was_illegal(pos)) list.push(m);
    pos.unmake_move(m);
  }
}

Move parse_uci_move(Position& pos, std::string_view uci) {
  MoveList list;
  generate_legal(pos, list);
  for (Move m : list) {
    if (m.to_uci() == uci) return m;
  }
  return Move::none();
}

}  // namespace nega
