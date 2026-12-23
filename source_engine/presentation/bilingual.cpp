#include "bilingual.hpp"
#include <cctype>

namespace ruina::pres {

namespace {

bool isAsciiAlpha(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool isAsciiDigit(char c) { return c >= '0' && c <= '9'; }

// Match exact regex from tools/align_bilingual.py:
// r'\\(?:[A-Za-z](?:\[(?:\d+|\\[Vv]\[\d+\])\])?|.)|[¥￥][A-Za-z]|%[sd]|\$[A-Za-z]|\]\]|\[\[|\n|\t'
size_t matchControlTokenLen(const std::string &s, size_t i) {
  const size_t n = s.size();
  if (i >= n)
    return 0;
  unsigned char ch = static_cast<unsigned char>(s[i]);

  if (ch == '\n' || ch == '\t')
    return 1;

  if (ch == '[' && i + 1 < n && s[i + 1] == '[')
    return 2;
  if (ch == ']' && i + 1 < n && s[i + 1] == ']')
    return 2;

  if (ch == '%' && i + 1 < n && (s[i + 1] == 's' || s[i + 1] == 'd'))
    return 2;

  if (ch == '$' && i + 1 < n && isAsciiAlpha(s[i + 1]))
    return 2;

  // UTF-8 '¥' (0xC2 0xA5) + [A-Za-z]
  if (ch == 0xC2 && i + 2 < n && static_cast<unsigned char>(s[i + 1]) == 0xA5 &&
      isAsciiAlpha(s[i + 2]))
    return 3;

  // UTF-8 '￥' (0xEF 0xBF 0xA5) + [A-Za-z]
  if (ch == 0xEF && i + 3 < n && static_cast<unsigned char>(s[i + 1]) == 0xBF &&
      static_cast<unsigned char>(s[i + 2]) == 0xA5 && isAsciiAlpha(s[i + 3]))
    return 4;

  if (ch == '\\' && i + 1 < n) {
    char next = s[i + 1];
    if (isAsciiAlpha(next)) {
      if (i + 2 < n && s[i + 2] == '[') {
        size_t p = i + 3;
        if (p < n && isAsciiDigit(s[p])) {
          while (p < n && isAsciiDigit(s[p]))
            ++p;
          if (p < n && s[p] == ']')
            return (p + 1) - i;
        } else if (p + 3 < n && s[p] == '\\' && (s[p + 1] == 'V' || s[p + 1] == 'v') &&
                   s[p + 2] == '[') {
          size_t q = p + 3;
          if (q < n && isAsciiDigit(s[q])) {
            while (q < n && isAsciiDigit(s[q]))
              ++q;
            if (q + 1 < n && s[q] == ']' && s[q + 1] == ']')
              return (q + 2) - i;
          }
        }
      }
      return 2;
    }
    // Single-char escape: \. \| \! \^ \> \< \$ \_ \\ etc. (exclude newline)
    if (next != '\n') {
      size_t end = i + 2;
      while (end < n && (static_cast<unsigned char>(s[end]) & 0xc0) == 0x80)
        ++end;
      return end - i;
    }
  }

  return 0;
}

} // namespace

BilingualStore::BilingualStore(Bytes stringsBin, Bytes identity) {
  load(stringsBin, identity);
}

void BilingualStore::load(Bytes stringsBin, Bytes identity) {
  loadOwned(std::string(stringsBin),identity);
}

void BilingualStore::loadOwned(std::string data, Bytes identity) {
  auto stable = std::make_shared<const std::string>(std::move(data));
  const Bytes stringsBin(*stable);
  entries_.clear();
  byId_.clear();
  byJa_.clear();
  backing_ = std::move(stable);
  Archive ar(stringsBin, "RUINSTR", identity);
  const U count = word(stringsBin, 16); // length validated by Archive
  entries_.reserve(count);
  byId_.reserve(count);
  byJa_.reserve(count);
  ar.each([&](U id, Bytes rec) {
    check(rec.size() >= 9, "bad string record");
    uint8_t st = static_cast<uint8_t>(rec[0]);
    check(st <= 3, "bad string status");
    U jaLen = word(rec, 1);
    U zhLen = word(rec, 5);
    check(uint64_t(9) + jaLen + zhLen == rec.size(), "string record bounds");
    BilingualEntry entry;
    entry.recordId = id;
    entry.status = static_cast<TranslationStatus>(st);
    entry.ja = rec.substr(9, jaLen);
    entry.zh = rec.substr(9 + jaLen, zhLen);
    size_t idx = entries_.size();
    entries_.push_back(std::move(entry));
    byId_[id] = idx;
    // Prefer translated entry if duplicate JA keys exist across units.
    auto [it, inserted] = byJa_.emplace(entries_.back().ja, idx);
    if (!inserted && entries_[it->second].zh.empty() && !entries_.back().zh.empty()) {
      it->second = idx;
    }
  });
}

const BilingualEntry *BilingualStore::findById(U recordId) const {
  auto it = byId_.find(recordId);
  return it == byId_.end() ? nullptr : &entries_[it->second];
}

const BilingualEntry *BilingualStore::findByJa(const std::string &ja) const {
  auto it = byJa_.find(ja);
  return it == byJa_.end() ? nullptr : &entries_[it->second];
}

std::string BilingualStore::protectControls(const std::string &raw,
                                            std::vector<std::string> &outControls) {
  outControls.clear();
  std::string out;
  out.reserve(raw.size() + 16);
  for (size_t i = 0; i < raw.size();) {
    size_t mlen = matchControlTokenLen(raw, i);
    if (mlen > 0) {
      size_t idx = outControls.size();
      outControls.push_back(raw.substr(i, mlen));
      out += "[[T";
      if (idx < 10)
        out.push_back('0');
      out += std::to_string(idx);
      out += "]]";
      i += mlen;
    } else {
      out.push_back(raw[i]);
      ++i;
    }
  }
  return out;
}

std::string BilingualStore::restoreControls(const std::string &protectedText,
                                            const std::vector<std::string> &controls) {
  if (controls.empty() || protectedText.find("[[T") == std::string::npos)
    return protectedText;
  std::string out;
  out.reserve(protectedText.size() + 16);
  const size_t n = protectedText.size();
  for (size_t i = 0; i < n;) {
    if (i + 6 < n && protectedText[i] == '[' && protectedText[i + 1] == '[' &&
        protectedText[i + 2] == 'T' && isAsciiDigit(protectedText[i + 3])) {
      size_t p = i + 3;
      size_t idx = 0;
      while (p < n && isAsciiDigit(protectedText[p])) {
        idx = idx * 10 + size_t(protectedText[p] - '0');
        ++p;
      }
      if (p + 1 < n && protectedText[p] == ']' && protectedText[p + 1] == ']') {
        if (idx < controls.size())
          out += controls[idx];
        i = p + 2;
        continue;
      }
    }
    out.push_back(protectedText[i]);
    ++i;
  }
  return out;
}

bool BilingualStore::lookup(const std::string &rawJa, std::string &outZh,
                            TranslationStatus *outStatus) const {
  outZh.clear();
  if (const BilingualEntry *e = findByJa(rawJa)) {
    if (outStatus)
      *outStatus = e->status;
    outZh = e->zh;
    return true;
  }
  std::vector<std::string> controls;
  std::string prot = protectControls(rawJa, controls);
  if (!controls.empty()) {
    if (const BilingualEntry *e = findByJa(prot)) {
      if (outStatus)
        *outStatus = e->status;
      if (!e->zh.empty())
        outZh = restoreControls(std::string(e->zh), controls);
      return true;
    }
  }
  if (outStatus)
    *outStatus = TranslationStatus::Missing;
  return false;
}

const char *exFontGlyph(char c) {
  static const char *kUpper[26] = {
      "♠", "♣", "◆", "♥", "☆", "★", "●", "○", "◆", "◇", "■", "□", "▲",
      "△", "▼", "▽", "◎", "※", "†", "‡", "♂", "♀", "↑", "↓", "→", "←"};
  static const char *kLower[26] = {
      "†", "◆", "★", "○", "◇", "☆", "♪", "♥", "●", "◎", "※", "‡", "↑",
      "↓", "→", "←", "▲", "△", "▼", "▽", "■", "□", "☆", "★", "♠", "♣"};
  if (c >= 'A' && c <= 'Z')
    return kUpper[c - 'A'];
  if (c >= 'a' && c <= 'z')
    return kLower[c - 'a'];
  return nullptr;
}

std::string BilingualStore::resolveLabel(const std::string &ja, Language lang) const {
  auto text = resolveText(ja, lang);
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '$' && i + 1 < text.size()) {
      if (auto *symbol = exFontGlyph(text[i + 1])) {
        out += symbol;
        ++i;
        continue;
      }
    }
    if (text[i] == '\n')
      out += " / ";
    else
      out += text[i];
  }
  return out;
}

std::string BilingualStore::resolveText(const std::string &ja, Language lang,
                                        TranslationStatus *outStatus) const {
  if (lang == Language::Ja && !outStatus)
    return ja;
  std::string zh;
  bool found = lookup(ja, zh, outStatus);
  if (!found)
    return ja;
  const bool hasZh = !zh.empty();
  switch (lang) {
  case Language::Ja:
    return ja;
  case Language::Zh:
    return hasZh ? zh : ja;
  case Language::Bilingual:
    if (!hasZh || zh == ja)
      return ja;
    return ja + "\n" + zh;
  }
  return ja;
}

} // namespace ruina::pres
