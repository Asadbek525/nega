#include <sstream>
#include <string>
#include <vector>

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

TEST_CASE(check_extension_sees_through_forcing_lines) {
  // 1.Qd8+ Bxd8 2.Re8#. Three plies, the last one a quiet move: a plain
  // depth-2 search stops before the mating move. Because the first move is
  // a check and the search extends checks, depth 2 is enough.
  const SearchResult r = search_fen("r1b2k1r/ppp1bppp/8/1B1Q4/5q2/2P5/PPP2PPP/R3R1K1 w - - 1 1", 2);
  CHECK_EQ(r.best.to_uci(), std::string("d5d8"));
  CHECK_EQ(mate_in_moves(r.score), 2);
}

TEST_CASE(aspiration_window_survives_a_score_jump) {
  // The first iterations see a quiet, roughly level position; around depth
  // 6 the mate in four appears and the score leaves every narrow window
  // around the previous one. The root search must widen and still come
  // back with an exact score and a complete line.
  const SearchResult r = search_fen("r1bk3r/pppq1ppp/5n2/4N1N1/2Bp4/Bn6/P4PPP/4R1K1 w - - 1 1", 10);
  CHECK_EQ(mate_in_moves(r.score), 4);
  CHECK(!r.pv.empty());
  CHECK(r.pv.front() == r.best);
  CHECK_EQ(int(r.pv.size()), 7);  // four white moves, three black replies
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

TEST_CASE(quiescence_results_are_stored_in_the_transposition_table) {
  // At depth 1 every reply to the root moves is a quiescence node.
  Position pos;
  CHECK(pos.set_fen("4k3/8/2p5/3p4/8/8/8/3QK3 w - - 0 1"));
  Search search;
  SearchLimits limits;
  limits.depth = 1;
  search.run(pos, limits);

  pos.make_move(parse_uci_move(pos, "d1d4"));
  const auto e = search.tt().probe(pos.key());
  CHECK(e.has_value());
  if (e) CHECK_EQ(int(e->depth), 0);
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

namespace {

// Plays `moves` (space-separated UCI) from `fen`, so the position carries
// the game history that repetition detection needs.
Position position_after(const char* fen, const std::string& moves) {
  Position pos;
  CHECK(pos.set_fen(fen));
  std::istringstream in(moves);
  std::string token;
  while (in >> token) {
    const Move m = parse_uci_move(pos, token);
    CHECK(m != Move::none());
    pos.make_move(m);
  }
  return pos;
}

// True if the PV, played out from `root`, passes through a position that
// is already a draw by threefold repetition or the fifty-move rule and
// still continues: a game would end there, so the line is not real.
bool pv_continues_past_draw(Position root, const std::vector<Move>& pv) {
  for (std::size_t i = 0; i + 1 < pv.size(); ++i) {
    root.make_move(pv[i]);
    if (root.is_repetition(0) || root.is_fifty_move_draw()) return true;
  }
  return false;
}

}  // namespace

TEST_CASE(pv_stops_at_repetition_reached_in_quiescence) {
  // Positions from real games (fastchess warned "PV continues after
  // threefold repetition"). A check at the root is answered by a quiet king
  // move that repeats the position a third time; that evasion is searched
  // in quiescence, which must recognise the draw like the main search does.
  const struct {
    const char* fen;
    const char* moves;
  } cases[] = {
      {"rnbqk1nr/pp2ppbp/2p3p1/3p4/3PP3/8/PPPNQPPP/R1B1KBNR w KQkq - 0 1",
       "g1f3 g8f6 e4e5 f6g4 h2h3 g4h6 d2b3 e8g8 c1f4 a7a5 a2a4 e7e6 e1c1 b8d7 c1b1 b7b6 g2g4 "
       "f7f6 f1g2 f6e5 f4g5 d8c7 g5h6 g7h6 f3e5 d7e5 d4e5 c8a6 e2e1 c7f7 f2f3 h6f4 h3h4 f7c7 "
       "b3d4 a8e8 h4h5 g6g5 e1c3 a6c4 h1e1 f4g3 e1e3 g3f2 b2b3 c6c5 b3c4 c5d4 d1d4 h7h6 c3d3 "
       "f2e3 d3e3 c7c5 c2c3 c5a3 e3d3 a3b3 b1c1 b3a3 c1b1 g8h8 c4d5 a3b3 b1a1 b3a3 a1b1 a3b3 "
       "b1a1"},
      {"rnbqk1nr/ppp1bppp/8/3p4/8/5N2/PPPPBPPP/RNBQK2R w KQkq - 0 1",
       "e1g1 g8f6 d2d4 e8g8 c1f4 c8f5 b1c3 b8c6 f3e5 f8e8 e2b5 f5d7 f1e1 a8b8 d1d3 c6b4 d3e2 "
       "e7d6 b5d7 f6d7 a2a3 b4c6 e2h5 d7e5 d4e5 g7g6 e5d6 g6h5 d6c7 d8d7 c7b8q c6b8 e1e8 d7e8 "
       "f4e3 b8c6 c3d5 e8e5 a1d1 h5h4 d5b4 e5h5 d1d2 h4h3 b4c6 b7c6 d2d8 g8g7 e3d4 f7f6 g2h3 "
       "h5g6 g1f1 g6c2 d8d7 g7g6 d4c3 a7a5 d7d6 c2b1 f1g2 b1e4 f2f3 e4e2 g2g3 e2e3 d6f6 g6g5 "
       "h3h4 g5h5 f6f5 h5h6 f5f6 h6h5 f6f5 h5h6"},
  };
  for (const auto& c : cases) {
    const Position root = position_after(c.fen, c.moves);
    for (int depth = 1; depth <= 5; ++depth) {
      Position pos = root;
      Search search;
      SearchLimits limits;
      limits.depth = depth;
      const SearchResult r = search.run(pos, limits);
      CHECK(!pv_continues_past_draw(root, r.pv));
    }
  }
}

TEST_CASE(quiescence_refuses_losing_exchange) {
  // QxN on d5 wins a knight but the pawn on e6 recaptures the queen.
  const SearchResult r = search_fen("4k3/8/4p3/3n4/8/8/8/3QK3 w - - 0 1", 1);
  CHECK(r.best.to_uci() != std::string("d1d5"));
}

TEST_CASE(threads_setting_is_clamped) {
  Search search;
  CHECK_EQ(search.threads(), 1);
  search.set_threads(4);
  CHECK_EQ(search.threads(), 4);
  search.set_threads(0);
  CHECK_EQ(search.threads(), 1);
  search.set_threads(100000);
  CHECK_EQ(search.threads(), Search::kMaxThreads);
}

TEST_CASE(multithreaded_search_finds_the_same_mates) {
  // Helpers and the main thread share one table; whatever the helpers
  // write there, the main thread must still report a correct mate score
  // and a legal line that delivers it.
  struct Case {
    const char* fen;
    int mate;
  };
  const Case cases[] = {
      {"r1b2k1r/ppp1bppp/8/1B1Q4/5q2/2P5/PPP2PPP/R3R1K1 w - - 1 1", 2},
      {"r5rk/5p1p/5R2/4B3/8/8/7P/7K w - - 0 1", 3},
      {"r1bk3r/pppq1ppp/5n2/4N1N1/2Bp4/Bn6/P4PPP/4R1K1 w - - 1 1", 4},
      {"k7/8/1K6/8/8/8/8/7R b - - 0 1", -1},
  };
  Search search;
  search.set_threads(4);
  for (const Case& c : cases) {
    Position pos;
    CHECK(pos.set_fen(c.fen));
    search.clear();
    SearchLimits limits;
    limits.depth = 2 * std::abs(c.mate) + 4;
    const SearchResult r = search.run(pos, limits);
    CHECK_EQ(mate_in_moves(r.score), c.mate);
    CHECK(!r.pv.empty() && r.pv.front() == r.best);
    for (Move m : r.pv) {
      MoveList legal;
      generate_legal(pos, legal);
      CHECK(legal.contains(m));
      pos.make_move(m);
    }
  }
}

TEST_CASE(multithreaded_search_counts_every_threads_nodes) {
  Position pos;
  SearchLimits limits;
  limits.depth = 8;

  Search one;
  const SearchResult single = one.run(pos, limits);

  Search four;
  four.set_threads(4);
  const SearchResult multi = four.run(pos, limits);
  MoveList legal;
  generate_legal(pos, legal);
  CHECK(legal.contains(multi.best));
  CHECK_EQ(multi.depth, 8);
  // The helpers' nodes are part of the total.
  CHECK(multi.nodes > single.nodes);

  // Going back to one thread gives the single-threaded search again.
  four.set_threads(1);
  four.clear();
  CHECK_EQ(four.run(pos, limits).nodes, single.nodes);
}
