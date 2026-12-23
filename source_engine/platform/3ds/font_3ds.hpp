#pragma once

#include "archive.hpp"
#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ruina::platform3ds {

struct TextSpan {
  std::string_view text;
  uint8_t colorIdx = 0;
};

class Font3DS {
  struct SizeTier {
    uint8_t fam = 0;
    uint8_t px = 14;
    uint8_t lineHeight = 16;
    uint8_t baseline = 12;
    uint16_t pageStart = 0;
    uint16_t pageCount = 0;
  };

  struct Glyph {
    uint32_t cp = 0;
    uint8_t fam = 0;
    uint8_t sizeIdx = 0;
    uint8_t page = 0;
    uint16_t x = 0, y = 0, w = 0, h = 0;
    uint16_t advX64 = 0;
    int8_t xoff = 0, yoff = 0;
  };

  struct PageTex {
    C3D_Tex tex{};
    Tex3DS_Texture t3x = nullptr;
    Tex3DS_SubTexture baseSub{};
    bool loaded = false;
    uint8_t fam = 0;
    uint8_t px = 14;
    uint16_t localIdx = 0;
    uint64_t lastUsedFrame = 0;
    size_t ramBytes = 0;
  };

  struct RetiredTex {
    C3D_Tex tex{};
    Tex3DS_Texture t3x = nullptr;
    uint64_t retireFrame = 0;
    size_t ramBytes = 0;
  };

  // A8 tiles for uncommon glyphs once only two full pages remain in budget.
  struct Cell {
    const Glyph *glyph = nullptr;
    uint64_t used = 0;
  };
  PageTex overflow_{};
  std::vector<Cell> cells_;
  size_t pinnedPages_ = 0;
  void drawGlyph(const Glyph &g, uint32_t page, float x, float y, float z, C2D_ImageTint &tint);

  std::vector<SizeTier> tiers_;
  std::vector<Glyph> glyphs_;
  std::vector<PageTex> pages_;
  std::vector<RetiredTex> retired_;

  uint64_t currentFrame_ = 1;
  size_t maxBytes_ = 2u * 1024u * 1024u; // Old 3DS 2 MiB budget by default
  size_t residentBytes_ = 0;
  size_t retiredBytes_ = 0;
  size_t loadedCount_ = 0;

  void flushRetired(bool forceAll);
  void retirePage(PageTex &pt);
  void evictOldestIfNeeded(size_t incomingBytes);
  bool ensurePageLoaded(uint32_t pidx);

  static uint8_t mapSizeIdx(uint8_t px);
  static bool isKinsokuNoStart(uint32_t cp);
  bool wrapBefore(float used, float width, float advance, uint8_t fam, uint8_t size,
                  uint32_t cp, std::string_view rest, bool colors, bool moreLines,
                  const TextSpan *next = nullptr, size_t count = 0) const;
  static size_t texFormatBpp(GPU_TEXCOLOR fmt);
  static uint32_t nextUtf8(std::string_view s, size_t &i);
  static bool tryParseColorEscape(std::string_view s, size_t i, int &outIdx,
                                  size_t &outNext);

  const Glyph *findGlyph(uint8_t fam, uint8_t sizeIdx, uint32_t cp) const;

public:
  ~Font3DS() { shutdown(); }

  void setBudgetBytes(size_t maxBytes);
  bool init(ruina::Bytes fontBin, ruina::Bytes identityBin);
  void beginFrame(uint64_t frameIndex);
  void shutdown();

  bool warmHeadingPage(std::string_view text);
  bool isReady() const { return !tiers_.empty() && !glyphs_.empty(); }
  size_t residentBytes() const { return residentBytes_ + retiredBytes_; }
  size_t budgetBytes() const { return maxBytes_; }
  size_t loadedPageCount() const { return loadedCount_; }

  int baseline(uint8_t fam, uint8_t px) const {
    const size_t index = std::min<int>(fam, 1) * 3 + mapSizeIdx(px);
    return index < tiers_.size() ? tiers_[index].baseline : px;
  }
  float lineHeight(uint8_t fam, uint8_t px) const;
  // Fit one plain-text label to a pixel budget, retaining complete UTF-8 codepoints.
  std::string fitLine(uint8_t fam, uint8_t px, const std::string &text, float maxWidth) const;
  float measureWidth(uint8_t fam, uint8_t px, const std::string &utf8,
                     bool parseColorCodes = false) const;
  int countWrappedLines(float maxW, uint8_t fam, uint8_t px,
                        const std::string &utf8, int maxLines = 16,
                        bool parseColorCodes = false, std::vector<size_t> *starts = nullptr) const;

  struct ParallelPage {
    std::string ja, zh;
    int index = 0, count = 1;
  };
  ParallelPage pairedPage(const std::string &ja, const std::string &zh, int width,
                          uint8_t family, int turn) const;

  void drawText(float x, float y, float maxW, u32 color, uint8_t fam, uint8_t px,
                const std::string &utf8, int maxLines = 16, float depth = 0.68f,
                const u32 *colorPalette20 = nullptr);

  void drawTextShadowed(float x, float y, float maxW, u32 color, u32 shadowColor,
                        uint8_t fam, uint8_t px, const std::string &utf8,
                        int maxLines = 16, float depth = 0.68f,
                        const u32 *colorPalette20 = nullptr);

  void drawTextCentered(float cx, float y, float maxW, u32 color, uint8_t fam,
                        uint8_t px, const std::string &utf8, float depth = 0.68f,
                        u32 shadowColor = 0);

  void drawTextRight(float rightX, float y, float maxW, u32 color, uint8_t fam,
                     uint8_t px, const std::string &utf8, float depth = 0.68f,
                     u32 shadowColor = 0);

  void drawSpans(float x, float y, float maxW, const TextSpan *spans, size_t count,
                 const u32 *palette20, u32 defaultColor, uint8_t fam, uint8_t px,
                 int maxLines = 16, float depth = 0.68f);

  void drawSpansShadowed(float x, float y, float maxW, const TextSpan *spans,
                         size_t count, const u32 *palette20, u32 defaultColor,
                         u32 shadowColor, uint8_t fam, uint8_t px,
                         int maxLines = 16, float depth = 0.68f);
};

} // namespace ruina::platform3ds
