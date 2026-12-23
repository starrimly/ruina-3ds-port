#include "storage_3ds.hpp"
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <memory>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <filesystem>
#else
#include <unistd.h>
#include <dirent.h>
#endif
#include <sys/stat.h>

namespace ruina::platform3ds {

namespace {

constexpr size_t maxSaveBytes = 1024 * 1024;
// Largest accepted v3 header + eight tab records + strokes (metadata, label, points) + CRC.
constexpr size_t maxAnnotationBytes = 36 + 80 + 2048 * (12 + 24 + 1024 * 4) + 4;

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

std::string Storage3DS::readFileBytes(const std::string &path, size_t maxBytes) const {
  // SlotFiles reserves empty for absence. A short invalid header follows the
  // existing damage/recovery path without ever being treated as a free slot.
  const auto invalid = [] { return std::string(1, 0); };
  std::unique_ptr<FILE, decltype(&std::fclose)> f(std::fopen(path.c_str(), "rb"), &std::fclose);
  // Power loss between moving the old file and promoting the verified temp.
  if (!f && errno == ENOENT)
    f.reset(std::fopen((path + ".bak").c_str(), "rb"));
  if (!f)
    return errno == ENOENT ? std::string{} : invalid();
  if (std::fseek(f.get(), 0, SEEK_END) != 0)
    return invalid();
  const long length = std::ftell(f.get());
  if (length <= 0 || size_t(length) > maxBytes || std::fseek(f.get(), 0, SEEK_SET) != 0)
    return invalid();
  // One sequential SD read. Reject truncation and growth since the size check.
  std::string out(size_t(length), '\0');
  const bool failed = std::fread(out.data(), 1, out.size(), f.get()) != out.size() ||
                      std::fgetc(f.get()) != EOF || std::ferror(f.get());
  if (std::fclose(f.release()) != 0 || failed)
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
#ifdef _WIN32
  ok = ok && _commit(_fileno(f)) == 0;
#else
  ok = ok && fsync(fileno(f)) == 0;
#endif
  if (std::fclose(f) != 0)
    ok = false;
  if (!ok) {
    std::remove(tmp.c_str());
    return false;
  }
  // Read back temporary file before replacing destination to confirm SD integrity.
  std::string verify = readFileBytes(tmp, data.size());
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
    // The title already reads the timestamp. Reuse short, complete annotations
    // from this same open file. Larger notes still take the normal bounded path.
    char buf[1024];
    const bool capture = title_ && title_->selected < 0 && slot < title_->slots.size();
    size_t n = std::fread(buf, 1, capture ? sizeof(buf) : 36, f);
    bool complete = n && std::feof(f) && !std::ferror(f);
    if (!std::fclose(f) && capture && complete) {
      auto &record = title_->slots[slot];
      record.note.assign(buf, n);
      record.noteGen = generation;
    }
    if (auto time = pres::AnnotationStore::savedTime(Bytes(buf, std::min(n, size_t(36))), slot, generation))
      return time;
  }
  auto path = slotPath(slot, generation);
  struct stat info {};
  if (stat(path.c_str(), &info) == 0 ||
      (errno == ENOENT && stat((path + ".bak").c_str(), &info) == 0))
    return info.st_mtime;
  return 0;
}

void Storage3DS::beginTitleScan() {
  title_ = std::make_unique<TitleScan>();
#ifdef __3DS__
  // Avoid up to 24 failed SD opens, including the backup probes. Only trust
  // a complete directory listing, and allow FAT case-insensitive filenames.
  if (DIR *dir = opendir(rootDir_.c_str())) {
    for (;;) {
      errno = 0;
      auto *entry = readdir(dir);
      if (!entry) {
        title_->listed = errno == 0;
        break;
      }
      std::string name(entry->d_name);
      for (char &c : name) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
      if (name.size() == 18 && name.compare(14, 4, ".bak") == 0) name.resize(14);
      if (name.size() == 14 && name.compare(0, 5, "slot_") == 0 &&
          name[5] >= '0' && name[5] <= '5' && name.compare(6, 2, "_g") == 0 &&
          (name[8] == '0' || name[8] == '1') && name.compare(9, 5, ".ruin") == 0)
        title_->present[2 * (name[5] - '0') + name[8] - '0'] = true;
    }
    if (closedir(dir)) title_->listed = false;
  }
#endif
}

void Storage3DS::keepContinueSlot(int slot) {
  if (!title_) return;
  // Never combine a cached generation with an uncached one.
  if (slot < 0 || size_t(slot) >= title_->slots.size() || title_->slots[slot].valid != 3) {
    dropTitleScan();
    return;
  }
  title_->selected = slot;
  for (int i = 0; i < int(title_->slots.size()); ++i)
    if (i != slot) title_->slots[i] = {};
}

std::string Storage3DS::read(ruina::U slot, ruina::U generation) {
  const unsigned side = generation & 1;
  if (title_ && title_->selected >= 0) {
    if (int(slot) == title_->selected && slot < title_->slots.size()) {
      auto &snapshot = title_->slots[slot];
      if (snapshot.valid & (1u << side)) {
        auto data = std::move(snapshot.data[side]);
        snapshot.valid &= ~(1u << side);
        if (!snapshot.valid && snapshot.note.empty()) dropTitleScan();
        return data;
      }
    }
    dropTitleScan();
  }
  const bool absent = title_ && title_->listed && slot < title_->slots.size() &&
                      !title_->present[2 * slot + side];
  auto data = absent ? std::string{} : readFileBytes(slotPath(slot, generation), maxSaveBytes);
  if (title_ && slot < title_->slots.size() && data.size() <= title_->remaining) {
    auto &snapshot = title_->slots[slot];
    snapshot.data[side] = data;
    snapshot.valid |= 1u << side;
    title_->remaining -= data.size();
  }
  return data;
}

bool Storage3DS::clearDamaged(ruina::U slot, ruina::U side) {
  dropTitleScan();
  const auto path = slotPath(slot, side);
  return (std::remove((path + ".bak").c_str()) == 0 || errno == ENOENT) &&
         (std::remove(path.c_str()) == 0 || errno == ENOENT);
}

bool Storage3DS::replace(ruina::U slot, ruina::U generation, ruina::Bytes data) {
  dropTitleScan();
  return !data.empty() && data.size() <= maxSaveBytes &&
         writeAtomicVerified(slotPath(slot, generation), data);
}

std::string Storage3DS::readSidecar(ruina::U slot, ruina::U generation) {
  if (title_ && title_->selected >= 0) {
    auto cache = std::move(title_);
    const auto &snap = cache->slots[cache->selected];
    if (slot == unsigned(cache->selected) && !snap.valid && snap.noteGen == generation &&
        !snap.note.empty())
      return snap.note;
  }
  std::string p = rootDir_ + "/slot_" + std::to_string(slot) + "_g" +
                  std::to_string(generation) + ".ann";
  return readFileBytes(p, maxAnnotationBytes);
}

bool Storage3DS::writeSidecar(ruina::U slot, ruina::U generation,
                              ruina::Bytes data) {
  dropTitleScan();
  std::string p = rootDir_ + "/slot_" + std::to_string(slot) + "_g" +
                  std::to_string(generation) + ".ann";
  if (data.empty() || data.size() > maxAnnotationBytes || !writeAtomicVerified(p, data))
    return false;
  // Only canonical names for this slot, after promoting the verified new file.
  const auto prefix = "slot_" + std::to_string(slot) + "_g";
  auto prune = [&](const std::string &name) {
    if (name.compare(0, prefix.size(), prefix) != 0)
      return;
    const auto digits = name.substr(prefix.size());
    if (digits.empty() || digits[0] < '0' || digits[0] > '9')
      return;
    char *end = nullptr;
    auto gen = std::strtoul(digits.c_str(), &end, 10);
    if (gen < generation && generation - gen > 1 && digits == std::to_string(gen) + ".ann")
      std::remove((rootDir_ + "/" + name).c_str());
  };
#ifdef _WIN32
  for (const auto &entry : std::filesystem::directory_iterator(rootDir_))
    if (entry.is_regular_file())
      prune(entry.path().filename().string());
#else
  if (auto *dir = opendir(rootDir_.c_str())) {
    while (auto *entry = readdir(dir))
      prune(entry->d_name);
    closedir(dir);
  }
#endif
  return true;
}

bool Storage3DS::savePreferences(const ruina::pres::UserPreferences &prefs) const {
  return writeAtomicVerified(rootDir_ + "/prefs.bin", prefs.serialize());
}

bool Storage3DS::loadPreferences(ruina::pres::UserPreferences &outPrefs) const {
  std::string bytes = readFileBytes(rootDir_ + "/prefs.bin", 20);
  if (bytes.empty() && rootDir_ == "sdmc:/ruina3ds/save")
    bytes = readFileBytes(rootDir_ + "/../prefs.bin", 20);
  return ruina::pres::UserPreferences::deserialize(bytes, outPrefs);
}

} // namespace ruina::platform3ds
