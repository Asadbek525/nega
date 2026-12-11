#pragma once

// Move ordering. Alpha-beta prunes the most when the best move is searched
// first: with perfect ordering it visits roughly the square root of the
// nodes plain minimax would. Moves are tried in this order:
//
//   1. the transposition-table move (best move from an earlier search)
//   2. captures and queen promotions that do not lose material (see
//      see.hpp), by MVV-LVA: Most Valuable Victim first, and among equal
//      victims the Least Valuable Attacker first (PxQ before QxQ before QxP)
//   3. killer moves: quiet moves that caused a beta cutoff at the same ply
//      in a sibling position; they often refute this position too
//   4. other quiet moves, by history score: how often the move (by colour,
//      from, to) caused cutoffs anywhere in the tree, plus how often it did
//      so in reply to the previous move and as a follow-up to our own move
//      before that (continuation history)
//   5. captures that lose material (QxP when the pawn is defended): most
//      of them are simply bad, so every quiet move gets its chance first
//   6. under-promotions, which are almost never best
//
// Moves are picked lazily, one selection-sort step at a time: if the first
// move already causes a cutoff, sorting the rest would be wasted work.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "position.hpp"
#include "types.hpp"

namespace nega {

// History heuristic scores, bounded to [-kMax, kMax] by "gravity": the
// bigger a score already is, the smaller further bonuses become.
class HistoryTable {
 public:
  static constexpr int kMax = 16384;

  int get(Color c, Move m) const { return table_[c][m.from()][m.to()]; }
  // `bonus` may be negative (a malus).
  void update(Color c, Move m, int bonus);
  void clear();
  // Halves every score, so old information fades between searches.
  void age();

 private:
  int table_[COLOR_NB][SQUARE_NB][SQUARE_NB] = {};
};

// Scores for "this piece going to this square", bounded like HistoryTable.
class PieceToHistory {
 public:
  int get(Piece pc, Square to) const { return table_[pc][to]; }
  void update(Piece pc, Square to, int bonus);

 private:
  std::int16_t table_[PIECE_NB][SQUARE_NB] = {};
};

// Continuation history: how well a quiet move has done *as the answer to
// one particular earlier move*. The plain history table knows that Nf3-e5
// is often good; this one knows that it is good right after ...Bg4xf3?? or
// as a follow-up to our own f2-f4. One PieceToHistory per earlier move,
// itself identified by (piece, target square).
class ContinuationHistory {
 public:
  ContinuationHistory() : table_(std::size_t(PIECE_NB) * SQUARE_NB) {}

  PieceToHistory& after(Piece pc, Square to) { return table_[std::size_t(pc) * SQUARE_NB + to]; }
  void clear() { table_.assign(table_.size(), PieceToHistory{}); }

 private:
  // About 1.2 MB: on the heap, so a Search object can live on the stack.
  std::vector<PieceToHistory> table_;
};

// MVV-LVA score of a capture (higher is better). Promotions count the
// promoted piece as an extra victim.
int mvv_lva(const Position& pos, Move m);

class MovePicker {
 public:
  // `killers` and `history` may be null (quiescence search uses neither).
  // `continuations` are the continuation-history tables of the moves played
  // one and two plies ago; either may be null.
  MovePicker(const Position& pos, const MoveList& moves, Move tt_move, const Move* killers,
             const HistoryTable* history, const PieceToHistory* const* continuations = nullptr);

  // Returns the next-best move, or Move::none() when all have been returned.
  Move next();
  // True if the move just returned by next() is a capture that loses
  // material according to static exchange evaluation.
  bool last_was_losing_capture() const;

 private:
  MoveList moves_;
  int scores_[MoveList::kCapacity];
  int index_ = 0;
};

}  // namespace nega
