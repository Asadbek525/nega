#include "tt.hpp"

#include <algorithm>

namespace nega {

namespace {

// Packed layout of a slot's data word: move (16 bits), score (16), depth
// (8), bound (8), generation (8). An all-zero word is an empty slot, since
// Bound::NONE is 0.
std::uint64_t pack(Move move, int score, int depth, Bound bound, std::uint8_t generation) {
  return std::uint64_t(move.raw()) | std::uint64_t(std::uint16_t(std::int16_t(score))) << 16 |
         std::uint64_t(std::uint8_t(std::int8_t(depth))) << 32 | std::uint64_t(bound) << 40 |
         std::uint64_t(generation) << 48;
}

TTEntry unpack(zobrist::Key key, std::uint64_t data) {
  TTEntry e;
  e.key = key;
  e.move = Move::from_raw(std::uint16_t(data));
  e.score = std::int16_t(std::uint16_t(data >> 16));
  e.depth = std::int8_t(std::uint8_t(data >> 32));
  e.bound = Bound(std::uint8_t(data >> 40));
  e.generation = std::uint8_t(data >> 48);
  return e;
}

constexpr auto kRelaxed = std::memory_order_relaxed;

}  // namespace

void TranspositionTable::resize(std::size_t mb) {
  const std::size_t bytes = std::max<std::size_t>(mb, 1) * 1024 * 1024;
  std::size_t count = 1;
  while (count * 2 * sizeof(Slot) <= bytes) count *= 2;
  slots_ = std::make_unique<Slot[]>(count);  // value-initialised: all empty
  count_ = count;
  mask_ = count - 1;
  generation_ = 0;
}

void TranspositionTable::clear() {
  for (std::size_t i = 0; i < count_; ++i) {
    slots_[i].data.store(0, kRelaxed);
    slots_[i].check.store(0, kRelaxed);
  }
  generation_ = 0;
}

std::optional<TTEntry> TranspositionTable::probe(zobrist::Key key) const {
  const Slot& s = slot(key);
  const std::uint64_t data = s.data.load(kRelaxed);
  if ((s.check.load(kRelaxed) ^ data) != key) return std::nullopt;
  const TTEntry e = unpack(key, data);
  if (e.bound == Bound::NONE) return std::nullopt;
  return e;
}

void TranspositionTable::store(zobrist::Key key, Move move, int score, int depth, Bound bound) {
  Slot& s = slot(key);
  const std::optional<TTEntry> old = probe(key);

  // Replacement policy: one entry per slot. Overwrite it unless it holds a
  // deeper result for the same position from this search, because a deeper
  // search is more valuable. Exact scores always win: they are the most
  // useful entries.
  if (old && old->generation == generation_ && depth < old->depth && bound != Bound::EXACT) {
    return;
  }

  // Keep the old best move if this search did not produce one (fail low).
  if (move == Move::none() && old) move = old->move;

  const std::uint64_t data = pack(move, score, depth, bound, generation_);
  s.data.store(data, kRelaxed);
  s.check.store(key ^ data, kRelaxed);
}

int TranspositionTable::hashfull() const {
  const std::size_t sample = std::min<std::size_t>(1000, count_);
  int used = 0;
  for (std::size_t i = 0; i < sample; ++i) {
    const TTEntry e = unpack(0, slots_[i].data.load(kRelaxed));
    used += e.bound != Bound::NONE && e.generation == generation_;
  }
  return int(used * 1000 / sample);
}

}  // namespace nega
