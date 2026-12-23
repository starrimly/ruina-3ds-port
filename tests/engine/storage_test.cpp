#include "storage_3ds.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

int main() {
  namespace fs = std::filesystem;
  const auto root = fs::path("storage-test-" + std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count()));
  if (!fs::create_directory(root))
    return 1;
  ruina::platform3ds::Storage3DS storage(root.string());
  const auto file = root / "slot_0_g1.ruin";
  const auto backup = file.string() + ".bak";
  if (!storage.replace(0, 1, "first") || !storage.replace(0, 3, "second"))
    return 2;
  fs::rename(file, backup);
  std::ofstream(file.string() + ".tmp") << "partial";
  if (storage.read(0, 3) != "second" || !storage.replace(0, 5, "third") ||
      storage.read(0, 5) != "third" || fs::exists(backup))
    return 3;
  fs::create_directory(backup);
  std::ofstream(fs::path(backup) / "block") << "busy";
  if (storage.replace(0, 7, "fourth") || storage.read(0, 5) != "third")
    return 4;
  if (!storage.read(1, 0).empty())
    return 5;
  const auto damaged = root / "slot_1_g0.ruin";
  std::ofstream(damaged).close();
  if (storage.read(1, 0).empty())
    return 6;
  fs::resize_file(damaged, 1024 * 1024 + 1);
  const auto rejected = storage.read(1, 0);
  if (rejected.empty() || rejected.size() >= 60)
    return 7;
  fs::rename(damaged, damaged.string() + ".bak");
  if (storage.read(1, 0).empty())
    return 8;
  const auto annotation = root / "slot_0_g5.ann";
  if (!storage.readSidecar(0, 5).empty() || !storage.writeSidecar(0, 5, "memo") ||
      storage.readSidecar(0, 5) != "memo")
    return 9;
  fs::resize_file(annotation, 9 * 1024 * 1024);
  auto invalid = storage.readSidecar(0, 5);
  if (invalid.empty() || invalid.size() >= 28 || storage.read(0, 5) != "third")
    return 10;
  for (unsigned gen = 6; gen <= 20; ++gen)
    if (!storage.writeSidecar(0, gen, "memo"))
      return 11;
  int files = 0;
  for (const auto &entry : fs::directory_iterator(root))
    files += entry.path().extension() == ".ann";
  if (files != 2 || storage.readSidecar(0, 19) != "memo" || storage.readSidecar(0, 20) != "memo")
    return 12;
  ruina::pres::UserPreferences prefs;
  if (!storage.savePreferences(prefs) || !fs::exists(root / "prefs.bin") ||
      !storage.loadPreferences(prefs))
    return 13;
  // Undo the intentionally unreplaceable backup directory from case 4.
  fs::remove(fs::path(backup) / "block");
  fs::remove(backup);
  storage.beginTitleScan();
  if (!storage.read(0, 0).empty() || storage.read(0, 1) != "third") return 14;
  storage.keepContinueSlot(0);
  if (!storage.replace(0, 7, "latest") || storage.read(0, 1) != "latest") return 15;
  storage.beginTitleScan();
  storage.read(0, 0);
  storage.read(0, 1);
  storage.keepContinueSlot(0);
  storage.dropTitleScan(); // suspend or departure from title
  std::ofstream(file) << "external";
  if (storage.read(0, 1) != "external") return 16;
  storage.beginTitleScan();
  storage.read(0, 1);
  storage.keepContinueSlot(0); // incomplete pair
  std::ofstream(file) << "fresh";
  if (storage.read(0, 1) != "fresh") return 17;
  storage.beginTitleScan();
  storage.read(0, 0);
  storage.read(0, 1);
  storage.keepContinueSlot(0);
  if (!storage.read(0, 0).empty() || storage.read(0, 1) != "fresh") return 18;
  std::ofstream(file) << "uncached";
  if (storage.read(0, 1) != "uncached") return 19;
  if (!storage.writeSidecar(0, 1, "old note")) return 20;
  storage.beginTitleScan();
  storage.read(0,0);
  storage.read(0,1);
  storage.modifiedTime(0,1);
  storage.keepContinueSlot(0);
  storage.read(0,0);
  storage.read(0,1);
  if (storage.readSidecar(0,1) != "old note") return 21;
  if (!storage.writeSidecar(0, 1, "new note") || storage.readSidecar(0,1) != "new note") return 22;
  fs::remove_all(root);
  return 0;
}
