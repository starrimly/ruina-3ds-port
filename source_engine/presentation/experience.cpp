#include "experience.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ruina::pres {

namespace {

void writeU16(std::string &out, uint16_t v) {
  out.push_back(static_cast<char>(v & 0xFF));
  out.push_back(static_cast<char>((v >> 8) & 0xFF));
}

void writeU32(std::string &out, uint32_t v) {
  for (int i = 0; i < 4; ++i)
    out.push_back(static_cast<char>((v >> (i * 8)) & 0xFF));
}

uint16_t readU16(Bytes b, size_t off) {
  return static_cast<uint16_t>(uint8_t(b[off]) | (uint8_t(b[off + 1]) << 8));
}

bool isProhibitedLineStart(const std::string &cp) {
  static const char *kNoStart[] = {
      "、", "。", "，", "．", "！", "？", "：", "；", "」", "』",
      "）", "】", "〉", "》", "…", "ー", "っ", "ゃ", "ゅ", "ょ",
      ",",  ".",  "!",  "?",  ":",  ";",  ")",  "]",
  };
  for (const char *s : kNoStart)
    if (cp == s)
      return true;
  return false;
}

bool isProhibitedLineEnd(const std::string &cp) {
  static const char *kNoEnd[] = {"「", "『", "（", "【", "〈", "《", "(", "["};
  for (const char *s : kNoEnd)
    if (cp == s)
      return true;
  return false;
}

WorldPoint clipPoint(WorldPoint p, const VisibleWorldRect &bounds) {
  int x = std::clamp<int>(p.wx, bounds.minWx, bounds.maxWx);
  int y = std::clamp<int>(p.wy, bounds.minWy, bounds.maxWy);
  return {static_cast<int16_t>(x), static_cast<int16_t>(y)};
}

} // namespace

void UserPreferences::setFontSize(uint8_t sz) {
  if (sz == 12 || sz == 14 || sz == 16)
    fontSize = sz;
}

std::string UserPreferences::serialize() const {
  std::string out = "RUINPREF";
  writeU16(out, 1);
  out.push_back(static_cast<char>(language));
  out.push_back(static_cast<char>(fontFamily));
  out.push_back(static_cast<char>(fontSize));
  out.push_back(static_cast<char>(stereoTier));
  out.push_back(static_cast<char>(pureMode ? 1 : 0));
  out.push_back(static_cast<char>(screen)); // v1 reserved byte, formerly zero
  writeU32(out, crc(out));
  return out;
}

bool UserPreferences::deserialize(Bytes data, UserPreferences &out) {
  if (data.size() != 20 || data.substr(0, 8) != "RUINPREF")
    return false;
  if (readU16(data, 8) != 1)
    return false;
  if (word(data, 16) != crc(data.substr(0, 16)))
    return false;
  uint8_t lang = uint8_t(data[10]);
  uint8_t fam = uint8_t(data[11]);
  uint8_t fsz = uint8_t(data[12]);
  uint8_t tier = uint8_t(data[13]);
  uint8_t pure = uint8_t(data[14]);
  if (lang > 2 || fam > 1 || (fsz != 12 && fsz != 14 && fsz != 16) ||
      tier > 3 || pure > 1 || uint8_t(data[15]) > 2)
    return false;
  out.language = static_cast<Language>(lang);
  out.fontFamily = static_cast<FontFamily>(fam);
  out.fontSize = fsz;
  out.stereoTier = static_cast<StereoTier>(tier);
  out.pureMode = pure != 0;
  out.screen = TopScreen(uint8_t(data[15]));
  return true;
}

size_t TextLayout::codepointWidthPx(const std::string &cp, uint8_t fontSize,
                                    FontFamily family) {
  if (cp.empty() || cp == "\n")
    return 0;
  if (cp.size() == 1 && static_cast<unsigned char>(cp[0]) < 0x80) {
    size_t half = std::max<size_t>(6, fontSize / 2 + (family == FontFamily::Mincho ? 1 : 0));
    return cp[0] == ' ' ? std::max<size_t>(4, fontSize / 3) : half;
  }
  return fontSize;
}

