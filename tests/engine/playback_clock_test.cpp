#include "playback_clock.hpp"
#include <iostream>
using namespace ruina::platform3ds;
int main() {
  constexpr uint64_t hz = 268111856;
  for (unsigned fps : {20, 30, 45, 60}) {
    LogicClock c;
    unsigned ticks = 0;
    for (uint64_t i = 1; i <= fps * 120; ++i)
      ticks += c.advance(i * hz / fps, hz);
    if (ticks != 7200) return 1;
    c.reset(hz * 3600, hz);
    if (c.advance(hz * 3600, hz) != 1 || c.advance(hz * 3601, hz) != 4) return 2;
  }
  StreamClock audio;
  audio.period = 4 * ((hz / 4) / 24000);
  for (uint64_t i = 1; i <= 3600 * 30; ++i)
    audio.advance(i * hz / 30);
  if (audio.frames != 3600 * hz / audio.period) return 3;
  audio.last += hz * 20;
  auto before = audio.frames;
  audio.advance(audio.last + audio.period);
  if (audio.frames != before + 1) return 4;
  std::cout << "Logic and CSND clock tests passed\n";
}
