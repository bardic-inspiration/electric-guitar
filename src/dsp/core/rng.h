// Deterministic noise source (xorshift32). Never seeded from the clock, so renders are repeatable.
#pragma once
#include <cstdint>

namespace gx {

struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed = 0x9E3779B9u) : s(seed ? seed : 1u) {}
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  float uni() { return float(next() >> 8) * (1.0f / 16777216.0f); }   // [0, 1)
  float bi() { return uni() * 2.0f - 1.0f; }                          // [-1, 1)
};

}  // namespace gx
