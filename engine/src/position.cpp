#include "position.hpp"

#include <algorithm>
#include <array>
#include <sstream>

namespace nega {

namespace {

constexpr std::string_view kPieceChars = "PNBRQKpnbrqk";

Piece piece_from_char(char c) {
  const auto idx = kPieceChars.find(c);
  return idx == std::string_view::npos ? NO_PIECE : Piece(idx);
}

bool parse_int(const std::string& s, int& out) {
  if (s.empty() || s.size() > 6) return false;
  int v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  out = v;
  return true;
}

bool fail(std::string* error, const std::string& msg) {
  if (error) *error = msg;
  return false;
}

// Castling rights that survive a move touching each square. Any move from
// or to e1 clears both white rights, from or to h1 clears white king-side,
// and so on; rights &= mask[from] & mask[to] handles rook captures too.
constexpr std::array<std::uint8_t, SQUARE_NB> kCastlingMask = [] {
  std::array<std::uint8_t, SQUARE_NB> m{};
  m.fill(ALL_CASTLING);
  m[E1] = ALL_CASTLING & ~(WHITE_OO | WHITE_OOO);
  m[H1] = ALL_CASTLING & ~WHITE_OO;
  m[A1] = ALL_CASTLING & ~WHITE_OOO;
  m[E8] = ALL_CASTLING & ~(BLACK_OO | BLACK_OOO);
  m[H8] = ALL_CASTLING & ~BLACK_OO;
  m[A8] = ALL_CASTLING & ~BLACK_OOO;
  return m;
}();

// Rook origin/destination for a castling move, derived from the king's
// destination: g1/g8 -> rook h->f, c1/c8 -> rook a->d.
void castling_rook_squares(Move m, Square& rook_from, Square& rook_to) {
  if (m.flag() == Move::KING_CASTLE) {
    rook_from = m.to() + 1;
    rook_to = m.to() - 1;
  } else {
    rook_from = m.to() - 2;
    rook_to = m.to() + 1;
  }
}

}  // namespace

Position::Position() {
  // Build the lookup tables exactly once (thread-safe static initialisation).
  static const bool tables_ready = (bitboards::init(), zobrist::init(), true);
  (void)tables_ready;
  set_fen(kStartFen);
}

void Position::clear() {
  for (auto& b : by_type_) b = 0;
  for (auto& b : by_color_) b = 0;
  for (auto& p : board_) p = NO_PIECE;
  side_ = WHITE;
  st_ = StateInfo{};
  history_.clear();
}

void Position::put_piece(Piece p, Square s) {
  const Bitboard b = square_bb(s);
  by_type_[type_of(p)] |= b;
  by_color_[color_of(p)] |= b;
  board_[s] = p;
}

void Position::remove_piece(Square s) {
  const Piece p = board_[s];
  const Bitboard b = square_bb(s);
  by_type_[type_of(p)] ^= b;
  by_color_[color_of(p)] ^= b;
  board_[s] = NO_PIECE;
}

void Position::move_piece(Square from, Square to) {
  const Piece p = board_[from];
  const Bitboard from_to = square_bb(from) | square_bb(to);
  by_type_[type_of(p)] ^= from_to;
  by_color_[color_of(p)] ^= from_to;
  board_[from] = NO_PIECE;
  board_[to] = p;
}

// FEN has six space-separated fields:
//   1. placement (rank 8 first, '/' between ranks, digits = empty squares)
//   2. side to move ("w" / "b")
//   3. castling rights ("KQkq" subset or "-")
//   4. en passant target square or "-"
//   5. halfmove clock   (optional, default 0)
//   6. fullmove number  (optional, default 1)
bool Position::set_fen(std::string_view fen, std::string* error) {
  std::istringstream in{std::string(fen)};
  std::string placement, side, castling, ep, halfmove = "0", fullmove = "1";
  if (!(in >> placement >> side >> castling >> ep)) {
    return fail(error, "FEN needs at least 4 fields");
  }
  in >> halfmove >> fullmove;

  Position p{EmptyTag{}};  // parse into a scratch copy so failures leave *this intact

  // 1. Piece placement.
  int rank = 7, file = 0;
  for (char c : placement) {
    if (c == '/') {
      if (file != 8) return fail(error, "rank " + std::to_string(rank + 1) + " is not 8 squares");
      if (--rank < 0) return fail(error, "too many ranks");
      file = 0;
    } else if (c >= '1' && c <= '8') {
      file += c - '0';
      if (file > 8) return fail(error, "rank " + std::to_string(rank + 1) + " overflows");
    } else {
      const Piece pc = piece_from_char(c);
      if (pc == NO_PIECE) return fail(error, std::string("unknown piece '") + c + "'");
      if (file > 7) return fail(error, "rank " + std::to_string(rank + 1) + " overflows");
      p.put_piece(pc, make_square(file, rank));
      ++file;
    }
  }
  if (rank != 0 || file != 8) return fail(error, "placement must describe exactly 8 ranks");

  if (popcount(p.pieces(WHITE, KING)) != 1 || popcount(p.pieces(BLACK, KING)) != 1) {
    return fail(error, "each side must have exactly one king");
  }
  if (p.pieces(PAWN) & (RANK_1_BB | RANK_8_BB)) {
    return fail(error, "pawns cannot stand on the first or last rank");
  }

  // 2. Side to move.
  if (side == "w")
    p.side_ = WHITE;
  else if (side == "b")
    p.side_ = BLACK;
  else
    return fail(error, "side to move must be 'w' or 'b'");

  // 3. Castling rights. A right is only kept if king and rook are still on
  //    their original squares, so inconsistent FENs cannot produce illegal
  //    castling moves.
  if (castling != "-") {
    for (char c : castling) {
      switch (c) {
        case 'K':
          p.st_.castling |= WHITE_OO;
          break;
        case 'Q':
          p.st_.castling |= WHITE_OOO;
          break;
        case 'k':
          p.st_.castling |= BLACK_OO;
          break;
        case 'q':
          p.st_.castling |= BLACK_OOO;
          break;
        default:
          return fail(error, std::string("bad castling character '") + c + "'");
      }
    }
  }
  if (p.piece_on(E1) != W_KING) p.st_.castling &= ~(WHITE_OO | WHITE_OOO);
  if (p.piece_on(H1) != W_ROOK) p.st_.castling &= ~WHITE_OO;
  if (p.piece_on(A1) != W_ROOK) p.st_.castling &= ~WHITE_OOO;
  if (p.piece_on(E8) != B_KING) p.st_.castling &= ~(BLACK_OO | BLACK_OOO);
  if (p.piece_on(H8) != B_ROOK) p.st_.castling &= ~BLACK_OO;
  if (p.piece_on(A8) != B_ROOK) p.st_.castling &= ~BLACK_OOO;

  // 4. En passant square: must be on rank 6 (white to move) or rank 3
  //    (black to move), with the pawn that just double-pushed in front of it.
  if (ep != "-") {
    const Square s = square_from_string(ep);
    if (s == NO_SQUARE) return fail(error, "bad en passant square '" + ep + "'");
    const int expected_rank = p.side_ == WHITE ? 5 : 2;
    const Square pawn_sq = s - pawn_push(p.side_);
    if (rank_of(s) != expected_rank || p.piece_on(pawn_sq) != make_piece(~p.side_, PAWN) ||
        !p.empty(s) || !p.empty(s + pawn_push(p.side_))) {
      return fail(error, "en passant square '" + ep + "' is inconsistent with the board");
    }
    // Like make_move, only keep it if a pawn can actually capture there, so
    // that the same position always has the same hash (see make_move).
    if (pawn_attacks(~p.side_, s) & p.pieces(p.side_, PAWN)) p.st_.ep_square = s;
  }

  // 5-6. Move counters.
  if (!parse_int(halfmove, p.st_.halfmove_clock)) return fail(error, "bad halfmove clock");
  if (!parse_int(fullmove, p.st_.fullmove_number) || p.st_.fullmove_number < 1) {
    return fail(error, "bad fullmove number");
  }

  // The side that just moved cannot have left its king in check.
  if (p.is_attacked(p.king_square(~p.side_), p.side_)) {
    return fail(error, "side not to move is in check");
  }

  p.st_.key = p.compute_key();
  *this = p;
  return true;
}

zobrist::Key Position::compute_key() const {
  zobrist::Key k = 0;
  for (Bitboard b = pieces(); b;) {
    const Square s = pop_lsb(b);
    k ^= zobrist::psq[board_[s]][s];
  }
  k ^= zobrist::castling[st_.castling];
  if (st_.ep_square != NO_SQUARE) k ^= zobrist::ep_file[file_of(st_.ep_square)];
  if (side_ == BLACK) k ^= zobrist::side;
  return k;
}

std::string Position::fen() const {
  std::string s;
  for (int r = 7; r >= 0; --r) {
    int empty_run = 0;
    for (int f = 0; f < 8; ++f) {
      const Piece p = board_[make_square(f, r)];
      if (p == NO_PIECE) {
        ++empty_run;
        continue;
      }
      if (empty_run) s += char('0' + empty_run);
      empty_run = 0;
      s += kPieceChars[p];
    }
    if (empty_run) s += char('0' + empty_run);
    if (r > 0) s += '/';
  }

  s += side_ == WHITE ? " w " : " b ";

  if (st_.castling == NO_CASTLING) s += '-';
  if (can_castle(WHITE_OO)) s += 'K';
  if (can_castle(WHITE_OOO)) s += 'Q';
  if (can_castle(BLACK_OO)) s += 'k';
  if (can_castle(BLACK_OOO)) s += 'q';

  s += ' ' + square_to_string(st_.ep_square);
  s += ' ' + std::to_string(st_.halfmove_clock);
  s += ' ' + std::to_string(st_.fullmove_number);
  return s;
}

std::string Position::pretty() const {
  std::string out;
  for (int r = 7; r >= 0; --r) {
    out += char('1' + r);
    out += ' ';
    for (int f = 0; f < 8; ++f) {
      const Piece p = board_[make_square(f, r)];
      out += p == NO_PIECE ? '.' : kPieceChars[p];
      out += ' ';
    }
    out += '\n';
  }
  out += "  a b c d e f g h\n\nFEN: " + fen() + '\n';
  return out;
}

Bitboard Position::attackers_to(Square s, Bitboard occ) const {
  // Trick: a white pawn on X attacks s exactly when a black pawn on s would
  // attack X, so we look "backwards" from s with the opposite colour's table.
  return (pawn_attacks(BLACK, s) & pieces(WHITE, PAWN)) |
         (pawn_attacks(WHITE, s) & pieces(BLACK, PAWN)) | (knight_attacks(s) & pieces(KNIGHT)) |
         (bishop_attacks(s, occ) & pieces(BISHOP, QUEEN)) |
         (rook_attacks(s, occ) & pieces(ROOK, QUEEN)) | (king_attacks(s) & pieces(KING));
}

bool Position::is_attacked(Square s, Color by) const {
  return attackers_to(s, pieces()) & pieces(by);
}

void Position::make_move(Move m) {
  history_.push_back(st_);

  const Color us = side_;
  const Color them = ~us;
  const Square from = m.from();
  const Square to = m.to();
  const Piece pc = board_[from];

  // The hash is updated alongside the board: XOR out what disappears, XOR in
  // what appears. Side to move flips on every move.
  zobrist::Key k = st_.key ^ zobrist::side;
  if (st_.ep_square != NO_SQUARE) k ^= zobrist::ep_file[file_of(st_.ep_square)];

  st_.ep_square = NO_SQUARE;
  st_.captured = NO_PIECE;
  ++st_.halfmove_clock;
  if (us == BLACK) ++st_.fullmove_number;

  // 1. Remove a captured piece. En passant captures the pawn that sits
  //    behind the destination square, not on it.
  if (m.is_capture()) {
    const Square cap_sq = m.is_en_passant() ? to - pawn_push(us) : to;
    st_.captured = board_[cap_sq];
    k ^= zobrist::psq[st_.captured][cap_sq];
    remove_piece(cap_sq);
    st_.halfmove_clock = 0;
  }

  // 2. Move the piece (and the rook, when castling).
  move_piece(from, to);
  k ^= zobrist::psq[pc][from] ^ zobrist::psq[pc][to];
  if (m.is_castle()) {
    Square rook_from, rook_to;
    castling_rook_squares(m, rook_from, rook_to);
    const Piece rook = board_[rook_from];
    move_piece(rook_from, rook_to);
    k ^= zobrist::psq[rook][rook_from] ^ zobrist::psq[rook][rook_to];
  }

  // 3. Pawn specifics: reset the 50-move clock, swap in the promoted piece,
  //    and record the en passant square after a double push.
  if (type_of(pc) == PAWN) {
    st_.halfmove_clock = 0;
    if (m.is_promotion()) {
      const Piece promoted = make_piece(us, m.promotion_type());
      remove_piece(to);
      put_piece(promoted, to);
      k ^= zobrist::psq[pc][to] ^ zobrist::psq[promoted][to];
    } else if (m.flag() == Move::DOUBLE_PUSH) {
      // Record the en passant square only if an enemy pawn can capture on
      // it. Otherwise "1.e4 e5 2.Nf3 Nf6 3.Ng1 Ng8" would not repeat the
      // position after 1...e5, because one key would include an e6 en
      // passant file and the other would not, although FIDE rules treat the
      // positions as identical.
      const Square ep = from + pawn_push(us);
      if (pawn_attacks(us, ep) & pieces(them, PAWN)) {
        st_.ep_square = ep;
        k ^= zobrist::ep_file[file_of(ep)];
      }
    }
  }

  k ^= zobrist::castling[st_.castling];
  st_.castling &= kCastlingMask[from] & kCastlingMask[to];
  k ^= zobrist::castling[st_.castling];

  st_.key = k;
  side_ = them;
}

void Position::unmake_move(Move m) {
  side_ = ~side_;
  const Color us = side_;
  const Square from = m.from();
  const Square to = m.to();

  if (m.is_promotion()) {
    remove_piece(to);
    put_piece(make_piece(us, PAWN), to);
  }

  move_piece(to, from);
  if (m.is_castle()) {
    Square rook_from, rook_to;
    castling_rook_squares(m, rook_from, rook_to);
    move_piece(rook_to, rook_from);
  }

  if (st_.captured != NO_PIECE) {
    const Square cap_sq = m.is_en_passant() ? to - pawn_push(us) : to;
    put_piece(st_.captured, cap_sq);
  }

  st_ = history_.back();
  history_.pop_back();
}

void Position::make_null_move() {
  history_.push_back(st_);

  zobrist::Key k = st_.key ^ zobrist::side;
  if (st_.ep_square != NO_SQUARE) k ^= zobrist::ep_file[file_of(st_.ep_square)];
  st_.ep_square = NO_SQUARE;
  st_.captured = NO_PIECE;
  // A position after a pass is not part of any real game, so it must not be
  // matched against earlier positions: resetting the clock stops the
  // repetition scan (and the fifty-move rule) at the null move.
  st_.halfmove_clock = 0;
  st_.key = k;
  side_ = ~side_;
}

void Position::unmake_null_move() {
  side_ = ~side_;
  st_ = history_.back();
  history_.pop_back();
}

bool Position::is_repetition(int ply_from_root) const {
  // Only positions since the last irreversible move (capture, pawn move) can
  // repeat, and only with the same side to move, so step back two plies at a
  // time. history_[size - i] holds the state from i plies ago.
  const int size = int(history_.size());
  const int limit = std::min(st_.halfmove_clock, size);
  int count = 0;
  for (int i = 4; i <= limit; i += 2) {
    if (history_[size - i].key != st_.key) continue;
    if (i < ply_from_root) return true;  // repeated inside the search tree
    if (++count == 2) return true;       // third occurrence overall
  }
  return false;
}

bool Position::has_insufficient_material() const {
  if (pieces(PAWN, ROOK) || pieces(QUEEN)) return false;
  // Only kings and at most one minor piece on the whole board.
  return popcount(pieces(KNIGHT, BISHOP)) <= 1;
}

}  // namespace nega
