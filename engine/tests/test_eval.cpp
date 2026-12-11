#include <cctype>
#include <sstream>
#include <string>
#include <vector>

#include "eval.hpp"
#include "movegen.hpp"
#include "position.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

Position from_fen(const std::string& fen) {
  Position pos;
  std::string err;
  if (!pos.set_fen(fen, &err)) std::cerr << "bad test FEN: " << fen << " (" << err << ")\n";
  return pos;
}

// The same position with colours swapped and the board flipped vertically.
// A correct evaluation must score it identically for the side to move.
std::string mirror_fen(const std::string& fen) {
  std::istringstream in(fen);
  std::string placement, side, castling, ep, half = "0", full = "1";
  in >> placement >> side >> castling >> ep >> half >> full;

  std::vector<std::string> ranks;
  std::string rank;
  for (char c : placement + "/") {
    if (c == '/') {
      ranks.push_back(rank);
      rank.clear();
    } else {
      rank += std::isupper(static_cast<unsigned char>(c)) ? char(std::tolower(c))
                                                          : char(std::toupper(c));
    }
  }
  std::string out;
  for (auto it = ranks.rbegin(); it != ranks.rend(); ++it) out += (out.empty() ? "" : "/") + *it;

  std::string cr;
  for (char c : castling) {
    cr += c == '-'                                      ? c
          : std::isupper(static_cast<unsigned char>(c)) ? char(std::tolower(c))
                                                        : char(std::toupper(c));
  }
  // Keep castling letters in canonical KQkq order.
  std::string canon;
  for (char c : std::string("KQkq"))
    if (cr.find(c) != std::string::npos) canon += c;
  if (canon.empty()) canon = "-";

  std::string mep = ep;
  if (ep != "-") mep[1] = ep[1] == '3' ? '6' : '3';
  return out + ' ' + (side == "w" ? "b" : "w") + ' ' + canon + ' ' + mep + ' ' + half + ' ' + full;
}

// Positions used for the exact-sum and symmetry checks: the perft test
// positions plus every position reached by short random walks from them.
std::vector<std::string> sample_positions() {
  const char* seeds[] = {
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
      "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
      "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
      "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
      "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
      "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
      "8/8/4k3/3p4/3P4/4K3/8/8 w - - 0 1",
      "4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1",
  };
  std::vector<std::string> out;
  std::uint64_t rng = 0x9E3779B97F4A7C15ULL;
  for (const char* seed : seeds) {
    out.push_back(seed);
    for (int walk = 0; walk < 12; ++walk) {
      Position pos = from_fen(seed);
      for (int ply = 0; ply < 24; ++ply) {
        MoveList moves;
        generate_legal(pos, moves);
        if (moves.empty()) break;
        rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
        pos.make_move(moves[int(rng % std::uint64_t(moves.size()))]);
        out.push_back(pos.fen());
      }
    }
  }
  return out;
}

}  // namespace

TEST_CASE(eval_mirror_fen_helper) {
  CHECK_EQ(mirror_fen("r3k2r/8/8/8/4P3/8/8/R3K1R1 b Qk e3 0 1"),
           std::string("r3k1r1/8/8/4p3/8/8/8/R3K2R w Kq e6 0 1"));
}

TEST_CASE(eval_start_position_is_balanced) {
  Position pos;
  CHECK_EQ(evaluate(pos), 0);
}

TEST_CASE(eval_phase) {
  Position pos;
  CHECK_EQ(game_phase(pos), kMaxPhase);
  CHECK_EQ(game_phase(from_fen("4k3/pppppppp/8/8/8/8/PPPPPPPP/4K3 w - - 0 1")), 0);
  CHECK_EQ(game_phase(from_fen("3qk3/8/8/8/8/8/8/R3K3 w - - 0 1")), 4 + 2);
  // Extra queens from promotion do not push the phase beyond the maximum.
  CHECK_EQ(game_phase(from_fen("qqqqkqqq/8/8/8/8/8/8/QQQQKQQQ w - - 0 1")), kMaxPhase);
}

TEST_CASE(eval_taper_blends_and_is_symmetric) {
  const ScorePair s{100, 20};
  CHECK_EQ(taper(s, kMaxPhase), 100);
  CHECK_EQ(taper(s, 0), 20);
  CHECK_EQ(taper(s, kMaxPhase / 2), 60);
  for (int phase = 0; phase <= kMaxPhase; ++phase) {
    CHECK_EQ(taper(ScorePair{-37, 11}, phase), -taper(ScorePair{37, -11}, phase));
  }
}

