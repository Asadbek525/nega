#include <atomic>
#include <chrono>

#include "search.hpp"
#include "test_framework.hpp"
#include "timeman.hpp"

using namespace nega;

TEST_CASE(time_budget_without_clock_is_unlimited) {
  const TimeBudget b = compute_time_budget(ClockState{}, WHITE, 30);
  CHECK(!b.limited());
}

TEST_CASE(time_budget_movetime_minus_overhead) {
  ClockState c;
  c.movetime_ms = 1000;
  const TimeBudget b = compute_time_budget(c, BLACK, 30);
  CHECK_EQ(b.hard_ms, std::int64_t(970));
  CHECK_EQ(b.soft_ms, std::int64_t(970));
}

TEST_CASE(time_budget_sudden_death_with_increment) {
  ClockState c;
  c.time_ms[WHITE] = 60'000;
  c.inc_ms[WHITE] = 1'000;
  c.time_ms[BLACK] = 1'000;  // black's clock must not matter for white
  const TimeBudget b = compute_time_budget(c, WHITE, 0);
  CHECK_EQ(b.soft_ms, std::int64_t(60'000 / 30 + 750));
  CHECK_EQ(b.hard_ms, std::int64_t(3 * (60'000 / 30 + 750)));
}

TEST_CASE(time_budget_never_exceeds_half_the_clock) {
  ClockState c;
  c.time_ms[BLACK] = 2'000;
  c.movestogo = 1;  // all remaining time "belongs" to this move
  const TimeBudget b = compute_time_budget(c, BLACK, 0);
  CHECK(b.hard_ms <= 1'000);
  CHECK(b.soft_ms <= b.hard_ms);

  // Almost flagging, big increment: still bounded by the clock itself.
  ClockState low;
  low.time_ms[WHITE] = 100;
  low.inc_ms[WHITE] = 5'000;
  const TimeBudget lb = compute_time_budget(low, WHITE, 30);
  CHECK(lb.hard_ms <= 35);
  CHECK(lb.hard_ms >= 1);
}

TEST_CASE(search_respects_movetime) {
  Position pos;
  Search search;
  SearchLimits limits;
  limits.clock.movetime_ms = 100;
  limits.move_overhead_ms = 0;
  const auto t0 = std::chrono::steady_clock::now();
  const SearchResult r = search.run(pos, limits);
  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
          .count();
  CHECK(r.best != Move::none());
  CHECK(ms < 300);  // generous margin for slow CI machines and sanitizers
}

TEST_CASE(search_honours_stop_signal_set_before_start) {
  Position pos;
  Search search;
  SearchLimits limits;
  limits.infinite = true;
  std::atomic<bool> stop{true};
  const SearchResult r = search.run(pos, limits, {}, &stop);
  CHECK(r.best != Move::none());  // falls back to a legal move
}

TEST_CASE(stability_scales_the_soft_limit) {
  // A best move that has just changed gets more than the nominal time...
  CHECK(stability_percent(0) > 100);
  // ...and the longer it has been stable, the less (never increasing).
  for (int i = 0; i < 20; ++i) CHECK(stability_percent(i + 1) <= stability_percent(i));
  CHECK(stability_percent(20) < 100);
  CHECK(stability_percent(20) >= 50);
  CHECK_EQ(stability_percent(-1), stability_percent(0));
}
