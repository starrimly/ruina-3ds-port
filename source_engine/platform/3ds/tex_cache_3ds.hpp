#pragma once

#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#include <cstddef>
#include <cstdint>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace ruina::platform3ds {

struct TexEntry {
  C3D_Tex tex{};
  Tex3DS_Texture t3x = nullptr;
  Tex3DS_SubTexture baseSub{};
  uint16_t origW = 0;
  uint16_t origH = 0;
  bool hasAlpha = true;
  size_t ramBytes = 0;
  uint64_t lastUsedFrame = 0;
};

class TexCache3DS {
  struct IndexItem {
    std::string relPath;
    uint16_t w = 0;
    uint16_t h = 0;
    bool hasAlpha = true;
    uint64_t failedFrame = 0;
  };

  struct RetiredTex {
    C3D_Tex tex{};
    Tex3DS_Texture t3x = nullptr;
    uint64_t retireFrame = 0;
    size_t ramBytes = 0;
  };

  std::unordered_map<std::string, IndexItem> index_;
  std::unordered_map<std::string, std::list<std::pair<std::string, TexEntry>>::iterator> cacheMap_;
  std::list<std::pair<std::string, TexEntry>> lru_;
  std::vector<RetiredTex> retired_;

  uint64_t currentFrame_ = 1;
  size_t maxBytes_ = 5u * 1024u * 1024u; // Old 3DS 5 MiB budget by default
  size_t curBytes_ = 0;
  size_t retiredBytes_ = 0;

  void flushRetired(bool forceAll);
  void evictIfNeeded(size_t incoming);
  static size_t texFormatBpp(GPU_TEXCOLOR fmt);
  static std::string normalizeKey(const std::string &category, const std::string &name);

public:
  explicit TexCache3DS(size_t maxBytes = 5u * 1024u * 1024u) : maxBytes_(maxBytes) {}
  ~TexCache3DS() { clear(); }

  void setBudgetBytes(size_t maxBytes);
  void beginFrame(uint64_t frameIndex);
  bool loadIndex(const char *romfsIndexPath);
  const TexEntry *get(const std::string &category, const std::string &name);
  void clear();

  size_t entryCount() const { return index_.size(); }
  size_t loadedCount() const { return lru_.size(); }
  size_t residentBytes() const { return curBytes_ + retiredBytes_; }
  size_t budgetBytes() const { return maxBytes_; }

  static Tex3DS_SubTexture subRect(const TexEntry &e, int x, int y, int w, int h);
};

} // namespace ruina::platform3ds
