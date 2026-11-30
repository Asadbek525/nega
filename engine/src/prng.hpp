#pragma once

#include <cstdint>

namespace nega {

// xorshift64* pseudo-random generator (Vigna, 2014). Small, fast and fully
// deterministic for a given seed, which keeps magic numbers and Zobrist keys
// reproducible across runs and platforms.
class PRNG {
 public:
  explicit constexpr PRNG(std::uint64_t seed) : s_(seed) {}

  constexpr std::uint64_t next() {
    s_ ^= s_ >> 12;
    s_ ^= s_ << 25;
    s_ ^= s_ >> 27;
    return s_ * 2685821657736338717ULL;
  }

  // A number with roughly 1/8 of its bits set. Sparse candidates are far
  // more likely to be valid magics.
  constexpr std::uint64_t sparse() { return next() & next() & next(); }

 private:
  std::uint64_t s_;
};

}  // namespace nega
