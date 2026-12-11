#include <string>
#include <vector>

#include "movegen.hpp"
#include "movepick.hpp"
#include "position.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

std::vector<std::string> picked_order(Position& pos, Move tt_move, const Move* killers,
                                      const HistoryTable* history) {
  MoveList moves;
  generate_pseudo_legal(pos, moves);
  MovePicker picker(pos, moves, tt_move, killers, history);
  std::vector<std::string> out;
  for (Move m = picker.next(); m != Move::none(); m = picker.next()) out.push_back(m.to_uci());
  return out;
}

int index_of(const std::vector<std::string>& v, const char* uci) {
  for (std::size_t i = 0; i < v.size(); ++i)
    if (v[i] == uci) return int(i);
  return -1;
}

}  // namespace

TEST_CASE(mvv_lva_prefers_valuable_victims_and_cheap_attackers) {
  Position pos;
  // PxQ (b4xc5), NxQ (d3xc5) and QxP (d1xh5) are all available.
  CHECK(pos.set_fen("4k3/8/8/2q4p/1P6/3N4/8/3QK3 w - - 0 1"));
  const Move pxq = parse_uci_move(pos, "b4c5");
  const Move nxq = parse_uci_move(pos, "d3c5");
  const Move qxp = parse_uci_move(pos, "d1h5");
  CHECK(mvv_lva(pos, pxq) > mvv_lva(pos, nxq));
  CHECK(mvv_lva(pos, nxq) > mvv_lva(pos, qxp));

  const auto order = picked_order(pos, Move::none(), nullptr, nullptr);
  CHECK_EQ(order[0], std::string("b4c5"));
  CHECK_EQ(order[1], std::string("d3c5"));
}

TEST_CASE(movepicker_band_order) {
  Position pos;
  // White can capture (Nxd5), promote (a7a8=Q and under-promotions) and
  // play quiet moves.
  CHECK(pos.set_fen("4k3/P7/8/3p4/8/2N5/8/4K3 w - - 0 1"));
  const Move tt = parse_uci_move(pos, "e1f2");
  const Move killers[2] = {parse_uci_move(pos, "c3b5"), parse_uci_move(pos, "c3e4")};
  HistoryTable history;
  history.update(WHITE, parse_uci_move(pos, "e1d2"), 500);

  const auto order = picked_order(pos, tt, killers, &history);
  CHECK_EQ(order[0], std::string("e1f2"));  // TT move
  // Queen promotion (victim value of the new queen) beats NxP.
  CHECK_EQ(order[1], std::string("a7a8q"));
  CHECK_EQ(order[2], std::string("c3d5"));
  CHECK_EQ(order[3], std::string("c3b5"));  // killers
  CHECK_EQ(order[4], std::string("c3e4"));
  CHECK_EQ(order[5], std::string("e1d2"));  // best history
  // Under-promotions come last.
  const int n = int(order.size());
  CHECK(index_of(order, "a7a8n") >= n - 3);
  CHECK(index_of(order, "a7a8b") >= n - 3);
  CHECK(index_of(order, "a7a8r") >= n - 3);
}

TEST_CASE(movepicker_puts_losing_captures_after_quiet_moves) {
  // Qxd5 loses the queen to c6xd5; Qxa4 wins a clean pawn.
  Position pos;
  CHECK(pos.set_fen("4k3/8/2p5/3p4/p7/8/8/3QK3 w - - 0 1"));
  MoveList moves;
  generate_pseudo_legal(pos, moves);
  MovePicker picker(pos, moves, Move::none(), nullptr, nullptr);

  CHECK_EQ(picker.next().to_uci(), std::string("d1a4"));
  CHECK(!picker.last_was_losing_capture());

  bool seen_quiet = false;
  bool seen_losing = false;
  for (Move m = picker.next(); m != Move::none(); m = picker.next()) {
    if (m.to_uci() == "d1d5") {
      CHECK(picker.last_was_losing_capture());
      CHECK(seen_quiet);
      seen_losing = true;
    } else {
      CHECK(!picker.last_was_losing_capture());
      CHECK(!seen_losing);  // nothing comes after it in this position
      seen_quiet = true;
    }
  }
  CHECK(seen_losing);
}

TEST_CASE(continuation_history_orders_quiet_moves) {
  // Two quiet knight moves with no history at all: the one that has done
  // well as a reply to the previous move comes first, and a follow-up
  // bonus two plies back can outweigh it.
  Position pos;
  CHECK(pos.set_fen("4k3/8/8/8/8/2N5/8/4K3 w - - 0 1"));
  MoveList moves;
  generate_pseudo_legal(pos, moves);
  HistoryTable history;

  PieceToHistory reply;
  reply.update(W_KNIGHT, E4, 400);
  PieceToHistory follow_up;
  follow_up.update(W_KNIGHT, B5, 900);

  {
    const PieceToHistory* const tables[2] = {&reply, nullptr};
    MovePicker picker(pos, moves, Move::none(), nullptr, &history, tables);
    CHECK_EQ(picker.next().to_uci(), std::string("c3e4"));
  }
  {
    const PieceToHistory* const tables[2] = {&reply, &follow_up};
    MovePicker picker(pos, moves, Move::none(), nullptr, &history, tables);
    CHECK_EQ(picker.next().to_uci(), std::string("c3b5"));
    CHECK_EQ(picker.next().to_uci(), std::string("c3e4"));
  }
}

TEST_CASE(continuation_history_scores_stay_bounded) {
  PieceToHistory table;
  for (int i = 0; i < 1000; ++i) table.update(B_QUEEN, H8, 5000);
  CHECK(table.get(B_QUEEN, H8) > 0);
  CHECK(table.get(B_QUEEN, H8) <= HistoryTable::kMax);
  for (int i = 0; i < 1000; ++i) table.update(B_QUEEN, H8, -5000);
  CHECK(table.get(B_QUEEN, H8) >= -HistoryTable::kMax);
  CHECK_EQ(table.get(W_PAWN, A1), 0);
}

TEST_CASE(movepicker_returns_every_move_once) {
  Position pos;
  CHECK(pos.set_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"));
  MoveList moves;
  generate_pseudo_legal(pos, moves);
  const auto order = picked_order(pos, moves[5], nullptr, nullptr);
  CHECK_EQ(int(order.size()), moves.size());
  for (Move m : moves) CHECK(index_of(order, m.to_uci().c_str()) >= 0);
}

TEST_CASE(history_scores_stay_bounded) {
  HistoryTable h;
  const Move m(E2, E4, Move::DOUBLE_PUSH);
  for (int i = 0; i < 1000; ++i) h.update(WHITE, m, 400);
  CHECK(h.get(WHITE, m) <= HistoryTable::kMax);
  CHECK(h.get(WHITE, m) > HistoryTable::kMax / 2);
  CHECK_EQ(h.get(BLACK, m), 0);
  for (int i = 0; i < 1000; ++i) h.update(WHITE, m, -400);
  CHECK(h.get(WHITE, m) >= -HistoryTable::kMax);
  h.age();
  CHECK(std::abs(h.get(WHITE, m)) <= HistoryTable::kMax / 2);
  h.clear();
  CHECK_EQ(h.get(WHITE, m), 0);
}
