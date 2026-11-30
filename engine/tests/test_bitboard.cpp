#include "bitboard.hpp"
#include "prng.hpp"
#include "test_framework.hpp"

using namespace nega;

TEST_CASE(bit_helpers) {
  Bitboard b = square_bb(C3) | square_bb(F7);
  CHECK_EQ(popcount(b), 2);
  CHECK(more_than_one(b));
  CHECK(lsb(b) == C3);
  CHECK(pop_lsb(b) == C3);
  CHECK(b == square_bb(F7));
  CHECK(!more_than_one(b));
}

TEST_CASE(shifts_do_not_wrap_between_files) {
  CHECK_EQ(shift_east(square_bb(H4)), Bitboard(0));
  CHECK_EQ(shift_west(square_bb(A4)), Bitboard(0));
  CHECK(shift_east(square_bb(A4)) == square_bb(B4));
  CHECK(shift_north(square_bb(E8)) == 0);
  CHECK(pawn_push_bb(square_bb(E2), WHITE) == square_bb(E3));
  CHECK(pawn_push_bb(square_bb(E7), BLACK) == square_bb(E6));
}

TEST_CASE(knight_attacks_counts) {
  bitboards::init();
  CHECK_EQ(popcount(knight_attacks(A1)), 2);
  CHECK_EQ(popcount(knight_attacks(B1)), 3);
  CHECK_EQ(popcount(knight_attacks(H8)), 2);
  CHECK_EQ(popcount(knight_attacks(D4)), 8);
  CHECK(knight_attacks(G1) == (square_bb(E2) | square_bb(F3) | square_bb(H3)));
}

TEST_CASE(king_attacks_counts) {
  bitboards::init();
  CHECK_EQ(popcount(king_attacks(A1)), 3);
  CHECK_EQ(popcount(king_attacks(E1)), 5);
  CHECK_EQ(popcount(king_attacks(E4)), 8);
  CHECK_EQ(popcount(king_attacks(H5)), 5);
}

TEST_CASE(pawn_attacks_edges) {
  bitboards::init();
  CHECK(pawn_attacks(WHITE, E4) == (square_bb(D5) | square_bb(F5)));
  CHECK(pawn_attacks(WHITE, A2) == square_bb(B3));
  CHECK(pawn_attacks(BLACK, H7) == square_bb(G6));
  CHECK(pawn_attacks(BLACK, E4) == (square_bb(D3) | square_bb(F3)));
  CHECK_EQ(pawn_attacks(WHITE, E8), Bitboard(0));
}

TEST_CASE(slider_attacks_on_empty_board) {
  bitboards::init();
  CHECK_EQ(popcount(rook_attacks(A1, 0)), 14);
  CHECK_EQ(popcount(rook_attacks(E4, 0)), 14);
  CHECK_EQ(popcount(bishop_attacks(A1, 0)), 7);
  CHECK_EQ(popcount(bishop_attacks(D4, 0)), 13);
  CHECK_EQ(popcount(queen_attacks(D4, 0)), 27);
}

TEST_CASE(slider_attacks_stop_at_blockers) {
  bitboards::init();
  // Rook on a1, blockers on a4 and d1: attacks a2,a3,a4,b1,c1,d1.
  const Bitboard occ = square_bb(A4) | square_bb(D1);
  const Bitboard expected =
      square_bb(A2) | square_bb(A3) | square_bb(A4) | square_bb(B1) | square_bb(C1) | square_bb(D1);
  CHECK(rook_attacks(A1, occ) == expected);
}

// The magic lookup must agree with the slow ray walk for every square and
// many random occupancies.
TEST_CASE(magic_attacks_match_slow_reference) {
  bitboards::init();
  PRNG rng(12345);
  int mismatches = 0;
  for (int i = 0; i < 64; ++i) {
    const Square s = Square(i);
    for (int k = 0; k < 2000; ++k) {
      const Bitboard occ = rng.next() & rng.next();
      if (rook_attacks(s, occ) != sliding_attacks_slow(ROOK, s, occ)) ++mismatches;
      if (bishop_attacks(s, occ) != sliding_attacks_slow(BISHOP, s, occ)) ++mismatches;
    }
  }
  CHECK_EQ(mismatches, 0);
}