size_t TextLayout::measureWidthPx(const std::string &utf8, uint8_t fontSize,
                                  FontFamily family) {
  size_t total = 0;
  for (const auto &cp : utf8Codepoints(utf8))
    total += codepointWidthPx(cp, fontSize, family);
  return total;
}

std::vector<LayoutLine> TextLayout::wrapLines(const std::string &utf8,
                                              size_t maxWidthPx,
                                              uint8_t fontSize,
                                              FontFamily family) {
  std::vector<LayoutLine> lines;
  auto cps = utf8Codepoints(utf8);
  std::vector<std::string> cur;
  size_t curW = 0;

  auto flush = [&]() {
    LayoutLine ln;
    for (const auto &c : cur)
      ln.text += c;
    ln.widthPx = curW;
    lines.push_back(std::move(ln));
    cur.clear();
    curW = 0;
  };

  for (size_t i = 0; i < cps.size(); ++i) {
    const std::string &cp = cps[i];
    if (cp == "\n") {
      flush();
      continue;
    }
    size_t w = codepointWidthPx(cp, fontSize, family);
    if (!cur.empty() && curW + w > maxWidthPx) {
      if (isProhibitedLineStart(cp)) {
        // Keep trailing punctuation on the current line unless line would explode.
        cur.push_back(cp);
        curW += w;
        flush();
        continue;
      }
      if (isProhibitedLineEnd(cur.back()) && cur.size() > 1) {
        std::string moved = cur.back();
        size_t mw = codepointWidthPx(moved, fontSize, family);
        cur.pop_back();
        curW -= mw;
        flush();
        cur.push_back(moved);
        curW = mw;
      } else {
        flush();
      }
    }
    cur.push_back(cp);
    curW += w;
  }
  if (!cur.empty() || lines.empty())
    flush();
  return lines;
}

std::vector<BilingualPage> TextLayout::paginateBilingual(
    const std::string &ja, const std::string &zh, size_t maxWidthPx,
    size_t maxLinesPerPage, uint8_t fontSize, FontFamily family) {
  auto jaAll = wrapLines(ja, maxWidthPx, fontSize, family);
  auto zhAll = zh.empty() ? std::vector<LayoutLine>{}
                          : wrapLines(zh, maxWidthPx, fontSize, family);
  std::vector<BilingualPage> pages;
  size_t perTrack = std::max<size_t>(1, zhAll.empty() ? maxLinesPerPage : maxLinesPerPage / 2);
  size_t iJa = 0, iZh = 0;
  while (iJa < jaAll.size() || iZh < zhAll.size()) {
    BilingualPage p;
    for (size_t k = 0; k < perTrack && iJa < jaAll.size(); ++k, ++iJa)
      p.jaLines.push_back(jaAll[iJa]);
    for (size_t k = 0; k < perTrack && iZh < zhAll.size(); ++k, ++iZh)
      p.zhLines.push_back(zhAll[iZh]);
    pages.push_back(std::move(p));
  }
  if (pages.empty())
    pages.push_back({});
  return pages;
}

float StereoOffsets::enemyPlane(float feetY) const {
  if (!stereoActive) return 0.f;
  // Near ranks stand in front of the distant ranks, behind the impact light.
  const float near = std::clamp((feetY - 72.f) / 84.f, 0.f, 1.f);
  return characterEnemyTotal + (1.2f - 2.1f * near) * mapPaperTotal;
}

int StereoOffsets::panoramaColumn(int start, int width, bool wraps, float eye) const {
  if (!stereoActive || width <= 0 || eye == 0.f) return start;
  const int shift = int(backgroundTotal * .5f + .5f) * (eye < 0 ? -1 : 1);
  if (wraps) return ((start - shift) % width + width) % width;
  // Both eyes lose depth together at the painted edge. Never read outside it.
  const int margin = std::min(start, width - 320 - start);
  const float falloff = std::clamp(margin / 8.f, 0.f, 1.f);
  return start - int(std::round(shift * falloff));
}

