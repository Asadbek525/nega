#pragma once

// Search: negamax alpha-beta inside an iterative-deepening loop.
//
// Negamax: a position's score is always from the point of view of the side
// to move, so "my best score" is the maximum over my moves of "minus my
// opponent's best score". One function serves both colours.
//
// Alpha-beta: (alpha, beta) is the window of scores that can still change
// the result. Once a move scores >= beta the opponent would never allow this
// position, so the remaining moves are skipped (a "beta cutoff").
//
// Iterative deepening: search depth 1, then 2, 3, ... until a limit is hit.
// The last completed iteration provides the move to play.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <vector>

#include "eval.hpp"
#include "movepick.hpp"
#include "position.hpp"
#include "timeman.hpp"
#include "tt.hpp"
#include "types.hpp"

namespace nega {

inline constexpr int kMaxPly = 128;

inline constexpr Score kInfinite = 32000;
// Score of delivering mate right now; a mate found n plies from the root
// scores kMateScore - n, so shorter mates are preferred.
inline constexpr Score kMateScore = 31000;
// Any |score| at or above this is a mate score.
inline constexpr Score kMateBound = kMateScore - kMaxPly;
inline constexpr Score kDrawScore = 0;

inline bool is_mate_score(Score s) {
  return std::abs(s) >= kMateBound;
}

// Converts a mate score into full moves, as UCI "score mate <n>" expects:
// positive if the side to move mates, negative if it gets mated.
inline int mate_in_moves(Score s) {
  return s > 0 ? (kMateScore - s + 1) / 2 : -(kMateScore + s) / 2;
}

// Mate scores are relative to the root ("mate in n plies from the root"),
// but a TT entry can be reached at any ply. Stored mate scores are therefore
// converted to "mate in n plies from this node" and back on retrieval;
// without this the engine misreports mate distances and can fail to mate.
inline Score score_to_tt(Score s, int ply) {
  return s >= kMateBound ? s + ply : s <= -kMateBound ? s - ply : s;
}
inline Score score_from_tt(Score s, int ply) {
  return s >= kMateBound ? s - ply : s <= -kMateBound ? s + ply : s;
}

struct SearchLimits {
  int depth = kMaxPly - 1;  // maximum iteration depth
  std::uint64_t nodes = 0;  // 0 = no node limit
  ClockState clock;         // wtime/btime/winc/binc/movestogo/movetime
  std::int64_t move_overhead_ms = 30;
  // Search until stopped externally ("go infinite"): no time limit, and do
  // not stop early on a proven mate.
  bool infinite = false;
  // Pondering ("go ponder"): the position is the one expected after the
  // opponent's most likely reply, searched on the opponent's time. While
  // this flag is true the search behaves like an infinite one; when the
  // caller clears it ("ponderhit": the opponent did play that move) the
  // clock limits apply, counted from the start of the search, so time
  // already spent pondering is time saved. Owned by the caller; may be null.
  const std::atomic<bool>* pondering = nullptr;
};

// Sent after every completed iteration (becomes a UCI "info" line).
struct SearchReport {
  int depth = 0;
  int seldepth = 0;
  Score score = 0;
  std::uint64_t nodes = 0;
  std::int64_t time_ms = 0;
  std::vector<Move> pv;
  int hashfull = 0;  // permille
};

struct SearchResult {
  Move best = Move::none();
  Score score = 0;
  int depth = 0;
  std::uint64_t nodes = 0;
  std::vector<Move> pv;
};

class Search {
 public:
  using Reporter = std::function<void(const SearchReport&)>;

  static constexpr int kMaxThreads = 64;

  Search();
  ~Search();
  Search(const Search&) = delete;
  Search& operator=(const Search&) = delete;

  // Searches `pos` (copied) until a limit is reached or `stop_signal`
  // becomes true. The signal is owned by the caller (the UCI thread sets it
  // on "stop"), so a stop that arrives before the search has even started
  // is never lost.
  SearchResult run(const Position& pos, const SearchLimits& limits, const Reporter& report = {},
                   const std::atomic<bool>* stop_signal = nullptr);

  // UCI "setoption name Hash" and "ucinewgame".
  void set_hash_size(std::size_t mb) { tt_.resize(mb); }
  void clear();

  // UCI "setoption name Threads". With more than one thread the search is
  // a "lazy SMP" search: every extra thread runs the same iterative
  // deepening on the same position, and the only thing the threads share
  // is the transposition table. They do not split the work explicitly;
  // through the table each one profits from what the others have already
  // found, and since no two of them visit the tree in quite the same order
  // they end up covering more of it. Always 1 in the WebAssembly build.
  void set_threads(int threads);
  int threads() const { return 1 + int(helpers_.size()); }

  const TranspositionTable& tt() const { return tt_; }

 private:
  // `allow_null` is false right after a null move: two passes in a row
  // would just return to the same position at a lower depth.
  Score negamax(int depth, int ply, Score alpha, Score beta, bool allow_null = true);
  Score quiescence(int ply, Score alpha, Score beta);
  bool has_legal_move();
  bool is_draw(int ply, bool in_check);
  void check_limits();
  bool pondering() const;
  void update_pv(int ply, Move m);

  // A helper thread's searcher: shares the main searcher's table.
  explicit Search(TranspositionTable& shared);

  // One thread's iterative-deepening loop.
  SearchResult iterate(const Position& pos, const SearchLimits& limits, const Reporter& report,
                       const std::atomic<bool>* stop_signal);
  // Nodes searched by this thread and its helpers.
  std::uint64_t total_nodes() const;

  // The main searcher owns the table; helpers hold a reference to it.
  std::unique_ptr<TranspositionTable> owned_tt_;
  TranspositionTable& tt_;
  // Helper searchers, one per extra thread (main searcher only). The main
  // searcher sets `stop_helpers_` once its own search is over.
  std::vector<std::unique_ptr<Search>> helpers_;
  std::atomic<bool> stop_helpers_{false};
  int first_depth_ = 1;  // helpers start at different depths

  Position pos_;
  SearchLimits limits_;
  const std::atomic<bool>* stop_signal_ = nullptr;
  bool stop_ = false;
  TimeBudget budget_;
  std::chrono::steady_clock::time_point start_;
  // Written by this thread only; atomic because the main thread reads the
  // helpers' counts while they search, to report the total.
  std::atomic<std::uint64_t> nodes_{0};
  int seldepth_ = 0;
  int root_depth_ = 0;  // depth of the current iteration
  // The move left out of a singular search at each ply (usually none).
  Move excluded_[kMaxPly] = {};
  // Static evaluation of the node at each ply of the current line
  // (-kInfinite where the side to move is in check).
  Score static_eval_[kMaxPly] = {};

  // Move-ordering state (see movepick.hpp).
  Move killers_[kMaxPly][2] = {};
  HistoryTable history_;
  ContinuationHistory continuation_history_;
  // continuation_[ply + 2] is the table for the move played at `ply`, or
  // null after a null move. The offset keeps "two plies ago" in bounds at
  // the root, where both entries are null.
  PieceToHistory* continuation_[kMaxPly + 2] = {};
  void update_quiet_stats(int ply, Move m, int bonus);

  // Triangular principal-variation table: pv_[ply] holds the best line found
  // from `ply` onwards, built bottom-up as scores improve.
  Move pv_[kMaxPly][kMaxPly] = {};
  int pv_length_[kMaxPly] = {};
};

}  // namespace nega
