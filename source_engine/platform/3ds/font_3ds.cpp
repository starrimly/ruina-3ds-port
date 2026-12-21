#include "font_3ds.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ruina::platform3ds {

namespace {

inline uint16_t u16le(const uint8_t *p) {
  return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

inline uint32_t u32le(const uint8_t *p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}

bool readAllBytes(const char *path, std::vector<uint8_t> &out) {
  FILE *f = std::fopen(path, "rb");
  if (!f)
    return false;
  if (std::fseek(f, 0, SEEK_END) != 0) {
    std::fclose(f);
    return false;
  }
  long sz = std::ftell(f);
  if (sz <= 0 || sz > 512 * 1024) {
    std::fclose(f);
    return false;
  }
  std::rewind(f);
  out.resize(size_t(sz));
  size_t rd = std::fread(out.data(), 1, size_t(sz), f);
  std::fclose(f);
  if (rd != size_t(sz)) {
    out.clear();
    return false;
  }
  return true;
}

} // namespace

uint8_t Font3DS::mapSizeIdx(uint8_t px) {
  if (px <= 12)
    return 0;
  if (px <= 14)
    return 1;
  return 2;
}

bool Font3DS::isKinsokuNoStart(uint32_t cp) {
  switch (cp) {
  case 0x3001: // 、
  case 0x3002: // 。
  case 0xFF0C: // ，
  case 0xFF0E: // ．
  case 0xFF01: // ！
  case 0xFF1F: // ？
  case 0xFF1A: // ：
  case 0xFF1B: // ；
  case 0x2019: // ’
  case 0x201D: // ”
  case 0x300D: // 」
  case 0x300F: // 』
  case 0x3011: // 】
  case 0xFF09: // ）
  case 0x300B: // 》
  case 0x3009: // 〉
  case 0x2026: // …
  case 0x2014: // —
  case 0x30FB: // ・
  case ',':
  case '.':
  case '!':
  case '?':
  case ':':
  case ';':
  case ')':
  case ']':
    return true;
  default:
    return false;
  }
}

size_t Font3DS::texFormatBpp(GPU_TEXCOLOR fmt) {
  switch (fmt) {
  case GPU_RGBA8:
    return 32;
  case GPU_RGB8:
    return 24;
  case GPU_RGBA5551:
  case GPU_RGB565:
  case GPU_RGBA4:
  case GPU_LA8:
  case GPU_HILO8:
    return 16;
  case GPU_L8:
  case GPU_A8:
  case GPU_LA4:
  case GPU_ETC1A4:
    return 8;
  case GPU_L4:
  case GPU_A4:
  case GPU_ETC1:
    return 4;
  default:
    return 8;
  }
}

void Font3DS::setBudgetBytes(size_t maxBytes) {
  maxBytes_ = std::max<size_t>(maxBytes, 512u * 1024u);
  evictOldestIfNeeded(0);
}

void Font3DS::flushRetired(bool forceAll) {
  size_t writeIdx = 0;
  for (size_t i = 0; i < retired_.size(); ++i) {
    RetiredTex &r = retired_[i];
    // Wait two frame boundaries from the last actual sample so PICA200 command lists have
    // finished sampling any referenced texture memory before linearFree().
    if (forceAll || currentFrame_ >= r.retireFrame + 2) {
      if (r.t3x)
        Tex3DS_TextureFree(r.t3x);
      C3D_TexDelete(&r.tex);
      if (retiredBytes_ >= r.ramBytes)
        retiredBytes_ -= r.ramBytes;
      else
        retiredBytes_ = 0;
    } else {
      if (writeIdx != i)
        retired_[writeIdx] = r;
      ++writeIdx;
    }
  }
  retired_.resize(writeIdx);
}

void Font3DS::retirePage(PageTex &pt) {
  if (!pt.loaded)
    return;
  RetiredTex rt{};
  rt.tex = pt.tex;
  rt.t3x = pt.t3x;
  rt.retireFrame = pt.lastUsedFrame;
  rt.ramBytes = pt.ramBytes;
  retired_.push_back(rt);
  retiredBytes_ += pt.ramBytes;

  if (residentBytes_ >= pt.ramBytes)
    residentBytes_ -= pt.ramBytes;
  else
    residentBytes_ = 0;
  if (loadedCount_ > 0)
    --loadedCount_;

  std::memset(&pt.tex, 0, sizeof(C3D_Tex));
  pt.t3x = nullptr;
  pt.loaded = false;
  pt.ramBytes = 0;
}

void Font3DS::evictOldestIfNeeded(size_t incomingBytes) {
  while (residentBytes_ + incomingBytes > maxBytes_) {
    int victim = -1;
    uint64_t oldestFrame = UINT64_MAX;
    for (size_t i = 0; i < pages_.size(); ++i) {
      const PageTex &pt = pages_[i];
      // CRITICAL: Never evict a page already referenced in the current frame!
      if (!pt.loaded || pt.lastUsedFrame == currentFrame_)
        continue;
      if (pt.lastUsedFrame < oldestFrame) {
        oldestFrame = pt.lastUsedFrame;
        victim = int(i);
      }
    }
    if (victim < 0)
      break;
    retirePage(pages_[size_t(victim)]);
  }
  flushRetired(false);
}

void Font3DS::beginFrame(uint64_t frameIndex) {
  currentFrame_ = frameIndex > 0 ? frameIndex : (currentFrame_ + 1);
  flushRetired(false);
}

void Font3DS::shutdown() {
  for (auto &pt : pages_) {
    if (pt.loaded) {
      if (pt.t3x)
        Tex3DS_TextureFree(pt.t3x);
      C3D_TexDelete(&pt.tex);
      pt.t3x = nullptr;
      pt.loaded = false;
      pt.ramBytes = 0;
    }
  }
  flushRetired(true);
  residentBytes_ = 0;
  retiredBytes_ = 0;
  loadedCount_ = 0;
}

bool Font3DS::init(ruina::Bytes fontBin, ruina::Bytes identityBin) {
  shutdown();
  tiers_.clear();
  glyphs_.clear();
  pages_.clear();
  try {
    ruina::Archive arch(fontBin, "RUINFNT", identityBin);
    ruina::Bytes tbl = arch.get(2);
    if (tbl.size() < 8)
      return false;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(tbl.data());
    uint32_t scount = u32le(p);
    uint32_t gcount = u32le(p + 4);
    size_t need = 8 + size_t(scount) * 8 + size_t(gcount) * 20;
    if (scount != 6 || gcount > (tbl.size() - 8) / 20 || tbl.size() != need)
      return false;

    size_t off = 8;
    uint32_t maxPage = 0;
    tiers_.resize(scount);
    for (uint32_t i = 0; i < scount; ++i) {
      tiers_[i].fam = p[off];
      tiers_[i].px = p[off + 1];
      tiers_[i].lineHeight = p[off + 2];
      tiers_[i].baseline = p[off + 3];
      tiers_[i].pageStart = u16le(p + off + 4);
      tiers_[i].pageCount = u16le(p + off + 6);
      if (tiers_[i].fam != i / 3 || tiers_[i].px != 12 + (i % 3) * 2 ||
          tiers_[i].pageStart != maxPage || !tiers_[i].pageCount || tiers_[i].pageCount > 256)
        return false;
      maxPage = std::max<uint32_t>(maxPage, tiers_[i].pageStart + tiers_[i].pageCount);
      off += 8;
    }
    pages_.resize(maxPage);
    for (const auto &t : tiers_) {
      for (uint16_t li = 0; li < t.pageCount; ++li) {
        size_t gi = size_t(t.pageStart) + li;
        if (gi < pages_.size()) {
          pages_[gi].fam = t.fam;
          pages_[gi].px = t.px;
          pages_[gi].localIdx = li;
        }
      }
    }

    glyphs_.resize(gcount);
    for (uint32_t i = 0; i < gcount; ++i) {
      Glyph &g = glyphs_[i];
      g.cp = u32le(p + off);
      g.fam = p[off + 4];
      g.sizeIdx = p[off + 5];
      g.page = p[off + 6];
      g.x = u16le(p + off + 8);
      g.y = u16le(p + off + 10);
      g.w = u16le(p + off + 12);
      g.h = u16le(p + off + 14);
      g.advX64 = u16le(p + off + 16);
      g.xoff = static_cast<int8_t>(p[off + 18]);
      g.yoff = static_cast<int8_t>(p[off + 19]);
      if (g.fam > 1 || g.sizeIdx >= 3 || g.page >= tiers_[g.fam * 3 + g.sizeIdx].pageCount ||
          g.x + g.w > 512 || g.y + g.h > 512)
        return false;
      off += 20;
    }
    return !tiers_.empty() && !glyphs_.empty();
  } catch (const std::exception &) {
    return false;
  }
}

bool Font3DS::ensurePageLoaded(uint32_t pidx) {
  if (pidx >= pages_.size())
    return false;
  PageTex &pt = pages_[pidx];
  if (pt.loaded) {
    pt.lastUsedFrame = currentFrame_;
    return true;
  }

  // Avoid retrying the same failed read for every glyph / shadow / eye.
  if (pt.lastUsedFrame == currentFrame_)
    return false;
  pt.lastUsedFrame = currentFrame_;

  // Estimate incoming 512x512 A8 page (~256 KiB) and evict stale LRU pages safely.
  constexpr size_t kEstPageBytes = 512u * 512u;
  evictOldestIfNeeded(kEstPageBytes);

  char path[96];
  std::snprintf(path, sizeof(path), "romfs:/font/f%u_s%u_p%u.t3x",
                unsigned(pt.fam), unsigned(pt.px), unsigned(pt.localIdx));
  std::vector<uint8_t> raw;
  if (!readAllBytes(path, raw))
    return false;

  pt.t3x = Tex3DS_TextureImport(raw.data(), raw.size(), &pt.tex, nullptr, false);
  if (!pt.t3x)
    return false;

  // Use GPU_NEAREST with integer-snapped glyph coordinates for crisp 12/14/16px text.
  C3D_TexSetFilter(&pt.tex, GPU_NEAREST, GPU_NEAREST);
  const Tex3DS_SubTexture *sub0 = Tex3DS_GetSubTexture(pt.t3x, 0);
  if (sub0)
    pt.baseSub = *sub0;
  pt.ramBytes = (size_t(pt.tex.width) * size_t(pt.tex.height) * texFormatBpp(pt.tex.fmt)) / 8u;
  pt.lastUsedFrame = currentFrame_;
  pt.loaded = true;
  residentBytes_ += pt.ramBytes;
  ++loadedCount_;
  return true;
}

const Font3DS::Glyph *Font3DS::findGlyph(uint8_t fam, uint8_t sizeIdx, uint32_t cp) const {
  auto it = std::lower_bound(
      glyphs_.begin(), glyphs_.end(), cp,
      [fam, sizeIdx](const Glyph &g, uint32_t targetCp) {
        if (g.fam != fam)
          return g.fam < fam;
        if (g.sizeIdx != sizeIdx)
          return g.sizeIdx < sizeIdx;
        return g.cp < targetCp;
      });
  if (it != glyphs_.end() && it->fam == fam && it->sizeIdx == sizeIdx &&
      it->cp == cp) {
    return &(*it);
  }
  return nullptr;
}

uint32_t Font3DS::nextUtf8(std::string_view s, size_t &i) {
  const auto lead = uint8_t(s[i++]);
  if (lead < 0x80)
    return lead;
  if (lead < 0xc2 || lead > 0xf4)
    return '?';
  const unsigned tail = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
  if (s.size() - i < tail)
    return '?';
  uint32_t cp = lead & (0x3fu >> tail);
  for (unsigned j = 0; j < tail; ++j) {
    unsigned byte = uint8_t(s[i + j]);
    if ((byte & 0xc0) != 0x80)
      return '?';
    cp = (cp << 6) | (byte & 0x3f);
  }
  if ((tail == 2 && cp < 0x800) || (tail == 3 && cp < 0x10000) ||
      (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff)
    return '?';
  i += tail;
  return cp;
}

bool Font3DS::tryParseColorEscape(std::string_view s, size_t i, int &outIdx,
                                  size_t &outNext) {
  if (i + 4 > s.size() || s[i] != '\\')
    return false;
  char c = s[i + 1];
  if (c != 'C' && c != 'c')
    return false;
  if (s[i + 2] != '[')
    return false;
  size_t p = i + 3;
  if (p >= s.size() || s[p] < '0' || s[p] > '9')
    return false;
  int val = 0;
  while (p < s.size() && s[p] >= '0' && s[p] <= '9') {
    val = val * 10 + (s[p] - '0');
    if (val > 99)
      val = 99;
    ++p;
  }
  if (p >= s.size() || s[p] != ']')
    return false;
  outIdx = val;
  outNext = p + 1;
  return true;
}

float Font3DS::lineHeight(uint8_t fam, uint8_t px) const {
  uint8_t sidx = mapSizeIdx(px);
  size_t tidx = size_t(fam > 1 ? 0 : fam) * 3u + size_t(sidx);
  if (tidx < tiers_.size())
    return float(tiers_[tidx].lineHeight);
  return float(px + 2);
}

std::string Font3DS::fitLine(uint8_t fam, uint8_t px, const std::string &text,
                             float maxWidth) const {
  if (text.empty() || !(maxWidth > 0))
    return {};
  const uint8_t f = fam > 1 ? 0 : fam;
  const uint8_t size = mapSizeIdx(px);
  const auto *fallback = findGlyph(f, size, '?');
  const auto *dots = findGlyph(f, size, 0x2026);
  const float dotsWidth = dots ? dots->advX64 / 64.0f : measureWidth(f, px, "...");
  // Keep the last legal byte boundary with room for the ellipsis. The
  // full string may still fit, so reserve that space only upon overflow.
  float width = 0;
  size_t i = 0, cut = 0;
  while (i < text.size()) {
    size_t before = i;
    uint32_t cp = nextUtf8(text, i);
    if (cp == '\n' || cp == '\r' || (cp == '?' && text[before] != '?'))
      break;
    const auto *g = findGlyph(f, size, cp);
    if (!g)
      g = fallback;
    width += g ? g->advX64 / 64.0f : float(px / 2);
    if (width > maxWidth)
      break;
    if (i == text.size())
      return text;
    if (width + dotsWidth <= maxWidth && cp != ' ' && cp != 0x3000)
      cut = i;
  }
  if (dotsWidth > maxWidth)
    return {};
  return text.substr(0, cut) + (dots ? "…" : "...");
}

float Font3DS::measureWidth(uint8_t fam, uint8_t px, const std::string &utf8,
                            bool parseColorCodes) const {
  uint8_t f = fam > 1 ? 0 : fam;
  uint8_t sidx = mapSizeIdx(px);
  float w = 0.0f;
  size_t i = 0;
  while (i < utf8.size()) {
    if (parseColorCodes) {
      int cidx = 0;
      size_t nxt = 0;
      if (tryParseColorEscape(utf8, i, cidx, nxt)) {
        i = nxt;
        continue;
      }
    }
    uint32_t cp = nextUtf8(utf8, i);
    if (cp == '\n')
      break;
    if (cp == '\r')
      continue;
    const Glyph *g = findGlyph(f, sidx, cp);
    if (!g)
      g = findGlyph(f, sidx, '?');
    w += g ? (float(g->advX64) / 64.0f) : float(px / 2);
  }
  return w;
}

// Keep measurement, plain text and colored spans on the same line breaks.
bool Font3DS::wrapBefore(float used, float width, float advance, uint8_t fam, uint8_t size,
                         uint32_t cp, std::string_view rest, bool colors, bool moreLines,
                         const TextSpan *next, size_t count) const {
  if (width <= 0 || used <= 0)
    return false;
  const float edge = used + advance;
  if (edge > width + (isKinsokuNoStart(cp) ? 6.0f : 0.0f))
    return true;
  // Preserve the full visible length of a clipped, single-line label.
  if (!moreLines || edge + 24.0f <= width || isKinsokuNoStart(cp))
    return false;
  size_t i = 0;
  int color = 0;
  size_t end = 0;
  while (colors && tryParseColorEscape(rest, i, color, end))
    i = end;
  while (i == rest.size() && count) {
    rest = next++->text;
    --count;
    i = 0;
  }
  if (i >= rest.size())
    return false;
  const uint32_t following = nextUtf8(rest, i);
  if (following == '\n' || following == '\r')
    return false;
  const bool opening = cp == 0x300C || cp == 0x300E || cp == 0x3010 || cp == 0xFF08 ||
                       cp == 0x300A || cp == 0x3008 || cp == 0x201C || cp == 0x2018 ||
                       cp == '(' || cp == '[';
  const bool closing = isKinsokuNoStart(following);
  if (!opening && !closing)
    return false;
  const Glyph *g = findGlyph(fam, size, following);
  if (!g)
    return false;
  const float pair = advance + float(g->advX64) / 64.0f;
  const float limit = width + (closing ? 6.0f : 0.0f);
  return pair <= limit && used + pair > limit;
}

int Font3DS::countWrappedLines(float maxW, uint8_t fam, uint8_t px,
                               const std::string &utf8, int maxLines,
                               bool parseColorCodes, std::vector<size_t> *starts) const {
  if (starts) starts->assign(1, 0);
  if (utf8.empty())
    return 0;
  uint8_t f = fam > 1 ? 0 : fam;
  uint8_t sidx = mapSizeIdx(px);
  float penX = 0.0f;
  int lines = 1;
  size_t i = 0;
  while (i < utf8.size()) {
    if (parseColorCodes) {
      int cidx = 0;
      size_t nxt = 0;
      if (tryParseColorEscape(utf8, i, cidx, nxt)) {
        i = nxt;
        continue;
      }
    }
    const size_t begin = i;
    uint32_t cp = nextUtf8(utf8, i);
    if (cp == '\r')
      continue;
    if (cp == '\n') {
      if (lines >= maxLines)
        break;
      ++lines;
      if (starts) starts->push_back(i);
      penX = 0.0f;
      continue;
    }
    const Glyph *g = findGlyph(f, sidx, cp);
    if (!g)
      g = findGlyph(f, sidx, '?');
    float adv = g ? (float(g->advX64) / 64.0f) : float(px / 2);
    if (wrapBefore(penX, maxW, adv, f, sidx, cp, std::string_view(utf8).substr(i),
                   parseColorCodes, lines < maxLines)) {
      if (lines >= maxLines)
        break;
      ++lines;
      if (starts) starts->push_back(begin);
      penX = 0.0f;
    }
    penX += adv;
  }
  return lines;
}

void Font3DS::drawText(float x, float y, float maxW, u32 color, uint8_t fam, uint8_t px,
                       const std::string &utf8, int maxLines, float depth,
                       const u32 *colorPalette20) {
  if (utf8.empty() || !isReady())
    return;
  uint8_t f = fam > 1 ? 0 : fam;
  uint8_t sidx = mapSizeIdx(px);
  size_t tidx = size_t(f) * 3u + size_t(sidx);
  if (tidx >= tiers_.size())
    return;
  const SizeTier &tier = tiers_[tidx];

  u32 curColor = color;
  C2D_ImageTint tint{};
  C2D_PlainImageTint(&tint, curColor, 1.0f);

  float penX = x;
  float penY = y;
  int lines = 1;
  size_t i = 0;
  while (i < utf8.size()) {
    if (colorPalette20) {
      int cidx = 0;
      size_t nxt = 0;
      if (tryParseColorEscape(utf8, i, cidx, nxt)) {
        curColor = (cidx >= 0 && cidx < 20) ? colorPalette20[cidx] : color;
        C2D_PlainImageTint(&tint, curColor, 1.0f);
        i = nxt;
        continue;
      }
    }
    uint32_t cp = nextUtf8(utf8, i);
    if (cp == '\r')
      continue;
    if (cp == '\n') {
      ++lines;
      if (lines > maxLines)
        break;
      penX = x;
      penY += float(tier.lineHeight);
      continue;
    }
    const Glyph *g = findGlyph(f, sidx, cp);
    if (!g)
      g = findGlyph(f, sidx, '?');
    float adv = g ? (float(g->advX64) / 64.0f) : float(px / 2);

    if (wrapBefore(penX - x, maxW, adv, f, sidx, cp, std::string_view(utf8).substr(i),
                   colorPalette20 != nullptr, lines < maxLines)) {
      ++lines;
      if (lines > maxLines)
        break;
      penX = x;
      penY += float(tier.lineHeight);
    }

    if (g && g->w > 0 && g->h > 0) {
      uint32_t pidx = uint32_t(tier.pageStart) + g->page;
      if (ensurePageLoaded(pidx)) {
        PageTex &pt = pages_[pidx];
        float bw = float(pt.baseSub.width > 0 ? pt.baseSub.width : 512);
        float bh = float(pt.baseSub.height > 0 ? pt.baseSub.height : 512);
        float du = pt.baseSub.right - pt.baseSub.left;
        float dv = pt.baseSub.bottom - pt.baseSub.top;
        Tex3DS_SubTexture sub{};
        sub.width = g->w;
        sub.height = g->h;
        sub.left = pt.baseSub.left + du * (float(g->x) / bw);
        sub.right = pt.baseSub.left + du * (float(g->x + g->w) / bw);
        sub.top = pt.baseSub.top + dv * (float(g->y) / bh);
        sub.bottom = pt.baseSub.top + dv * (float(g->y + g->h) / bh);
        C2D_Image img{&pt.tex, &sub};
        float dx = std::floor(penX + float(g->xoff) + 0.5f);
        float dy = std::floor(penY + float(g->yoff) + 0.5f);
        C2D_DrawImageAt(img, dx, dy, depth, &tint, 1.0f, 1.0f);
      }
    }
    penX += adv;
  }
}

void Font3DS::drawTextShadowed(float x, float y, float maxW, u32 color, u32 shadowColor,
                               uint8_t fam, uint8_t px, const std::string &utf8,
                               int maxLines, float depth, const u32 *colorPalette20) {
  if (utf8.empty())
    return;
  if ((shadowColor >> 24) != 0) {
    // Shadow renders without color palette switching so every glyph gets uniform drop shadow.
    u32 shadowPalette[20];
    const u32 *sp = nullptr;
    if (colorPalette20) {
      for (int k = 0; k < 20; ++k)
        shadowPalette[k] = shadowColor;
      sp = shadowPalette;
    }
    drawText(x + 1.0f, y + 1.0f, maxW, shadowColor, fam, px, utf8, maxLines,
             depth - 0.002f, sp);
  }
  drawText(x, y, maxW, color, fam, px, utf8, maxLines, depth, colorPalette20);
}

void Font3DS::drawTextCentered(float cx, float y, float maxW, u32 color, uint8_t fam,
                               uint8_t px, const std::string &utf8, float depth,
                               u32 shadowColor) {
  if (utf8.empty())
    return;
  const auto label = maxW > 0.0f ? fitLine(fam, px, utf8, maxW) : utf8;
  float w = measureWidth(fam, px, label, false);
  float x = std::floor(cx - w * 0.5f + 0.5f);
  if ((shadowColor >> 24) != 0)
    drawTextShadowed(x, y, maxW, color, shadowColor, fam, px, label, 1, depth);
  else
    drawText(x, y, maxW, color, fam, px, label, 1, depth);
}

void Font3DS::drawTextRight(float rightX, float y, float maxW, u32 color, uint8_t fam,
                            uint8_t px, const std::string &utf8, float depth,
                            u32 shadowColor) {
  if (utf8.empty())
    return;
  const auto label = maxW > 0.0f ? fitLine(fam, px, utf8, maxW) : utf8;
  float w = measureWidth(fam, px, label, false);
  float x = std::floor(rightX - w + 0.5f);
  if ((shadowColor >> 24) != 0)
    drawTextShadowed(x, y, maxW, color, shadowColor, fam, px, label, 1, depth);
  else
    drawText(x, y, maxW, color, fam, px, label, 1, depth);
}

void Font3DS::drawSpans(float x, float y, float maxW, const TextSpan *spans, size_t count,
                        const u32 *palette20, u32 defaultColor, uint8_t fam, uint8_t px,
                        int maxLines, float depth) {
  if (!spans || count == 0 || !isReady())
    return;
  uint8_t f = fam > 1 ? 0 : fam;
  uint8_t sidx = mapSizeIdx(px);
  size_t tidx = size_t(f) * 3u + size_t(sidx);
  if (tidx >= tiers_.size())
    return;
  const SizeTier &tier = tiers_[tidx];

  float penX = x;
  float penY = y;
  int lines = 1;

  for (size_t s = 0; s < count && lines <= maxLines; ++s) {
    std::string_view sv = spans[s].text;
    if (sv.empty())
      continue;
    u32 col = (palette20 && spans[s].colorIdx < 20) ? palette20[spans[s].colorIdx] : defaultColor;
    C2D_ImageTint tint{};
    C2D_PlainImageTint(&tint, col, 1.0f);

    size_t i = 0;
    while (i < sv.size()) {
      uint32_t cp = nextUtf8(sv, i);
      if (cp == '\r')
        continue;
      if (cp == '\n') {
        ++lines;
        if (lines > maxLines)
          break;
        penX = x;
        penY += float(tier.lineHeight);
        continue;
      }
      const Glyph *g = findGlyph(f, sidx, cp);
      if (!g)
        g = findGlyph(f, sidx, '?');
      float adv = g ? (float(g->advX64) / 64.0f) : float(px / 2);

      if (wrapBefore(penX - x, maxW, adv, f, sidx, cp, sv.substr(i), false,
                     lines < maxLines, spans + s + 1, count - s - 1)) {
        ++lines;
        if (lines > maxLines)
          break;
        penX = x;
        penY += float(tier.lineHeight);
      }

      if (g && g->w > 0 && g->h > 0) {
        uint32_t pidx = uint32_t(tier.pageStart) + g->page;
        if (ensurePageLoaded(pidx)) {
          PageTex &pt = pages_[pidx];
          float bw = float(pt.baseSub.width > 0 ? pt.baseSub.width : 512);
          float bh = float(pt.baseSub.height > 0 ? pt.baseSub.height : 512);
          float du = pt.baseSub.right - pt.baseSub.left;
          float dv = pt.baseSub.bottom - pt.baseSub.top;
          Tex3DS_SubTexture sub{};
          sub.width = g->w;
          sub.height = g->h;
          sub.left = pt.baseSub.left + du * (float(g->x) / bw);
          sub.right = pt.baseSub.left + du * (float(g->x + g->w) / bw);
          sub.top = pt.baseSub.top + dv * (float(g->y) / bh);
          sub.bottom = pt.baseSub.top + dv * (float(g->y + g->h) / bh);
          C2D_Image img{&pt.tex, &sub};
          float dx = std::floor(penX + float(g->xoff) + 0.5f);
          float dy = std::floor(penY + float(g->yoff) + 0.5f);
          C2D_DrawImageAt(img, dx, dy, depth, &tint, 1.0f, 1.0f);
        }
      }
      penX += adv;
    }
  }
}

void Font3DS::drawSpansShadowed(float x, float y, float maxW, const TextSpan *spans,
                                size_t count, const u32 *palette20, u32 defaultColor,
                                u32 shadowColor, uint8_t fam, uint8_t px,
                                int maxLines, float depth) {
  if (!spans || count == 0)
    return;
  if ((shadowColor >> 24) != 0) {
    drawSpans(x + 1.0f, y + 1.0f, maxW, spans, count, nullptr, shadowColor, fam, px,
              maxLines, depth - 0.002f);
  }
  drawSpans(x, y, maxW, spans, count, palette20, defaultColor, fam, px, maxLines, depth);
}

} // namespace ruina::platform3ds
