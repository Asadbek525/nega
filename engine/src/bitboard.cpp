#include "bitboard.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "prng.hpp"

namespace nega {

namespace detail {
Bitboard pawn_attacks[COLOR_NB][SQUARE_NB];
Bitboard knight_attacks[SQUARE_NB];
Bitboard king_attacks[SQUARE_NB];
Magic bishop_magics[SQUARE_NB];
Magic rook_magics[SQUARE_NB];
}  // namespace detail

namespace {

// Sizes are the sum over all squares of 2^(relevant blocker bits).
Bitboard rook_table[0x19000];   // 102,400 entries
Bitboard bishop_table[0x1480];  // 5,248 entries

// Bitboard of `to` if it is on the board and at most `max_dist` king steps
// away from `from` (guards against wrap-around between the a- and h-files).
Bitboard safe_destination(Square from, int delta, int max_dist = 2) {
  const int to = int(from) + delta;
  if (to < 0 || to > 63) return 0;
  const int df = std::abs(file_of(Square(to)) - file_of(from));
  const int dr = std::abs(rank_of(Square(to)) - rank_of(from));
  return std::max(df, dr) <= max_dist ? square_bb(Square(to)) : 0;
}

void init_leapers() {
  constexpr int kKnight[] = {-17, -15, -10, -6, 6, 10, 15, 17};
  constexpr int kKing[] = {-9, -8, -7, -1, 1, 7, 8, 9};

  for (int i = 0; i < 64; ++i) {
    const Square s = Square(i);
    detail::knight_attacks[s] = 0;
    detail::king_attacks[s] = 0;
    for (int d : kKnight) detail::knight_attacks[s] |= safe_destination(s, d, 2);
    for (int d : kKing) detail::king_attacks[s] |= safe_destination(s, d, 1);

    const Bitboard b = square_bb(s);
    detail::pawn_attacks[WHITE][s] = shift_north(shift_east(b) | shift_west(b));
    detail::pawn_attacks[BLACK][s] = shift_south(shift_east(b) | shift_west(b));
  }
}

// Finds a magic number for every square of one slider type, filling `table`.
// For each square: enumerate every subset of the relevant-blocker mask
// (Carry-Rippler trick), compute its true attack set, then try random sparse
// multipliers until one maps every subset to a slot without a destructive
// collision (two subsets may share a slot only if their attacks are equal).
void init_magics(PieceType pt, Bitboard* table, Magic* magics) {
  static std::array<Bitboard, 4096> occupancy;
  static std::array<Bitboard, 4096> reference;
  static std::array<int, 4096> epoch;  // which attempt last wrote each slot
  epoch.fill(0);
  int attempt = 0;
  PRNG rng(0x4E454741ULL);  // "NEGA"

  for (int i = 0; i < 64; ++i) {
    const Square s = Square(i);
    Magic& m = magics[s];

    // Board edges are never relevant blockers: a piece on the edge cannot
    // stop the ray from reaching it anyway.
    const Bitboard edges = ((RANK_1_BB | RANK_8_BB) & ~rank_bb(rank_of(s))) |
                           ((FILE_A_BB | FILE_H_BB) & ~file_bb(file_of(s)));
    m.mask = sliding_attacks_slow(pt, s, 0) & ~edges;
    m.shift = unsigned(64 - popcount(m.mask));
    m.attacks = (i == 0) ? table : magics[i - 1].attacks + (1u << (64 - magics[i - 1].shift));

    int size = 0;
    Bitboard b = 0;
    do {
      occupancy[size] = b;
      reference[size] = sliding_attacks_slow(pt, s, b);
      ++size;
      b = (b - m.mask) & m.mask;
    } while (b);

    for (int k = 0; k < size;) {
      // Reject candidates that leave the top byte too empty: they cannot
      // spread the blocker bits across the index range.
      do {
        m.magic = rng.sparse();
      } while (popcount((m.magic * m.mask) >> 56) < 6);

      ++attempt;
      for (k = 0; k < size; ++k) {
        const unsigned idx = m.index(occupancy[k]);
        if (epoch[idx] < attempt) {
          epoch[idx] = attempt;
          m.attacks[idx] = reference[k];
        } else if (m.attacks[idx] != reference[k]) {
          break;  // destructive collision, try another magic
        }
      }
    }
  }
}

}  // namespace

Bitboard sliding_attacks_slow(PieceType pt, Square s, Bitboard occupied) {
  constexpr int kRookDirs[4][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}};
  constexpr int kBishopDirs[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  const auto& dirs = (pt == ROOK) ? kRookDirs : kBishopDirs;

  Bitboard attacks = 0;
  for (const auto& d : dirs) {
    int f = file_of(s) + d[0];
    int r = rank_of(s) + d[1];
    while (f >= 0 && f <= 7 && r >= 0 && r <= 7) {
      const Bitboard b = square_bb(make_square(f, r));
      attacks |= b;
      if (occupied & b) break;  // the blocker itself is attacked, then stop
      f += d[0];
      r += d[1];
    }
  }
  return attacks;
}

namespace bitboards {

void init() {
  static bool initialised = false;
  if (initialised) return;
  init_leapers();
  init_magics(ROOK, rook_table, detail::rook_magics);
  init_magics(BISHOP, bishop_table, detail::bishop_magics);
  initialised = true;
}

std::string pretty(Bitboard b) {
  std::string out;
  for (int r = 7; r >= 0; --r) {
    out += char('1' + r);
    out += ' ';
    for (int f = 0; f < 8; ++f) {
      out += (b & square_bb(make_square(f, r))) ? 'X' : '.';
      out += ' ';
    }
    out += '\n';
  }
  out += "  a b c d e f g h\n";
  return out;
}

}  // namespace bitboards

}  // namespace nega
