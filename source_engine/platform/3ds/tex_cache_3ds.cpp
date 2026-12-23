#include "tex_cache_3ds.hpp"
#include <algorithm>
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

bool readBinaryFile(const char *path, std::vector<uint8_t> &out) {
  FILE *f = std::fopen(path, "rb");
  if (!f)
    return false;
  if (std::fseek(f, 0, SEEK_END) != 0) {
    std::fclose(f);
    return false;
  }
  long sz = std::ftell(f);
  if (sz <= 0 || sz > 5 * 1024 * 1024) {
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

size_t TexCache3DS::texFormatBpp(GPU_TEXCOLOR fmt) {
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
    return 32;
  }
}

std::string TexCache3DS::normalizeKey(const std::string &category, const std::string &name) {
  std::string s = category + "/" + name;
  for (char &c : s) {
    if (c >= 'A' && c <= 'Z')
      c = char(c - 'A' + 'a');
    else if (c == '\\')
      c = '/';
  }
  return s;
}

void TexCache3DS::setBudgetBytes(size_t maxBytes) {
  maxBytes_ = std::max<size_t>(maxBytes, 1024u * 1024u);
  evictIfNeeded(0);
}

void TexCache3DS::beginFrame(uint64_t frameIndex) {
  currentFrame_ = frameIndex > 0 ? frameIndex : (currentFrame_ + 1);
  flushRetired(false);
}

void TexCache3DS::flushRetired(bool forceAll) {
  size_t writeIdx = 0;
  for (size_t i = 0; i < retired_.size(); ++i) {
    RetiredTex &r = retired_[i];
    if (forceAll || currentFrame_ > r.retireFrame) {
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

void TexCache3DS::clear() {
  for (auto &kv : lru_) {
    if (kv.second.t3x)
      Tex3DS_TextureFree(kv.second.t3x);
    C3D_TexDelete(&kv.second.tex);
  }
  lru_.clear();
  cacheMap_.clear();
  curBytes_ = 0;
  flushRetired(true);
  retiredBytes_ = 0;
}

void TexCache3DS::evictIfNeeded(size_t incoming) {
  while (!lru_.empty() && curBytes_ + retiredBytes_ + incoming > maxBytes_) {
    // Walk from oldest (back) to find an entry not referenced during the current frame.
    bool evictedAny = false;
    for (auto it = lru_.end(); it != lru_.begin();) {
      --it;
      if (it->second.lastUsedFrame == currentFrame_)
        continue;
      RetiredTex rt{};
      rt.tex = it->second.tex;
      rt.t3x = it->second.t3x;
      rt.retireFrame = it->second.lastUsedFrame;
      rt.ramBytes = it->second.ramBytes;
      retired_.push_back(rt);
      retiredBytes_ += rt.ramBytes;

      if (curBytes_ >= it->second.ramBytes)
        curBytes_ -= it->second.ramBytes;
      else
        curBytes_ = 0;

      cacheMap_.erase(it->first);
      lru_.erase(it);
      evictedAny = true;
      break;
    }
    if (!evictedAny)
      break;
    flushRetired(false);
  }
  // Old entries already beyond their DMA safety window can be freed
  // before the next linear allocation, even on a cold scene transition.
  flushRetired(false);
}

bool TexCache3DS::loadIndex(const char *romfsIndexPath) {
  std::vector<uint8_t> buf;
  if (!readBinaryFile(romfsIndexPath, buf))
    return false;
  if (buf.size() < 12 || std::memcmp(buf.data(), "RUINTEX\0", 8) != 0)
    return false;
  uint32_t count = u32le(buf.data() + 8);
  if (!count || count > (buf.size() - 12) / 12)
    return false;
  size_t off = 12;
  index_.clear();
  index_.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    if (off + 12 > buf.size())
      return false;
    uint16_t klen = u16le(buf.data() + off);
    uint16_t flen = u16le(buf.data() + off + 2);
    uint16_t w = u16le(buf.data() + off + 4);
    uint16_t h = u16le(buf.data() + off + 6);
    bool alpha = buf[off + 8] != 0;
    off += 12;
    if (!w || !h || w > 1024 || h > 1024 || off + klen + flen > buf.size())
      return false;
    std::string key(reinterpret_cast<const char *>(buf.data() + off), klen);
    off += klen;
    std::string rel(reinterpret_cast<const char *>(buf.data() + off), flen);
    off += flen;
    index_[key] = IndexItem{"romfs:/tex/" + rel, w, h, alpha, 0};
  }
  return true;
}

const TexEntry *TexCache3DS::get(const std::string &category, const std::string &name) {
  if (name.empty() || name == "(OFF)")
    return nullptr;
  std::string key = normalizeKey(category, name);
  auto cit = cacheMap_.find(key);
  if (cit != cacheMap_.end()) {
    lru_.splice(lru_.begin(), lru_, cit->second);
    cit->second->second.lastUsedFrame = currentFrame_;
    return &cit->second->second;
  }

  auto iit = index_.find(key);
  if (iit == index_.end() || iit->second.failedFrame == currentFrame_)
    return nullptr;
  iit->second.failedFrame = currentFrame_;

  std::vector<uint8_t> raw;
  if (!readBinaryFile(iit->second.relPath.c_str(), raw))
    return nullptr;

  // tex3ds header: two-byte subtexture count, dimensions, pixel format.
  if (raw.size() < 5 || (raw[3] != 0 && raw[3] != 3))
    return nullptr;
  // Make room before importing instead of after the peak allocation.
  auto extent = [](size_t n) {
    size_t size = 8;
    while (size < n)
      size *= 2;
    return size;
  };
  const size_t predicted = extent(iit->second.w) * extent(iit->second.h) * (raw[3] == 3 ? 2 : 4);
  evictIfNeeded(predicted);
  if (residentBytes() + predicted > maxBytes_)
    return nullptr;
  TexEntry entry;
  entry.t3x = Tex3DS_TextureImport(raw.data(), raw.size(), &entry.tex, nullptr, false);
  if (!entry.t3x)
    return nullptr;

  C3D_TexSetFilter(&entry.tex, GPU_NEAREST, GPU_NEAREST);
  const Tex3DS_SubTexture *sub0 = Tex3DS_GetSubTexture(entry.t3x, 0);
  if (sub0)
    entry.baseSub = *sub0;
  entry.origW = iit->second.w;
  entry.origH = iit->second.h;
  entry.hasAlpha = iit->second.hasAlpha;
  size_t bpp = texFormatBpp(entry.tex.fmt);
  entry.ramBytes = std::max<size_t>(
      64u, (size_t(entry.tex.width) * size_t(entry.tex.height) * bpp) / 8u);
  entry.lastUsedFrame = currentFrame_;

  iit->second.failedFrame = 0;
  if (entry.ramBytes > predicted)
    evictIfNeeded(entry.ramBytes);
  if (residentBytes() + entry.ramBytes > maxBytes_) {
    Tex3DS_TextureFree(entry.t3x);
    C3D_TexDelete(&entry.tex);
    return nullptr;
  }
  lru_.emplace_front(key, entry);
  cacheMap_[key] = lru_.begin();
  curBytes_ += entry.ramBytes;
  return &lru_.front().second;
}

Tex3DS_SubTexture TexCache3DS::subRect(const TexEntry &e, int x, int y, int w, int h) {
  Tex3DS_SubTexture sub{};
  sub.width = uint16_t(w);
  sub.height = uint16_t(h);
  float bw = float(e.baseSub.width > 0 ? e.baseSub.width : e.origW);
  float bh = float(e.baseSub.height > 0 ? e.baseSub.height : e.origH);
  if (bw <= 0.0f)
    bw = 1.0f;
  if (bh <= 0.0f)
    bh = 1.0f;
  float du = e.baseSub.right - e.baseSub.left;
  float dv = e.baseSub.bottom - e.baseSub.top;
  // Atlas neighbours can be opaque ink beside a transparent or paper tile.
  // Inset just the UV boundaries by 1/16 texel. At native resolution
  // every pixel still selects the same nearest texel, including the edges.
  const float u = w == h && (w == 8 || w == 16) ? 0.0625f : 0.0f;
  sub.left = e.baseSub.left + du * ((float(x) + u) / bw);
  sub.right = e.baseSub.left + du * ((float(x + w) - u) / bw);
  sub.top = e.baseSub.top + dv * ((float(y) + u) / bh);
  sub.bottom = e.baseSub.top + dv * ((float(y + h) - u) / bh);
  return sub;
}

} // namespace ruina::platform3ds
