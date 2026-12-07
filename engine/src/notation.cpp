#include "notation.hpp"

#include "movegen.hpp"

namespace nega {

namespace {

constexpr char kPieceLetter[PIECE_TYPE_NB] = {'P', 'N', 'B', 'R', 'Q', 'K'};

char file_char(Square s) {
  return char('a' + file_of(s));
}
char rank_char(Square s) {
  return char('1' + rank_of(s));
}

// Extra origin information needed when another piece of the same type can
// also reach the destination: the file if that is unique, else the rank,
// else both (e.g. three queens attacking one square).
std::string disambiguation(const MoveList& legal, const Position& pos, Move m) {
  const Piece piece = pos.piece_on(m.from());
  bool ambiguous = false, same_file = false, same_rank = false;
  for (Move other : legal) {
    if (other == m || other.to() != m.to() || other.from() == m.from() ||
        pos.piece_on(other.from()) != piece) {
      continue;
    }
    ambiguous = true;
    same_file |= file_of(other.from()) == file_of(m.from());
    same_rank |= rank_of(other.from()) == rank_of(m.from());
  }
  if (!ambiguous) return "";
  if (!same_file) return std::string(1, file_char(m.from()));
  if (!same_rank) return std::string(1, rank_char(m.from()));
  return {file_char(m.from()), rank_char(m.from())};
}

}  // namespace

std::string move_to_san(Position& pos, Move m) {
  MoveList legal;
  generate_legal(pos, legal);

  std::string san;
  if (m.is_castle()) {
    san = m.flag() == Move::KING_CASTLE ? "O-O" : "O-O-O";
  } else {
    const PieceType pt = type_of(pos.piece_on(m.from()));
    if (pt == PAWN) {
      if (m.is_capture()) san += file_char(m.from());
    } else {
      san += kPieceLetter[pt];
      san += disambiguation(legal, pos, m);
    }
    if (m.is_capture()) san += 'x';
    san += square_to_string(m.to());
    if (m.is_promotion()) {
      san += '=';
      san += kPieceLetter[m.promotion_type()];
    }
  }

  pos.make_move(m);
  if (pos.in_check()) {
    MoveList replies;
    generate_legal(pos, replies);
    san += replies.empty() ? '#' : '+';
  }
  pos.unmake_move(m);
  return san;
}

std::vector<std::string> line_to_san(Position pos, const std::vector<Move>& line) {
  std::vector<std::string> out;
  for (Move m : line) {
    MoveList legal;
    generate_legal(pos, legal);
    if (!legal.contains(m)) break;
    out.push_back(move_to_san(pos, m));
    pos.make_move(m);
  }
  return out;
}

}  // namespace nega
