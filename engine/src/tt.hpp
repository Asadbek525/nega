#pragma once

// Transposition table: a hash table of positions already searched, keyed by
// Zobrist hash. Different move orders often reach the same position
// ("transpositions"); the table lets the search reuse the earlier result,
// and the stored best move is tried first on the next visit, which is what
// makes iterative deepening cheap.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include "types.hpp"
#include "zobrist.hpp"

namespace nega {

// What a stored score means relative to the true value of the position.
enum class Bound : std::uint8_t {
  NONE,   // empty slot
  UPPER,  // no move reached alpha: true score <= stored score ("fail low")
  LOWER,  // a move reached beta: true score >= stored score ("fail high")
  EXACT,  // alpha < score < beta: the exact score
};

// One stored result. The full 64-bit key is kept, so two positions that
// share a slot are always told apart (a 16-bit check would be smaller but
// would occasionally accept the wrong position).
struct TTEntry {
  zobrist::Key key = 0;
  Move move = Move::none();
  std::int16_t score = 0;
  std::int8_t depth = 0;
  Bound bound = Bound::NONE;
  std::uint8_t generation = 0;  // which search wrote the entry
};

// The table is shared by all search threads and has no locks: taking one on
// every node would cost more than the table saves. Instead each 16-byte
// slot is two atomic 64-bit words, the packed data and `key XOR data`.
// If two threads write the same slot at the same moment a reader may see
// one word from each; then `stored XOR data` no longer gives the key that
// was asked for, and the entry is simply treated as a miss.
class TranspositionTable {
 public:
  static constexpr std::size_t kDefaultMb = 16;

  explicit TranspositionTable(std::size_t mb = kDefaultMb) { resize(mb); }

  // Reallocates to the largest power-of-two entry count that fits in `mb`
  // megabytes (so the index is a cheap bit mask) and clears the table.
  // Not to be called while a search is running.
  void resize(std::size_t mb);
  void clear();
  // Called at the start of every search; entries from older searches are
  // replaced first.
  void new_search() { ++generation_; }

  // Returns the entry for `key`, if the position is stored.
  std::optional<TTEntry> probe(zobrist::Key key) const;
  void store(zobrist::Key key, Move move, int score, int depth, Bound bound);

  std::size_t size() const { return count_; }
  // Permille of sampled slots used by the current search (UCI "hashfull").
  int hashfull() const;

 private:
  struct Slot {
    std::atomic<std::uint64_t> data{0};
    std::atomic<std::uint64_t> check{0};  // key XOR data
  };
  static_assert(sizeof(Slot) == 16);

  Slot& slot(zobrist::Key key) { return slots_[key & mask_]; }
  const Slot& slot(zobrist::Key key) const { return slots_[key & mask_]; }

  std::unique_ptr<Slot[]> slots_;
  std::size_t count_ = 0;
  std::uint64_t mask_ = 0;
  std::uint8_t generation_ = 0;
};

}  // namespace nega
