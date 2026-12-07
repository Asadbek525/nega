#include <string>
#include <vector>

#include "movegen.hpp"
#include "notation.hpp"
#include "position.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

// SAN of the UCI move `uci` in the position `fen`; "<illegal>" if the move
// is not legal there (so a broken test FEN fails loudly).
std::string san(const char* fen, const char* uci) {
  Position pos;
  if (!pos.set_fen(fen)) return "<bad fen>";
  const Move m = parse_uci_move(pos, uci);
  if (m == Move::none()) return "<illegal>";
  const std::string before = pos.fen();
  std::string result = move_to_san(pos, m);
  if (pos.fen() != before) result += " <position changed>";
  return result;
}

}  // namespace

TEST_CASE(san_pawn_and_piece_moves) {
  const char* start = Position::kStartFen.data();
  CHECK_EQ(san(start, "e2e4"), std::string("e4"));
  CHECK_EQ(san(start, "g1f3"), std::string("Nf3"));
}

TEST_CASE(san_captures) {
  CHECK_EQ(san("rnbqkbnr/ppp1pppp/8/3p4/4P3/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 2", "e4d5"),
           std::string("exd5"));
  // En passant is written like any pawn capture.
  CHECK_EQ(san("rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3", "e5f6"),
           std::string("exf6"));
  CHECK_EQ(san("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", "e5f7"),
           std::string("Nxf7"));
}

TEST_CASE(san_castling) {
  const char* kiwipete = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
  CHECK_EQ(san(kiwipete, "e1g1"), std::string("O-O"));
  CHECK_EQ(san(kiwipete, "e1c1"), std::string("O-O-O"));
}

TEST_CASE(san_promotions) {
  const char* fen = "1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1";
  CHECK_EQ(san(fen, "a7b8q"), std::string("axb8=Q+"));
  CHECK_EQ(san(fen, "a7a8q"), std::string("a8=Q"));
  CHECK_EQ(san(fen, "a7a8n"), std::string("a8=N"));
}

TEST_CASE(san_check_and_mate_suffixes) {
  CHECK_EQ(san("4k3/8/8/8/8/8/8/R3K3 w Q - 0 1", "a1a8"), std::string("Ra8+"));
  CHECK_EQ(san("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "h5f7"),
           std::string("Qxf7#"));
}

TEST_CASE(san_disambiguation) {
  // By file: both rooks reach d1.
  const char* rooks_file = "6k1/8/8/8/8/8/K7/R6R w - - 0 1";
  CHECK_EQ(san(rooks_file, "a1d1"), std::string("Rad1"));
  CHECK_EQ(san(rooks_file, "h1d1"), std::string("Rhd1"));

  // By rank: both rooks stand on the a-file.
  const char* rooks_rank = "4k3/8/8/R7/8/8/8/R5K1 w - - 0 1";
  CHECK_EQ(san(rooks_rank, "a1a3"), std::string("R1a3"));
  CHECK_EQ(san(rooks_rank, "a5a3"), std::string("R5a3"));

  // Three queens reach b2: the a1 queen needs both file and rank.
  const char* queens = "4k3/8/8/8/8/Q7/8/Q1Q3K1 w - - 0 1";
  CHECK_EQ(san(queens, "a1b2"), std::string("Qa1b2"));
  CHECK_EQ(san(queens, "c1b2"), std::string("Qcb2"));
  CHECK_EQ(san(queens, "a3b2"), std::string("Q3b2"));

  // A pinned rival cannot legally move there, so no disambiguation.
  CHECK_EQ(san("4r2k/8/1N6/8/8/4N3/8/4K3 w - - 0 1", "b6c4"), std::string("Nc4"));
}

TEST_CASE(san_line_conversion) {
  Position pos;
  std::vector<Move> line;
  Position walk;
  for (const char* uci : {"e2e4", "e7e5", "g1f3"}) {
    const Move m = parse_uci_move(walk, uci);
    line.push_back(m);
    walk.make_move(m);
  }
  const std::vector<std::string> expected = {"e4", "e5", "Nf3"};
  CHECK(line_to_san(pos, line) == expected);
  CHECK_EQ(pos.fen(), std::string(Position::kStartFen));

  // An illegal move ends the conversion instead of corrupting the board.
  line.insert(line.begin() + 1, line[0]);  // e2e4 twice
  CHECK_EQ(line_to_san(pos, line).size(), std::size_t(1));
}
