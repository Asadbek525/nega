#include <string>

#include "eval.hpp"
#include "movegen.hpp"
#include "position.hpp"
#include "search.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

SearchResult search_fen(const char* fen, int depth) {
  Position pos;
  std::string err;
  if (!pos.set_fen(fen, &err)) std::cerr << "bad test FEN: " << fen << " (" << err << ")\n";
  Search search;
  SearchLimits limits;
  limits.depth = depth;
  return search.run(pos, limits);
}

}  // namespace

TEST_CASE(mate_score_conversion) {
  CHECK_EQ(mate_in_moves(kMateScore - 1), 1);  // we mate with our next move
  CHECK_EQ(mate_in_moves(kMateScore - 3), 2);
  CHECK_EQ(mate_in_moves(-(kMateScore - 2)), -1);  // we get mated after one move
  CHECK(is_mate_score(kMateScore - 10));
  CHECK(!is_mate_score(900));
}

TEST_CASE(search_finds_back_rank_mate_in_one) {
  const SearchResult r = search_fen("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", 3);
  CHECK_EQ(r.best.to_uci(), std::string("a1a8"));
  CHECK_EQ(mate_in_moves(r.score), 1);
}

TEST_CASE(search_finds_scholars_mate) {
  const SearchResult r =
      search_fen("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", 3);
  CHECK_EQ(r.best.to_uci(), std::string("h5f7"));
  CHECK_EQ(mate_in_moves(r.score), 1);
}

TEST_CASE(search_finds_rook_ladder_mate_in_two) {
  // No mate in one (the king escapes to h7), but 1.Rb7 or 1.Ra7 forces it.
  const SearchResult r = search_fen("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", 5);
  CHECK_EQ(mate_in_moves(r.score), 2);
}

TEST_CASE(search_reports_being_mated) {
  // Black's only move is Kb8, then Rh8 is mate.
  const SearchResult r = search_fen("k7/8/1K6/8/8/8/8/7R b - - 0 1", 4);
  CHECK_EQ(r.best.to_uci(), std::string("a8b8"));
  CHECK_EQ(mate_in_moves(r.score), -1);
}

TEST_CASE(search_wins_hanging_queen) {
  // The black queen on d5 is undefended; Nc3xd5 wins it.
  const SearchResult r = search_fen("4k3/8/8/3q4/8/2N5/8/4K3 w - - 0 1", 2);
  CHECK_EQ(r.best.to_uci(), std::string("c3d5"));
}

TEST_CASE(search_returns_no_move_when_game_is_over) {
  // Fool's mate: white is checkmated.
  SearchResult r = search_fen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3", 3);
  CHECK(r.best == Move::none());
  // Stalemate.
  r = search_fen("k7/2Q5/1K6/8/8/8/8/8 b - - 0 1", 3);
  CHECK(r.best == Move::none());
}

TEST_CASE(search_always_returns_a_legal_move) {
  Position pos;
  Search search;
  SearchLimits limits;
  limits.nodes = 1;  // stop almost immediately
  const SearchResult r = search.run(pos, limits);
  MoveList legal;
  generate_legal(pos, legal);
  CHECK(legal.contains(r.best));
}

TEST_CASE(search_pv_is_a_legal_line) {
  Position pos;
  Search search;
  SearchLimits limits;
  limits.depth = 4;
  const SearchResult r = search.run(pos, limits);
  CHECK(!r.pv.empty());
  CHECK(r.pv.front() == r.best);
  for (Move m : r.pv) {
    MoveList legal;
    generate_legal(pos, legal);
    CHECK(legal.contains(m));
    pos.make_move(m);
  }
}

TEST_CASE(quiescence_avoids_horizon_effect) {
  // QxP on d5 looks like +1 pawn at depth 1, but c6xd5 wins the queen.
  // Quiescence search sees the recapture, so the engine keeps its queen.
  const SearchResult r = search_fen("4k3/8/2p5/3p4/8/8/8/3QK3 w - - 0 1", 1);
  CHECK(r.best.to_uci() != std::string("d1d5"));
  CHECK(r.score > 500);  // still a queen against two pawns
}

TEST_CASE(quiescence_resolves_exchange_sequence) {
  // Either capture on d5 wins the knight outright: after exd5 the recapture
  // Qxd5 loses the queen to Nxd5, and after Nxd5 it loses it to exd5.
  // Quiescence must see that Black cannot recapture.
  const char* fen = "3qk3/8/8/3n4/4P3/2N5/8/4K3 w - - 0 1";
  const SearchResult r = search_fen(fen, 1);
  const std::string best = r.best.to_uci();
  CHECK(best == "e4d5" || best == "c3d5");
  // White is still behind (N+P against Q), but a whole knight better off.
  Position root;
  CHECK(root.set_fen(fen));
  CHECK(r.score > evaluate(root) + 250);
}

TEST_CASE(quiescence_refuses_losing_exchange) {
  // QxN on d5 wins a knight but the pawn on e6 recaptures the queen.
  const SearchResult r = search_fen("4k3/8/4p3/3n4/8/8/8/3QK3 w - - 0 1", 1);
  CHECK(r.best.to_uci() != std::string("d1d5"));
}
