#include "audio_mixer.hpp"
#include <algorithm>
#include <cstring>

namespace ruina::platform3ds {

namespace {
// A master trim preserves the ratio of quiet cues to music. The effects
// bus shares its remaining peak allowance across all live device channels.
// Leave headroom for resampling and the hardware's fixed-point mix.
constexpr float kMaster = 0.62f;
constexpr float kEffectsPeak = 0.34f;

struct MixerGuard {
  LightLock *lock;
  explicit MixerGuard(LightLock *l) : lock(l) { LightLock_Lock(lock); }
  ~MixerGuard() { LightLock_Unlock(lock); }
};

inline uint16_t u16le(const uint8_t *p) {
  return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

inline uint32_t u32le(const uint8_t *p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}

// Common event 89 uses a short switch click. Its strongest high-frequency
// transient lies 10 ms into the original sample, well beyond the edge ramp.
// A symmetric three-tap filter keeps timing and both silent endpoints intact.
void softenSwitch(int16_t *pcm, size_t frames) {
  if (frames < 3)
    return;
  int previous = pcm[0];
  for (size_t i = 1; i + 1 < frames; ++i) {
    int current = pcm[i];
    pcm[i] = int16_t((previous + 4 * current + pcm[i + 1]) / 6);
    previous = current;
  }
}

} // namespace

std::string AudioMixer::normalizeKey(const std::string &category, const std::string &name) {
  std::string s = category + "/" + name;
  for (char &c : s) {
    if (c >= 'A' && c <= 'Z')
      c = char(c - 'A' + 'a');
    else if (c == '\\')
      c = '/';
  }
  return s;
}

bool AudioMixer::loadIndex(const char *romfsIndexPath, Bytes identity) {
  identity_ = identity;
  if (identity_.size() != 32)
    return false;
  FILE *f = std::fopen(romfsIndexPath, "rb");
  if (!f)
    return false;
  if (std::fseek(f, 0, SEEK_END) != 0) {
    std::fclose(f);
    return false;
  }
  long sz = std::ftell(f);
  if (sz < 12 || sz > 256 * 1024) {
    std::fclose(f);
    return false;
  }
  std::rewind(f);
  std::vector<uint8_t> buf(static_cast<size_t>(sz));
  if (std::fread(buf.data(), 1, size_t(sz), f) != size_t(sz)) {
    std::fclose(f);
    return false;
  }
  std::fclose(f);

  if (std::memcmp(buf.data(), "RUINAIDX", 8) != 0)
    return false;
  uint32_t count = u32le(buf.data() + 8);
  if (count > (buf.size() - 12) / 20)
    return false;
  size_t off = 12;
  decltype(index_) entries;
  entries.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    if (off + 20 > buf.size())
      return false;
    uint16_t klen = u16le(buf.data() + off);
    uint16_t rlen = u16le(buf.data() + off + 2);
    uint32_t rate = u32le(buf.data() + off + 4);
    uint32_t frames = u32le(buf.data() + off + 8);
    uint16_t ch = u16le(buf.data() + off + 12);
    uint32_t blocks = u32le(buf.data() + off + 16);
    off += 20;
    if (off + klen + rlen > buf.size() || !klen || !rlen ||
        !frames || (ch != 1 && ch != 2) || rate < 8000 || rate > 48000 ||
        blocks != 1 + (frames - 1) / 1024)
      return false;
    std::string key(reinterpret_cast<const char *>(buf.data() + off), klen);
    off += klen;
    std::string rel(reinterpret_cast<const char *>(buf.data() + off), rlen);
    off += rlen;
    if (rel.find_first_of("/\\:") != std::string::npos ||
        !entries.emplace(key, IndexEntry{"romfs:/audio/" + rel, rate, frames, ch, blocks}).second)
      return false;
  }
  if (off != buf.size() || entries.empty())
    return false;
  index_.swap(entries);
  return true;
}

void AudioMixer::closeBgmStream() {
  if (initialized_ && backend_.isNdsp()) {
    ndspChnWaveBufClear(0);
    for (auto &wave : waveBuf_)
      wave.status = NDSP_WBUF_DONE;
    firstSubmitted_ = false;
    nextBuf_ = 0;
  }
  bgmSamplePos_ = 0;
  if (bgmFile_) {
    std::fclose(bgmFile_);
    bgmFile_ = nullptr;
  }
  bgmBlocks_ = bgmFrames_ = skipFrames_ = 0;
  bgmStash_.clear();
  bgmStashPos_ = 0;
  nextBlockIdx_ = 0;
  bgmPoolOff_ = 0;
  if (csndPlaying_ && backend_.isCsnd()) {
    CSND_SetPlayState(8, 0);
    csndExecCmds(true);
    cursor_.advance(svcGetSystemTick());
    csndPlaying_ = false;
  }
}

bool AudioMixer::openBgmStream(const std::string &name) {
  if (name.empty() || name == "(OFF)")
    return false;
  auto it = index_.find(normalizeKey("music", name));
  if (it == index_.end())
    it = index_.find(normalizeKey("sound", name));
  if (it == index_.end())
    return false;

  FILE *f = std::fopen(it->second.relPath.c_str(), "rb");
  if (!f)
    return false;

  // Sequential RomFS reads otherwise cross the service boundary for
  // every small IMA block. Keep the stdio storage alive until fclose.
  readAhead_.resize(16 * 1024);
  std::setvbuf(f, readAhead_.data(), _IOFBF, readAhead_.size());
  uint8_t hdr[124];
  if (std::fread(hdr, 1, 124, f) != 124 || std::memcmp(hdr, "RUINAUD\0", 8) != 0) {
    std::fclose(f);
    return false;
  }
  uint32_t count = u32le(hdr + 16);
  if (count == 0 || count > 16384 || count != it->second.blocks ||
      std::memcmp(hdr + 92, identity_.data(), 32) != 0) {
    std::fclose(f);
    return false;
  }
  const uint32_t pool = 124 + count * 12;
  const uint32_t total = it->second.totalFrames;
  const uint32_t channels = it->second.channels;
  const uint32_t stride = paddedLength(imaBlockLength(1024, channels));
  const uint32_t tail = imaBlockLength(total - (count - 1) * 1024, channels);
  if (pool + stride * (count - 1) + paddedLength(tail) != u32le(hdr + 24)) {
    std::fclose(f);
    return false;
  }
  // Check all offsets while reading the directory in bounded batches.
  uint8_t directory[12 * 64];
  for (uint32_t i = 0; i < count;) {
    uint32_t n = std::min<uint32_t>(64, count - i);
    if (std::fread(directory, 12, n, f) != n) {
      std::fclose(f);
      return false;
    }
    for (uint32_t j = 0; j < n; ++j, ++i) {
      const uint8_t *e = directory + j * 12;
      uint32_t expected = i + 1 == count ? tail : imaBlockLength(1024, channels);
      if (u32le(e) != i + 1 || u32le(e + 4) != i * stride || u32le(e + 8) != expected) {
        std::fclose(f);
        return false;
      }
    }
  }
  bgmBlocks_ = count;
  bgmFrames_ = total;
  bgmStride_ = stride;
  filePos_ = bgmPoolOff_ = pool;
  bgmFile_ = f;
  bgmRateHz_ = it->second.sampleRate;
  bgmChannels_ = it->second.channels;
  nextBlockIdx_ = 0;
  bgmSamplePos_ = 0;

  if (backend_.isNdsp()) {
    ndspChnSetRate(0, float(bgmRateHz_) * bgmRate_);
  } else if (backend_.isCsnd()) {
    constexpr size_t bytes = kChunk * kChunks * sizeof(int16_t);
    if (!csndBgmBuf_)
      csndBgmBuf_ = static_cast<int16_t *>(linearAlloc(bytes));
    if (!csndBgmBuf_ || !bgmRateHz_) {
      closeBgmStream();
      return false;
    }
    csndBgmBytes_ = bytes;
    if (!primeCsnd(0)) {
      closeBgmStream();
      return false;
    }
  }
  return true;
}

bool AudioMixer::primeCsnd(uint64_t startFrame) {
  if (csndPlaying_) {
    CSND_SetPlayState(8, 0);
    csndExecCmds(true);
    csndPlaying_ = false;
  }
  const auto seek = uint32_t(startFrame % bgmFrames_);
  bgmStash_.clear();
  bgmStashPos_ = 0;
  nextBlockIdx_ = seek / 1024;
  skipFrames_ = seek % 1024;
  for (size_t i = 0; i < kChunks; ++i)
    if (!refillChunk(i))
      return false;
  const auto rate = uint32_t(float(bgmRateHz_) * bgmRate_);
  if (csndPlaySound(8, SOUND_FORMAT_16BIT | SOUND_LINEAR_INTERP | SOUND_REPEAT, rate,
                    deviceVolume_, bgmPan_, csndBgmBuf_, csndBgmBuf_, csndBgmBytes_) != 0)
    return false;
  cursor_ = {};
  cursor_.period = 4 * CSND_TIMER(rate);
  cursor_.last = svcGetSystemTick();
  cursor_.frames = ringStartFrame_ = startFrame;
  replaced_ = 0;
  csndPlaying_ = true;
  return true;
}

bool AudioMixer::refillChunk(size_t index) {
  auto &stereo = csndStereo_;
  stereo.resize(kChunk * 2);
  if (!fillStreamBlock(stereo.data(), kChunk))
    return false;
  auto *out = csndBgmBuf_ + index * kChunk;
  for (size_t i = 0; i < kChunk; ++i)
    out[i] = int16_t((int32_t(stereo[2*i]) + stereo[2*i+1]) / 2);
  GSPGPU_FlushDataCache(out, kChunk * sizeof(int16_t));
  ++submittedBlocks_;
  return true;
}

bool AudioMixer::fillStreamBlock(int16_t *dstStereo, size_t framesWanted) {
  if (!bgmFile_ || !bgmBlocks_)
    return false;
  size_t filled = 0;
  auto &rawBlock = rawBlock_;
  auto &pcm = blockPcm_;
  while (filled < framesWanted) {
    size_t avail = bgmStash_.size() / 2 - bgmStashPos_;
    if (avail == 0) {
      const uint32_t block = nextBlockIdx_;
      const uint32_t expectedFrames = std::min<uint32_t>(1024u, bgmFrames_ - block * 1024);
      const uint32_t length = imaBlockLength(expectedFrames, bgmChannels_);
      const uint32_t pos = bgmPoolOff_ + block * bgmStride_;
      if (pos != filePos_ && std::fseek(bgmFile_, long(pos), SEEK_SET) != 0)
        break;
      // Consume archive alignment padding too, avoiding a file seek for every 1024 frames.
      rawBlock.resize(paddedLength(length));
      if (std::fread(rawBlock.data(), 1, rawBlock.size(), bgmFile_) != rawBlock.size()) {
        filePos_ = 0;
        break;
      }
      filePos_ = pos + rawBlock.size();
      rawBlock.resize(length);
      uint16_t frames = 0, ch = 0;
      if (!ImaDecoder::decodeBlock(rawBlock, pcm, frames, ch) || ch != bgmChannels_ ||
          frames != expectedFrames)
        break;
      if (!block || block + 1 == bgmBlocks_)
        taperTrackEdges(pcm.data(), frames, ch, bgmRateHz_, !block, block + 1 == bgmBlocks_);
      nextBlockIdx_ = block + 1 == bgmBlocks_ ? 0 : block + 1;
      bgmStash_.resize(size_t(frames) * 2);
      if (ch == 2) {
        std::memcpy(bgmStash_.data(), pcm.data(), size_t(frames) * 2 * sizeof(int16_t));
      } else {
        for (uint16_t f = 0; f < frames; ++f) {
          bgmStash_[size_t(f) * 2] = pcm[f];
          bgmStash_[size_t(f) * 2 + 1] = pcm[f];
        }
      }
      bgmStashPos_ = skipFrames_;
      skipFrames_ = 0;
      avail = frames - bgmStashPos_;
    }
    size_t take = std::min(avail, framesWanted - filled);
    std::memcpy(dstStereo + filled * 2, bgmStash_.data() + bgmStashPos_ * 2,
                take * 2 * sizeof(int16_t));
    bgmStashPos_ += take;
    filled += take;
  }
  if (filled < framesWanted) {
    std::memset(dstStereo + filled * 2, 0, (framesWanted - filled) * 2 * sizeof(int16_t));
  }
  return filled == framesWanted;
}

void AudioMixer::stopSe(int channel) {
  auto &slot = seSlots_[channel];
  if (!slot.until)
    return;
  if (backend_.isNdsp()) {
    ndspChnWaveBufClear(1 + channel);
  } else if (backend_.isCsnd()) {
    CSND_SetPlayState(9 + channel, 0);
    csndExecCmds(true);
  }
  slot.until = 0;
}

void AudioMixer::stopAllSe() {
  for (int i = 0; i < kSeChannels; ++i)
    stopSe(i);
}

// Only the main thread owns SE channels. Never reuse DMA storage until
// playback has explicitly been stopped, even on a predicted cache hit.
int AudioMixer::reserveSe(size_t bytes, const std::string &key, uint32_t rate) {
  const auto now = svcGetSystemTick();
  int selected = 0;
  for (int i = 0; i < kSeChannels; ++i) {
    auto &slot = seSlots_[i];
    if (slot.key == key && slot.rate == rate && slot.capBytes >= bytes && slot.until <= now) {
      stopSe(i);
      return i;
    }
    if (slot.until < seSlots_[selected].until)
      selected = i;
  }
  stopSe(selected);
  auto &slot = seSlots_[selected];
  slot.key.clear();
  if (slot.capBytes >= bytes)
    return selected;

  // A single long effect may borrow unused space from other voices. Retire
  // the nearest-to-completion voice first only if the budget is exhausted.
  auto release = [&](int i) {
    stopSe(i);
    if (seSlots_[i].buf)
      linearFree(seSlots_[i].buf);
    seSlots_[i] = {};
  };
  release(selected);
  size_t total = bytes;
  for (const auto &s : seSlots_)
    total += s.capBytes;
  while (total > kSeBudget) {
    int next = -1;
    for (int i = 0; i < kSeChannels; ++i)
      if (seSlots_[i].buf && (next < 0 || seSlots_[i].until < seSlots_[next].until))
        next = i;
    if (next < 0)
      return -1;
    total -= seSlots_[next].capBytes;
    release(next);
  }
  slot.buf = static_cast<int16_t *>(linearAlloc(bytes));
  if (!slot.buf)
    return -1;
  slot.capBytes = bytes;
  return selected;
}

// Called with lock_ held. The actual decoded peaks bound the *sum* even
// when several full-volume battle sounds happen to be phase-coherent. Do
// not pump the BGM or boost trailing effects as each shorter sound ends.
void AudioMixer::reserveHeadroom(int channel, float &gain) {
  auto &next = seSlots_[channel];
  float sum = next.peak * gain;
  const auto now = svcGetSystemTick();
  for (int i = 0; i < kSeChannels; ++i) {
    const auto &s = seSlots_[i];
    if (i != channel && s.until > now)
      sum += s.peak * s.gain;
  }
  if (sum > kEffectsPeak) {
    const float factor = kEffectsPeak / sum;
    gain *= factor;
    for (int i = 0; i < kSeChannels; ++i) {
      auto &s = seSlots_[i];
      if (i == channel || s.until <= now)
        continue;
      s.gain *= factor;
      if (backend_.isNdsp()) {
        float mix[12] = {s.gain * std::min(1.0f - s.pan, 1.0f),
                         s.gain * std::min(1.0f + s.pan, 1.0f)};
        ndspChnSetMix(1 + i, mix);
      } else if (backend_.isCsnd()) {
        auto v = CSND_VOL(s.gain, s.pan);
        CSND_SetVol(9 + i, v, v);
      }
    }
  }
  next.gain = gain;
}

void AudioMixer::playSeOneShot(const ruina::pres::SeCue &cue) {
  if (!initialized_ || paused_)
    return;
  if (cue.name == "(OFF)") {
    MixerGuard guard(&lock_);
    stopAllSe();
    return;
  }
  if (cue.volume <= 0)
    return;
  auto it = index_.find(normalizeKey("sound", cue.name));
  if (it == index_.end() || it->second.totalFrames > kMaxSeFrames) {
    ++seErrors_;
    return;
  }
  const auto &entry = it->second;
  const bool choiceSwitch = it->first == "sound/スイッチ2";
  const float gain = choiceSwitch ? 0.46f : 0.80f;
  float vol = kMaster * gain * std::clamp(float(cue.volume) / 100.0f, 0.0f, 1.0f);
  uint32_t rate = (entry.sampleRate * std::clamp(cue.tempo, 50, 200)) / 100;
  float pan = std::clamp((float(cue.balance) - 50.0f) / 50.0f, -1.0f, 1.0f);

  // CSND expects a whole number of 32-bit words. Pad odd lengths with silence.
  const size_t bytes = ((entry.totalFrames + 1u) & ~1u) * sizeof(int16_t);
  int slotIdx;
  {
    MixerGuard guard(&lock_);
    slotIdx = reserveSe(bytes, it->first, rate);
  }
  if (slotIdx < 0) {
    ++seErrors_;
    return;
  }
  auto &slot = seSlots_[slotIdx];
  if (slot.key.empty()) {
    if (!readOneShot(entry.relPath.c_str(), slot.buf, entry.totalFrames, rate, identity_)) {
      ++seErrors_;
      return;
    }
    if (choiceSwitch)
      softenSwitch(slot.buf, entry.totalFrames); // Once per decode, never on a cache hit.
    if (entry.totalFrames & 1)
      slot.buf[entry.totalFrames] = 0;
    int peak = 0;
    for (uint32_t i = 0; i < entry.totalFrames; ++i)
      peak = std::max(peak, std::abs(int(slot.buf[i])));
    slot.peak = peak / 32768.0f;
    slot.key = it->first;
    slot.rate = rate;
  }

  // Serialize CSND command queue access with the fade worker, without
  // blocking BGM refills on one-shot disk reads or decoding.
  MixerGuard guard(&lock_);
  if (paused_)
    return;
  slot.pan = pan;
  reserveHeadroom(slotIdx, vol);
  if (backend_.isNdsp()) {
    int chn = 1 + slotIdx;
    ndspChnReset(chn);
    ndspChnSetInterp(chn, NDSP_INTERP_LINEAR);
    ndspChnSetRate(chn, rate);
    ndspChnSetFormat(chn, NDSP_FORMAT_MONO_PCM16);
    float mix[12] = {vol * std::clamp(1.0f - pan, 0.0f, 1.0f),
                     vol * std::clamp(1.0f + pan, 0.0f, 1.0f), 0};
    ndspChnSetMix(chn, mix);
    DSP_FlushDataCache(slot.buf, bytes);
    std::memset(&slot.wave, 0, sizeof(ndspWaveBuf));
    slot.wave.data_vaddr = slot.buf;
    slot.wave.nsamples = entry.totalFrames;
    ndspChnWaveBufAdd(chn, &slot.wave);
  } else if (backend_.isCsnd()) {
    int chn = 9 + slotIdx;
    GSPGPU_FlushDataCache(slot.buf, bytes);
    if (csndPlaySound(chn, SOUND_FORMAT_16BIT | SOUND_LINEAR_INTERP | SOUND_ONE_SHOT,
                               rate, vol, pan, slot.buf, nullptr, bytes) != 0) {
      ++seErrors_;
      return;
    }
  }
  // Include the final DMA quantum when budgeting overlapping sounds.
  slot.until = svcGetSystemTick() + uint64_t(entry.totalFrames) * SYSCLOCK_ARM11 / rate
               + SYSCLOCK_ARM11 / 200;
}

bool AudioMixer::init() {
  shutdown();
  if (!backend_.init()) {
    initialized_ = false;
    return false;
  }
  if (backend_.isNdsp()) {
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_POLYPHASE);
    ndspChnSetRate(0, 24000.0f);
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    float mix[12] = {bgmVolume_, bgmVolume_, 0};
    ndspChnSetMix(0, mix);
    for (int i = 0; i < kBuffers; ++i) {
      pcmBuf_[i] = static_cast<int16_t *>(linearAlloc(kStreamBytes));
      if (!pcmBuf_[i]) {
        shutdown();
        return false;
      }
      std::memset(pcmBuf_[i], 0, kStreamBytes);
      std::memset(&waveBuf_[i], 0, sizeof(ndspWaveBuf));
      waveBuf_[i].data_vaddr = pcmBuf_[i];
      waveBuf_[i].nsamples = kStreamFrames;
      waveBuf_[i].status = NDSP_WBUF_DONE;
    }
  }
  initialized_ = true;
  paused_ = false;
  stop_.store(false);
  // Refill independently of graphics stalls. On thread allocation failure
  // stepFrame continues servicing the device on the main thread.
  worker_ = threadCreate([](void *arg) {
    auto *self = static_cast<AudioMixer *>(arg);
    while (!self->stop_.load()) {
      self->refill();
      svcSleepThread(4000000LL);
    }
  }, this, 32768, 0x2f, -2, false);
  return true;
}

