#pragma once

// Core value types shared by the whole engine: colours, pieces, squares,
// castling rights and the 16-bit move encoding.

#include <cstdint>
#include <string>

namespace nega {

using Bitboard = std::uint64_t;

// ---------------------------------------------------------------------------
// Colours and pieces
// ---------------------------------------------------------------------------
enum Color : std::uint8_t { WHITE, BLACK, COLOR_NB = 2 };

constexpr Color operator~(Color c) {
  return Color(c ^ 1);
}

enum PieceType : std::uint8_t {
  PAWN,
  KNIGHT,
  BISHOP,
  ROOK,
  QUEEN,
  KING,
  PIECE_TYPE_NB = 6,
  NO_PIECE_TYPE = 6,
};

// A coloured piece: white pieces are 0..5, black pieces 6..11.
enum Piece : std::uint8_t {
  W_PAWN,
  W_KNIGHT,
  W_BISHOP,
  W_ROOK,
  W_QUEEN,
  W_KING,
  B_PAWN,
  B_KNIGHT,
  B_BISHOP,
  B_ROOK,
  B_QUEEN,
  B_KING,
  PIECE_NB = 12,
  NO_PIECE = 12,
};

constexpr Piece make_piece(Color c, PieceType pt) {
  return Piece(c * 6 + pt);
}
constexpr Color color_of(Piece p) {
  return Color(p / 6);
}
constexpr PieceType type_of(Piece p) {
  return PieceType(p % 6);
}

// ---------------------------------------------------------------------------
// Squares: little-endian rank-file mapping (a1 = 0, b1 = 1, ..., h8 = 63).
// ---------------------------------------------------------------------------
// clang-format off
enum Square : std::uint8_t {
  A1, B1, C1, D1, E1, F1, G1, H1,
  A2, B2, C2, D2, E2, F2, G2, H2,
  A3, B3, C3, D3, E3, F3, G3, H3,
  A4, B4, C4, D4, E4, F4, G4, H4,
  A5, B5, C5, D5, E5, F5, G5, H5,
  A6, B6, C6, D6, E6, F6, G6, H6,
  A7, B7, C7, D7, E7, F7, G7, H7,
  A8, B8, C8, D8, E8, F8, G8, H8,
  SQUARE_NB = 64,
  NO_SQUARE = 64,
};
// clang-format on

constexpr int file_of(Square s) {
  return s & 7;
}
constexpr int rank_of(Square s) {
  return s >> 3;
}
constexpr Square make_square(int file, int rank) {
  return Square(rank * 8 + file);
}
constexpr bool is_ok(Square s) {
  return s < SQUARE_NB;
}
constexpr Square operator+(Square s, int d) {
  return Square(int(s) + d);
}
constexpr Square operator-(Square s, int d) {
  return Square(int(s) - d);
}

// Offset of a single pawn push for the given colour.
constexpr int pawn_push(Color c) {
  return c == WHITE ? 8 : -8;
}

// Square name such as "e4"; "-" for NO_SQUARE.
std::string square_to_string(Square s);
// Parses "e4" into a square; returns NO_SQUARE on malformed input.
Square square_from_string(const std::string& s);

// ---------------------------------------------------------------------------
// Castling rights: a 4-bit set.
// ---------------------------------------------------------------------------
enum CastlingRights : std::uint8_t {
  NO_CASTLING = 0,
  WHITE_OO = 1,
  WHITE_OOO = 2,
  BLACK_OO = 4,
  BLACK_OOO = 8,
  ALL_CASTLING = 15,
  CASTLING_NB = 16,
};

// ---------------------------------------------------------------------------
// Move: 16 bits.
//   bits  0-5   from square
//   bits  6-11  to square
//   bits 12-15  flag (see Move::Flag)
// The flag layout follows the chessprogramming.org "from-to based" scheme:
// bit 2 (value 4) marks captures, bit 3 (value 8) marks promotions, and the
// low two bits of a promotion pick the piece (knight, bishop, rook, queen).
// ---------------------------------------------------------------------------
class Move {
 public:
  enum Flag : std::uint16_t {
    QUIET = 0,
    DOUBLE_PUSH = 1,
    KING_CASTLE = 2,
    QUEEN_CASTLE = 3,
    CAPTURE = 4,
    EP_CAPTURE = 5,
    PROMO_KNIGHT = 8,
    PROMO_BISHOP = 9,
    PROMO_ROOK = 10,
    PROMO_QUEEN = 11,
    PROMO_CAPTURE_KNIGHT = 12,
    PROMO_CAPTURE_BISHOP = 13,
    PROMO_CAPTURE_ROOK = 14,
    PROMO_CAPTURE_QUEEN = 15,
  };

  constexpr Move() = default;
  constexpr Move(Square from, Square to, Flag flag = QUIET)
      : data_(std::uint16_t(from | (to << 6) | (flag << 12))) {}

  static constexpr Move none() { return Move(); }
  // Rebuilds a move from raw(), e.g. out of the transposition table.
  static constexpr Move from_raw(std::uint16_t raw) {
    Move m;
    m.data_ = raw;
    return m;
  }

  constexpr Square from() const { return Square(data_ & 0x3F); }
  constexpr Square to() const { return Square((data_ >> 6) & 0x3F); }
  constexpr Flag flag() const { return Flag(data_ >> 12); }
  constexpr std::uint16_t raw() const { return data_; }

  constexpr bool is_capture() const { return flag() & CAPTURE; }
  constexpr bool is_promotion() const { return flag() & PROMO_KNIGHT; }
  constexpr bool is_castle() const { return flag() == KING_CASTLE || flag() == QUEEN_CASTLE; }
  constexpr bool is_en_passant() const { return flag() == EP_CAPTURE; }
  constexpr PieceType promotion_type() const { return PieceType(KNIGHT + (flag() & 3)); }

  constexpr bool operator==(const Move&) const = default;

  // Long algebraic notation as used by UCI: "e2e4", "e7e8q", "0000" for none.
  std::string to_uci() const;

 private:
  std::uint16_t data_ = 0;
};

static_assert(sizeof(Move) == 2, "Move must stay 16 bits");

// Fixed-capacity move list: no heap allocation during search or perft.
// 218 is the known maximum number of legal moves in any chess position.
class MoveList {
 public:
  static constexpr int kCapacity = 256;

  void push(Move m) { moves_[size_++] = m; }
  int size() const { return size_; }
  bool empty() const { return size_ == 0; }
  void clear() { size_ = 0; }
  Move operator[](int i) const { return moves_[i]; }
  Move& operator[](int i) { return moves_[i]; }
  const Move* begin() const { return moves_; }
  const Move* end() const { return moves_ + size_; }
  bool contains(Move m) const;

 private:
  Move moves_[kCapacity];
  int size_ = 0;
};

}  // namespace nega
