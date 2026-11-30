#include "test_framework.hpp"
#include "types.hpp"

using namespace nega;

TEST_CASE(square_mapping_is_little_endian_rank_file) {
  CHECK_EQ(int(A1), 0);
  CHECK_EQ(int(H1), 7);
  CHECK_EQ(int(A8), 56);
  CHECK_EQ(int(H8), 63);
  CHECK_EQ(file_of(E4), 4);
  CHECK_EQ(rank_of(E4), 3);
  CHECK(make_square(4, 3) == E4);
}

TEST_CASE(square_string_roundtrip) {
  for (int s = 0; s < 64; ++s) {
    CHECK(square_from_string(square_to_string(Square(s))) == Square(s));
  }
  CHECK_EQ(square_to_string(E4), std::string("e4"));
  CHECK(square_from_string("i1") == NO_SQUARE);
  CHECK(square_from_string("a9") == NO_SQUARE);
  CHECK(square_from_string("e") == NO_SQUARE);
}

TEST_CASE(piece_helpers) {
  CHECK(make_piece(BLACK, QUEEN) == B_QUEEN);
  CHECK(color_of(B_KNIGHT) == BLACK);
  CHECK(color_of(W_KING) == WHITE);
  CHECK(type_of(B_ROOK) == ROOK);
  CHECK(~WHITE == BLACK);
}

TEST_CASE(move_encoding_packs_from_to_flag) {
  const Move m(E2, E4, Move::DOUBLE_PUSH);
  CHECK(m.from() == E2);
  CHECK(m.to() == E4);
  CHECK(m.flag() == Move::DOUBLE_PUSH);
  CHECK(!m.is_capture());
  CHECK(!m.is_promotion());
  CHECK_EQ(m.to_uci(), std::string("e2e4"));
}

TEST_CASE(move_flag_bits) {
  CHECK(Move(E5, D6, Move::EP_CAPTURE).is_capture());
  CHECK(Move(E5, D6, Move::EP_CAPTURE).is_en_passant());
  CHECK(Move(E1, G1, Move::KING_CASTLE).is_castle());
  CHECK(!Move(E1, G1, Move::KING_CASTLE).is_capture());

  const Move promo(B7, A8, Move::PROMO_CAPTURE_QUEEN);
  CHECK(promo.is_capture());
  CHECK(promo.is_promotion());
  CHECK(promo.promotion_type() == QUEEN);
  CHECK_EQ(promo.to_uci(), std::string("b7a8q"));
  CHECK(Move(G7, G8, Move::PROMO_KNIGHT).promotion_type() == KNIGHT);
  CHECK_EQ(Move(G2, G1, Move::PROMO_ROOK).to_uci(), std::string("g2g1r"));
}

TEST_CASE(null_move_prints_0000) {
  CHECK_EQ(Move::none().to_uci(), std::string("0000"));
}
