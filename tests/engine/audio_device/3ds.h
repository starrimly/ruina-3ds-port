#pragma once
// Test-only sink for the production mixer's PCM submissions. It does not
// capture a sound device. It simulates a single-threaded 24 kHz output bus.
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <map>
#include <vector>

using Result = int;
using Thread = void *;
#include <mutex>
using LightLock = std::mutex;
inline void LightLock_Init(LightLock *) {}
inline void LightLock_Lock(LightLock *l) { l->lock(); }
inline void LightLock_Unlock(LightLock *l) { l->unlock(); }
inline Thread threadCreate(void (*)(void *), void *, int, int, int, bool) { return nullptr; }
inline void threadFree(Thread) {}
inline void threadJoin(Thread, uint64_t) {}
inline void svcSleepThread(int64_t) {}
constexpr uint64_t SYSCLOCK_ARM11 = 268111856;
#define R_SUCCEEDED(r) ((r) >= 0)
struct ndspWaveBuf {
  int16_t *data_vaddr;
  uint32_t nsamples;
  int status;
};
enum {
  NDSP_WBUF_DONE, NDSP_INTERP_POLYPHASE, NDSP_INTERP_LINEAR, NDSP_FORMAT_MONO_PCM16, NDSP_FORMAT_STEREO_PCM16,
  NDSP_OUTPUT_STEREO, SOUND_FORMAT_16BIT = 1, SOUND_LINEAR_INTERP = 2,
  SOUND_REPEAT = 4, SOUND_ONE_SHOT = 8
};

namespace sink {
constexpr int rate = 24000;
struct Buffer {
  const int16_t *pcm;
  uint32_t frames;
  ndspWaveBuf *wave;
};
struct Voice {
  std::deque<Buffer> queued;
  double position = 0, speed = 1;
  float gain[2]{};
  int channels = 1;
  bool loop = false, paused = false;
  float sample(int ear) const {
    if (paused || queued.empty())
      return 0;
    auto &b = queued.front();
    int c = channels == 1 ? 0 : ear;
    uint32_t k = uint32_t(position);
    float x = b.pcm[k * channels + c], y = x;
    if (k + 1 < b.frames)
      y = b.pcm[(k + 1) * channels + c];
    else if (loop)
      y = b.pcm[c];
    else if (queued.size() > 1)
      y = queued[1].pcm[c];
    return (x + (y - x) * float(position - k)) * gain[ear];
  }
  void advance() {
    if (queued.empty() || paused)
      return;
    position += speed;
    if (position >= queued[0].frames) {
      position -= queued[0].frames;
      if (!loop) {
        if (queued[0].wave)
          queued[0].wave->status = NDSP_WBUF_DONE;
        queued.pop_front();
      }
      if (queued.empty())
        position = 0;
    }
  }
};
struct Device {
  bool dsp = false;
  int starts = 0, forcedStops = 0, cuts = 0, loudestCut = 0;
  int peakEdge = 0, maxVoices = 0;
  std::array<Voice, 5> voices{};
  std::map<void *, size_t> allocations;
  // BGM left/right followed by SE left/right, before quantization or clipping.
  std::vector<std::array<float, 4>> frames;
  void clear(int index) {
    auto &v = voices.at(index);
    if (index && !v.queued.empty()) {
      ++forcedStops;
      auto n = int(std::max(std::abs(v.sample(0)), std::abs(v.sample(1))));
      loudestCut = std::max(loudestCut, n);
      cuts += n > 0;
    }
    for (auto &b : v.queued)
      if (b.wave)
        b.wave->status = NDSP_WBUF_DONE;
    v.queued.clear();
    v.position = 0;
  }
  void submit(int index, Buffer b) {
    auto &v = voices.at(index);
    assert(allocations.at(const_cast<int16_t *>(b.pcm)) >= b.frames * v.channels * sizeof(int16_t));
    if (index) {
      assert(v.queued.empty() && v.channels == 1);
      ++starts;
      peakEdge = std::max({peakEdge, std::abs(int(b.pcm[0])), std::abs(int(b.pcm[b.frames - 1]))});
    }
    v.queued.push_back(b);
  }
  void render() {
    for (int i = 0; i < rate / 60; ++i) {
      std::array<float, 4> frame{};
      int n = 0;
      for (int v = 0; v < 5; ++v) {
        int bus = v == 0 ? 0 : 2;
        auto &voice = voices[v];
        n += v && !voice.queued.empty() && !voice.paused;
        for (int ear = 0; ear < 2; ++ear)
          frame[bus + ear] += voice.sample(ear);
        voice.advance();
      }
      maxVoices = std::max(maxVoices, n);
      frames.push_back(frame);
    }
  }
};
inline Device output;
} // namespace sink

