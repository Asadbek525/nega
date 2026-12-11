#include "movepick.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "see.hpp"

namespace nega {

namespace {

// Score bands; each band's moves always come before the next band's.
constexpr int kTTMoveScore = 1 << 30;
constexpr int kCaptureScore = 1 << 28;
constexpr int kKillerScore = 1 << 27;             // first killer; second is one less
constexpr int kLosingCaptureScore = -(1 << 26);   // below every history score
constexpr int kUnderPromotionScore = -(1 << 28);  // below everything else
constexpr int kBandWidth = 1 << 10;               // more than any MVV-LVA score

// A capture can only lose material if the capturing piece is worth more
// than what it takes; only then is the (more expensive) exchange
// evaluation needed.
bool loses_material(const Position& pos, Move m) {
  if (!m.is_capture() || m.is_promotion()) return false;
  const PieceType attacker = type_of(pos.piece_on(m.from()));
  const PieceType victim = m.is_en_passant() ? PAWN : type_of(pos.piece_on(m.to()));
  if (kSeeValue[victim] >= kSeeValue[attacker]) return false;
  return !see_ge(pos, m, 0);
}

}  // namespace

void HistoryTable::update(Color c, Move m, int bonus) {
  int& h = table_[c][m.from()][m.to()];
  bonus = std::clamp(bonus, -kMax, kMax);
  h += bonus - h * std::abs(bonus) / kMax;
}

void PieceToHistory::update(Piece pc, Square to, int bonus) {
  std::int16_t& h = table_[pc][to];
  bonus = std::clamp(bonus, -HistoryTable::kMax, HistoryTable::kMax);
  h = std::int16_t(h + bonus - h * std::abs(bonus) / HistoryTable::kMax);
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
                       const Move* killers, const HistoryTable* history,
                       const PieceToHistory* const* continuations)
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
      s = (loses_material(pos, m) ? kLosingCaptureScore : kCaptureScore) + mvv_lva(pos, m);
    } else if (killers && m == killers[0]) {
      s = kKillerScore;
    } else if (killers && m == killers[1]) {
      s = kKillerScore - 1;
    } else {
      s = history ? history->get(us, m) : 0;
      if (continuations) {
        const Piece pc = pos.piece_on(m.from());
        for (int i = 0; i < 2; ++i) {
          if (continuations[i]) s += continuations[i]->get(pc, m.to());
        }
      }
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

bool MovePicker::last_was_losing_capture() const {
  if (index_ == 0) return false;
  const int s = scores_[index_ - 1];
  return s >= kLosingCaptureScore - kBandWidth && s < kLosingCaptureScore + kBandWidth;
}

}  // namespace nega
