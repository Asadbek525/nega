#include "search.hpp"
#include "test_framework.hpp"
#include "tt.hpp"

using namespace nega;

TEST_CASE(tt_size_is_power_of_two_within_budget) {
  TranspositionTable tt(1);
  CHECK_EQ(tt.size(), std::size_t(1024 * 1024 / sizeof(TTEntry)));
  tt.resize(3);  // 3 MB rounds down to 2 MB worth of entries
  CHECK_EQ(tt.size(), std::size_t(2 * 1024 * 1024 / sizeof(TTEntry)));
}

TEST_CASE(tt_store_and_probe) {
  TranspositionTable tt(1);
  const zobrist::Key key = 0x123456789ABCDEF0ULL;
  CHECK(tt.probe(key) == nullptr);

  const Move m(E2, E4, Move::DOUBLE_PUSH);
  tt.store(key, m, 37, 5, Bound::EXACT);
  const TTEntry* e = tt.probe(key);
  CHECK(e != nullptr);
  CHECK(e->move == m);
  CHECK_EQ(int(e->score), 37);
  CHECK_EQ(int(e->depth), 5);
  CHECK(e->bound == Bound::EXACT);

  // A different key mapping to the same slot is not mistaken for this one.
  CHECK(tt.probe(key ^ (std::uint64_t(1) << 63)) == nullptr);

  tt.clear();
  CHECK(tt.probe(key) == nullptr);
}

TEST_CASE(tt_replacement_prefers_deeper_entries) {
  TranspositionTable tt(1);
  const zobrist::Key key = 42;
  const Move deep(D2, D4, Move::DOUBLE_PUSH);
  tt.store(key, deep, 10, 8, Bound::LOWER);

  // A shallower non-exact result from the same search does not overwrite.
  tt.store(key, Move(G1, F3), 20, 3, Bound::LOWER);
  CHECK(tt.probe(key)->move == deep);

  // Results from a newer search do.
  tt.new_search();
  tt.store(key, Move(G1, F3), 20, 3, Bound::LOWER);
  CHECK(tt.probe(key)->move == Move(G1, F3));

  // A fail-low (no best move) keeps the previously stored move.
  tt.store(key, Move::none(), -5, 4, Bound::UPPER);
  CHECK(tt.probe(key)->move == Move(G1, F3));
}

TEST_CASE(tt_mate_scores_are_stored_relative_to_node) {
  // Mate in 5 plies from the root, seen at ply 3: from that node it is a
  // mate in 2 plies, and must come back as mate in 5 from the root when
  // retrieved at ply 3 again, or mate in 4 when reached at ply 2.
  const Score root_score = kMateScore - 5;
  const Score stored = score_to_tt(root_score, 3);
  CHECK_EQ(stored, kMateScore - 2);
  CHECK_EQ(score_from_tt(stored, 3), root_score);
  CHECK_EQ(score_from_tt(stored, 2), kMateScore - 4);
  // Ordinary scores are unchanged.
  CHECK_EQ(score_to_tt(150, 7), 150);
  CHECK_EQ(score_from_tt(-150, 7), -150);
  // Being mated works symmetrically.
  CHECK_EQ(score_from_tt(score_to_tt(-(kMateScore - 6), 4), 4), -(kMateScore - 6));
}