StereoOffsets StereoController::compute(const UserPreferences &prefs,
                                        const HardwareCaps &caps,
                                        float rawSlider, bool reading) {
  StereoOffsets out;
  const float slider = std::isfinite(rawSlider) ? std::clamp(rawSlider, 0.f, 1.f) : 0.f;
  if (prefs.displayMode(caps) != TopScreen::Auto || prefs.pureMode ||
      prefs.stereoTier == StereoTier::Off) {
    reset();
    out.stereoActive = false;
    out.sliderFiltered = 0.0f;
    out.uiTextTotal = 0.0f;
    return out;
  }
  if (active_) {
    if (slider < kExitThreshold)
      active_ = false;
  } else {
    if (slider > kEnterThreshold)
      active_ = true;
  }
  if (!active_) {
    reset();
    out.stereoActive = false;
    out.sliderFiltered = 0.0f;
    out.uiTextTotal = 0.0f;
    return out;
  }
  float tierScale = 1.0f;
  switch (prefs.stereoTier) {
  case StereoTier::Soft:
    tierScale = 0.6f;
    break;
  case StereoTier::Standard:
    tierScale = 1.0f;
    break;
  case StereoTier::Deep:
    tierScale = 1.35f;
    break;
  case StereoTier::Off:
    tierScale = 0.0f;
    break;
  }
  // Smooth large jumps and ignore noisy readings. Slider zero remains instant.
  if (std::abs(slider - filtered_) > .012f || slider == 1.f)
    filtered_ += std::clamp(slider - filtered_, -.12f, .12f);
  readingMix_ = std::clamp(readingMix_ + (reading ? .125f : -.125f), 0.f, 1.f);
  const float mul = filtered_ * tierScale * (1.f - .45f * readingMix_);
  out.stereoActive = true;
  out.sliderFiltered = filtered_;
  out.backgroundTotal = 3.5f * mul;
  out.mapPaperTotal = 1.0f * mul;
  out.characterEnemyTotal = 0.4f * mul;
  out.foregroundWeatherTotal = -1.2f * mul;
  out.uiTextTotal = 0.0f; // Constitution hard rule: zero parallax on UI & text.
  return out;
}

void TabMemory::save(U generation, TabCategory cat, int tabIndex,
                     int scrollAnchor, int focusId) {
  states_[{generation, static_cast<uint8_t>(cat)}] = {
      std::max(0, tabIndex), std::max(0, scrollAnchor), focusId, false};
}

TabState TabMemory::restore(U generation, TabCategory cat,
                            const std::vector<int> &validFocusIds,
                            int maxTabs) const {
  TabState res;
  auto it = states_.find({generation, static_cast<uint8_t>(cat)});
  if (it != states_.end())
    res = it->second;
  res.pendingConfirm = false; // Never restore payment/overwrite/drop confirmations.
  if (maxTabs > 0)
    res.tabIndex = std::clamp(res.tabIndex, 0, maxTabs - 1);
  else
    res.tabIndex = 0;

  if (validFocusIds.empty()) {
    res.focusId = -1;
    res.scrollAnchor = 0;
  } else if (std::find(validFocusIds.begin(), validFocusIds.end(),
                       res.focusId) == validFocusIds.end()) {
    // Fall back to nearest available item when party/inventory changed.
    int best = validFocusIds.front();
    int bestDist = std::abs(best - res.focusId);
    for (int id : validFocusIds) {
      int d = std::abs(id - res.focusId);
      if (d < bestDist) {
        best = id;
        bestDist = d;
      }
    }
    res.focusId = best;
    res.scrollAnchor = std::min(res.scrollAnchor, int(validFocusIds.size()) - 1);
  }
  return res;
}

void TabMemory::advanceGeneration(U previous, U next) {
  if (previous == next)
    return;
  TabMemory current;
  for (const auto &entry : states_)
    if (entry.first.first == previous)
      current.states_[{next, entry.first.second}] = entry.second;
  states_.swap(current.states_);
}

