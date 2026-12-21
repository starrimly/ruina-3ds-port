// Native host-side encoder, invoked by bake_audio.py. The device still
// reads ordinary independent 1024-frame RUINAUD IMA-ADPCM blocks.
#include "../source_engine/platform/3ds/audio_ima.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

using namespace ruina::platform3ds;
namespace {
int delta[89][16], after[89][16];
void initTables() {
  for (int i = 0; i < 89; ++i) {
    int s = kStepTable[i];
    for (int n = 0; n < 16; ++n) {
      int d = (s >> 3) + ((n & 1) ? s >> 2 : 0) + ((n & 2) ? s >> 1 : 0) +
              ((n & 4) ? s : 0);
      delta[i][n] = (n & 8) ? -d : d;
      after[i][n] = std::clamp(i + kIndexTable[n], 0, 88);
    }
  }
}

int16_t pcm(float input, bool music) {
  // Float synth output can exceed +/-1. Keep soft passages linear. Compress
  // only peaks above -3.74 dBFS, with a continuous first derivative.
  double a = std::abs(double(input));
  if (music && a > .65)
    a = .65 + .20 * (a - .65) / (.20 + a - .65);
  return int16_t(std::lround(
      std::clamp(std::copysign(a, input) * 32768., -32768., 32767.)));
}

constexpr int clampSample(int x) { return std::clamp(x, -32768, 32767); }
inline int64_t sq(int x) { return int64_t(x) * x; }
inline int nearest(int i, int diff) {
  return (diff < 0 ? 8 : 0) | std::min(7, std::abs(diff) * 4 / kStepTable[i]);
}

int startIndex(const int16_t *samples, int frames, int channels) {
  // Search just the start of each block. An index fixed at zero forces up
  // to a dozen slope-overloaded samples at precisely 23.4375 Hz (24 kHz).
  int best = 0;
  int64_t minimum = INT64_MAX;
  for (int i = 0; i < 89 && minimum; ++i) {
    int p = samples[0], idx = i;
    int64_t cost = 0;
    for (int j = 1; j < std::min(frames, 12) && cost < minimum; ++j) {
      int x = samples[j * channels], n = nearest(idx, x - p);
      p = clampSample(p + delta[idx][n]);
      idx = after[idx][n];
      cost += sq(x - p);
    }
    if (cost < minimum) {
      minimum = cost;
      best = i;
    }
  }
  return best;
}

int quantize(int pred, int idx, int x, int next, bool hasNext, bool music) {
  // Select by actual decoder output. Look one sample ahead to reduce
  // slope overload on transients. Reserve headroom on both music channels.
  int best = 0;
  int64_t low = INT64_MAX;
  for (int n = 0; n < 16; ++n) {
    int p = clampSample(pred + delta[idx][n]);
    if (music && std::abs(p) > 29490)
      continue;
    int64_t cost = 4 * sq(x - p);
    if (cost >= low)
      continue;
    if (hasNext) {
      int i = after[idx][n];
      cost += 3 * sq(next - clampSample(p + delta[i][nearest(i, next - p)]));
    }
    if (cost < low) {
      low = cost;
      best = n;
    }
  }
  return best;
}

void half(uint8_t *out, uint16_t v) {
  out[0] = uint8_t(v);
  out[1] = uint8_t(v >> 8);
}
} // namespace

int main(int argc, char **argv) {
  if (argc != 2)
    return 1;
  const int channels = std::atoi(argv[1]);
  if (channels != 1 && channels != 2)
    return 1;
#ifdef _WIN32
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  initTables();
  std::array<float, 2048> raw;
  std::array<int16_t, 2048> samples;
  int peak = 0;
  while (size_t count =
             std::fread(raw.data(), sizeof(float), channels * 1024, stdin)) {
    if (count % channels)
      return 2;
    int frames = int(count) / channels;
    for (size_t i = 0; i < count; ++i) {
      if (!std::isfinite(raw[i]))
        return 3;
      samples[i] = pcm(raw[i], channels == 2);
      peak = std::max(peak, std::abs(int(samples[i])));
    }
    std::array<uint8_t, 1036> out{};
    half(out.data(), frames);
    half(out.data() + 2, channels);
    int header = 4 + 4 * channels;
    for (int c = 0; c < channels; ++c) {
      int pred = samples[c],
          idx = startIndex(samples.data() + c, frames, channels);
      half(out.data() + 4 + 4 * c, uint16_t(pred));
      out[6 + 4 * c] = uint8_t(idx);
      for (int j = 1; j < frames; ++j) {
        int k = j * channels + c;
        int n = quantize(pred, idx, samples[k],
                         j + 1 < frames ? samples[k + channels] : 0,
                         j + 1 < frames, channels == 2);
        int h = k - channels;
        out[header + h / 2] |= uint8_t(n << ((h & 1) * 4));
        pred = clampSample(pred + delta[idx][n]);
        idx = after[idx][n];
      }
    }
    size_t length = header + ((frames - 1) * channels + 1) / 2;
    if (std::fwrite(out.data(), 1, length, stdout) != length)
      return 4;
  }
  if (channels == 2 && peak < 8)
    return 5;
  return std::ferror(stdin) || std::fflush(stdout);
}
