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
  fs::remove_all(root);
  return 0;
}