bool AudioMixer::retryInit() { return init(); }

void AudioMixer::shutdown() {
  if (worker_) {
    stop_.store(true);
    threadJoin(worker_, UINT64_MAX);
    threadFree(worker_);
    worker_ = nullptr;
  }
  stopAllSe();
  activeBgmName_.clear();
  fade_ = {};
  replacing_ = fadedOut_ = bgmFailed_ = false;
  closeBgmStream();
  if (initialized_ && backend_.isNdsp()) {
    for (int c = 0; c < 1 + kSeChannels; ++c)
      ndspChnWaveBufClear(c);
  }
  // Stop the device before releasing PCM buffers referenced by the mixer.
  backend_.shutdown();
  for (int i = 0; i < kBuffers; ++i) {
    if (pcmBuf_[i]) {
      linearFree(pcmBuf_[i]);
      pcmBuf_[i] = nullptr;
    }
    std::memset(&waveBuf_[i], 0, sizeof(ndspWaveBuf));
  }
  for (auto &s : seSlots_) {
    if (s.buf) {
      linearFree(s.buf);
      s = {};
    }
  }
  if (csndBgmBuf_) {
    linearFree(csndBgmBuf_);
    csndBgmBuf_ = nullptr;
    csndBgmBytes_ = 0;
  }
  initialized_ = false;
  firstSubmitted_ = false;
}

