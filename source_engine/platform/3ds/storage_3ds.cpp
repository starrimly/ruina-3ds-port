#include "storage_3ds.hpp"
#include <cerrno>
#include <cstdio>
#ifdef _WIN32
#include <direct.h>
#endif
#include <sys/stat.h>

namespace ruina::platform3ds {

namespace {

void mkDirSafe(const std::string &p) {
#ifdef _WIN32
  _mkdir(p.c_str());
#else
  mkdir(p.c_str(), 0777);
#endif
}

} // namespace

Storage3DS::Storage3DS(std::string rootDir) : rootDir_(std::move(rootDir)) {}

void Storage3DS::ensureDirs() const {
  if (rootDir_.rfind("sdmc:/ruina3ds/", 0) == 0)
    mkDirSafe("sdmc:/ruina3ds");
  mkDirSafe(rootDir_);
}

std::string Storage3DS::readFileBytes(const std::string &path, bool slot) const {
  // SlotFiles reserves empty for absence. A short invalid header follows the
  // existing damage/recovery path without ever being treated as a free slot.
  const auto invalid = [slot] { return slot ? std::string(1, 0) : std::string{}; };
  FILE *f = std::fopen(path.c_str(), "rb");
  // Power loss between moving the old file and promoting the verified temp.
  if (!f && errno == ENOENT)
    f = std::fopen((path + ".bak").c_str(), "rb");
  if (!f)
    return errno == ENOENT ? std::string{} : invalid();
  std::string out;
  char buf[4096];
  while (true) {
    size_t n = std::fread(buf, 1, sizeof(buf), f);
    if (slot && out.size() + n > 1024 * 1024) {
      std::fclose(f);
      return invalid();
    }
    if (n > 0)
      out.append(buf, n);
    if (n < sizeof(buf))
      break;
  }
  const bool failed = std::ferror(f) || out.empty();
  if (std::fclose(f) != 0 || failed)
    return invalid();
  return out;
}

bool Storage3DS::writeAtomicVerified(const std::string &path,
                                     ruina::Bytes data) const {
  ensureDirs();
  std::string tmp = path + ".tmp";
  FILE *f = std::fopen(tmp.c_str(), "wb");
  if (!f)
    return false;
  size_t written = 0;
  if (!data.empty())
    written = std::fwrite(data.data(), 1, data.size(), f);
  bool ok = (written == data.size()) && (std::fflush(f) == 0);
  if (std::fclose(f) != 0)
    ok = false;
  if (!ok) {
    std::remove(tmp.c_str());
    return false;
  }
  // Read back temporary file before replacing destination to confirm SD integrity.
  std::string verify = readFileBytes(tmp);
  if (verify != data) {
    std::remove(tmp.c_str());
    return false;
  }
  // FAT rename cannot replace an existing file. Never unlink the only copy.
  const std::string backup = path + ".bak";
  struct stat info {};
  const bool hadOld = stat(path.c_str(), &info) == 0;
  if ((!hadOld && errno != ENOENT) ||
      (hadOld && (!S_ISREG(info.st_mode) ||
                  (std::remove(backup.c_str()) != 0 && errno != ENOENT) ||
                  std::rename(path.c_str(), backup.c_str()) != 0))) {
    std::remove(tmp.c_str());
    return false;
  }
  if (std::rename(tmp.c_str(), path.c_str()) != 0) {
    if (hadOld)
      std::rename(backup.c_str(), path.c_str());
    std::remove(tmp.c_str());
    return false;
  }
  if (hadOld || stat(backup.c_str(), &info) == 0)
    std::remove(backup.c_str());
  return true;
}

std::string Storage3DS::slotPath(ruina::U slot, ruina::U generation) const {
  return rootDir_ + "/slot_" + std::to_string(slot) + "_g" +
         std::to_string(generation & 1) + ".ruin";
}

int64_t Storage3DS::modifiedTime(ruina::U slot, ruina::U generation) const {
  // Some SD archives report st_mtime == 0. The annotation prefix is optional.
  const auto ann = rootDir_ + "/slot_" + std::to_string(slot) + "_g" +
                   std::to_string(generation) + ".ann";
  if (FILE *f = std::fopen(ann.c_str(), "rb")) {
    char buf[36];
    size_t n = std::fread(buf, 1, sizeof(buf), f);
    std::fclose(f);
    if (auto time = pres::AnnotationStore::savedTime(Bytes(buf, n), slot, generation))
      return time;
  }
  auto path = slotPath(slot, generation);
  struct stat info {};
  if (stat(path.c_str(), &info) == 0 ||
      (errno == ENOENT && stat((path + ".bak").c_str(), &info) == 0))
    return info.st_mtime;
  return 0;
}

std::string Storage3DS::read(ruina::U slot, ruina::U generation) {
  return readFileBytes(slotPath(slot, generation), true);
}

bool Storage3DS::replace(ruina::U slot, ruina::U generation, ruina::Bytes data) {
  return writeAtomicVerified(slotPath(slot, generation), data);
}

std::string Storage3DS::readSidecar(ruina::U slot, ruina::U generation) {
  std::string p = rootDir_ + "/slot_" + std::to_string(slot) + "_g" +
                  std::to_string(generation) + ".ann";
  return readFileBytes(p);
}

bool Storage3DS::writeSidecar(ruina::U slot, ruina::U generation,
                              ruina::Bytes data) {
  std::string p = rootDir_ + "/slot_" + std::to_string(slot) + "_g" +
                  std::to_string(generation) + ".ann";
  return writeAtomicVerified(p, data);
}

bool Storage3DS::savePreferences(const ruina::pres::UserPreferences &prefs) const {
  return writeAtomicVerified("sdmc:/ruina3ds/prefs.bin", prefs.serialize());
}

bool Storage3DS::loadPreferences(ruina::pres::UserPreferences &outPrefs) const {
  std::string bytes = readFileBytes("sdmc:/ruina3ds/prefs.bin");
  return ruina::pres::UserPreferences::deserialize(bytes, outPrefs);
}

} // namespace ruina::platform3ds
