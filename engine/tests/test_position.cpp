#include <string>

#include "movegen.hpp"
#include "position.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

constexpr const char* kKiwipete =
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

}  // namespace

TEST_CASE(fen_default_is_start_position) {
  Position pos;
  CHECK_EQ(pos.fen(), std::string(Position::kStartFen));
  CHECK(pos.side_to_move() == WHITE);
  CHECK(pos.castling_rights() == ALL_CASTLING);
  CHECK(pos.ep_square() == NO_SQUARE);
  CHECK(pos.piece_on(E1) == W_KING);
  CHECK(pos.piece_on(D8) == B_QUEEN);
  CHECK(pos.empty(E4));
  CHECK_EQ(popcount(pos.pieces()), 32);
  CHECK_EQ(popcount(pos.pieces(WHITE, PAWN)), 8);
  CHECK(pos.king_square(BLACK) == E8);
}

TEST_CASE(fen_roundtrip) {
  const char* fens[] = {
      kKiwipete,
      "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
      "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
      "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
      "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
      "rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3",
      "rnbqkbnr/pppp1ppp/8/8/3Pp3/8/PPP1PPPP/RNBQKBNR b KQkq d3 0 2",
  };
  for (const char* fen : fens) {
    Position pos;
    std::string err;
    CHECK(pos.set_fen(fen, &err));
    CHECK_EQ(pos.fen(), std::string(fen));
  }
}

TEST_CASE(fen_parses_state_fields) {
  Position pos;
  CHECK(pos.set_fen("rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3"));
  CHECK(pos.ep_square() == F6);
  CHECK_EQ(pos.fullmove_number(), 3);

  CHECK(pos.set_fen("4k3/8/8/8/8/8/8/4K2R b K - 17 42"));
  CHECK(pos.side_to_move() == BLACK);
  CHECK(pos.castling_rights() == WHITE_OO);
  CHECK_EQ(pos.halfmove_clock(), 17);
  CHECK_EQ(pos.fullmove_number(), 42);
}

TEST_CASE(fen_counters_are_optional) {
  Position pos;
  CHECK(pos.set_fen("4k3/8/8/8/8/8/8/4K3 w - -"));
  CHECK_EQ(pos.fen(), std::string("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
}

TEST_CASE(fen_drops_castling_rights_without_rook_or_king) {
  Position pos;
  // FEN claims all rights, but the h1 rook and the black king have moved.
  CHECK(pos.set_fen("r5kr/8/8/8/8/8/8/R3KR2 w KQkq - 0 1"));
  CHECK(pos.castling_rights() == WHITE_OOO);
}

TEST_CASE(fen_rejects_malformed_input) {
  const char* bad[] = {
      "",
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP w KQkq - 0 1",            // 7 ranks
      "rnbqkbnr/pppppppp/9/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",   // 9 squares
      "rnbqkbnr/ppppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",  // rank overflow
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNX w KQkq - 0 1",   // bad piece
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR x KQkq - 0 1",   // bad side
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkz - 0 1",   // bad castling
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq e9 0 1",  // bad ep square
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq e6 0 1",  // ep with no pawn
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - x 1",   // bad clock
      "8/8/8/8/8/8/8/4K3 w - - 0 1",                                // no black king
      "4k3/8/8/8/8/8/8/3KK3 w - - 0 1",                             // two white kings
      "P3k3/8/8/8/8/8/8/4K3 w - - 0 1",                             // pawn on rank 8
      "4k2R/8/8/8/8/8/8/4K3 w - - 0 1",  // white to move could capture the king
  };
  for (const char* fen : bad) {
    Position pos;
    std::string err;
    const bool ok = pos.set_fen(fen, &err);
    CHECK(!ok);
    CHECK(!err.empty());
    // A failed parse must leave the previous position untouched.
    CHECK_EQ(pos.fen(), std::string(Position::kStartFen));
  }
}

TEST_CASE(attackers_and_check_detection) {
  Position pos;
  CHECK(!pos.in_check());
  CHECK(pos.is_attacked(F3, WHITE));   // knight g1 and pawns
  CHECK(!pos.is_attacked(E4, WHITE));  // nothing reaches e4 yet
  CHECK(pos.is_attacked(F6, BLACK));

  // Black queen on h4 checks the white king on e1 through the empty f2 square.
  CHECK(pos.set_fen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3"));
  CHECK(pos.in_check());
  CHECK((pos.attackers_to(E1, pos.pieces()) & pos.pieces(BLACK)) == square_bb(H4));
}

TEST_CASE(pretty_contains_board_and_fen) {
  Position pos;
  const std::string s = pos.pretty();
  CHECK(s.find("r n b q k b n r") != std::string::npos);
  CHECK(s.find(std::string(Position::kStartFen)) != std::string::npos);
}

TEST_CASE(null_move_only_passes_the_turn) {
  // After 1.e4 Black could capture en passant on e3 in principle; a pass
  // by Black must clear that square and hand the move to White.
  Position pos;
  CHECK(pos.set_fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1"));
  const std::string before = pos.fen();
  const zobrist::Key key_before = pos.key();

  pos.make_null_move();
  CHECK(pos.side_to_move() == WHITE);
  CHECK(pos.ep_square() == NO_SQUARE);
  CHECK_EQ(pos.key(), pos.compute_key());
  Position passed;
  CHECK(passed.set_fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 1"));
  CHECK_EQ(pos.key(), passed.key());

  pos.unmake_null_move();
  CHECK_EQ(pos.fen(), before);
  CHECK_EQ(pos.key(), key_before);
}

TEST_CASE(null_move_is_never_matched_as_a_repetition) {
  // Knights go out and back, so the start position occurs twice; seen from
  // a search root five plies ago that is a repetition inside the tree. A
  // pass afterwards must not be seen as repeating anything.
  Position pos;
  for (const char* uci : {"g1f3", "g8f6", "f3g1", "f6g8"}) {
    pos.make_move(parse_uci_move(pos, uci));
  }
  CHECK(pos.is_repetition(5));
  pos.make_null_move();
  CHECK(!pos.is_repetition(6));
  pos.make_null_move();
  CHECK(!pos.is_repetition(7));
  pos.unmake_null_move();
  pos.unmake_null_move();
  CHECK(pos.is_repetition(5));
}

TEST_CASE(non_pawn_material) {
  Position pos;
  CHECK(pos.has_non_pawn_material(WHITE));
  CHECK(pos.set_fen("4k3/pppp4/8/8/8/8/8/4K2N w - - 0 1"));
  CHECK(pos.has_non_pawn_material(WHITE));
  CHECK(!pos.has_non_pawn_material(BLACK));
}
