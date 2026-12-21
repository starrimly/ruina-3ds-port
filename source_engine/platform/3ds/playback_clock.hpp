#pragma once
#include <cstdint>

namespace ruina::platform3ds {

// Credit is measured in ticks times 60. Preserve fractions at fractional refresh rates.
struct LogicClock {
  uint64_t last = 0, credit = 0;
  void reset(uint64_t now, uint64_t hz) { last = now; credit = hz; }
  unsigned advance(uint64_t now, uint64_t hz) {
    credit += (now - last) * 60;
    last = now;
    const auto due = credit / hz;
    credit %= hz;
    return due > 4 ? 4 : unsigned(due);
  }
};

// CSND's divider runs at a quarter of the ARM system tick frequency.
struct StreamClock {
  uint64_t last = 0, remainder = 0, frames = 0;
  uint32_t period = 1;
  void advance(uint64_t now) {
    const auto elapsed = now - last + remainder;
    last = now;
    frames += elapsed / period;
    remainder = elapsed % period;
  }
};

} // namespace ruina::platform3ds
