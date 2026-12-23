#pragma once
#include "archive.hpp"
#include <cstdint>
#include <string>
#include <memory>
#include <unordered_map>
#include <vector>

namespace ruina::pres {

const char *exFontGlyph(char c);

enum class Language : uint8_t { Zh = 0, Ja = 1, Bilingual = 2 };

enum class TranslationStatus : uint8_t {
  Missing = 0,
  DraftUnapproved = 1,
  FlaggedUnapproved = 2,
  Approved = 3,
};

inline Language cycleLanguage(Language lang) {
  return static_cast<Language>((static_cast<uint8_t>(lang) + 1) % 3);
}

struct BilingualEntry {
  U recordId = 0;
  TranslationStatus status = TranslationStatus::Missing;
  Bytes ja;
  Bytes zh;
};

class BilingualStore {
  std::shared_ptr<const std::string> backing_;
  std::vector<BilingualEntry> entries_;
  std::unordered_map<U, size_t> byId_;
  std::unordered_map<Bytes, size_t> byJa_;

public:
  BilingualStore() = default;
  BilingualStore(Bytes stringsBin, Bytes identity);

  void load(Bytes stringsBin, Bytes identity);
  void loadOwned(std::string data, Bytes identity);
  bool empty() const { return entries_.empty(); }
  size_t size() const { return entries_.size(); }

  const BilingualEntry *findById(U recordId) const;
  const BilingualEntry *findByJa(const std::string &ja) const;

  // Control-token protection matching tools/align_bilingual.py ([[T00]], [[T01]], ...).
  static std::string protectControls(const std::string &raw,
                                     std::vector<std::string> &outControls);
  static std::string restoreControls(const std::string &protectedText,
                                     const std::vector<std::string> &controls);

  // Lookup raw JA (tries exact match first, then [[Txx]]-protected match with restoration).
  bool lookup(const std::string &rawJa, std::string &outZh,
              TranslationStatus *outStatus = nullptr) const;

  // A single printed line, including RM symbols and both languages if requested.
  std::string resolveLabel(const std::string &ja, Language lang) const;

  // Resolve display text for a given raw JA source string without elevating draft status.
  std::string resolveText(const std::string &ja, Language lang,
                          TranslationStatus *outStatus = nullptr) const;
};

} // namespace ruina::pres
