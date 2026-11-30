#pragma once

// Zobrist hashing: every (piece, square) pair, each castling-rights set, each
// en passant file and the side to move get a random 64-bit key. A position's
// hash is the XOR of the keys of everything present in it. Because XOR is its
// own inverse, a move updates the hash incrementally: XOR out what left, XOR
// in what arrived. The transposition table (milestone 2) is keyed on this.

#include <cstdint>

#include "types.hpp"

namespace nega::zobrist {

using Key = std::uint64_t;

extern Key psq[PIECE_NB][SQUARE_NB];
extern Key castling[CASTLING_NB];
extern Key ep_file[8];
extern Key side;  // XORed in when black is to move

// Fills the tables from a fixed seed. Called once by Position's constructor.
void init();

}  // namespace nega::zobrist