void AudioMixer::applyBgmGain() {
  deviceVolume_ = bgmVolume_ * fade_.gain;
  if (initialized_ && backend_.isNdsp()) {
    float mix[12] = {deviceVolume_ * std::clamp(1.0f - bgmPan_, 0.0f, 1.0f),
                     deviceVolume_ * std::clamp(1.0f + bgmPan_, 0.0f, 1.0f), 0};
    ndspChnSetMix(0, mix);
  } else if (csndPlaying_ && !paused_) {
    auto v = CSND_VOL(deviceVolume_, bgmPan_);
    CSND_SetVol(8, v, v);
    csndExecCmds(true);
  }
}

void AudioMixer::serviceFade(uint64_t now) {
  fade_.advance(now);
  if (deviceVolume_ != bgmVolume_ * fade_.gain)
    applyBgmGain();
  // The view continues to carry the last music name after 11520. Do not
  // restart it until a new play command or a genuine scene change arrives.
  if (fadedOut_ && !fade_.duration && bgmFile_)
    closeBgmStream();
}

void AudioMixer::syncBgm(const ruina::pres::SceneView &sv) {
  MixerGuard guard(&lock_);
  if (!initialized_ || paused_)
    return;
  const float volume = kMaster * std::clamp(sv.bgmVolume / 100.0f, 0.0f, 1.0f);
  const float pan = std::clamp((float(sv.bgmBalance) - 50) / 50, -1.0f, 1.0f);
  const float rate = std::clamp(sv.bgmTempo / 100.0f, 0.5f, 2.0f);
  const auto now = svcGetSystemTick();
  if (replacing_) {
    serviceFade(now);
    if (bgmFile_) {
      if (sv.bgmName == activeBgmName_) {
        // A transient layer went away before the old voice was retired.
        replacing_ = fadedOut_ = false;
        fade_.ramp(1.0f, 12, now, SYSCLOCK_ARM11);
      } else {
        return;
      }
    }
  }
  if (!replacing_ && bgmFile_ && sv.bgmName != activeBgmName_ && deviceVolume_ > 0) {
    // A raw channel reset at an arbitrary sample produces a full-band
    // impulse. Release the old channel without blocking the main thread.
    fade_.advance(now);
    fade_.ramp(0.0f, 12, now, SYSCLOCK_ARM11);
    replacing_ = fadedOut_ = true;
    return;
  }
  if (replacing_ || sv.bgmName != activeBgmName_ ||
      (sv.bgmPlayEvent && (fadedOut_ || bgmFailed_))) {
    replacing_ = false;
    // Retire the old voice *before* changing gain, balance or pitch.
    closeBgmStream();
    activeBgmName_ = sv.bgmName;
    fadedOut_ = bgmFailed_ = false;
    fade_ = {};
    if (activeBgmName_.empty())
      return;
    fade_.gain = sv.bgmFadeMs > 0 ? 0.0f : 1.0f;
    playCue(0, volume, pan, rate);
    bgmFailed_ = !openBgmStream(activeBgmName_);
    // The initial CSND ring fill may take several logic frames on Old 3DS.
    fade_.ramp(1.0f, sv.bgmFadeMs, svcGetSystemTick(), SYSCLOCK_ARM11);
  } else if (bgmFile_ && (volume != bgmVolume_ || pan != bgmPan_ || rate != bgmRate_)) {
    playCue(0, volume, pan, rate);
  }
  if (bgmFile_ && sv.bgmFadeOutMs >= 0) {
    const auto now = svcGetSystemTick();
    fade_.advance(now);
    fadedOut_ = true;
    fade_.ramp(0.0f, std::max(12, sv.bgmFadeOutMs), now, SYSCLOCK_ARM11);
    serviceFade(now);
  }
}

