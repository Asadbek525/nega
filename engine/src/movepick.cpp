#include "movepick.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace nega {

namespace {

// Score bands; each band's moves always come before the next band's.
constexpr int kTTMoveScore = 1 << 30;
constexpr int kCaptureScore = 1 << 28;
constexpr int kKillerScore = 1 << 27;             // first killer; second is one less
constexpr int kUnderPromotionScore = -(1 << 28);  // below every history score

}  // namespace

void HistoryTable::update(Color c, Move m, int bonus) {
  int& h = table_[c][m.from()][m.to()];
  bonus = std::clamp(bonus, -kMax, kMax);
  h += bonus - h * std::abs(bonus) / kMax;
}

void HistoryTable::clear() {
  for (auto& by_color : table_)
    for (auto& from : by_color)
      for (int& h : from) h = 0;
}

void HistoryTable::age() {
  for (auto& by_color : table_)
    for (auto& from : by_color)
      for (int& h : from) h /= 2;
}

int mvv_lva(const Position& pos, Move m) {
  // Piece type indices run PAWN=0 .. KING=5. Victim dominates (x8), then
  // a cheaper attacker breaks ties.
  int score = 0;
  if (m.is_capture()) {
    const PieceType victim = m.is_en_passant() ? PAWN : type_of(pos.piece_on(m.to()));
    score += 8 * (victim + 1);
  }
  if (m.is_promotion()) score += 8 * (m.promotion_type() + 1);
  return score - type_of(pos.piece_on(m.from()));
}

MovePicker::MovePicker(const Position& pos, const MoveList& moves, Move tt_move,
                       const Move* killers, const HistoryTable* history)
    : moves_(moves) {
  const Color us = pos.side_to_move();
  for (int i = 0; i < moves_.size(); ++i) {
    const Move m = moves_[i];
    int& s = scores_[i];
    if (m == tt_move) {
      s = kTTMoveScore;
    } else if (m.is_promotion() && m.promotion_type() != QUEEN) {
      s = kUnderPromotionScore + mvv_lva(pos, m);
    } else if (m.is_capture() || m.is_promotion()) {
      s = kCaptureScore + mvv_lva(pos, m);
    } else if (killers && m == killers[0]) {
      s = kKillerScore;
    } else if (killers && m == killers[1]) {
      s = kKillerScore - 1;
    } else {
      s = history ? history->get(us, m) : 0;
    }
  }
}

Move MovePicker::next() {
  if (index_ >= moves_.size()) return Move::none();
  int best = index_;
  for (int i = index_ + 1; i < moves_.size(); ++i) {
    if (scores_[i] > scores_[best]) best = i;
  }
  std::swap(moves_[index_], moves_[best]);
  std::swap(scores_[index_], scores_[best]);
  return moves_[index_++];
}

}  // namespace nega