TEST_CASE(eval_is_relative_to_side_to_move) {
  Position w = from_fen("4k3/8/8/8/8/8/8/3QK3 w - - 0 1");
  Position b = from_fen("4k3/8/8/8/8/8/8/3QK3 b - - 0 1");
  CHECK(evaluate(w) > 800);
  CHECK_EQ(evaluate(b), -evaluate(w));
}

TEST_CASE(eval_terms_sum_exactly_to_score) {
  int checked = 0;
  for (const std::string& fen : sample_positions()) {
    const Position pos = from_fen(fen);
    EvalTrace t;
    const Score s = evaluate(pos, t);
    int sum = 0;
    for (int term = 0; term < TERM_NB; ++term) {
      sum += t.net(Term(term));
      for (Color c : {WHITE, BLACK}) CHECK_EQ(t.tapered[term][c], taper(t.raw[term][c], t.phase));
    }
    CHECK_EQ(sum, t.white_pov);
    CHECK_EQ(s, pos.side_to_move() == WHITE ? sum : -sum);
    CHECK_EQ(s, evaluate(pos));  // the traced and untraced paths agree
    ++checked;
  }
  CHECK(checked > 500);
}

TEST_CASE(eval_is_colour_symmetric) {
  for (const std::string& fen : sample_positions()) {
    const Position pos = from_fen(fen);
    const Position mirrored = from_fen(mirror_fen(fen));
    if (evaluate(pos) != evaluate(mirrored)) {
      std::cerr << "  asymmetric: " << fen << '\n';
      CHECK_EQ(evaluate(pos), evaluate(mirrored));
      break;
    }
  }
}

TEST_CASE(eval_pst_rewards_good_squares) {
  // Endgame: a white pawn on e7 is worth far more than one on e2, and a
  // black pawn on e2 likewise (the tables flip for Black).
  EvalTrace a, b;
  evaluate(from_fen("4k3/4P3/8/8/8/8/8/K7 w - - 0 1"), a);
  evaluate(from_fen("4k3/8/8/8/8/8/4P3/K7 w - - 0 1"), b);
  CHECK(a.raw[TERM_PST][WHITE].eg > b.raw[TERM_PST][WHITE].eg + 100);
  evaluate(from_fen("k7/8/8/8/8/8/4p3/4K3 b - - 0 1"), a);
  evaluate(from_fen("k7/4p3/8/8/8/8/8/4K3 b - - 0 1"), b);
  CHECK(a.raw[TERM_PST][BLACK].eg > b.raw[TERM_PST][BLACK].eg + 100);

  // Middlegame: a centralised knight beats a knight in the corner.
  evaluate(from_fen("4k3/8/8/8/4N3/8/8/4K3 w - - 0 1"), a);
  evaluate(from_fen("4k3/8/8/8/8/8/8/N3K3 w - - 0 1"), b);
  CHECK(a.raw[TERM_PST][WHITE].mg > b.raw[TERM_PST][WHITE].mg);
}

namespace {
ScorePair raw_term(const char* fen, Term term, Color c) {
  EvalTrace t;
  evaluate(from_fen(fen), t);
  return t.raw[term][c];
}
}  // namespace

TEST_CASE(eval_doubled_pawns) {
  // Two white pawns on the e-file: one doubled-pawn penalty; three: two.
  CHECK(raw_term("4k3/8/8/8/4P3/4P3/8/4K3 w - - 0 1", TERM_DOUBLED_PAWNS, WHITE) == kDoubledPawn);
  CHECK(raw_term("4k3/8/8/4P3/4P3/4P3/8/4K3 w - - 0 1", TERM_DOUBLED_PAWNS, WHITE) ==
        kDoubledPawn * 2);
  CHECK(raw_term("4k3/8/8/8/3PP3/8/8/4K3 w - - 0 1", TERM_DOUBLED_PAWNS, WHITE) == ScorePair{});
}

