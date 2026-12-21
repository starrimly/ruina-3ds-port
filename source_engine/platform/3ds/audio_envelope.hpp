#pragma once
#include <algorithm>
#include <cstdint>

namespace ruina::platform3ds {

// Advance only on the audio clock. Pausing discards elapsed wall time without
// restarting a script fade or jumping to its endpoint on the next frame.
struct BgmEnvelope {
  float gain = 1.0f;
  float start = 1.0f;
  float target = 1.0f;
  uint64_t last = 0, elapsed = 0, duration = 0;

  void ramp(float end, int ms, uint64_t now, uint64_t hz) {
    start = gain;
    target = end;
    elapsed = 0;
    last = now;
    duration = hz * uint64_t(std::clamp(ms, 0, 60000)) / 1000;
    if (!duration)
      gain = target;
  }

  void advance(uint64_t now) {
    if (!duration)
      return;
    elapsed += now - last;
    last = now;
    if (elapsed >= duration) {
      duration = 0;
      gain = target;
    } else {
      gain = start + (target - start) * (float(elapsed) / float(duration));
    }
  }
};

// RUINAUD has 1024-frame IMA blocks, with only the final block shorter.
// The fixed stride lets even the longest BGM stream without a resident directory.
inline uint32_t imaBlockLength(uint32_t frames, uint32_t channels) {
  return 4 + 4 * channels + ((frames - 1) * channels + 1) / 2;
}
inline uint32_t paddedLength(uint32_t bytes) { return (bytes + 3u) & ~3u; }

// Smooth only the outer 2 ms of a track, never the internal block boundaries.
inline void taperTrackEdges(int16_t *pcm, uint32_t frames, uint32_t channels,
                            uint32_t sampleRate, bool first, bool last) {
  const auto fade = std::min(first && last ? frames / 2 : frames, sampleRate / 500u);
  for (uint32_t i = 0; i < fade; ++i) {
    float weight = float(i) / float(fade);
    for (uint32_t c = 0; c < channels; ++c) {
      if (first) {
        auto &s = pcm[i * channels + c];
        s = int16_t(s * weight);
      }
      if (last) {
        auto &s = pcm[(frames - 1 - i) * channels + c];
        s = int16_t(s * weight);
      }
    }
  }
}
} // namespace ruina::platform3ds
