#include <string>

#include "movegen.hpp"
#include "position.hpp"
#include "see.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

// The exact SEE value of `uci` in `fen`: the largest threshold see_ge accepts.
int see_value(const char* fen, const char* uci) {
  Position pos;
  CHECK(pos.set_fen(fen));
  const Move m = parse_uci_move(pos, uci);
  CHECK(m != Move::none());
  int value = -3000;
  while (value < 3000 && see_ge(pos, m, value + 1)) ++value;
  return value;
}

}  // namespace

TEST_CASE(see_undefended_piece_is_won_whole) {
  // The e5 pawn is not defended: RxP simply wins it.
  CHECK_EQ(see_value("1k1r4/1pp4p/p7/4p3/8/P5P1/1PP4P/2K1R3 w - - 0 1", "e1e5"), 100);
}

TEST_CASE(see_stops_when_continuing_would_lose) {
  // The classic test position: NxP is answered by NxN, and White does best
  // to stop there (a knight for a pawn), because recapturing with the rook
  // would cost even more against the bishop and queen lined up behind.
  CHECK_EQ(see_value("1k1r3q/1ppn3p/p4b2/4p3/8/P2N2P1/1PP1R1BP/2K1Q3 w - - 0 1", "d3e5"),
           100 - 320);
}

TEST_CASE(see_defended_pawn_costs_the_queen) {
  // QxP, PxQ: a queen for a pawn.
  CHECK_EQ(see_value("4k3/8/2p5/3p4/8/8/8/3QK3 w - - 0 1", "d1d5"), 100 - 900);
}

TEST_CASE(see_counts_xray_attackers) {
  // Rooks doubled on the e-file against a pawn defended once by a rook:
  // RxP RxR RxR wins a pawn only because the second rook backs up the first.
  CHECK_EQ(see_value("4r1k1/8/8/4p3/8/8/4R3/4R1K1 w - - 0 1", "e2e5"), 100);
  // Without the second rook the same capture loses a rook for a pawn.
  CHECK_EQ(see_value("4r1k1/8/8/4p3/8/8/4R3/6K1 w - - 0 1", "e2e5"), 100 - 500);
}

TEST_CASE(see_king_cannot_capture_a_defended_piece) {
  // RxP BxR KxB: the king takes part in the exchange like any other piece.
  CHECK_EQ(see_value("6k1/8/8/8/8/2b5/3p4/3RK3 w - - 0 1", "d1d2"), 100 - 500 + 330);
  // With a black rook also covering d2, KxB would be illegal: the exchange
  // ends one capture earlier and White has lost a rook for a pawn.
  CHECK_EQ(see_value("3r2k1/8/8/8/8/2b5/3p4/3RK3 w - - 0 1", "d1d2"), 100 - 500);
  // An undefended pawn next to the enemy king: the king takes back.
  CHECK_EQ(see_value("6k1/5p2/8/8/8/8/8/5RK1 w - - 0 1", "f1f7"), 100 - 500);
  // The rook is backed up by a second rook: the king may not recapture.
  CHECK_EQ(see_value("6k1/5p2/8/8/8/8/5R2/5RK1 w - - 0 1", "f2f7"), 100);
}

TEST_CASE(see_en_passant_and_quiet_moves) {
  // exd6 e.p. wins a pawn; c7xd6 takes back: an even trade.
  CHECK_EQ(see_value("4k3/2p5/8/3pP3/8/8/8/4K3 w - d6 0 1", "e5d6"), 0);
  // A quiet move onto an attacked square loses the piece.
  CHECK_EQ(see_value("4k3/8/2p5/8/8/8/8/3QK3 w - - 0 1", "d1d5"), -900);
  // A quiet move onto a safe square is neutral.
  CHECK_EQ(see_value("4k3/8/2p5/8/8/8/8/3QK3 w - - 0 1", "d1d4"), 0);
}