void TabMemory::rollbackAbove(U generation) {
  for (auto it = states_.begin(); it != states_.end();) {
    if (it->first.first > generation)
      it = states_.erase(it);
    else
      ++it;
  }
}

void AnnotationStore::setWritingMode(bool on) {
  writingMode_ = on;
  liftPen();
}

void AnnotationStore::setKeyCursor(int16_t wx, int16_t wy,
                                   const VisibleWorldRect &seenBounds) {
  WorldPoint clipped = clipPoint({wx, wy}, seenBounds);
  cursorWx_ = clipped.wx;
  cursorWy_ = clipped.wy;
}

void AnnotationStore::moveKeyCursor(int dx, int dy, bool penHeld, U mapId,
                                    U mapInstanceId, U generation,
                                    const VisibleWorldRect &seenBounds) {
  WorldPoint prev{cursorWx_, cursorWy_};
  WorldPoint next = clipPoint(
      {static_cast<int16_t>(cursorWx_ + dx), static_cast<int16_t>(cursorWy_ + dy)},
      seenBounds);
  cursorWx_ = next.wx;
  cursorWy_ = next.wy;
  if (penHeld && activeTool_ == PenTool::Eraser) {
    eraseNear(mapId, mapInstanceId, generation, next, 14);
    return;
  }
  if (penHeld && (activeTool_ == PenTool::Circle || activeTool_ >= PenTool::Doubt)) {
    addStroke(mapId, mapInstanceId, generation, activeTool_, {next}, seenBounds);
    return;
  }
  if (penHeld && (dx || dy)) {
    if (!keyPenDown_ || strokes_.empty() || strokes_.back().mapId != mapId ||
        strokes_.back().mapInstanceId != mapInstanceId ||
        strokes_.back().saveGeneration != generation) {
      addStroke(mapId, mapInstanceId, generation, activeTool_, {prev, next},
                seenBounds);
    } else if (strokes_.back().points.size() < 256) {
      strokes_.back().points.push_back(next);
    }
  }
  keyPenDown_ = penHeld;
}

std::vector<WorldPoint> AnnotationStore::circlePath(WorldPoint center, WorldPoint edge,
                                                     const VisibleWorldRect &seenBounds) {
  std::vector<WorldPoint> ring;
  ring.reserve(49);
  auto c = clipPoint(center, seenBounds);
  auto end = clipPoint(edge, seenBounds);
  const float dx = end.wx - c.wx, dy = end.wy - c.wy;
  const float radius = std::max(9.0f, std::sqrt(dx * dx + dy * dy));
  for (int i = 0; i < 48; ++i) {
    float a = i * (6.2831853f / 48);
    WorldPoint p = clipPoint({int16_t(c.wx + std::lround(radius * std::cos(a))),
                              int16_t(c.wy + std::lround(radius * std::sin(a)))}, seenBounds);
    if (ring.empty() || p.wx != ring.back().wx || p.wy != ring.back().wy)
      ring.push_back(p);
  }
  ring.push_back(ring.front());
  return ring;
}

