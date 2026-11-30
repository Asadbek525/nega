#pragma once

// Bitboard helpers and precomputed attack tables.
//
// Leaper pieces (pawn, knight, king) use plain 64-entry lookup tables.
// Slider pieces (bishop, rook, queen) use "fancy" magic bitboards: the
// relevant blockers on a square's rays are hashed by a multiply-and-shift
// into a per-square table of precomputed attack sets.

#include <bit>
#include <cassert>
#include <string>

#include "types.hpp"

namespace nega {

constexpr Bitboard FILE_A_BB = 0x0101010101010101ULL;
constexpr Bitboard FILE_H_BB = FILE_A_BB << 7;
constexpr Bitboard RANK_1_BB = 0xFFULL;
constexpr Bitboard RANK_8_BB = RANK_1_BB << 56;

constexpr Bitboard file_bb(int file) {
  return FILE_A_BB << file;
}
constexpr Bitboard rank_bb(int rank) {
  return RANK_1_BB << (8 * rank);
}
constexpr Bitboard square_bb(Square s) {
  return 1ULL << s;
}

constexpr int popcount(Bitboard b) {
  return std::popcount(b);
}

// Index of the least significant set bit. b must be non-zero.
constexpr Square lsb(Bitboard b) {
  assert(b);
  return Square(std::countr_zero(b));
}

// Returns the least significant square and clears it from b.
constexpr Square pop_lsb(Bitboard& b) {
  const Square s = lsb(b);
  b &= b - 1;
  return s;
}

constexpr bool more_than_one(Bitboard b) {
  return b & (b - 1);
}

// One-step shifts with wrap-around masking ("north" = towards rank 8).
constexpr Bitboard shift_north(Bitboard b) {
  return b << 8;
}
constexpr Bitboard shift_south(Bitboard b) {
  return b >> 8;
}
constexpr Bitboard shift_east(Bitboard b) {
  return (b & ~FILE_H_BB) << 1;
}
constexpr Bitboard shift_west(Bitboard b) {
  return (b & ~FILE_A_BB) >> 1;
}

// Pushes a set of pawns one rank forward from the given side's point of view.
constexpr Bitboard pawn_push_bb(Bitboard b, Color c) {
  return c == WHITE ? shift_north(b) : shift_south(b);
}

// ---------------------------------------------------------------------------
// Attack tables. bitboards::init() must be called once before use.
// ---------------------------------------------------------------------------
namespace bitboards {

void init();

// 8x8 ASCII diagram of a bitboard, rank 8 at the top. Debugging aid.
std::string pretty(Bitboard b);

}  // namespace bitboards

struct Magic {
  Bitboard mask = 0;            // relevant blocker squares (rays without edges)
  Bitboard magic = 0;           // multiplier that hashes blockers without collisions
  Bitboard* attacks = nullptr;  // slice of the shared attack table
  unsigned shift = 0;           // 64 - popcount(mask)

  unsigned index(Bitboard occupied) const { return unsigned(((occupied & mask) * magic) >> shift); }
};

namespace detail {
extern Bitboard pawn_attacks[COLOR_NB][SQUARE_NB];
extern Bitboard knight_attacks[SQUARE_NB];
extern Bitboard king_attacks[SQUARE_NB];
extern Magic bishop_magics[SQUARE_NB];
extern Magic rook_magics[SQUARE_NB];
}  // namespace detail

// Squares attacked by a pawn of colour c standing on s.
inline Bitboard pawn_attacks(Color c, Square s) {
  return detail::pawn_attacks[c][s];
}
inline Bitboard knight_attacks(Square s) {
  return detail::knight_attacks[s];
}
inline Bitboard king_attacks(Square s) {
  return detail::king_attacks[s];
}

inline Bitboard bishop_attacks(Square s, Bitboard occupied) {
  const Magic& m = detail::bishop_magics[s];
  return m.attacks[m.index(occupied)];
}

inline Bitboard rook_attacks(Square s, Bitboard occupied) {
  const Magic& m = detail::rook_magics[s];
  return m.attacks[m.index(occupied)];
}

inline Bitboard queen_attacks(Square s, Bitboard occupied) {
  return bishop_attacks(s, occupied) | rook_attacks(s, occupied);
}

// Attacks of a non-pawn piece type from s, given the board occupancy.
inline Bitboard attacks_bb(PieceType pt, Square s, Bitboard occupied) {
  switch (pt) {
    case KNIGHT:
      return knight_attacks(s);
    case BISHOP:
      return bishop_attacks(s, occupied);
    case ROOK:
      return rook_attacks(s, occupied);
    case QUEEN:
      return queen_attacks(s, occupied);
    case KING:
      return king_attacks(s);
    default:
      assert(false);
      return 0;
  }
}

// Slow ray-walking reference implementation. Used to build the magic tables
// and by tests to validate them; never called in the hot path.
Bitboard sliding_attacks_slow(PieceType pt, Square s, Bitboard occupied);

}  // namespace nega