void AudioMixer::syncFromView(const ruina::pres::SceneView &sv) {
  syncBgm(sv);
  // Identical, simultaneous attacks are phase-coherent. Merging only
  // within one logic tick preserves deliberate echoes in subsequent ticks.
  for (size_t i = 0; i < sv.seCues.size(); ++i) {
    const auto &cue = sv.seCues[i];
    bool repeated = false;
    for (size_t j = i; j > 0; --j) {
      const auto &other = sv.seCues[j - 1];
      if (other.name == "(OFF)")
        break;
      if (other.name == cue.name && other.volume == cue.volume &&
          other.tempo == cue.tempo && other.balance == cue.balance) {
        repeated = true;
        break;
      }
    }
    if (!repeated)
      playSeOneShot(cue);
  }
}

void AudioMixer::playCue(uint32_t seqId, float volume, float pan, float rate) {
  (void)seqId;
  bgmVolume_ = std::clamp(volume, 0.0f, 1.0f);
  bgmPan_ = std::clamp(pan, -1.0f, 1.0f);
  const auto oldRate = bgmRate_;
  bgmRate_ = std::clamp(rate, 0.5f, 2.0f);
  if (initialized_ && backend_.isNdsp()) {
    ndspChnSetRate(0, float(bgmRateHz_) * bgmRate_);
  } else if (csndPlaying_ && !paused_ && oldRate != bgmRate_) {
    cursor_.advance(svcGetSystemTick());
    const auto timer = CSND_TIMER(uint32_t(float(bgmRateHz_) * bgmRate_));
    cursor_.period = 4 * timer;
    CSND_SetTimer(8, timer);
  }
  applyBgmGain();
}

