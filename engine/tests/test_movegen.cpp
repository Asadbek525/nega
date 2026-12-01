#include <string>

#include "movegen.hpp"
#include "position.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

Position from_fen(const char* fen) {
  Position pos;
  std::string err;
  if (!pos.set_fen(fen, &err)) std::cerr << "bad test FEN: " << fen << " (" << err << ")\n";
  return pos;
}

int count_legal(Position& pos) {
  MoveList list;
  generate_legal(pos, list);
  return list.size();
}

bool has_move(Position& pos, const char* uci) {
  return parse_uci_move(pos, uci) != Move::none();
}

// Walks the whole tree to `depth` and checks that every make/unmake pair
// restores the exact FEN. Returns the number of failures.
int check_make_unmake(Position& pos, int depth) {
  if (depth == 0) return 0;
  int failures = 0;
  const std::string before = pos.fen();
  MoveList list;
  generate_legal(pos, list);
  for (Move m : list) {
    pos.make_move(m);
    failures += check_make_unmake(pos, depth - 1);
    pos.unmake_move(m);
    if (pos.fen() != before) {
      std::cerr << "  unmake of " << m.to_uci() << " broke " << before << '\n';
      ++failures;
    }
  }
  return failures;
}

}  // namespace

TEST_CASE(movegen_start_position_has_20_moves) {
  Position pos;
  CHECK_EQ(count_legal(pos), 20);
  CHECK(has_move(pos, "e2e4"));
  CHECK(has_move(pos, "g1f3"));
  CHECK(!has_move(pos, "e2e5"));
}

TEST_CASE(movegen_make_unmake_restores_position) {
  const char* fens[] = {
      Position::kStartFen.data(),
      "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
      "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
      "rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3",
  };
  for (const char* fen : fens) {
    Position pos = from_fen(fen);
    CHECK_EQ(check_make_unmake(pos, 3), 0);
    CHECK_EQ(pos.ply(), 0);
  }
}

TEST_CASE(movegen_make_move_updates_state) {
  Position pos;
  pos.make_move(parse_uci_move(pos, "e2e4"));
  // No black pawn can capture on e3, so no en passant square is recorded.
  CHECK_EQ(pos.fen(), std::string("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1"));
  pos.make_move(parse_uci_move(pos, "g8f6"));
  CHECK_EQ(pos.fen(), std::string("rnbqkb1r/pppppppp/5n2/8/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 1 2"));
  pos.make_move(parse_uci_move(pos, "e1e2"));  // king move loses both white rights
  CHECK(pos.castling_rights() == (BLACK_OO | BLACK_OOO));
}

TEST_CASE(movegen_castling_rules) {
  // Both sides can castle both ways.
  Position pos = from_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
  CHECK(has_move(pos, "e1g1"));
  CHECK(has_move(pos, "e1c1"));

  // Path blocked by a knight on b1: queen-side is illegal, king-side fine.
  pos = from_fen("r3k2r/8/8/8/8/8/8/RN2K2R w KQkq - 0 1");
  CHECK(!has_move(pos, "e1c1"));
  CHECK(has_move(pos, "e1g1"));

  // Rook on f8 attacks f1: cannot castle through check.
  pos = from_fen("4kr2/8/8/8/8/8/8/R3K2R w KQ - 0 1");
  CHECK(!has_move(pos, "e1g1"));
  CHECK(has_move(pos, "e1c1"));

  // Only b1 is attacked: queen-side castling is still legal.
  pos = from_fen("1r2k3/8/8/8/8/8/8/R3K2R w KQ - 0 1");
  CHECK(has_move(pos, "e1c1"));

  // In check: no castling at all.
  pos = from_fen("4r1k1/8/8/8/8/8/8/R3K2R w KQ - 0 1");
  CHECK(!has_move(pos, "e1g1"));
  CHECK(!has_move(pos, "e1c1"));

  // Castling moves the rook too.
  pos = from_fen("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1");
  pos.make_move(parse_uci_move(pos, "e8c8"));
  CHECK(pos.piece_on(C8) == B_KING);
  CHECK(pos.piece_on(D8) == B_ROOK);
  CHECK(pos.empty(A8));
  CHECK(pos.castling_rights() == (WHITE_OO | WHITE_OOO));
}

