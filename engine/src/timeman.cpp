#include "timeman.hpp"

#include <algorithm>

namespace nega {

TimeBudget compute_time_budget(const ClockState& clock, Color us, std::int64_t overhead_ms) {
  TimeBudget b;

  if (clock.movetime_ms > 0) {
    b.hard_ms = std::max<std::int64_t>(1, clock.movetime_ms - overhead_ms);
    b.soft_ms = b.hard_ms;
    return b;
  }

  if (clock.time_ms[us] <= 0) return b;  // no clock: depth/nodes/infinite only

  const std::int64_t remaining = std::max<std::int64_t>(1, clock.time_ms[us] - overhead_ms);
  const std::int64_t inc = clock.inc_ms[us];

  // Spread the remaining time over the moves left in this time control
  // (assume 30 in sudden death), and spend most of the increment, which is
  // refilled every move anyway.
  const int moves_left = clock.movestogo > 0 ? std::min(clock.movestogo, 50) : 30;
  const std::int64_t base = remaining / moves_left + inc * 3 / 4;

  // Never risk more than half the clock on a single move.
  b.hard_ms = std::max<std::int64_t>(1, std::min(base * 3, remaining / 2));
  b.soft_ms = std::max<std::int64_t>(1, std::min(base, b.hard_ms));
  return b;
}

int stability_percent(int stable_iterations) {
  static constexpr int kPercent[] = {160, 130, 110, 95, 80, 70};
  constexpr int kLast = int(sizeof(kPercent) / sizeof(kPercent[0])) - 1;
  return kPercent[std::clamp(stable_iterations, 0, kLast)];
}

}  // namespace nega