bool AnnotationStore::addStroke(U mapId, U mapInstanceId, U saveGeneration,
                                PenTool tool,
                                const std::vector<WorldPoint> &rawPoints,
                                const VisibleWorldRect &seenBounds,
                                const std::string &shortLabel) {
  if (rawPoints.empty() || tool == PenTool::Eraser)
    return false;
  // Store a closed polyline, keeping the sidecar compatible with older readers.
  // A tap circles one tile. A drag sets the radius from the initial contact.
  std::vector<WorldPoint> ring;
  if (tool == PenTool::Circle)
    ring = circlePath(rawPoints.front(), rawPoints.back(), seenBounds);
  const auto &points = ring.empty() ? rawPoints : ring;
  std::vector<WorldPoint> clipped;
  clipped.reserve(std::min<size_t>(1024, points.size()));
  for (const auto &pt : points) {
    if (clipped.size() == 1024)
      break;
    if (pt.wx < seenBounds.minWx || pt.wx > seenBounds.maxWx ||
        pt.wy < seenBounds.minWy || pt.wy > seenBounds.maxWy) {
      clipped.push_back(clipPoint(pt, seenBounds));
    } else {
      clipped.push_back(pt);
    }
  }
  if (clipped.empty())
    return false;
  AnnotationStroke st;
  st.mapId = mapId;
  st.mapInstanceId = mapInstanceId;
  st.saveGeneration = saveGeneration;
  st.tool = tool;
  st.label = shortLabel.size() > 24 ? shortLabel.substr(0, 24) : shortLabel;
  if (tool >= PenTool::Doubt) {
    st.label = stampLabel(tool);
    clipped.resize(2, clipped.front());
    clipped[1] = clipped[0];
  }
  st.points = std::move(clipped);
  if (strokes_.size() >= 1024) {
    strokes_.erase(strokes_.begin());
    erased_.clear();
  }
  strokes_.push_back(std::move(st));
  return true;
}

bool AnnotationStore::eraseNear(U mapId, U mapInstanceId, U saveGeneration,
                                WorldPoint pt, int radiusPx) {
  int r2 = radiusPx * radiusPx;
  for (auto it = strokes_.rbegin(); it != strokes_.rend(); ++it) {
    if (it->mapId != mapId || it->mapInstanceId != mapInstanceId ||
        it->saveGeneration != saveGeneration)
      continue;
    // Check the whole segment, including long gaps between touch samples.
    for (size_t i = 0; i < it->points.size(); ++i) {
      auto p = it->points[i], q = it->points[i ? i - 1 : i];
      float dx = pt.wx - p.wx, dy = pt.wy - p.wy;
      float vx = q.wx - p.wx, vy = q.wy - p.wy;
      float len2 = vx * vx + vy * vy;
      float t = len2 ? std::clamp((dx * vx + dy * vy) / len2, 0.0f, 1.0f) : 0;
      dx -= t * vx;
      dy -= t * vy;
      if (dx * dx + dy * dy <= r2) {
        auto pos = std::next(it).base();
        // Store each edit, including its original z-order. Group samples of one drag.
        if (erased_.size() == 1024)
          erased_.erase(erased_.begin());
        // Other maps can change independently while this edit is pending.
        auto here = [&](const AnnotationStroke &s) {
          return s.mapId == mapId && s.mapInstanceId == mapInstanceId &&
                 s.saveGeneration == saveGeneration;
        };
        const size_t index = std::count_if(strokes_.begin(), pos, here);
        const size_t remaining = index + std::count_if(pos + 1, strokes_.end(), here);
        erased_.push_back({index, remaining, gesture_, std::move(*pos)});
        strokes_.erase(pos);
        return true;
      }
    }
  }
  return false;
}

bool AnnotationStore::undo(U mapId, U mapInstanceId, U saveGeneration) {
  liftPen();
  auto here = [&](const AnnotationStroke &s) {
    return s.mapId == mapId && s.mapInstanceId == mapInstanceId &&
           s.saveGeneration == saveGeneration;
  };
  size_t count = std::count_if(strokes_.begin(), strokes_.end(), here);
  bool restored = false;
  unsigned group = 0;
  for (size_t n = erased_.size(); n > 0; --n) {
    auto &edit = erased_[n - 1];
    if (!here(edit.stroke))
      continue;
    if (edit.remaining != count || (restored && group != edit.gesture))
      break;
    if (strokes_.size() >= 1024)
      return restored;
    size_t index = edit.index;
    auto pos = strokes_.begin();
    for (; pos != strokes_.end(); ++pos) {
      if (!here(*pos))
        continue;
      if (!index)
        break;
      --index;
    }
    group = edit.gesture;
    strokes_.insert(pos, std::move(edit.stroke));
    erased_.erase(erased_.begin() + n - 1);
    ++count;
    restored = true;
  }
  if (restored)
    return true;
  auto it = std::find_if(strokes_.rbegin(), strokes_.rend(), here);
  if (it == strokes_.rend())
    return false;
  strokes_.erase(std::next(it).base());
  return true;
}