TEST_CASE(eval_isolated_pawns) {
  // a2 and c2 are isolated from each other; d2 rescues c2.
  CHECK(raw_term("4k3/8/8/8/8/8/P1P5/4K3 w - - 0 1", TERM_ISOLATED_PAWNS, WHITE) ==
        kIsolatedPawn * 2);
  CHECK(raw_term("4k3/8/8/8/8/8/P1PP4/4K3 w - - 0 1", TERM_ISOLATED_PAWNS, WHITE) == kIsolatedPawn);
  // Black pawns are judged the same way.
  CHECK(raw_term("4k3/p7/8/8/8/8/8/4K3 w - - 0 1", TERM_ISOLATED_PAWNS, BLACK) == kIsolatedPawn);
}

TEST_CASE(eval_passed_pawns) {
  // White pawn on e5 with no black pawns on d/e/f ahead: passed, rank 5.
  CHECK(raw_term("4k3/8/8/4P3/8/8/8/4K3 w - - 0 1", TERM_PASSED_PAWNS, WHITE) == kPassedPawn[4]);
  // A black pawn on d6 can capture it on its way: not passed.
  CHECK(raw_term("4k3/8/3p4/4P3/8/8/8/4K3 w - - 0 1", TERM_PASSED_PAWNS, WHITE) == ScorePair{});
  // A black pawn behind it (d4) does not stop it.
  CHECK(raw_term("4k3/8/8/4P3/3p4/8/8/4K3 w - - 0 1", TERM_PASSED_PAWNS, WHITE) == kPassedPawn[4]);
  // Black passed pawn on c2 is on its 7th rank.
  CHECK(raw_term("4k3/8/8/8/8/8/2p5/4K3 w - - 0 1", TERM_PASSED_PAWNS, BLACK) == kPassedPawn[6]);
  // Doubled passed pawns: only the front one counts.
  CHECK(raw_term("4k3/8/4P3/4P3/8/8/8/4K3 w - - 0 1", TERM_PASSED_PAWNS, WHITE) == kPassedPawn[5]);
  // The bonus grows as the pawn advances.
  for (int r = 1; r < 6; ++r) CHECK(kPassedPawn[r + 1].eg > kPassedPawn[r].eg);
}

TEST_CASE(eval_mobility) {
  // Knight on e4: 8 squares (4 above baseline). Knight on a1: 2 (2 below).
  CHECK(raw_term("4k3/8/8/8/4N3/8/8/K7 w - - 0 1", TERM_MOBILITY, WHITE) ==
        kMobilityPerSquare[KNIGHT] * (8 - kMobilityBaseline[KNIGHT]));
  CHECK(raw_term("4k3/8/8/8/8/8/8/N6K w - - 0 1", TERM_MOBILITY, WHITE) ==
        kMobilityPerSquare[KNIGHT] * (2 - kMobilityBaseline[KNIGHT]));
  // Squares attacked by enemy pawns do not count: black pawns on c7 and e7
  // cover d6 and f6, two of the e4 knight's eight squares.
  CHECK(raw_term("4k3/2p1p3/8/8/4N3/8/8/K7 w - - 0 1", TERM_MOBILITY, WHITE) ==
        kMobilityPerSquare[KNIGHT] * (6 - kMobilityBaseline[KNIGHT]));
  // A bishop hemmed in by its own pawns has poor mobility.
  EvalTrace t;
  evaluate(Position{}, t);
  CHECK(t.raw[TERM_MOBILITY][WHITE].mg < 0);
}

TEST_CASE(eval_king_pawn_shield) {
  // Castled king with an intact f2/g2/h2 shield vs. one with g- and h-pawns
  // gone (no attackers in either position).
  const ScorePair intact = raw_term("4k3/8/8/8/8/8/5PPP/6K1 w - - 0 1", TERM_KING_SAFETY, WHITE);
  const ScorePair broken = raw_term("4k3/8/8/8/8/8/5P2/6K1 w - - 0 1", TERM_KING_SAFETY, WHITE);
  CHECK(intact == kShieldPawnNear * 3);
  CHECK(broken == kShieldPawnNear + kShieldPawnMissing * 2);
  // A pawn two squares ahead (h3) still helps, less.
  CHECK(raw_term("4k3/8/8/8/8/7P/5PP1/6K1 w - - 0 1", TERM_KING_SAFETY, WHITE) ==
        kShieldPawnNear * 2 + kShieldPawnFar);
  // A king that has walked up the board gets no shield term at all.
  CHECK(raw_term("8/8/8/8/4K3/8/8/k7 w - - 0 1", TERM_KING_SAFETY, WHITE) == ScorePair{});
}

