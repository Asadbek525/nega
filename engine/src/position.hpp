#pragma once

// The board: piece placement plus all game state needed to generate moves.
//
// Representation (see README "Board representation"):
//   - by_type_[6]  one bitboard per piece type, both colours together
//   - by_color_[2] all white / all black pieces
//   - board_[64]   mailbox: which piece stands on each square (fast lookup)
// "White knights" is therefore by_type_[KNIGHT] & by_color_[WHITE].

#include <string>
#include <string_view>
#include <vector>

#include "bitboard.hpp"
#include "types.hpp"
#include "zobrist.hpp"

namespace nega {

// State that cannot be recomputed when a move is taken back. A copy is
// pushed on every make_move and popped on unmake_move.
struct StateInfo {
  std::uint8_t castling = NO_CASTLING;
  Square ep_square = NO_SQUARE;  // square *behind* a pawn that just moved two
  int halfmove_clock = 0;        // plies since last capture or pawn move
  int fullmove_number = 1;
  Piece captured = NO_PIECE;  // piece taken by the move that led here
  zobrist::Key key = 0;       // incrementally updated Zobrist hash
};

class Position {
 public:
  static constexpr std::string_view kStartFen =
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

  Position();  // the standard starting position

  // Parses a FEN string. On failure returns false, leaves the position
  // unchanged and, if `error` is given, describes the problem.
  bool set_fen(std::string_view fen, std::string* error = nullptr);
  std::string fen() const;

  // ASCII diagram plus FEN, for debugging.
  std::string pretty() const;

  // --- Board queries --------------------------------------------------------
  Piece piece_on(Square s) const { return board_[s]; }
  bool empty(Square s) const { return board_[s] == NO_PIECE; }
  Bitboard pieces() const { return by_color_[WHITE] | by_color_[BLACK]; }
  Bitboard pieces(Color c) const { return by_color_[c]; }
  Bitboard pieces(PieceType pt) const { return by_type_[pt]; }
  Bitboard pieces(Color c, PieceType pt) const { return by_color_[c] & by_type_[pt]; }
  Bitboard pieces(PieceType a, PieceType b) const { return by_type_[a] | by_type_[b]; }
  Square king_square(Color c) const { return lsb(pieces(c, KING)); }

  Color side_to_move() const { return side_; }
  std::uint8_t castling_rights() const { return st_.castling; }
  bool can_castle(CastlingRights cr) const { return st_.castling & cr; }
  Square ep_square() const { return st_.ep_square; }
  int halfmove_clock() const { return st_.halfmove_clock; }
  int fullmove_number() const { return st_.fullmove_number; }

  // Zobrist hash, updated incrementally by make_move.
  zobrist::Key key() const { return st_.key; }
  // Hash recomputed from scratch; used on FEN load and to verify key().
  zobrist::Key compute_key() const;

  // --- Attacks --------------------------------------------------------------
  // All pieces (of both colours) attacking square s, given occupancy occ.
  Bitboard attackers_to(Square s, Bitboard occ) const;
  bool is_attacked(Square s, Color by) const;
  bool in_check() const { return is_attacked(king_square(side_), ~side_); }

  // --- Making moves ---------------------------------------------------------
  // Plays a pseudo-legal move. The caller is responsible for legality (see
  // movegen); after the move, the side that moved may be left in check.
  void make_move(Move m);
  // Takes back the last move made with make_move. `m` must be that move.
  void unmake_move(Move m);
  // "Passes": only the side to move changes. Never legal in chess, but the
  // search uses it to ask "is my position so good that I could even skip a
  // move?" (null-move pruning). Not allowed while in check.
  void make_null_move();
  void unmake_null_move();
  // Number of moves that can currently be taken back.
  int ply() const { return int(history_.size()); }

  // --- Draw detection -------------------------------------------------------
  // True if the current position occurred before. `ply_from_root` is how many
  // moves the search has played since its root position: a single repetition
  // inside the search tree is scored as a draw (the side to move could repeat
  // again), while positions from the game before the root must have occurred
  // twice already, i.e. this would be a genuine threefold repetition.
  bool is_repetition(int ply_from_root) const;
  // 100 plies without a capture or pawn move. Note that checkmate on the
  // 100th ply takes precedence; the search handles that case.
  bool is_fifty_move_draw() const { return st_.halfmove_clock >= 100; }
  // Neither side can possibly deliver mate: K v K, K+minor v K.
  bool has_insufficient_material() const;
  // True if `c` has a knight, bishop, rook or queen.
  bool has_non_pawn_material(Color c) const {
    return pieces(c) & ~(by_type_[PAWN] | by_type_[KING]);
  }

 private:
  struct EmptyTag {};
  explicit Position(EmptyTag) { clear(); }

  void clear();
  void put_piece(Piece p, Square s);
  void remove_piece(Square s);
  void move_piece(Square from, Square to);

  Bitboard by_type_[PIECE_TYPE_NB] = {};
  Bitboard by_color_[COLOR_NB] = {};
  Piece board_[SQUARE_NB];
  Color side_ = WHITE;
  StateInfo st_;
  std::vector<StateInfo> history_;
};

}  // namespace nega
