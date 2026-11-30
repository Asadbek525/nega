#include "types.hpp"

#include <algorithm>

namespace nega {

std::string square_to_string(Square s) {
  if (!is_ok(s)) return "-";
  return {char('a' + file_of(s)), char('1' + rank_of(s))};
}

Square square_from_string(const std::string& s) {
  if (s.size() != 2) return NO_SQUARE;
  const int file = s[0] - 'a';
  const int rank = s[1] - '1';
  if (file < 0 || file > 7 || rank < 0 || rank > 7) return NO_SQUARE;
  return make_square(file, rank);
}

std::string Move::to_uci() const {
  if (*this == Move::none()) return "0000";
  std::string s = square_to_string(from()) + square_to_string(to());
  if (is_promotion()) s += "nbrq"[promotion_type() - KNIGHT];
  return s;
}

bool MoveList::contains(Move m) const {
  return std::find(begin(), end(), m) != end();
}

}  // namespace nega