void AnnotationStore::rollbackAboveGeneration(U generation) {
  erased_.clear();
  strokes_.erase(
      std::remove_if(strokes_.begin(), strokes_.end(),
                     [&](const AnnotationStroke &s) {
                       return s.saveGeneration > generation;
                     }),
      strokes_.end());
}

std::vector<AnnotationStroke> AnnotationStore::strokesFor(U mapId,
                                                          U mapInstanceId,
                                                          U saveGeneration) const {
  std::vector<AnnotationStroke> out;
  for (const auto &s : strokes_) {
    if (s.mapId == mapId && s.mapInstanceId == mapInstanceId &&
        s.saveGeneration == saveGeneration)
      out.push_back(s);
  }
  return out;
}

void AnnotationStore::advanceGeneration(U previous, U next) {
  for (auto &edit : erased_)
    if (edit.stroke.saveGeneration == previous)
      edit.stroke.saveGeneration = next;
  for (auto &stroke : strokes_)
    if (stroke.saveGeneration == previous)
      stroke.saveGeneration = next;
}

std::string AnnotationStore::serializeSidecar(U slot, U generation, U activeInstance, U savedAt, const TabMemory *tabs) const {
  std::string body;
  std::vector<const AnnotationStroke *> match;
  for (const auto &s : strokes_) {
    if (s.saveGeneration == generation)
      match.push_back(&s);
  }
  for (const auto *s : match) {
    writeU32(body, s->mapId);
    writeU32(body, s->mapInstanceId);
    body.push_back(static_cast<char>(s->tool));
    uint8_t lblLen = static_cast<uint8_t>(std::min<size_t>(24, s->label.size()));
    body.push_back(static_cast<char>(lblLen));
    writeU16(body, static_cast<uint16_t>(std::min<size_t>(65535, s->points.size())));
    body.append(s->label.data(), lblLen);
    for (size_t i = 0; i < std::min<size_t>(65535, s->points.size()); ++i) {
      writeU16(body, static_cast<uint16_t>(s->points[i].wx));
      writeU16(body, static_cast<uint16_t>(s->points[i].wy));
    }
  }
  std::string out = "RUINANN";
  out.push_back('\0');
  writeU16(out, tabs ? 3 : activeInstance ? 2 : 1);
  writeU16(out, (tabs || activeInstance) ? 36 : 24);
  writeU32(out, slot);
  writeU32(out, generation);
  writeU32(out, static_cast<uint32_t>(match.size()));
  if (activeInstance || tabs) {
    writeU32(out, activeInstance);
    writeU32(out, savedAt);
    writeU32(out, crc(out));
  }
  out += body;
  // v3 ends in ordered, fixed-width records. Confirmation state has no wire field.
  if (tabs) {
    for (const auto &entry : tabs->states_) {
      if (entry.first.first != generation)
        continue;
      out.push_back(char(entry.first.second));
      out.push_back(char(entry.second.tabIndex));
      writeU32(out, entry.second.scrollAnchor);
      writeU32(out, entry.second.focusId);
    }
  }
  writeU32(out, crc(out));
  return out;
}

U AnnotationStore::savedTime(Bytes prefix, U slot, U generation) {
  if (prefix.size() < 36 || prefix.substr(0, 8) != Bytes("RUINANN\0", 8) ||
      (readU16(prefix, 8) != 2 && readU16(prefix, 8) != 3) || readU16(prefix, 10) != 36 ||
      word(prefix, 12) != slot || word(prefix, 16) != generation ||
      word(prefix, 32) != crc(prefix.substr(0, 32)))
    return 0;
  return word(prefix, 28);
}

