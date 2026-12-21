#pragma once
#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace ruina::pres::name_entry {

constexpr size_t byteLimit = 36;  // The existing input buffer accepts 12 three-byte characters.
constexpr size_t pageSize = 18;
struct Syllable {
  std::string_view spelling;
  std::string_view characters;
};

inline constexpr Syllable syllables[] = {
#include "name_pinyin.inc"
};

// All characters here and in the generated index are single three-byte Hanzi.
// Incomplete syllables show the first spelling with the requested prefix.
inline Syllable lookup(std::string_view prefix) {
  if (prefix.empty())
    return {"", "王李张刘陈杨黄赵吴周小云星月夜风雪龙林白石叶夏花江安乐秋尘明天雨青羽梦心"};
  auto it = std::lower_bound(std::begin(syllables), std::end(syllables), prefix,
                             [](const Syllable &s, std::string_view p) { return s.spelling < p; });
  return it != std::end(syllables) && it->spelling.substr(0, prefix.size()) == prefix
             ? *it : Syllable{};
}

inline int pages(Syllable s) {
  return int((s.characters.size() / 3 + pageSize - 1) / pageSize);
}

inline std::vector<std::string> grid(Syllable s, int page) {
  std::vector<std::string> cells(50);
  for (size_t i = 0; i < pageSize; ++i) {
    size_t pos = (size_t(page) * pageSize + i) * 3;
    if (pos < s.characters.size())
      cells[i] = s.characters.substr(pos, 3);
  }
  if (pages(s) > 1) {
    cells[18] = "←";
    cells[19] = "→";
  }
  constexpr std::string_view letters = "qwertyuiopasdfghjkl zxcvbnm";
  for (size_t i = 0; i < letters.size(); ++i)
    cells[i+20] = letters[i];
  cells[39] = "清空";
  cells[47] = "·";
  cells[48] = "删除";
  cells[49] = "确定";
  return cells;
}

} // namespace ruina::pres::name_entry
