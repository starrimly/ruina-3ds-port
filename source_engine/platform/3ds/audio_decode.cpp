#include "audio_decode.hpp"
#include "audio_ima.hpp"
#include <cstdio>

namespace ruina::platform3ds {
bool ImaDecoder::decodeBlock(ruina::Bytes block, std::vector<int16_t> &outPcm,
                             uint16_t &outFrames, uint16_t &outChannels) {
  if (block.size() < 4)
    return false;
  outFrames = static_cast<uint16_t>(uint8_t(block[0]) | (uint8_t(block[1]) << 8));
  outChannels = static_cast<uint16_t>(uint8_t(block[2]) | (uint8_t(block[3]) << 8));
  if (outFrames == 0 || outFrames > 1024 || (outChannels != 1 && outChannels != 2))
    return false;
  size_t headerEnd = 4 + size_t(outChannels) * 4;
  size_t codes = size_t(outFrames - 1) * outChannels;
  if (block.size() != headerEnd + (codes + 1) / 2 ||
      ((codes & 1) && (uint8_t(block.back()) & 0xf0)))
    return false;

  std::array<int, 2> pred{0, 0};
  std::array<int, 2> index{0, 0};
  outPcm.assign(size_t(outFrames) * outChannels, 0);
  for (uint16_t c = 0; c < outChannels; ++c) {
    size_t off = 4 + size_t(c) * 4;
    int16_t p = static_cast<int16_t>(uint8_t(block[off]) | (uint8_t(block[off + 1]) << 8));
    uint8_t idx = uint8_t(block[off + 2]);
    if (idx > 88 || block[off + 3] != 0)
      return false;
    pred[c] = p;
    index[c] = idx;
    outPcm[c] = p;
  }

  size_t pos = headerEnd;
  for (uint16_t f = 1; f < outFrames; ++f) {
    for (uint16_t c = 0; c < outChannels; ++c) {
      size_t byteIdx = pos + size_t((f - 1) * outChannels + c) / 2;
      uint8_t b = uint8_t(block[byteIdx]);
      uint8_t nib = (((f - 1) * outChannels + c) & 1) ? ((b >> 4) & 0xF) : (b & 0xF);
      int step = kStepTable[index[c]];
      int diff = step >> 3;
      if (nib & 1)
        diff += step >> 2;
      if (nib & 2)
        diff += step >> 1;
      if (nib & 4)
        diff += step;
      if (nib & 8)
        diff = -diff;
      pred[c] = std::clamp(pred[c] + diff, -32768, 32767);
      index[c] = std::clamp(index[c] + kIndexTable[nib], 0, 88);
      outPcm[size_t(f) * outChannels + c] = static_cast<int16_t>(pred[c]);
    }
  }
  return true;
}

bool readOneShot(const char *path, int16_t *out, size_t frames, unsigned rate, Bytes identity) {
  if (!out || !frames || frames > kMaxSeFrames || !rate)
    return false;
  FILE *f = std::fopen(path, "rb");
  if (!f)
    return false;
  // One sequential read. Even the longest SE is < 96 KiB compressed.
  long size = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1;
  if (size < 124 || size > 96 * 1024) {
    std::fclose(f);
    return false;
  }
  std::rewind(f);
  std::string data(size_t(size), 0);
  bool complete = std::fread(data.data(), 1, data.size(), f) == data.size();
  std::fclose(f);
  if (!complete)
    return false;
  try {
    Archive clip(data, "RUINAUD", identity);
    std::vector<int16_t> block;
    size_t offset = 0;
    U next = 1;
    clip.each([&](U id, Bytes raw) {
      uint16_t n = 0, ch = 0;
      check(id == next++ && ImaDecoder::decodeBlock(raw, block, n, ch) &&
                ch == 1 && offset + n <= frames, "bad SE block");
      std::copy(block.begin(), block.end(), out + offset);
      offset += n;
    });
    if (offset != frames)
      return false;
  } catch (const std::runtime_error &) {
    return false;
  }
  // Two milliseconds to/from silence, adjusted to the actual playback rate.
  size_t ramp = std::min(frames / 2, size_t(rate / 500));
  for (size_t i = 0; i < ramp; ++i) {
    float weight = float(i) / float(ramp);
    out[i] = int16_t(out[i] * weight);
    out[frames - 1 - i] = int16_t(out[frames - 1 - i] * weight);
  }
  return true;
}

} // namespace ruina::platform3ds