inline uint64_t svcGetSystemTick() { return sink::output.frames.size() * SYSCLOCK_ARM11 / sink::rate; }
inline Result ndspInit() { return sink::output.dsp ? 0 : -1; }
inline void ndspExit() {}
inline bool csndAvailable = true;
inline bool dmaBusy = false;
inline unsigned ndspChnGetSamplePos(int c) { return unsigned(sink::output.voices.at(c).position); }
inline bool ndspChnIsPlaying(int c) { return dmaBusy || !sink::output.voices.at(c).queued.empty(); }
inline Result csndInit() { return csndAvailable ? 0 : -1; }
inline void csndExit() { sink::output.clear(0); }
inline void *linearAlloc(size_t n) {
  auto *raw = static_cast<uint8_t *>(std::malloc(n + 64));
  assert(raw);
  std::fill_n(raw, n + 64, uint8_t(0xa5));
  auto *p = raw + 32;
  sink::output.allocations[p] = n;
  return p;
}
inline void linearFree(void *p) {
  auto &d = sink::output;
  for (auto &v : d.voices)
    for (auto &b : v.queued)
      assert(b.pcm != p);
  auto *raw = static_cast<uint8_t *>(p) - 32;
  size_t n = d.allocations.at(p);
  for (size_t i = 0; i < 32; ++i)
    assert(raw[i] == 0xa5 && raw[32 + n + i] == 0xa5);
  d.allocations.erase(p);
  std::free(raw);
}
inline void ndspChnSetMix(int c, float *v) {
  std::copy_n(v, 2, sink::output.voices.at(c).gain);
}
inline void ndspChnWaveBufClear(int c) { sink::output.clear(c); }
inline void ndspChnSetRate(int c, float f) { sink::output.voices.at(c).speed = f / sink::rate; }
inline void ndspChnReset(int c) { sink::output.clear(c); sink::output.voices.at(c) = {}; }
inline void ndspSetOutputMode(int) {}
inline void ndspChnSetPaused(int c, bool p) { sink::output.voices.at(c).paused = p; }
inline void ndspChnSetInterp(int channel, int i) {
  assert(i == (channel ? NDSP_INTERP_LINEAR : NDSP_INTERP_POLYPHASE));
}
inline void ndspChnSetFormat(int c, int f) {
  sink::output.voices.at(c).channels = f == NDSP_FORMAT_STEREO_PCM16 ? 2 : 1;
}
inline void DSP_FlushDataCache(void *, int) {}
inline void ndspChnWaveBufAdd(int c, ndspWaveBuf *w) {
  w->status = 1;
  sink::output.submit(c, {w->data_vaddr, w->nsamples, w});
}
inline void CSND_SetPlayState(int c, int play) {
  if (c == 8)
    sink::output.voices[0].paused = !play;
  else if (!play)
    sink::output.clear(c - 8);
}
inline void csndExecCmds(bool) {}
inline void CSND_SetTimer(int c, uint32_t timer) {
  sink::output.voices.at(c - 8).speed = double(SYSCLOCK_ARM11) / (4 * timer * sink::rate);
}
inline void GSPGPU_FlushDataCache(void *, int) {}
inline uint32_t CSND_TIMER(uint32_t r) { return 0x3FEC3FC / r; }
inline std::array<float, 2> CSND_VOL(float v, float p) {
  return {v * std::min(1.f, 1 - p), v * std::min(1.f, 1 + p)};
}
inline void CSND_SetVol(int c, std::array<float, 2> gain, std::array<float, 2>) {
  std::copy_n(gain.begin(), 2, sink::output.voices.at(c - 8).gain);
}
inline int csndPlaySound(int c, int flags, uint32_t hz, float vol, float pan, int16_t *data,
                         int16_t *, size_t bytes) {
  assert(bytes % 4 == 0 && (flags & SOUND_FORMAT_16BIT));
  auto &d = sink::output;
  d.clear(c - 8);
  auto &v = d.voices.at(c - 8);
  v.loop = flags & SOUND_REPEAT;
  v.paused = false;
  CSND_SetTimer(c, CSND_TIMER(hz));
  CSND_SetVol(c, CSND_VOL(vol, pan), {});
  d.submit(c - 8, {data, uint32_t(bytes / 2), nullptr});
  return 0;
}
