#include "eval.hpp"

#include <algorithm>

#include "bitboard.hpp"
#include "pst.hpp"

namespace nega {

const TermInfo kTermInfo[TERM_NB] = {
    {"material", "Material"},
    {"placement", "Piece placement"},
};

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

// Accumulates every term for one colour.
void evaluate_side(const Position& pos, Color us, EvalTrace& t) {
  for (int pt = PAWN; pt <= KING; ++pt) {
    for (Bitboard b = pos.pieces(us, PieceType(pt)); b;) {
      const int i = pst::pst_index(us, pop_lsb(b));
      t.raw[TERM_MATERIAL][us] += kMaterial[pt];
      t.raw[TERM_PST][us] += ScorePair{pst::kMg[pt][i], pst::kEg[pt][i]};
    }
  }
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
