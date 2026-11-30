#pragma once

// Move generation.
//
// Strategy: generate pseudo-legal moves (moves that obey piece movement rules
// but may leave our own king in check), then filter them by playing each one
// and testing whether the king is attacked. Castling is the exception: its
// extra rules (not out of, through or into check) are checked up front.
//
// This "make, test, unmake" filter is simple and hard to get wrong, which is
// what matters for a perft-verified first version. Pin/check masks can make
// it faster later without changing the interface.

#include <string_view>

#include "position.hpp"
#include "types.hpp"

namespace nega {

// Appends all pseudo-legal moves for the side to move.
void generate_pseudo_legal(const Position& pos, MoveList& list);

// Fills `list` with all legal moves for the side to move. Takes the position
// by non-const reference because it plays and takes back each candidate;
// the position is unchanged on return.
void generate_legal(Position& pos, MoveList& list);

// True if the side that just moved left its own king in check.
bool last_move_was_illegal(const Position& pos);

// Finds the legal move matching a UCI string such as "e2e4" or "e7e8q".
// Returns Move::none() if there is no such legal move.
Move parse_uci_move(Position& pos, std::string_view uci);

}  // namespace nega
