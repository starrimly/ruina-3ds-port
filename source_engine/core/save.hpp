#pragma once
#include "vm.hpp"
namespace ruina {
// A platform writes only the inactive generation and confirms it by readback.
struct SlotFiles {
  virtual std::string read(U slot, U generation) = 0;
  virtual bool replace(U slot, U generation, Bytes data) = 0;
  virtual int64_t modifiedTime(U, U) const { return 0; }
  virtual ~SlotFiles() = default;
};
struct SavePreview {
  U generation, playSeconds, mapId, gold;
};
struct Save {
  static SavePreview inspect(const VM &, Bytes, U slot, U side);
  static std::string serialize(const VM &, U slot, U generation, U seconds);
  static U restore(VM &, Bytes, U slot);
  static U write(SlotFiles &, const VM &, U slot, U seconds);
  static U load(SlotFiles &, VM &, U slot, bool allowRecovery = false,
                U *playSeconds = nullptr);

private:
  // Validation and load use the same decoder. Null target means inspect only.
  static SavePreview decode(const VM &source, Bytes, U slot, VM *target);
};
} // namespace ruina
