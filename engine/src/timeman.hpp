#pragma once

// Time management: how long to think about one move.
//
// Two limits come out of the clock state:
//   - soft: after an iteration finishes past half the soft limit, do not
//     start another one. The next iteration typically takes longer than all
//     previous ones together, so it would most likely overrun anyway. The
//     limit is stretched while the best move keeps changing and shortened
//     once it has settled (see stability_percent).
//   - hard: abort the search mid-iteration, no matter what. This is the
//     safety net against losing on time.

#include <cstdint>

#include "types.hpp"

namespace nega {

struct ClockState {
  std::int64_t time_ms[COLOR_NB] = {0, 0};  // remaining time; 0 = not given
  std::int64_t inc_ms[COLOR_NB] = {0, 0};
  int movestogo = 0;             // moves until the next time control; 0 = sudden death
  std::int64_t movetime_ms = 0;  // fixed time per move; 0 = not given
};

struct TimeBudget {
  std::int64_t soft_ms = 0;  // 0 = no time limit
  std::int64_t hard_ms = 0;
  bool limited() const { return hard_ms > 0; }
};

// How much of the soft limit to use, in percent, given for how many
// iterations in a row the best move has stayed the same. A move that has
// just changed deserves a deeper look; one that has been the choice for
// many iterations will most likely still be the choice one ply deeper, and
// the time is better saved for a later move.
int stability_percent(int stable_iterations);

// `overhead_ms` is reserved for GUI and network latency (UCI option
// "Move Overhead").
TimeBudget compute_time_budget(const ClockState& clock, Color us, std::int64_t overhead_ms);

}  // namespace nega
