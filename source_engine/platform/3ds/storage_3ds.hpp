#pragma once

#include "experience.hpp"
#include "save.hpp"
#include <string>
#include <memory>
#include <array>

namespace ruina::platform3ds {

class Storage3DS : public ruina::SlotFiles, public ruina::pres::AnnotationFiles {
  std::string rootDir_;
  struct TitleSlot {
    std::array<std::string, 2> data;
    unsigned valid = 0;
    ruina::U noteGen = 0;
    std::string note;
  };
  struct TitleScan {
    std::array<TitleSlot, 6> slots;
    size_t remaining = 384 * 1024;
    int selected = -1;
    bool listed = false;
    std::array<bool, 12> present{};
  };
  std::unique_ptr<TitleScan> title_;

  std::string slotPath(ruina::U slot, ruina::U generation) const;
  void ensureDirs() const;
  bool writeAtomicVerified(const std::string &path, ruina::Bytes data) const;
  std::string readFileBytes(const std::string &path, size_t maxBytes) const;

public:
  explicit Storage3DS(std::string rootDir = "sdmc:/ruina3ds/save");

  // First title only. Save::load still validates the exact snapshot presented.
  void beginTitleScan();
  void keepContinueSlot(int slot);
  void dropTitleScan() { title_.reset(); }
  std::string read(ruina::U slot, ruina::U generation) override;
  int64_t modifiedTime(ruina::U slot, ruina::U generation) const override;
  bool clearDamaged(ruina::U slot, ruina::U side) override;
  bool replace(ruina::U slot, ruina::U generation, ruina::Bytes data) override;

  std::string readSidecar(ruina::U slot, ruina::U generation) override;
  bool writeSidecar(ruina::U slot, ruina::U generation, ruina::Bytes data) override;

  std::string readGallery() override { return readFileBytes(rootDir_ + "/gallery.bin", 12 + 512 * 133); }
  bool writeGallery(ruina::Bytes data) override {
    return data.size() >= 12 && data.size() <= 12 + 512 * 133 &&
           writeAtomicVerified(rootDir_ + "/gallery.bin", data);
  }
  bool savePreferences(const ruina::pres::UserPreferences &prefs) const;
  bool loadPreferences(ruina::pres::UserPreferences &outPrefs) const;
};

} // namespace ruina::platform3ds
