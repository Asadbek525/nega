#include "eval.hpp"
#include "position.hpp"
#include "test_framework.hpp"

using namespace nega;

TEST_CASE(eval_start_position_is_balanced) {
  Position pos;
  CHECK_EQ(evaluate(pos), 0);
}

TEST_CASE(eval_is_relative_to_side_to_move) {
  Position pos;
  // White is a queen up.
  CHECK(pos.set_fen("4k3/8/8/8/8/8/8/3QK3 w - - 0 1"));
  CHECK_EQ(evaluate(pos), kPieceValue[QUEEN]);
  CHECK(pos.set_fen("4k3/8/8/8/8/8/8/3QK3 b - - 0 1"));
  CHECK_EQ(evaluate(pos), -kPieceValue[QUEEN]);
}

TEST_CASE(eval_counts_every_piece_type) {
  Position pos;
  // White: R+B+N+P = 500+330+320+100; black: Q = 900.
  CHECK(pos.set_fen("3qk3/8/8/8/8/8/P7/RBN1K3 w - - 0 1"));
  CHECK_EQ(evaluate(pos), 1250 - 900);
}