SidecarStatus AnnotationStore::loadSidecar(Bytes data, U expectedSlot,
                                           U expectedGeneration, U loadedMap, U loadedInstance, TabMemory *tabs) {
  if (data.empty())
    return SidecarStatus::NotFound;
  if (data.size() < 28 || data.substr(0, 7) != "RUINANN" || data[7] != '\0')
    return SidecarStatus::Corrupt;
  const auto version = readU16(data, 8);
  const auto headerSize = readU16(data, 10);
  if (!((version == 1 && headerSize == 24) ||
        (version == 2 && headerSize == 28 && data.size() >= 32) ||
        ((version == 2 || version == 3) && headerSize == 36 && data.size() >= 40 &&
         word(data, 32) == crc(data.substr(0, 32)))))
    return SidecarStatus::Corrupt;
  if (word(data, data.size() - 4) != crc(data.substr(0, data.size() - 4)))
    return SidecarStatus::Corrupt;
  U slot = word(data, 12);
  U gen = word(data, 16);
  U count = word(data, 20);
  if (slot != expectedSlot || gen != expectedGeneration)
    return SidecarStatus::GenerationMismatch;
  if (count > 2048)
    return SidecarStatus::Corrupt;

  std::vector<AnnotationStroke> parsed;
  const U savedInstance = version >= 2 ? word(data, 24) : 0;
  size_t off = headerSize;
  size_t end = data.size() - 4;
  for (U i = 0; i < count; ++i) {
    if (off + 12 > end)
      return SidecarStatus::Corrupt;
    AnnotationStroke st;
    st.mapId = word(data, off);
    st.mapInstanceId = word(data, off + 4);
    uint8_t tool = uint8_t(data[off + 8]);
    uint8_t lblLen = uint8_t(data[off + 9]);
    uint16_t ptCount = readU16(data, off + 10);
    off += 12;
    if (tool > (version >= 3 ? 7 : 2) || lblLen > 24 || ptCount == 0 || ptCount > 1024)
      return SidecarStatus::Corrupt;
    if (off + lblLen + size_t(ptCount) * 4 > end)
      return SidecarStatus::Corrupt;
    st.saveGeneration = gen;
    st.tool = static_cast<PenTool>(tool);
    st.label.assign(data.substr(off, lblLen));
    off += lblLen;
    st.points.reserve(ptCount);
    for (uint16_t k = 0; k < ptCount; ++k) {
      int16_t wx = static_cast<int16_t>(readU16(data, off));
      int16_t wy = static_cast<int16_t>(readU16(data, off + 2));
      off += 4;
      st.points.push_back({wx, wy});
    }
    // A process-local instance number can recur after loading another slot.
    // Legacy tags are session-local. v3 fixed maps have stable tags.
    if (loadedInstance && (version < 3 || VM::randomFloor(st.mapId))) {
      if (!savedInstance || st.mapId != loadedMap || st.mapInstanceId != savedInstance)
        continue;
      st.mapInstanceId = loadedInstance;
    }
    parsed.push_back(std::move(st));
  }
  TabMemory restored;
  if (version == 3) {
    int previous = -1;
    while (off < end) {
      if (end - off < 10)
        return SidecarStatus::Corrupt;
      const int category = uint8_t(data[off]), tab = uint8_t(data[off + 1]);
      const U anchor = word(data, off + 2), id = word(data, off + 6);
      if (category <= previous || category > int(TabCategory::Settings) ||
          tab > 15 || anchor > 65535 || id > 65535)
        return SidecarStatus::Corrupt;
      restored.save(gen, TabCategory(category), tab, int(anchor), int(id));
      previous = category;
      off += 10;
    }
  }
  if (off != end)
    return SidecarStatus::Corrupt;
  if (tabs)
    *tabs = std::move(restored);

  erased_.clear();
  // Replace strokes belonging to this generation cleanly.
  strokes_.erase(
      std::remove_if(strokes_.begin(), strokes_.end(),
                     [&](const AnnotationStroke &s) {
                       return s.saveGeneration == expectedGeneration;
                     }),
      strokes_.end());
  strokes_.insert(strokes_.end(), parsed.begin(), parsed.end());
  return SidecarStatus::Ok;
}

} // namespace ruina::pres