void AudioMixer::pauseForLifecycle() {
  MixerGuard guard(&lock_);
  if (paused_)
    return;
  serviceFade(svcGetSystemTick());
  paused_ = true;
  stopAllSe();
  if (initialized_ && backend_.isNdsp()) {
    ndspChnSetPaused(0, true);
  } else if (initialized_ && backend_.isCsnd() && csndPlaying_) {
    CSND_SetPlayState(8, 0);
    csndExecCmds(true);
    cursor_.advance(svcGetSystemTick());
  }
}

void AudioMixer::resumeFromLifecycle() {
  MixerGuard guard(&lock_);
  if (!paused_)
    return;
  paused_ = false;
  fade_.last = svcGetSystemTick();
  if (initialized_ && backend_.isNdsp()) {
    ndspChnSetPaused(0, false);
  } else if (initialized_ && backend_.isCsnd() && csndPlaying_) {
    cursor_.last = svcGetSystemTick();
    CSND_SetPlayState(8, 1);
    csndExecCmds(false);
  }
}

void AudioMixer::stepFrame() {
  if (!worker_)
    refill();
}

void AudioMixer::refill() {
  MixerGuard guard(&lock_);
  if (initialized_ && !paused_ && bgmFile_)
    serviceFade(svcGetSystemTick());
  if (initialized_ && !paused_ && csndPlaying_) {
    cursor_.advance(svcGetSystemTick());
    bgmSamplePos_ = cursor_.frames;
    // Leave one whole chunk behind the estimated playhead for DMA safety.
    const auto consumed = (cursor_.frames - ringStartFrame_) / kChunk;
    if (consumed >= replaced_ + kChunks - 1) {
      ++underruns_;
      // More than a ring of stale data cannot be repaired by skipping
      // writes. Re-prime from the current musical position, including the
      // intra-block offset, so an old ring never plays for a second cycle.
      if (!primeCsnd(cursor_.frames)) {
        bgmFailed_ = true;
        closeBgmStream();
      }
      return;
    }
    while (replaced_ + 1 < consumed) {
      if (!refillChunk(replaced_ % kChunks)) {
        ++underruns_;
        bgmFailed_ = true;
        closeBgmStream();
        break;
      }
      ++replaced_;
    }
  }
  if (!initialized_ || paused_ || !backend_.isNdsp() || !bgmFile_)
    return;
  const int start = nextBuf_;
  for (int i = 0; i < kBuffers; ++i) {
    int idx = (start + i) % kBuffers;
    if (waveBuf_[idx].status == NDSP_WBUF_DONE && pcmBuf_[idx]) {
      if (firstSubmitted_ && std::all_of(std::begin(waveBuf_), std::end(waveBuf_),
          [](const ndspWaveBuf &b) { return b.status == NDSP_WBUF_DONE; }))
        ++underruns_;
      if (!fillStreamBlock(pcmBuf_[idx], kStreamFrames)) {
        ++underruns_;
        bgmFailed_ = true;
        closeBgmStream();
        return;
      }
      bgmSamplePos_ += kStreamFrames;
      DSP_FlushDataCache(pcmBuf_[idx], kStreamBytes);
      waveBuf_[idx].nsamples = kStreamFrames;
      ndspChnWaveBufAdd(0, &waveBuf_[idx]);
      ++submittedBlocks_;
      firstSubmitted_ = true;
      nextBuf_ = static_cast<uint8_t>((idx + 1) % kBuffers);
    }
  }
}

AudioDiag AudioMixer::diagnostics() const {
  MixerGuard guard(&lock_);
  AudioDiag d;
  d.backend = backend_.name();
  d.ndspRc = backend_.ndspRc();
  d.csndRc = backend_.csndRc();
  d.submittedBlocks = submittedBlocks_;
  d.underruns = underruns_;
  d.seErrors = seErrors_;
  d.savedBgmSamplePos = bgmSamplePos_;
  d.paused = paused_;
  d.retrySuggested = !backend_.ready() || index_.empty() || bgmFailed_;
  if (bgmFile_)
    d.activeBgm = activeBgmName_;
  return d;
}

} // namespace ruina::platform3ds
