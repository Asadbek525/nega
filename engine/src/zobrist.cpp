#include "zobrist.hpp"

#include "prng.hpp"

namespace nega::zobrist {

Key psq[PIECE_NB][SQUARE_NB];
Key castling[CASTLING_NB];
Key ep_file[8];
Key side;

void init() {
  PRNG rng(0x5A0B5157ULL);  // fixed seed: identical keys on every run
  for (auto& piece : psq) {
    for (Key& k : piece) k = rng.next();
  }
  for (Key& k : castling) k = rng.next();
  for (Key& k : ep_file) k = rng.next();
  side = rng.next();
}

}  // namespace nega::zobrist
