#pragma once
#include "archive.hpp"

namespace ruina::platform3ds {
// Bit-exact software decoder matching tools/ima.py 1024-frame RUINAUD blocks.
class ImaDecoder {
public:
  static bool decodeBlock(ruina::Bytes block, std::vector<int16_t> &outPcm,
                          uint16_t &outFrames, uint16_t &outChannels);
};

// Bounds cover all mono SE in the 1.21 audio index, including the 155203-frame earthquake.
constexpr size_t kMaxSeFrames = 160 * 1024;
bool readOneShot(const char *path, int16_t *out, size_t frames, unsigned rate, Bytes identity);
} // namespace ruina::platform3ds
