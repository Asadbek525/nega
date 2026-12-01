#include <string>

#include "movegen.hpp"
#include "position.hpp"
#include "test_framework.hpp"

using namespace nega;

namespace {

void play(Position& pos, std::initializer_list<const char*> moves) {
  for (const char* uci : moves) {
    const Move m = parse_uci_move(pos, uci);
    CHECK(m != Move::none());
    pos.make_move(m);
  }
}

}  // namespace

TEST_CASE(repetition_in_game_needs_three_occurrences) {
  Position pos;
  // Knights out and back: the start position occurs for the second time.
  play(pos, {"g1f3", "g8f6", "f3g1", "f6g8"});
  CHECK(!pos.is_repetition(0));  // twofold: not yet a draw at the root
  play(pos, {"g1f3", "g8f6", "f3g1", "f6g8"});
  CHECK(pos.is_repetition(0));  // threefold
}

TEST_CASE(repetition_inside_search_tree_is_twofold) {
  Position pos;
  play(pos, {"g1f3", "g8f6", "f3g1", "f6g8"});
  // If the search played these four plies itself, one repetition suffices.
  CHECK(pos.is_repetition(5));
  // Same position exactly at the root distance does not count as "inside".
  CHECK(!pos.is_repetition(4));
}

TEST_CASE(irreversible_move_breaks_repetition) {
  Position pos;
  play(pos, {"g1f3", "g8f6", "f3g1", "f6g8"});
  play(pos, {"e2e4", "e7e5"});  // pawn moves reset the halfmove clock
  play(pos, {"g1f3", "g8f6", "f3g1", "f6g8"});
  CHECK(pos.is_repetition(5));   // repeats the position after 1.e4 e5
  CHECK(!pos.is_repetition(0));  // but only twice
}

TEST_CASE(fifty_move_rule) {
  Position pos;
  CHECK(pos.set_fen("4k3/8/8/8/8/8/8/R3K3 w - - 99 80"));
  CHECK(!pos.is_fifty_move_draw());
  play(pos, {"a1a2"});
  CHECK(pos.is_fifty_move_draw());
}

TEST_CASE(insufficient_material) {
  Position pos;
  CHECK(!pos.has_insufficient_material());
  const char* drawn[] = {
      "4k3/8/8/8/8/8/8/4K3 w - - 0 1",    // K v K
      "4k3/8/8/8/8/8/8/2N1K3 w - - 0 1",  // K+N v K
      "4k3/8/8/2b5/8/8/8/4K3 w - - 0 1",  // K v K+B
  };
  for (const char* fen : drawn) {
    CHECK(pos.set_fen(fen));
    CHECK(pos.has_insufficient_material());
  }
  const char* not_drawn[] = {
      "4k3/8/8/8/8/8/P7/4K3 w - - 0 1",    // a pawn can promote
      "4k3/8/8/8/8/8/8/R3K3 w - - 0 1",    // rook mates
      "4k3/8/8/8/8/8/8/1NN1K3 w - - 0 1",  // two knights (cannot force, can mate)
  };
  for (const char* fen : not_drawn) {
    CHECK(pos.set_fen(fen));
    CHECK(!pos.has_insufficient_material());
  }
}