TEST_CASE(eval_king_attacks_grow_quadratically) {
  CHECK(king_danger(0) == ScorePair{});
  CHECK(king_danger(10).mg < 2 * king_danger(5).mg);  // more than twice as bad
  CHECK(king_danger(1000).mg == -kKingDangerCap);

  // Black king on g8 with its shield; add a white queen and then a rook
  // bearing down on it: king safety (from Black's view) keeps dropping.
  const ScorePair calm = raw_term("6k1/5ppp/8/8/8/8/8/4K3 w - - 0 1", TERM_KING_SAFETY, BLACK);
  const ScorePair queen = raw_term("6k1/5ppp/8/6Q1/8/8/8/4K3 w - - 0 1", TERM_KING_SAFETY, BLACK);
  const ScorePair queen_rook =
      raw_term("6k1/5ppp/8/6Q1/8/8/8/4KR2 w - - 0 1", TERM_KING_SAFETY, BLACK);
  CHECK(queen.mg < calm.mg);
  CHECK(queen_rook.mg < queen.mg);
}

TEST_CASE(eval_bishop_pair) {
  CHECK(raw_term("4k3/8/8/8/8/8/8/2B1KB2 w - - 0 1", TERM_BISHOP_PAIR, WHITE) == kBishopPair);
  CHECK(raw_term("4k3/8/8/8/8/8/8/2B1KN2 w - - 0 1", TERM_BISHOP_PAIR, WHITE) == ScorePair{});
  CHECK(raw_term("2b1kb2/8/8/8/8/8/8/4K3 w - - 0 1", TERM_BISHOP_PAIR, BLACK) == kBishopPair);
}

TEST_CASE(eval_rook_files) {
  // d-file open, e-file semi-open for White (only a black pawn), a-file
  // closed by a white pawn.
  CHECK(raw_term("4k3/4p3/8/8/8/8/P7/R2RK3 w - - 0 1", TERM_ROOK_FILES, WHITE) == kRookOpenFile);
  CHECK(raw_term("4k3/4p3/8/8/8/8/8/4RK2 w - - 0 1", TERM_ROOK_FILES, WHITE) == kRookSemiOpenFile);
  CHECK(raw_term("4k3/8/8/8/8/8/P7/R3K3 w - - 0 1", TERM_ROOK_FILES, WHITE) == ScorePair{});
  // Black rook on the open c-file.
  CHECK(raw_term("2r1k3/8/8/8/8/8/8/4K3 w - - 0 1", TERM_ROOK_FILES, BLACK) == kRookOpenFile);
}

TEST_CASE(default_params_are_the_named_constants) {
  const EvalParams& p = default_eval_params();
  CHECK(p.material[QUEEN] == kMaterial[QUEEN]);
  CHECK(p.passed_pawn[5] == kPassedPawn[5]);
  CHECK(p.bishop_pair == kBishopPair);
  CHECK_EQ(p.king_danger_cap, kKingDangerCap);
  // The engine's own evaluation is the parameterised one with the defaults.
  Position pos;
  CHECK(pos.set_fen("r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N1PN2/PP2BPPP/R1BQ1RK1 w - - 0 8"));
  EvalTrace a, b;
  CHECK_EQ(evaluate(pos, a), evaluate(pos, b, p));
}

TEST_CASE(changed_params_change_exactly_their_term) {
  // White has the bishop pair, Black a bishop and a knight; nothing else in
  // the position depends on the bishop-pair bonus.
  Position pos;
  CHECK(pos.set_fen("2b1k1n1/8/8/8/8/8/8/2B1KB2 w - - 0 1"));
  EvalParams p = default_eval_params();
  EvalTrace before, after;
  evaluate(pos, before, p);
  p.bishop_pair = p.bishop_pair + ScorePair{24, 48};
  evaluate(pos, after, p);
  CHECK_EQ(after.raw[TERM_BISHOP_PAIR][WHITE].mg, before.raw[TERM_BISHOP_PAIR][WHITE].mg + 24);
  CHECK_EQ(after.raw[TERM_BISHOP_PAIR][WHITE].eg, before.raw[TERM_BISHOP_PAIR][WHITE].eg + 48);
  CHECK(after.white_pov > before.white_pov);
  for (int term = 0; term < TERM_NB; ++term) {
    if (term == TERM_BISHOP_PAIR) continue;
    CHECK_EQ(after.net(Term(term)), before.net(Term(term)));
  }
}
