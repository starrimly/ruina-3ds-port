#pragma once

#include "experience.hpp"
#include "save.hpp"
#include <string>

namespace ruina::platform3ds {

class Storage3DS : public ruina::SlotFiles, public ruina::pres::AnnotationFiles {
  std::string rootDir_;
  std::string slotPath(ruina::U slot, ruina::U generation) const;
  void ensureDirs() const;
  bool writeAtomicVerified(const std::string &path, ruina::Bytes data) const;
  std::string readFileBytes(const std::string &path, bool slot = false) const;

public:
  explicit Storage3DS(std::string rootDir = "sdmc:/ruina3ds/save");

  std::string read(ruina::U slot, ruina::U generation) override;
  int64_t modifiedTime(ruina::U slot, ruina::U generation) const override;
  bool replace(ruina::U slot, ruina::U generation, ruina::Bytes data) override;

  std::string readSidecar(ruina::U slot, ruina::U generation) override;
  bool writeSidecar(ruina::U slot, ruina::U generation, ruina::Bytes data) override;

  bool savePreferences(const ruina::pres::UserPreferences &prefs) const;
  bool loadPreferences(ruina::pres::UserPreferences &outPrefs) const;
};

} // namespace ruina::platform3ds
