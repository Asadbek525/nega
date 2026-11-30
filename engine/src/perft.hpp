#pragma once

// Perft ("performance test, move path enumeration"): counts the leaf nodes of
// the legal move tree to a fixed depth. Comparing against published counts is
// the standard way to prove a move generator correct, because a single wrong
// move anywhere in the tree changes the total.

#include <cstdint>
#include <ostream>

#include "position.hpp"

namespace nega {

std::uint64_t perft(Position& pos, int depth);

// Prints the node count below each root move ("e2e4: 9744"), then the total.
// When a total disagrees with a reference engine, comparing the two divide
// outputs shows which root move is wrong; repeat from that child position
// until the single bad move is found.
std::uint64_t divide(Position& pos, int depth, std::ostream& out);

}  // namespace nega
