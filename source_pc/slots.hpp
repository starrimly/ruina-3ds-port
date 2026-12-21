#pragma once
#include "save.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif
namespace ruina {
class DiskSlots final : public SlotFiles {
  std::filesystem::path root;
  std::filesystem::path path(U slot, U generation) const {
    check(slot < 6 && generation < 2, "bad save slot");
    return root / ("slot-" + std::to_string(slot) + "-" +
                   std::to_string(generation) + ".ruin");
  }

public:
  explicit DiskSlots(std::filesystem::path folder) : root(std::move(folder)) {}
  std::string read(U slot, U generation) override {
    auto file = path(slot, generation);
    if (!std::filesystem::exists(file))
      return {};
    std::ifstream f(file, std::ios::binary | std::ios::ate);
    auto n = f.tellg();
    check(n > 0 && n <= 1024 * 1024, "inaccessible or invalid save");
    std::string s(size_t(n), 0);
    f.seekg(0);
    check(bool(f.read(s.data(), n)), "short save read");
    return s;
  }
  bool replace(U slot, U generation, Bytes data) override {
    std::filesystem::create_directories(root);
    auto file = path(slot, generation), temp = file;
    temp += ".tmp";
#ifdef _WIN32
    int fd = _wopen(temp.c_str(), _O_CREAT | _O_EXCL | _O_BINARY | _O_WRONLY,
                    _S_IREAD | _S_IWRITE);
    if (fd < 0)
      return false;
    FILE *f = _fdopen(fd, "wb");
    if (!f) {
      _close(fd);
      return false;
    }
#else
    FILE *f = fopen(temp.c_str(), "wbx");
#endif
    if (!f)
      return false;
    bool ok =
        fwrite(data.data(), 1, data.size(), f) == data.size() && fflush(f) == 0;
#ifdef _WIN32
    if (ok)
      ok = _commit(_fileno(f)) == 0;
#else
    if (ok)
      ok = fsync(fileno(f)) == 0;
#endif
    if (fclose(f) != 0 || !ok)
      return false;
    std::filesystem::rename(temp, file);
    return true;
  }
};
} // namespace ruina
