#include "perft.hpp"

#include "movegen.hpp"

namespace nega {

std::uint64_t perft(Position& pos, int depth) {
  if (depth == 0) return 1;

  MoveList list;
  generate_legal(pos, list);

  // Bulk counting: at depth 1 the number of legal moves *is* the leaf count,
  // so there is no need to play them one by one.
  if (depth == 1) return std::uint64_t(list.size());

  std::uint64_t nodes = 0;
  for (Move m : list) {
    pos.make_move(m);
    nodes += perft(pos, depth - 1);
    pos.unmake_move(m);
  }
  return nodes;
}

std::uint64_t divide(Position& pos, int depth, std::ostream& out) {
  MoveList list;
  generate_legal(pos, list);

  std::uint64_t total = 0;
  for (Move m : list) {
    pos.make_move(m);
    const std::uint64_t n = depth > 1 ? perft(pos, depth - 1) : 1;
    pos.unmake_move(m);
    out << m.to_uci() << ": " << n << '\n';
    total += n;
  }
  out << "\nNodes searched: " << total << '\n';
  return total;
}

}  // namespace nega
