#pragma once
#include "playback_clock.hpp"

#include "audio_decode.hpp"
#include "audio_envelope.hpp"
#include "audio_backend.h"
#include "scene_view.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace ruina::platform3ds {

struct AudioDiag {
  const char *backend = "NONE";
  Result ndspRc = 0;
  Result csndRc = 0;
  uint32_t submittedBlocks = 0;
  uint32_t underruns = 0;
  uint32_t seErrors = 0;
  uint64_t savedBgmSamplePos = 0;
  bool paused = false;
  bool retrySuggested = false;
  std::string activeBgm;
};

class AudioMixer {
  struct IndexEntry {
    std::string relPath;
    uint32_t sampleRate = 24000;
    uint32_t totalFrames = 0;
    uint16_t channels = 2;
    uint32_t blocks = 0;
  };

  mutable LightLock lock_;
  Thread worker_ = nullptr;
  std::atomic<bool> stop_{false};
  void refill();
  AudioBackend backend_;
  bool initialized_ = false;
  bool paused_ = false;
  uint32_t submittedBlocks_ = 0;
  uint32_t underruns_ = 0;
  uint32_t seErrors_ = 0;
  uint64_t bgmSamplePos_ = 0;
  float bgmVolume_ = 0.8f;
  float bgmPan_ = 0.0f;
  float bgmRate_ = 1.0f;
  std::string activeBgmName_;
  BgmEnvelope fade_;
  bool fadedOut_ = false;
  bool replacing_ = false;
  bool bgmFailed_ = false;
  float deviceVolume_ = -1.0f;
  void applyBgmGain();
  void serviceFade(uint64_t now);

  std::unordered_map<std::string, IndexEntry> index_;
  std::string identity_;

  // Streaming RUINAUD BGM state
  FILE *bgmFile_ = nullptr;
  std::vector<char> readAhead_;
  uint32_t bgmPoolOff_ = 0;
  uint32_t filePos_ = 0;
  std::string rawBlock_;
  std::vector<int16_t> blockPcm_;
  uint32_t bgmRateHz_ = 24000;
  uint16_t bgmChannels_ = 2;
  uint32_t nextBlockIdx_ = 0;
  uint32_t bgmBlocks_ = 0, bgmFrames_ = 0, bgmStride_ = 0;
  uint32_t skipFrames_ = 0;
  std::vector<int16_t> bgmStash_; // leftover stereo frames from decoded 1024-frame blocks
  size_t bgmStashPos_ = 0;        // in frames

  // Leave three queued blocks even while a refill waits on RomFS. At
  // double tempo the device can still play for 128 ms with no further I/O.
  static constexpr int kBuffers = 4;
  static constexpr size_t kStreamFrames = 2048;
  static constexpr size_t kStreamBytes = kStreamFrames * 2 * sizeof(int16_t);
  int16_t *pcmBuf_[kBuffers]{};
  ndspWaveBuf waveBuf_[kBuffers]{};
  uint8_t nextBuf_ = 0;
  bool firstSubmitted_ = false;

  // One-shot SE channels (NDSP 1..4, CSND 9..12). Keep finished sounds as a bounded cache.
  static constexpr int kSeChannels = 4;
  struct SeSlot {
    int16_t *buf = nullptr;
    size_t capBytes = 0;
    ndspWaveBuf wave{};
    std::string key;
    uint32_t rate = 0;
    uint64_t until = 0;
    float peak = 0, gain = 0, pan = 0;
  };
  std::array<SeSlot, kSeChannels> seSlots_{};
  static constexpr size_t kSeBudget = 384 * 1024;
  void stopSe(int channel);
  void stopAllSe();
  void reserveHeadroom(int channel, float &gain);
  int reserveSe(size_t bytes, const std::string &key, uint32_t rate);

  // CSND fallback BGM loop buffer (channel 8, mono/stereo PCM16)
  int16_t *csndBgmBuf_ = nullptr;
  size_t csndBgmBytes_ = 0;
  static constexpr size_t kChunk = 4096, kChunks = 16;
  std::vector<int16_t> csndStereo_;
  StreamClock cursor_{};
  uint64_t replaced_ = 0;
  bool refillChunk(size_t index);
  bool primeCsnd(uint64_t startFrame);
  uint64_t ringStartFrame_ = 0;
  bool csndPlaying_ = false;

  static std::string normalizeKey(const std::string &category, const std::string &name);
  void closeBgmStream();
  bool openBgmStream(const std::string &name);
  bool fillStreamBlock(int16_t *dstStereo, size_t framesWanted);
  void syncBgm(const ruina::pres::SceneView &sv);
  void playSeOneShot(const ruina::pres::SeCue &cue);

public:
  AudioMixer() { LightLock_Init(&lock_); }
  ~AudioMixer() { shutdown(); }

  bool init();
  bool retryInit();
  void shutdown();
  bool loadIndex(const char *romfsIndexPath, Bytes identity);

  void syncFromView(const ruina::pres::SceneView &sv);
  void playCue(uint32_t seqId, float volume, float pan, float rate);
  void pauseForLifecycle();
  void resumeFromLifecycle();
  void stepFrame();

  AudioDiag diagnostics() const;
};

} // namespace ruina::platform3ds
