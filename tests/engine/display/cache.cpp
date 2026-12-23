#include "font_3ds.hpp"
#include "tex_cache_3ds.hpp"
#include <fstream>
#include <iostream>
using namespace ruina::platform3ds;

static std::string read(const char *path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error(path);
  return {std::istreambuf_iterator<char>(in), {}};
}
int main() {
  Font3DS font;
  TexCache3DS tex;
  font.setBudgetBytes(2 << 20);
  tex.setBudgetBytes(5 << 20);
  auto data = read("work/bake/font/font.bin"), identity = read("work/bake/identity.bin");
  const char *path = "work/bake/tex/tex_index.bin";
  if (!font.init(data, identity) || !tex.loadIndex(path)) return 2;
  auto index = read(path);
  auto get16 = [&](size_t pos) { return uint8_t(index.at(pos)) + 256 * uint8_t(index.at(pos + 1)); };
  std::vector<std::string> keys;
  std::vector<size_t> bytes;
  for (size_t off = 12; off < index.size();) {
    size_t k = get16(off), n = get16(off + 2);
    if (get16(off + 4) >= 300 && get16(off + 6) >= 200) {
      keys.push_back(index.substr(off + 12, k));
      auto extent = [](int n) { int x = 8; while (x < n) x *= 2; return x; };
      bytes.push_back(4 * extent(get16(off + 4)) * extent(get16(off + 6)));
    }
    off += 12 + k + n;
  }
  if (keys.size() < 12) return 3;
  // Sample four distinct atlas pages per size, using the actual glyph table.
  std::string samples[2][2][4];
  auto u32at = [&](size_t off) {
    return uint32_t(uint8_t(data.at(off))) | (uint32_t(uint8_t(data.at(off + 1))) << 8) |
           (uint32_t(uint8_t(data.at(off + 2))) << 16) | (uint32_t(uint8_t(data.at(off + 3))) << 24);
  };
  size_t table = u32at(76) + u32at(140);
  for (size_t pos = table + 56; pos + 20 <= data.size(); pos += 20) {
    auto cp = u32at(pos);
    auto field = [&](size_t offset) {
      return uint8_t(data.at(pos + offset)) + 256 * uint8_t(data.at(pos + offset + 1));
    };
    if ((field(8) % 8) + field(12) > 24 || (field(10) % 8) + field(14) > 24) {
      std::cerr << "glyph exceeds overflow cell: " << cp << '\n';
      return 4;
    }
    const int family = data[pos + 4], size = data[pos + 5], page = data[pos + 6];
    if (cp < 0x4e00 || cp > 0x9fff || !size || page >= 4) continue;
    samples[family][size - 1][page] = {char(0xe0 | cp >> 12), char(0x80 | ((cp >> 6) & 63)), char(0x80 | (cp & 63))};
  }
  size_t peakTex = 0, peakFont = 0;
  int misses = 0, rejected = 0;
  std::string deferred;
  for (int frame = 1; frame <= 120; ++frame) {
    font.beginFrame(frame);
    tex.beginFrame(2 * frame);
    if (!deferred.empty()) {
      const auto split = deferred.find('/');
      if (!tex.get(deferred.substr(0, split), deferred.substr(split + 1))) ++misses;
      deferred.clear();
      tex.beginFrame(2 * frame + 1);
    }
    size_t pinned = 0;
    for (int i = 0; i < 4; ++i) {
      auto &key = keys[(frame * 4 + i) % keys.size()];
      auto split = key.find('/');
      const auto size = bytes[(frame * 4 + i) % keys.size()];
      if (!tex.get(key.substr(0, split), key.substr(split + 1))) {
        if (pinned + size <= tex.budgetBytes()) ++misses;
        ++rejected;
        deferred = key;
        std::cerr << "texture miss frame=" << frame << " key=" << key << " used=" << tex.residentBytes() << '\n';
      } else pinned += size;
      peakTex = std::max(peakTex, tex.residentBytes());
    }
    for (int size : {14, 16}) {
      int before = drawnGlyphs;
      std::string text;
      for (auto &glyph : samples[frame % 2][(size - 14) / 2]) text += glyph;
      font.drawText(0, 0, 304, 0, frame % 2, size, text);
      if (drawnGlyphs - before != 4) ++misses;
      peakFont = std::max(peakFont, font.residentBytes());
    }
  }
  // Dialogue, two history lines and mixed-size UI can reference >8 A8 pages.
  for (int frame = 121; frame <= 124; ++frame) {
    font.beginFrame(frame);
    int before = drawnGlyphs;
    for (int family : {0, 1})
      for (int size : {14, 16}) {
        std::string text;
        for (auto &glyph : samples[family][(size - 14) / 2]) text += glyph;
        font.drawText(0, 0, 304, 0, family, size, text);
      }
    font.drawText(0, 0, 304, 0, 0, 14, "准备妥当再来。");
    if (drawnGlyphs - before != 23) {
      std::cerr << "mixed page glyphs " << drawnGlyphs - before << "/23" << '\n';
      ++misses;
    }
    peakFont = std::max(peakFont, font.residentBytes());
  }
  std::cout << "host frame simulation peak texture=" << peakTex << " font=" << peakFont
            << " over-budget rejections=" << rejected << " unexpected misses=" << misses << '\n';
  return misses || peakTex > tex.budgetBytes() || peakFont > font.budgetBytes();
}
