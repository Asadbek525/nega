#include "search.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#ifndef __EMSCRIPTEN__
#include <thread>
#endif

#include "movegen.hpp"
#include "movepick.hpp"
#include "see.hpp"

namespace nega {

namespace {

using Clock = std::chrono::steady_clock;

// Null-move pruning: minimum remaining depth, and how much shallower the
// search after the pass is (kNullBaseReduction + depth / kNullDepthDivisor).
constexpr int kNullMinDepth = 3;
constexpr int kNullBaseReduction = 3;
constexpr int kNullDepthDivisor = 4;
// ...plus one more ply for every kNullEvalDivisor centipawns the static
// evaluation is above beta, up to kNullEvalMax plies.
constexpr int kNullEvalDivisor = 200;
constexpr int kNullEvalMax = 3;

// Reverse futility pruning: up to this remaining depth, a static evaluation
// this many centipawns per ply above beta ends the node.
constexpr int kRfpMaxDepth = 6;
constexpr int kRfpMargin = 80;

// Futility pruning: up to this remaining depth, quiet moves are skipped if
// the static evaluation is further below alpha than the margin.
constexpr int kFutilityMaxDepth = 6;
constexpr int kFutilityBase = 100;
constexpr int kFutilityMargin = 90;

// Late-move pruning: up to this remaining depth, only the first
// kLmpBase + depth^2 moves are searched.
constexpr int kLmpMaxDepth = 4;
constexpr int kLmpBase = 4;

// Aspiration windows: from this depth on, the root is searched with a
// window of +-kAspirationDelta around the previous iteration's score.
constexpr int kAspirationMinDepth = 5;
constexpr int kAspirationDelta = 25;
// Once the window has been widened beyond this, search without one.
constexpr int kAspirationGiveUp = 1000;

// SEE pruning: up to this remaining depth, moves that lose more than the
// margin (centipawns per remaining ply) in the exchange are skipped.
constexpr int kSeePruneMaxDepth = 6;
constexpr int kSeeQuietMargin = 50;
constexpr int kSeeNoisyMargin = 90;

// Singular extensions: minimum remaining depth, how much shallower the TT
// entry may be, and the margin (centipawns per remaining ply) by which every
// other move must fall short of the TT move's score.
constexpr int kSingularMinDepth = 8;
constexpr int kSingularTTDepthSlack = 3;
constexpr int kSingularMargin = 2;

// Internal iterative reduction: from this remaining depth on, a node
// without a transposition-table move is searched one ply shallower.
constexpr int kIirMinDepth = 4;

// Late-move reductions: minimum remaining depth, and how many moves are
// always searched at full depth first.
constexpr int kLmrMinDepth = 3;
constexpr int kLmrFullDepthMoves = 3;
// One ply less (more) reduction per this much positive (negative) history.
constexpr int kLmrHistoryDivisor = 6000;

// Reduction in plies for the n-th move at a given remaining depth. It grows
// with both: the later a move comes in a well-ordered list the less likely
// it is to matter, and at high depth there is more to save.
using LmrTable = std::array<std::array<std::int8_t, 64>, 64>;
const LmrTable kLmrTable = [] {
  LmrTable t{};
  for (int depth = 1; depth < 64; ++depth) {
    for (int n = 1; n < 64; ++n) {
      t[depth][n] = std::int8_t(0.75 + std::log(depth) * std::log(n) / 2.25);
    }
  }
  return t;
}();

int lmr_reduction(int depth, int move_number) {
  return kLmrTable[std::min(depth, 63)][std::min(move_number, 63)];
}

std::int64_t elapsed_ms(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

}  // namespace

Search::Search() : owned_tt_(std::make_unique<TranspositionTable>()), tt_(*owned_tt_) {}

Search::Search(TranspositionTable& shared) : tt_(shared) {}

Search::~Search() = default;

void Search::clear() {
  if (owned_tt_) tt_.clear();
  history_.clear();
  continuation_history_.clear();
  for (auto& helper : helpers_) helper->clear();
}

void Search::set_threads(int threads) {
#ifdef __EMSCRIPTEN__
  threads = 1;  // the WebAssembly build has no threads
#endif
  const std::size_t wanted = std::size_t(std::clamp(threads, 1, kMaxThreads)) - 1;
  while (helpers_.size() > wanted) helpers_.pop_back();
  while (helpers_.size() < wanted) {
    helpers_.emplace_back(new Search(tt_));
    // Odd and even helpers start one ply apart, so that from the first
    // iteration on the threads are not all doing exactly the same work.
    helpers_.back()->first_depth_ = 1 + int(helpers_.size() % 2);
  }
}

std::uint64_t Search::total_nodes() const {
  std::uint64_t total = nodes_.load(std::memory_order_relaxed);
  for (const auto& helper : helpers_) total += helper->total_nodes();
  return total;
}

SearchResult Search::run(const Position& pos, const SearchLimits& limits, const Reporter& report,
                         const std::atomic<bool>* stop_signal) {
  tt_.new_search();

#ifndef __EMSCRIPTEN__
  // Helpers search without limits of their own until the main thread is
  // done; only the main thread watches the clock and reports.
  stop_helpers_.store(false);
  SearchLimits helper_limits;
  helper_limits.infinite = true;
  std::vector<std::thread> threads;
  threads.reserve(helpers_.size());
  for (auto& helper : helpers_) {
    threads.emplace_back([this, &pos, &helper_limits, h = helper.get()] {
      h->iterate(pos, helper_limits, {}, &stop_helpers_);
    });
  }
#endif

  SearchResult result = iterate(pos, limits, report, stop_signal);

#ifndef __EMSCRIPTEN__
  stop_helpers_.store(true);
  for (auto& t : threads) t.join();
#endif
  result.nodes = total_nodes();
  return result;
}

SearchResult Search::iterate(const Position& pos, const SearchLimits& limits,
                             const Reporter& report, const std::atomic<bool>* stop_signal) {
  start_ = Clock::now();
  pos_ = pos;
  limits_ = limits;
  stop_signal_ = stop_signal;
  stop_ = false;
  budget_ = limits.infinite
                ? TimeBudget{}
                : compute_time_budget(limits.clock, pos.side_to_move(), limits.move_overhead_ms);
  nodes_.store(0, std::memory_order_relaxed);
  history_.age();
  for (auto& k : killers_) k[0] = k[1] = Move::none();

  SearchResult result;

  // Always have a move to play, even if the very first iteration is
  // interrupted: any legal move beats an illegal "0000".
  {
    MoveList legal;
    generate_legal(pos_, legal);
    if (legal.size() == 0) return result;  // checkmate or stalemate at the root
    result.best = *legal.begin();
  }

  Score score = 0;
  int stable_iterations = 0;  // for how many iterations the best move has not changed
  for (int depth = first_depth_; depth <= limits_.depth; ++depth) {
    seldepth_ = 0;
    root_depth_ = depth;

    // Aspiration windows. The score rarely changes much from one iteration
    // to the next, so instead of (-inf, +inf) the root is searched with a
    // narrow window around the previous score: more cutoffs, fewer nodes.
    // If the true score lies outside ("fail low" / "fail high") the result
    // is only a bound, and the search is repeated with that side of the
    // window pushed out, further each time.
    Score alpha = -kInfinite;
    Score beta = kInfinite;
    int delta = kAspirationDelta;
    if (depth >= kAspirationMinDepth && !is_mate_score(score)) {
      alpha = score - delta;
      beta = score + delta;
    }
    while (true) {
      score = negamax(depth, 0, alpha, beta);
      if (stop_) break;
      if (score <= alpha) {
        // Pull beta in as well: the fail low makes a fail high unlikely.
        beta = (alpha + beta) / 2;
        alpha = std::max(score - delta, -kInfinite);
      } else if (score >= beta) {
        beta = std::min(score + delta, kInfinite);
      } else {
        break;
      }
      delta *= 2;
      if (delta > kAspirationGiveUp) {
        alpha = -kInfinite;
        beta = kInfinite;
      }
    }

    // An interrupted iteration's result is unreliable: its remaining moves
    // were never searched. Keep the last completed iteration instead.
    if (stop_) break;

    stable_iterations = pv_[0][0] == result.best ? stable_iterations + 1 : 0;
    result.best = pv_[0][0];
    result.score = score;
    result.depth = depth;
    result.pv.assign(pv_[0], pv_[0] + pv_length_[0]);

    if (report) {
      report(
          {depth, seldepth_, score, total_nodes(), elapsed_ms(start_), result.pv, tt_.hashfull()});
    }

    if (limits_.infinite || pondering()) continue;

    // A mate within the searched depth is proven: deeper search cannot find
    // anything better (a shorter mate would already have been found).
    if (is_mate_score(score) && kMateScore - std::abs(score) <= depth) break;

    // Soft time limit: the next iteration would most likely not finish.
    // Think longer while the best move is still changing, shorter once it
    // has settled.
    if (budget_.limited() &&
        elapsed_ms(start_) >= budget_.soft_ms * stability_percent(stable_iterations) / 200) {
      break;
    }
  }

  result.nodes = nodes_.load(std::memory_order_relaxed);
  return result;
}

Score Search::negamax(int depth, int ply, Score alpha, Score beta, bool allow_null) {
  pv_length_[ply] = 0;

  const std::uint64_t nodes = nodes_.load(std::memory_order_relaxed);
  if ((nodes & 2047) == 0) check_limits();
  if (stop_) return 0;

  nodes_.store(nodes + 1, std::memory_order_relaxed);
  if (ply > seldepth_) seldepth_ = ply;

  // Check extension: a check leaves only a handful of replies, so looking
  // one ply deeper is cheap, and it is exactly in these forcing lines that
  // tactics hide. It also means the search never drops into quiescence
  // while in check.
  const bool in_check = pos_.in_check();
  if (in_check) ++depth;

  // Quiescence does its own draw detection.
  if (depth <= 0) return quiescence(ply, alpha, beta);

  if (is_draw(ply, in_check)) return kDrawScore;
  if (ply >= kMaxPly - 1) return evaluate(pos_);

  // A "PV node" is searched with an open window: its exact score is wanted.
  // Everywhere else the window is (alpha, alpha + 1) and the only question
  // is "above or below?" (see the move loop), which allows pruning that
  // would be too risky on the principal variation itself.
  const bool pv_node = beta - alpha > 1;

  // Transposition table lookup. A stored result from an equal or deeper
  // search can end this node right away, if its bound allows: an exact
  // score always, a lower bound only if it already reaches beta, an upper
  // bound only if it cannot reach alpha. Not at PV nodes (which include the
  // root), where we need a move and a full line, not just a score.
  //
  // In a singular search (see the move loop) one move is excluded: the
  // result says nothing about the position as a whole, so the table is
  // neither consulted nor written.
  const Move excluded = excluded_[ply];
  const bool singular_search = excluded != Move::none();
  Move tt_move = Move::none();
  Score tt_score = 0;
  int tt_depth = -1;
  Bound tt_bound = Bound::NONE;
  if (const auto e = singular_search ? std::nullopt : tt_.probe(pos_.key())) {
    tt_move = e->move;
    tt_score = score_from_tt(e->score, ply);
    tt_depth = e->depth;
    tt_bound = e->bound;
    if (!pv_node && tt_depth >= depth) {
      if (tt_bound == Bound::EXACT || (tt_bound == Bound::LOWER && tt_score >= beta) ||
          (tt_bound == Bound::UPPER && tt_score <= alpha)) {
        return tt_score;
      }
    }
  }

  // Internal iterative reduction. No TT move means this position has not
  // been searched before (or never produced a good move), so the move
  // ordering here is poor and a deep search would be expensive. Search it
  // one ply shallower: that fills in the TT move for the next iteration.
  if (depth >= kIirMinDepth && tt_move == Move::none() && !singular_search) --depth;

  const Color us = pos_.side_to_move();

  // The static evaluation steers the pruning decisions below. In check it
  // means little (the check has to be answered first), so nothing is
  // pruned on its account there.
  const Score static_eval = in_check ? -kInfinite : evaluate(pos_);
  const bool can_prune = !pv_node && !in_check && !is_mate_score(beta);

  // "Improving": our position looks better than it did two plies ago, the
  // last time we were to move. Then the moves we have been playing are
  // working and less is pruned; if it is getting worse, this line is
  // probably heading nowhere and more can go.
  static_eval_[ply] = static_eval;
  const bool improving = !in_check && ply >= 2 && static_eval > static_eval_[ply - 2];

  // Reverse futility pruning: near the leaves, if the position is already
  // so far above beta that losing `margin` per remaining ply would not
  // bring it back down, assume the opponent will avoid it and stop here.
  if (can_prune && !singular_search && depth <= kRfpMaxDepth &&
      static_eval - kRfpMargin * (depth - int(improving)) >= beta) {
    return static_eval;
  }

  // Null-move pruning. Give the opponent a free move and search the result
  // at reduced depth: if we are still at or above beta, the real position
  // (where we do get to move) is almost certainly above beta too, and this
  // whole subtree is cut off after a fraction of the work.
  //
  // "Almost": in zugzwang every move makes things worse and passing would
  // be best, so the assumption fails. Zugzwang is practically confined to
  // endgames without pieces, hence the non-pawn-material condition. The
  // static evaluation test skips positions where a pass has no chance of
  // staying above beta anyway.
  if (can_prune && !singular_search && allow_null && depth >= kNullMinDepth &&
      static_eval >= beta && pos_.has_non_pawn_material(us)) {
    const int reduction = kNullBaseReduction + depth / kNullDepthDivisor +
                          std::min((static_eval - beta) / kNullEvalDivisor, kNullEvalMax);
    continuation_[ply + 2] = nullptr;
    pos_.make_null_move();
    const Score score = -negamax(depth - 1 - reduction, ply + 1, -beta, -beta + 1, false);
    pos_.unmake_null_move();
    if (stop_) return 0;
    // A mate score found with a pass is not a real mate: return a bound.
    if (score >= beta) return is_mate_score(score) ? beta : score;
  }

  MoveList moves;
  generate_pseudo_legal(pos_, moves);
  // The moves played one and two plies ago (continuation_[ply + 1] and
  // continuation_[ply]) select the continuation-history tables.
  const PieceToHistory* const continuations[2] = {continuation_[ply + 1], continuation_[ply]};
  MovePicker picker(pos_, moves, tt_move, killers_[ply], &history_, continuations);

  const Score original_alpha = alpha;
  Score best = -kInfinite;
  Move best_move = Move::none();
  int legal_moves = 0;
  // Quiet moves searched before the current one, penalised in the history
  // table if a later move turns out to cause the cutoff.
  Move quiets_tried[MoveList::kCapacity];
  int quiet_count = 0;

  for (Move m = picker.next(); m != Move::none(); m = picker.next()) {
    if (m == excluded) continue;
    const bool quiet = !m.is_capture() && !m.is_promotion();

    // SEE pruning: near the leaves, skip moves that simply lose material
    // on the square they go to (a piece put en prise, a capture that is
    // recaptured at a loss). The deeper the remaining search, the more
    // material a move may give up and still be looked at: sacrifices need
    // depth to pay off.
    if (can_prune && depth <= kSeePruneMaxDepth && best > -kMateBound &&
        !see_ge(pos_, m, -(quiet ? kSeeQuietMargin : kSeeNoisyMargin) * depth)) {
      continue;
    }

    // Singular extension. The TT says this move is good (a lower bound from
    // a search nearly as deep as this one). Is it the *only* good move? To
    // find out, search all the others at half depth against a bar set a
    // little below the TT score. If none of them clears it, the position
    // hangs on this one move: a forced recapture, the only defence, the
    // one move that keeps an attack going. Such a move is searched one ply
    // deeper, because a mistake in judging it cannot be repaired by any
    // alternative.
    int extension = 0;
    if (m == tt_move && ply > 0 && depth >= kSingularMinDepth &&
        tt_depth >= depth - kSingularTTDepthSlack &&
        (tt_bound == Bound::LOWER || tt_bound == Bound::EXACT) && !is_mate_score(tt_score) &&
        ply < 2 * root_depth_) {
      const Score singular_beta = tt_score - kSingularMargin * depth;
      excluded_[ply] = m;
      const Score s = negamax((depth - 1) / 2, ply, singular_beta - 1, singular_beta, false);
      excluded_[ply] = Move::none();
      if (stop_) return 0;
      if (s < singular_beta) {
        extension = 1;
      } else if (!pv_node && singular_beta >= beta) {
        // Multi-cut: at least two moves (the TT move and the one that just
        // cleared the bar) reach beta, so this node will fail high anyway.
        return singular_beta;
      }
    }
    const int new_depth = depth - 1 + extension;

    continuation_[ply + 2] = &continuation_history_.after(pos_.piece_on(m.from()), m.to());
    pos_.make_move(m);
    if (last_move_was_illegal(pos_)) {
      pos_.unmake_move(m);
      continue;
    }
    ++legal_moves;
    const bool gives_check = pos_.in_check();

    // Shallow pruning of quiet moves, once at least one move has been
    // searched and we are not being mated. Checks are never skipped.
    if (can_prune && quiet && !gives_check && legal_moves > 1 && best > -kMateBound) {
      // Late-move pruning: with only a few plies left, quiet moves this far
      // down a well-ordered list practically never turn out best.
      const bool late =
          depth <= kLmpMaxDepth && legal_moves > (kLmpBase + depth * depth) / (improving ? 1 : 2);
      // Futility pruning: the mirror image of reverse futility. We are so
      // far below alpha that a quiet move cannot be expected to catch up
      // in the few plies that remain.
      const bool futile = depth <= kFutilityMaxDepth &&
                          static_eval + kFutilityBase + kFutilityMargin * depth <= alpha;
      if (late || futile) {
        pos_.unmake_move(m);
        continue;
      }
    }

    // Principal variation search. With good move ordering the first move
    // is usually the best one, so it alone gets the full (alpha, beta)
    // window. Every later move is first asked the cheaper question "can
    // you beat alpha at all?" with the empty window (alpha, alpha + 1);
    // only if the answer is yes is it searched again with the full window.
    Score score;
    if (legal_moves == 1) {
      score = -negamax(new_depth, ply + 1, -beta, -alpha);
    } else {
      // Late-move reductions: quiet moves far down the list are searched
      // less deeply. If one of them beats alpha after all, the reduction
      // was a mistake and it is searched again at full depth. Moves that
      // escape from or give check are too forcing to reduce.
      int reduction = 0;
      if (depth >= kLmrMinDepth && legal_moves > kLmrFullDepthMoves && quiet && !in_check &&
          !gives_check) {
        reduction = lmr_reduction(depth, legal_moves);
        if (pv_node) --reduction;
        if (!improving) ++reduction;
        // Trust the move-ordering statistics: killers and moves with a
        // good history are reduced less, moves that keep failing more.
        if (m == killers_[ply][0] || m == killers_[ply][1]) --reduction;
        reduction -= history_.get(us, m) / kLmrHistoryDivisor;
        reduction = std::clamp(reduction, 0, depth - 2);
      }
      score = -negamax(new_depth - reduction, ply + 1, -alpha - 1, -alpha);
      if (score > alpha && reduction > 0) {
        score = -negamax(new_depth, ply + 1, -alpha - 1, -alpha);
      }
      if (score > alpha && score < beta) {
        score = -negamax(new_depth, ply + 1, -beta, -alpha);
      }
    }
    pos_.unmake_move(m);

    if (stop_) return 0;

    if (score > best) {
      best = score;
      if (score > alpha) {
        alpha = score;
        best_move = m;
        update_pv(ply, m);
        if (alpha >= beta) {
          // Beta cutoff: the opponent avoids this line. Remember quiet
          // refutations for move ordering elsewhere in the tree. Captures
          // are already ordered well by MVV-LVA.
          if (quiet) {
            if (killers_[ply][0] != m) {
              killers_[ply][1] = killers_[ply][0];
              killers_[ply][0] = m;
            }
            const int bonus = depth * depth;
            update_quiet_stats(ply, m, bonus);
            for (int i = 0; i < quiet_count; ++i) update_quiet_stats(ply, quiets_tried[i], -bonus);
          }
          break;
        }
      }
    }
    if (quiet) quiets_tried[quiet_count++] = m;
  }

  // No legal move: checkmate (scored by distance from the root, so the
  // search prefers quicker mates and slower losses) or stalemate.
  // In a singular search "no move" only means that the excluded move is
  // the single legal one, which makes it as singular as a move can be.
  if (legal_moves == 0) {
    if (singular_search) return alpha;
    return in_check ? -(kMateScore - ply) : kDrawScore;
  }

  if (!singular_search) {
    const Bound bound = best >= beta            ? Bound::LOWER
                        : best > original_alpha ? Bound::EXACT
                                                : Bound::UPPER;
    tt_.store(pos_.key(), best_move, score_to_tt(best, ply), depth, bound);
  }

  return best;
}

// Quiescence search: at the end of the main search, keep playing captures
// (and queen promotions) until the position is quiet, so that the static
// evaluation is never taken in the middle of an exchange. Without it the
// search suffers the "horizon effect": at depth 1, QxP looks like winning a
// pawn even if the pawn was defended and the queen is lost next move.
Score Search::quiescence(int ply, Score alpha, Score beta) {
  pv_length_[ply] = 0;

  const std::uint64_t nodes = nodes_.load(std::memory_order_relaxed);
  if ((nodes & 2047) == 0) check_limits();
  if (stop_) return 0;

  nodes_.store(nodes + 1, std::memory_order_relaxed);
  if (ply > seldepth_) seldepth_ = ply;

  // In check, "doing nothing" is not an option: every evasion is searched
  // and no evasion means checkmate.
  const bool in_check = pos_.in_check();

  // Captures can never repeat a position, but check evasions are often
  // quiet moves, and one of them may complete a threefold repetition (or
  // reach the fifty-move limit). Without this test quiescence would score
  // that drawn position as if play went on.
  if (is_draw(ply, in_check)) return kDrawScore;
  if (ply >= kMaxPly - 1) return evaluate(pos_);

  // Transposition table. Quiescence positions are reached again and again
  // through different capture orders. Any stored result is at least as deep
  // as a quiescence search, so any entry may end the node (outside the PV).
  const bool pv_node = beta - alpha > 1;
  Move tt_move = Move::none();
  if (const auto e = tt_.probe(pos_.key())) {
    tt_move = e->move;
    if (!pv_node) {
      const Score s = score_from_tt(e->score, ply);
      if (e->bound == Bound::EXACT || (e->bound == Bound::LOWER && s >= beta) ||
          (e->bound == Bound::UPPER && s <= alpha)) {
        return s;
      }
    }
  }

  const Score original_alpha = alpha;
  Score best = -kInfinite;
  Move best_move = Move::none();
  if (!in_check) {
    // Stand pat: the side to move is not forced to capture, so the static
    // evaluation is a lower bound on the score.
    best = evaluate(pos_);
    if (best >= beta) return best;
    if (best > alpha) alpha = best;
  }

  MoveList moves;
  generate_pseudo_legal(pos_, moves);
  MovePicker picker(pos_, moves, tt_move, nullptr, nullptr);

  int legal_moves = 0;
  for (Move m = picker.next(); m != Move::none(); m = picker.next()) {
    const bool noisy = m.is_capture() || (m.is_promotion() && m.promotion_type() == QUEEN);
    if (!in_check && !noisy) continue;
    // A capture that loses material on the spot will not raise the score
    // above standing pat; skipping it keeps quiescence small. In check
    // every evasion counts, however bad it looks.
    if (!in_check && picker.last_was_losing_capture()) continue;

    pos_.make_move(m);
    if (last_move_was_illegal(pos_)) {
      pos_.unmake_move(m);
      continue;
    }
    ++legal_moves;
    const Score score = -quiescence(ply + 1, -beta, -alpha);
    pos_.unmake_move(m);

    if (stop_) return 0;

    if (score > best) {
      best = score;
      if (score > alpha) {
        alpha = score;
        best_move = m;
        update_pv(ply, m);
        if (alpha >= beta) break;
      }
    }
  }

  if (in_check && legal_moves == 0) return -(kMateScore - ply);

  const Bound bound = best >= beta            ? Bound::LOWER
                      : best > original_alpha ? Bound::EXACT
                                              : Bound::UPPER;
  tt_.store(pos_.key(), best_move, score_to_tt(best, ply), 0, bound);
  return best;
}

bool Search::has_legal_move() {
  MoveList moves;
  generate_legal(pos_, moves);
  return moves.size() > 0;
}

void Search::check_limits() {
  if ((stop_signal_ && stop_signal_->load(std::memory_order_relaxed)) ||
      (limits_.nodes && nodes_.load(std::memory_order_relaxed) >= limits_.nodes) ||
      (budget_.limited() && !pondering() && elapsed_ms(start_) >= budget_.hard_ms)) {
    stop_ = true;
  }
}

bool Search::pondering() const {
  return limits_.pondering && limits_.pondering->load(std::memory_order_relaxed);
}

// Draws recognised below the root (at the root a move must still be
// chosen): repetition, insufficient material, and the fifty-move rule
// unless the side to move has just been checkmated.
bool Search::is_draw(int ply, bool in_check) {
  if (ply == 0) return false;
  if (pos_.is_repetition(ply) || pos_.has_insufficient_material()) return true;
  return pos_.is_fifty_move_draw() && (!in_check || has_legal_move());
}

// Rewards (or, with a negative bonus, penalises) a quiet move in the
// history table and in the continuation histories of the two moves that
// led to this node.
void Search::update_quiet_stats(int ply, Move m, int bonus) {
  history_.update(pos_.side_to_move(), m, bonus);
  const Piece pc = pos_.piece_on(m.from());
  for (PieceToHistory* table : {continuation_[ply + 1], continuation_[ply]}) {
    if (table) table->update(pc, m.to(), bonus);
  }
}

void Search::update_pv(int ply, Move m) {
  pv_[ply][0] = m;
  for (int i = 0; i < pv_length_[ply + 1]; ++i) pv_[ply][i + 1] = pv_[ply + 1][i];
  pv_length_[ply] = pv_length_[ply + 1] + 1;
}

}  // namespace nega
