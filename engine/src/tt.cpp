#include "tt.hpp"

#include <algorithm>

namespace nega {

void TranspositionTable::resize(std::size_t mb) {
  const std::size_t bytes = std::max<std::size_t>(mb, 1) * 1024 * 1024;
  std::size_t count = 1;
  while (count * 2 * sizeof(TTEntry) <= bytes) count *= 2;
  entries_.assign(count, TTEntry{});
  mask_ = count - 1;
  generation_ = 0;
}

void TranspositionTable::clear() {
  std::fill(entries_.begin(), entries_.end(), TTEntry{});
  generation_ = 0;
}

const TTEntry* TranspositionTable::probe(zobrist::Key key) const {
  const TTEntry& e = slot(key);
  return e.bound != Bound::NONE && e.key == key ? &e : nullptr;
}

void TranspositionTable::store(zobrist::Key key, Move move, int score, int depth, Bound bound) {
  TTEntry& e = slot(key);
  const bool same_position = e.key == key && e.bound != Bound::NONE;

  // Replacement policy: one entry per slot. Overwrite it unless it holds a
  // deeper result for the same position from this search, because a deeper
  // search is more valuable. Exact scores always win: they are the most
  // useful entries.
  if (same_position && e.generation == generation_ && depth < e.depth && bound != Bound::EXACT) {
    return;
  }

  // Keep the old best move if this search did not produce one (fail low).
  if (move == Move::none() && same_position) move = e.move;

  e.key = key;
  e.move = move;
  e.score = std::int16_t(score);
  e.depth = std::int8_t(depth);
  e.bound = bound;
  e.generation = generation_;
}

int TranspositionTable::hashfull() const {
  const std::size_t sample = std::min<std::size_t>(1000, entries_.size());
  int used = 0;
  for (std::size_t i = 0; i < sample; ++i) {
    used += entries_[i].bound != Bound::NONE && entries_[i].generation == generation_;
  }
  return int(used * 1000 / sample);
}

}  // namespace nega