TEST_CASE(movegen_capturing_a_rook_removes_castling_right) {
  Position pos = from_fen("r3k2r/8/8/8/8/8/6B1/R3K2R w KQkq - 0 1");
  pos.make_move(parse_uci_move(pos, "g2a8"));
  CHECK(pos.castling_rights() == (WHITE_OO | WHITE_OOO | BLACK_OO));
}

TEST_CASE(movegen_en_passant) {
  Position pos = from_fen("rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3");
  const Move ep = parse_uci_move(pos, "e5f6");
  CHECK(ep.is_en_passant());
  CHECK(!has_move(pos, "e5d6"));  // d-pawn moved earlier: no ep right
  pos.make_move(ep);
  CHECK(pos.empty(F5));
  CHECK(pos.piece_on(F6) == W_PAWN);
  pos.unmake_move(ep);
  CHECK(pos.piece_on(F5) == B_PAWN);

  // Horizontal pin: capturing en passant would expose the king on a5 to the
  // rook on h5, so the move is illegal.
  pos = from_fen("8/8/8/KPp4r/8/8/8/4k3 w - c6 0 1");
  CHECK(!has_move(pos, "b5c6"));
}

TEST_CASE(movegen_promotions) {
  Position pos = from_fen("1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1");
  // a7-a8 (4 promotions) + a7xb8 (4 promotions) + 5 king moves.
  CHECK_EQ(count_legal(pos), 13);
  const Move m = parse_uci_move(pos, "a7b8n");
  CHECK(m.is_promotion());
  CHECK(m.is_capture());
  pos.make_move(m);
  CHECK(pos.piece_on(B8) == W_KNIGHT);
  pos.unmake_move(m);
  CHECK(pos.piece_on(A7) == W_PAWN);
  CHECK(pos.piece_on(B8) == B_ROOK);
}

TEST_CASE(movegen_pinned_piece_and_check_evasion) {
  // Bishop on e2 is pinned by the rook on e8: it may not leave the e-file.
  Position pos = from_fen("4r1k1/8/8/8/8/8/4B3/4K3 w - - 0 1");
  CHECK(!has_move(pos, "e2d3"));

  // Checkmate and stalemate both have zero legal moves.
  pos = from_fen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3");
  CHECK(pos.in_check());
  CHECK_EQ(count_legal(pos), 0);
  pos = from_fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
  CHECK(!pos.in_check());
  CHECK_EQ(count_legal(pos), 0);
}

namespace {

// Every node of the tree: the incrementally updated key must equal the key
// recomputed from scratch, and unmake must restore the previous key.
int check_zobrist(Position& pos, int depth) {
  int failures = pos.key() == pos.compute_key() ? 0 : 1;
  if (failures) std::cerr << "  key mismatch at " << pos.fen() << '\n';
  if (depth == 0) return failures;
  const zobrist::Key before = pos.key();
  MoveList list;
  generate_legal(pos, list);
  for (Move m : list) {
    pos.make_move(m);
    failures += check_zobrist(pos, depth - 1);
    pos.unmake_move(m);
    if (pos.key() != before) ++failures;
  }
  return failures;
}

}  // namespace

TEST_CASE(zobrist_incremental_matches_full_recompute) {
  const char* fens[] = {
      Position::kStartFen.data(),
      "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
      "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
      "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
  };
  for (const char* fen : fens) {
    Position pos = from_fen(fen);
    CHECK_EQ(check_zobrist(pos, 3), 0);
  }
}

TEST_CASE(zobrist_transpositions_share_a_key) {
  // 1.Nf3 Nf6 2.Nc3 Nc6 and 1.Nc3 Nc6 2.Nf3 Nf6 reach the same position.
  Position a, b;
  for (const char* m : {"g1f3", "g8f6", "b1c3", "b8c6"}) a.make_move(parse_uci_move(a, m));
  for (const char* m : {"b1c3", "b8c6", "g1f3", "g8f6"}) b.make_move(parse_uci_move(b, m));
  CHECK(a.key() == b.key());

  // Same placement, different side to move / castling / ep: different keys.
  Position w = from_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
  Position bl = from_fen("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1");
  Position nc = from_fen("r3k2r/8/8/8/8/8/8/R3K2R w Kkq - 0 1");
  CHECK(w.key() != bl.key());
  CHECK(w.key() != nc.key());
}
