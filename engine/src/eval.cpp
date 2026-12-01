#include "eval.hpp"

#include <algorithm>

#include "bitboard.hpp"
#include "pst.hpp"

namespace nega {

// clang-format off
const TermInfo kTermInfo[TERM_NB] = {
    {"material",       "Material"},
    {"placement",      "Piece placement"},
    {"doubled_pawns",  "Doubled pawns"},
    {"isolated_pawns", "Isolated pawns"},
    {"passed_pawns",   "Passed pawns"},
    {"mobility",       "Mobility"},
    {"king_safety",    "King safety"},
    {"bishop_pair",    "Bishop pair"},
    {"rook_files",     "Rooks on open files"},
};
// clang-format on

int game_phase(const Position& pos) {
  int phase = 0;
  for (int pt = KNIGHT; pt <= QUEEN; ++pt) {
    phase += kPhaseWeight[pt] * popcount(pos.pieces(PieceType(pt)));
  }
  // Early promotions can push the count above the maximum.
  return std::min(phase, kMaxPhase);
}

int taper(ScorePair s, int phase) {
  // Integer division truncates towards zero, so taper(-s) == -taper(s): the
  // evaluation stays exactly symmetric between the colours.
  return (s.mg * phase + s.eg * (kMaxPhase - phase)) / kMaxPhase;
}

namespace {

int relative_rank(Color c, Square s) {
  return c == WHITE ? rank_of(s) : 7 - rank_of(s);
}

constexpr Bitboard adjacent_files(int f) {
  return (f > 0 ? file_bb(f - 1) : 0) | (f < 7 ? file_bb(f + 1) : 0);
}

// All squares on ranks strictly in front of `s`, as seen by colour `c`.
Bitboard ranks_ahead(Color c, Square s) {
  const int r = rank_of(s);
  if (c == WHITE) return r == 7 ? 0 : ~0ULL << (8 * (r + 1));
  return r == 0 ? 0 : (1ULL << (8 * r)) - 1;
}

void evaluate_pawns(const Position& pos, Color us, EvalTrace& t) {
  const Bitboard ours = pos.pieces(us, PAWN);
  const Bitboard theirs = pos.pieces(~us, PAWN);

  for (int f = 0; f < 8; ++f) {
    const int n = popcount(ours & file_bb(f));
    if (n > 1) t.raw[TERM_DOUBLED_PAWNS][us] += kDoubledPawn * (n - 1);
  }

  for (Bitboard b = ours; b;) {
    const Square s = pop_lsb(b);
    const int f = file_of(s);

    if (!(ours & adjacent_files(f))) t.raw[TERM_ISOLATED_PAWNS][us] += kIsolatedPawn;

    // Passed: no enemy pawn in front of it on its own or an adjacent file,
    // and it is the front pawn of its file (a pawn behind a friendly pawn
    // would be counted twice otherwise).
    const Bitboard ahead = ranks_ahead(us, s);
    const bool passed =
        !(theirs & ahead & (file_bb(f) | adjacent_files(f))) && !(ours & ahead & file_bb(f));
    if (passed) t.raw[TERM_PASSED_PAWNS][us] += kPassedPawn[relative_rank(us, s)];
  }
}

Bitboard pawn_attacks_bb(Bitboard pawns, Color c) {
  const Bitboard pushed = pawn_push_bb(pawns, c);
  return shift_east(pushed) | shift_west(pushed);
}

void evaluate_mobility(const Position& pos, Color us, EvalTrace& t) {
  const Bitboard occupied = pos.pieces();
  const Bitboard safe = ~pos.pieces(us) & ~pawn_attacks_bb(pos.pieces(~us, PAWN), ~us);

  for (int pt = KNIGHT; pt <= QUEEN; ++pt) {
    for (Bitboard b = pos.pieces(us, PieceType(pt)); b;) {
      const Square s = pop_lsb(b);
      const int squares = popcount(attacks_bb(PieceType(pt), s, occupied) & safe);
      t.raw[TERM_MOBILITY][us] += kMobilityPerSquare[pt] * (squares - kMobilityBaseline[pt]);
    }
  }
}

void evaluate_king_safety(const Position& pos, Color us, EvalTrace& t) {
  const Color them = ~us;
  const Square ksq = pos.king_square(us);
  const Bitboard our_pawns = pos.pieces(us, PAWN);

  // Pawn shield, only for a king still on its first two ranks.
  if (relative_rank(us, ksq) <= 1) {
    const int kf = file_of(ksq);
    const int r1 = rank_of(ksq) + (us == WHITE ? 1 : -1);
    const int r2 = rank_of(ksq) + (us == WHITE ? 2 : -2);
    for (int f = std::max(kf - 1, 0); f <= std::min(kf + 1, 7); ++f) {
      if (our_pawns & square_bb(make_square(f, r1))) {
        t.raw[TERM_KING_SAFETY][us] += kShieldPawnNear;
      } else if (our_pawns & square_bb(make_square(f, r2))) {
        t.raw[TERM_KING_SAFETY][us] += kShieldPawnFar;
      } else {
        t.raw[TERM_KING_SAFETY][us] += kShieldPawnMissing;
      }
    }
  }

  // Attacks on the king zone.
  const Bitboard zone = king_attacks(ksq) | square_bb(ksq);
  const Bitboard occupied = pos.pieces();
  int units = 0;
  for (int pt = KNIGHT; pt <= QUEEN; ++pt) {
    for (Bitboard b = pos.pieces(them, PieceType(pt)); b;) {
      const Bitboard hits = attacks_bb(PieceType(pt), pop_lsb(b), occupied) & zone;
      units += kKingAttackWeight[pt] * popcount(hits);
    }
  }
  t.raw[TERM_KING_SAFETY][us] += king_danger(units);
}

void evaluate_pieces(const Position& pos, Color us, EvalTrace& t) {
  if (popcount(pos.pieces(us, BISHOP)) >= 2) t.raw[TERM_BISHOP_PAIR][us] += kBishopPair;

  const Bitboard our_pawns = pos.pieces(us, PAWN);
  const Bitboard all_pawns = pos.pieces(PAWN);
  for (Bitboard b = pos.pieces(us, ROOK); b;) {
    const Bitboard file = file_bb(file_of(pop_lsb(b)));
    if (!(file & all_pawns)) {
      t.raw[TERM_ROOK_FILES][us] += kRookOpenFile;
    } else if (!(file & our_pawns)) {
      t.raw[TERM_ROOK_FILES][us] += kRookSemiOpenFile;
    }
  }
}

// Accumulates every term for one colour.
void evaluate_side(const Position& pos, Color us, EvalTrace& t) {
  for (int pt = PAWN; pt <= KING; ++pt) {
    for (Bitboard b = pos.pieces(us, PieceType(pt)); b;) {
      const int i = pst::pst_index(us, pop_lsb(b));
      t.raw[TERM_MATERIAL][us] += kMaterial[pt];
      t.raw[TERM_PST][us] += ScorePair{pst::kMg[pt][i], pst::kEg[pt][i]};
    }
  }
  evaluate_pawns(pos, us, t);
  evaluate_mobility(pos, us, t);
  evaluate_king_safety(pos, us, t);
  evaluate_pieces(pos, us, t);
}

}  // namespace

Score evaluate(const Position& pos, EvalTrace& t) {
  t = EvalTrace{};
  evaluate_side(pos, WHITE, t);
  evaluate_side(pos, BLACK, t);

  t.phase = game_phase(pos);
  for (int term = 0; term < TERM_NB; ++term) {
    for (Color c : {WHITE, BLACK}) t.tapered[term][c] = taper(t.raw[term][c], t.phase);
    t.white_pov += t.net(Term(term));
  }
  t.score = pos.side_to_move() == WHITE ? t.white_pov : -t.white_pov;
  return t.score;
}

Score evaluate(const Position& pos) {
  EvalTrace t;
  return evaluate(pos, t);
}

}  // namespace nega
