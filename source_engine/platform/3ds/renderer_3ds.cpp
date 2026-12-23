#include "renderer_3ds.hpp"
#include "map_tiles_3ds.hpp"
#include "../../core/event_media.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace ruina::platform3ds {

using Layout = ruina::pres::ViewportTransform;
using ruina::pres::Control;

namespace {

// --- Hand-drawn Gamebook Color Palette (docs/EXPERIENCE.md + docs/SCREEN_STUDY.html) ---
constexpr u32 kPaperTop = C2D_Color32(0xEF, 0xE5, 0xCE, 0xFF);
constexpr u32 kPaperBase = C2D_Color32(232, 220, 192, 255);
constexpr u32 kPaperCardTop = C2D_Color32(0xF5, 0xED, 0xDA, 0xFF);
constexpr u32 kPaperCardBot = C2D_Color32(0xEB, 0xDF, 0xC4, 0xFF);
constexpr u32 kPaperRecessed = C2D_Color32(0xDC, 0xCE, 0xAE, 0xFF);
constexpr u32 kPaperSelectedTop = C2D_Color32(0xFA, 0xF2, 0xDF, 0xFF);
constexpr u32 kEdgeShade = C2D_Color32(0xAE, 0x97, 0x72, 0x30);
constexpr u32 kEdgeShadeClear = C2D_Color32(0xAE, 0x97, 0x72, 0x00);

constexpr u32 kInk = C2D_Color32(0x2B, 0x21, 0x18, 0xFF);
constexpr u32 kInkSoft = C2D_Color32(0x5E, 0x4C, 0x3A, 0xFF);
constexpr u32 kInkDisabled = C2D_Color32(0x73, 0x67, 0x57, 0xFF);
constexpr u32 kBorderOuter = C2D_Color32(0x6E, 0x58, 0x3E, 0xFF);
constexpr u32 kBorderInner = C2D_Color32(0xA6, 0x8F, 0x6C, 0xCC);
constexpr u32 kHighlight = C2D_Color32(0xFB, 0xF5, 0xE6, 0xA8);
constexpr u32 kDropShadow = C2D_Color32(0x36, 0x28, 0x1A, 0x2B);

constexpr u32 kAccent = C2D_Color32(0x8E, 0x2F, 0x2A, 0xFF);
constexpr u32 kAccentSoft = C2D_Color32(0x8E, 0x2F, 0x2A, 0x28);
constexpr u32 kFocus = C2D_Color32(0xC9, 0xA2, 0x27, 0xFF);
constexpr u32 kFocusDark = C2D_Color32(0x9A, 0x76, 0x19, 0xFF);

constexpr u32 kHpFill = C2D_Color32(122, 65, 50, 255);
constexpr u32 kHpLow = C2D_Color32(0xA8, 0x3A, 0x32, 0xFF);
constexpr u32 kMpFill = C2D_Color32(56, 91, 97, 255);
constexpr u32 kBarTrack = C2D_Color32(0xC6, 0xB5, 0x93, 0xFF);

constexpr u32 kWhiteWarm = C2D_Color32(0xF8, 0xF4, 0xEA, 0xFF);
constexpr u32 kDarkShadow = C2D_Color32(0x0B, 0x09, 0x0E, 0xDD);
constexpr u32 kWingOuter = C2D_Color32(0x14, 0x10, 0x0E, 0xFF);
constexpr u32 kWingInner = C2D_Color32(0x22, 0x1C, 0x17, 0xFF);
constexpr u32 kWingRule = C2D_Color32(0x70, 0x5B, 0x42, 0x88);
constexpr u32 kWingText = C2D_Color32(0xCC, 0xBC, 0x9E, 0xCC);

// Authentic 20-color RM2k System palettes extracted directly from Ruina 1.21 System/*.png
constexpr u32 kRuinaParchmentPalette[20] = {
    C2D_Color32(29, 29, 30, 255),    // C[0] deep ink
    C2D_Color32(60, 85, 145, 255),   // C[1] indigo blue
    C2D_Color32(151, 71, 46, 255),   // C[2] terracotta red
    C2D_Color32(84, 84, 88, 255),    // C[3] slate grey
    C2D_Color32(124, 88, 16, 255),   // C[4] ochre gold
    C2D_Color32(135, 62, 62, 255),   // C[5] rose brown
    C2D_Color32(72, 76, 152, 255),   // C[6] periwinkle
    C2D_Color32(146, 68, 146, 255),  // C[7] plum
    C2D_Color32(175, 106, 34, 255),  // C[8] amber
    C2D_Color32(72, 145, 36, 255),   // C[9] moss green
    C2D_Color32(56, 105, 165, 255),  // C[10] cobalt
    C2D_Color32(148, 54, 54, 255),   // C[11] crimson
    C2D_Color32(121, 142, 20, 255),  // C[12] olive
    C2D_Color32(133, 68, 158, 255),  // C[13] violet
    C2D_Color32(168, 102, 17, 255),  // C[14] bronze
    C2D_Color32(32, 135, 64, 255),   // C[15] forest
    C2D_Color32(61, 40, 79, 255),    // C[16] deep purple
    C2D_Color32(24, 53, 72, 255),    // C[17] midnight
    C2D_Color32(10, 71, 34, 255),    // C[18] pine
    C2D_Color32(79, 40, 18, 255),    // C[19] umber
};

// High-contrast light-on-dark palette for transparent/dark cutscenes (廃都システム白文字 / 黒地)
constexpr u32 kRuinaDarkBgPalette[20] = {
    C2D_Color32(248, 244, 234, 255), // C[0] warm white
    C2D_Color32(142, 176, 232, 255), // C[1] sky indigo
    C2D_Color32(236, 144, 114, 255), // C[2] warm coral
    C2D_Color32(174, 170, 166, 255), // C[3] soft silver
    C2D_Color32(232, 198, 104, 255), // C[4] bright gold
    C2D_Color32(226, 144, 144, 255), // C[5] soft rose
    C2D_Color32(156, 162, 238, 255), // C[6] lavender
    C2D_Color32(222, 150, 222, 255), // C[7] orchid
    C2D_Color32(242, 182, 112, 255), // C[8] honey amber
    C2D_Color32(148, 218, 116, 255), // C[9] sage bright
    C2D_Color32(126, 184, 240, 255), // C[10] azure
    C2D_Color32(236, 116, 112, 255), // C[11] scarlet
    C2D_Color32(204, 220, 104, 255), // C[12] lime gold
    C2D_Color32(208, 146, 232, 255), // C[13] amethyst
    C2D_Color32(242, 176, 92, 255),  // C[14] marigold
    C2D_Color32(114, 216, 146, 255), // C[15] emerald
    C2D_Color32(182, 152, 212, 255), // C[16] lilac
    C2D_Color32(128, 178, 206, 255), // C[17] mist blue
    C2D_Color32(112, 196, 142, 255), // C[18] jade
    C2D_Color32(204, 158, 118, 255), // C[19] sand
};

bool isWhiteTextSkinName(const std::string &name) {
  // Check UTF-8 markers for "白文字", "白白文字", "黒地"
  return name.find("\xE7\x99\xBD\xE6\x96\x87\xE5\xAD\x97") != std::string::npos ||
         name.find("\xE7\x99\xBD\xE7\x99\xBD") != std::string::npos ||
         name.find("\xE9\xBB\x92\xE5\x9C\xB0") != std::string::npos;
}

std::string pickLang(ruina::pres::Language lang, const char *zh, const char *ja,
                     const char *bi = nullptr) {
  switch (lang) {
  case ruina::pres::Language::Zh:
    return zh;
  case ruina::pres::Language::Ja:
    return ja;
  case ruina::pres::Language::Bilingual:
    return bi ? bi : (std::string(ja) + "/" + zh);
  }
  return zh;
}

float lampShade(const ruina::pres::SceneView &sv) {
  for (const auto &pic : sv.activePictures)
    if (pic.id == 30 && pic.name == "一色黒" && pic.magnify >= 100)
      return std::clamp((100 - pic.topTrans) * 0.01f, 0.0f, 0.30f);
  return 0;
}

// Small two-ink symbols sit on the text baseline, like marginal illustrations.
void indexMark(int x, int y, int item, u32 ink) {
  auto pen = [&](int a, int b, int c, int d) {
    C2D_DrawLine(x + a, y + b, ink, x + c, y + d, ink, 1, 0.24f);
  };
  auto wash = [&](int a, int b, int c, int d, int e, int f) {
    C2D_DrawTriangle(x+a,y+b,kBorderInner,x+c,y+d,kBorderInner,x+e,y+f,kAccentSoft,0.23f);
  };
  switch (item) {
  case 0: // tied purse
    wash(6,5,2,13,9,14);
    pen(4,1,12,1); pen(4,1,6,5); pen(12,1,10,5); pen(4,5,12,5);
    pen(6,5,2,10); pen(2,10,3,14); pen(3,14,13,14); pen(13,14,14,10);
    pen(14,10,10,5); pen(6,5,6,8); pen(9,5,11,9); break;
  case 1: // four-point star
    wash(8,0,8,16,4,8);
    for (int a : {-1,1}) for (int b : {-1,1}) {
      pen(8,8+a*8,8+b*2,8+a*2); pen(8+b*2,8+a*2,8+b*8,8);
      pen(8+b*4,8+a*4,8+b*5,8+a*5);
    }
    break;
  case 2: // sword
    wash(4,9,15,1,8,11);
    pen(1,15,6,10); pen(1,13,3,15); pen(2,7,9,14);
    pen(4,9,12,1); pen(12,1,15,1); pen(15,1,15,4); pen(15,4,7,12);
    pen(6,10,13,3); break;
  case 3: // folded map
    wash(6,1,6,13,11,15);
    for (int j : {0,11}) {
      pen(1,4+j,6,1+j); pen(6,1+j,11,4+j); pen(11,4+j,16,1+j);
    }
    for (int j : {1,6,11,16}) pen(j,(j%2)?4:1,j,(j%2)?15:12);
    break;
  case 4: // quill
    wash(4,11,14,1,10,10);
    pen(1,15,12,4); pen(4,11,6,5); pen(6,5,10,2); pen(10,2,15,1);
    pen(15,1,13,7); pen(13,7,10,8); pen(11,9,5,12); pen(6,15,16,15); break;
  case 5: // open book
    wash(1,2,8,4,1,13);
    for (int s : {-1,1}) {
      pen(8,4,8+s*7,2); pen(8+s*7,2,8+s*7,13); pen(8+s*7,13,8,15);
      pen(8+s*2,7,8+s*5,6); pen(8+s*2,10,8+s*5,9);
    }
    pen(8,4,8,15); break;
  }
}

uint8_t headingFamily() { return 1; } // Mincho (明朝体) for chapter & page titles

} // namespace

Renderer3DS::Renderer3DS(TexCache3DS &tex, Font3DS &font) : tex_(tex), font_(font) {
  fallbackBuf_ = C2D_TextBufNew(2048);
}

Renderer3DS::~Renderer3DS() {
  if (fallbackBuf_) {
    C2D_TextBufDelete(fallbackBuf_);
    fallbackBuf_ = nullptr;
  }
}

void Renderer3DS::clearFallbackBuf() {
  if (fallbackBuf_)
    C2D_TextBufClear(fallbackBuf_);
}

void Renderer3DS::drawFallbackText(float x, float y, float scale, u32 color,
                                   const std::string &s) {
  if (!fallbackBuf_ || s.empty())
    return;
  C2D_Text txt;
  C2D_TextParse(&txt, fallbackBuf_, s.c_str());
  C2D_TextOptimize(&txt);
  C2D_DrawText(&txt, C2D_WithColor, x, y, 0.72f, scale, scale, color);
}

void Renderer3DS::drawTextSmart(float x, float y, float maxW, u32 color, uint8_t fam, uint8_t px,
                                const std::string &utf8, int maxLines, float depth,
                                u32 shadowColor, const u32 *palette20) {
  if (utf8.empty())
    return;
  if (font_.isReady()) {
    if ((shadowColor >> 24) != 0)
      font_.drawTextShadowed(x, y, maxW, color, shadowColor, fam, px, utf8, maxLines, depth,
                             palette20);
    else
      font_.drawText(x, y, maxW, color, fam, px, utf8, maxLines, depth, palette20);
    return;
  }
  float sc = px == 16 ? 0.50f : (px == 12 ? 0.38f : 0.44f);
  drawFallbackText(x, y, sc, color, utf8);
}

void Renderer3DS::drawTextCentered(float cx, float y, float maxW, u32 color, uint8_t fam,
                                   uint8_t px, const std::string &utf8, float depth,
                                   u32 shadowColor) {
  if (utf8.empty())
    return;
  if (font_.isReady()) {
    font_.drawTextCentered(cx, y, maxW, color, fam, px, utf8, depth, shadowColor);
    return;
  }
  float sc = px == 16 ? 0.50f : (px == 12 ? 0.38f : 0.44f);
  drawFallbackText(cx - maxW * 0.35f, y, sc, color, utf8);
}

void Renderer3DS::drawTextRight(float rightX, float y, float maxW, u32 color, uint8_t fam,
                                uint8_t px, const std::string &utf8, float depth,
                                u32 shadowColor) {
  if (utf8.empty())
    return;
  if (font_.isReady()) {
    font_.drawTextRight(rightX, y, maxW, color, fam, px, utf8, depth, shadowColor);
    return;
  }
  float sc = px == 16 ? 0.50f : (px == 12 ? 0.38f : 0.44f);
  drawFallbackText(rightX - 48.0f, y, sc, color, utf8);
}

void Renderer3DS::drawSpansSmart(float x, float y, float maxW,
                                 const std::vector<ruina::pres::ColoredSpan> &spans,
                                 const u32 *palette20, u32 defaultColor, u32 shadowColor,
                                 uint8_t fam, uint8_t px, int maxLines, float depth) {
  if (spans.empty())
    return;
  if (font_.isReady()) {
    std::vector<TextSpan> refs;
    refs.reserve(spans.size());
    for (const auto &sp : spans) {
      refs.push_back({sp.text, sp.colorIndex});
    }
    font_.drawSpansShadowed(x, y, maxW, refs.data(), refs.size(), palette20, defaultColor,
                            shadowColor, fam, px, maxLines, depth);
    return;
  }
  std::string flat;
  for (const auto &sp : spans)
    flat += sp.text;
  drawTextSmart(x, y, maxW, defaultColor, fam, px, flat, maxLines, depth, shadowColor, nullptr);
}

void Renderer3DS::drawRectFrame(float x, float y, float w, float h, float t, u32 color,
                                float depth) {
  C2D_DrawRectSolid(x, y, depth, w, t, color);
  C2D_DrawRectSolid(x, y + h - t, depth, w, t, color);
  C2D_DrawRectSolid(x, y, depth, t, h, color);
  C2D_DrawRectSolid(x + w - t, y, depth, t, h, color);
}

void Renderer3DS::drawCornerBrackets(float x, float y, float w, float h, float len, u32 color,
                                     float depth) {
  // Delicate antique book corner ticks (4 corners)
  constexpr float t = 1.5f;
  // Top-left
  C2D_DrawRectSolid(x, y, depth, len, t, color);
  C2D_DrawRectSolid(x, y, depth, t, len, color);
  // Top-right
  C2D_DrawRectSolid(x + w - len, y, depth, len, t, color);
  C2D_DrawRectSolid(x + w - t, y, depth, t, len, color);
  // Bottom-left
  C2D_DrawRectSolid(x, y + h - t, depth, len, t, color);
  C2D_DrawRectSolid(x, y + h - len, depth, t, len, color);
  // Bottom-right
  C2D_DrawRectSolid(x + w - len, y + h - t, depth, len, t, color);
  C2D_DrawRectSolid(x + w - t, y + h - len, depth, t, len, color);
}

void Renderer3DS::drawParchmentPageBg(bool pureMode) {
  C2D_DrawRectSolid(0, 0, 0.02f, 320, 240, kPaperBase);
  if (pureMode)
    return;
  // Use only the unprinted margins of the original, already packaged
  // handbook page. Keep tears at native resolution, with no overlaid frame.
  auto *paper = tex_.get("Panorama", "背景・テキスト");
  if (paper && paper->origW == 320 && paper->origH == 240) {
    auto strip = [&](int x, int y, int w, int h) {
      auto sub = TexCache3DS::subRect(*paper, x, y, w, h);
      C2D_Image img{const_cast<C3D_Tex *>(&paper->tex), &sub};
      C2D_DrawImageAt(img, x, y, 0.03f);
    };
    strip(0, 0, 320, 12);
    strip(0, 228, 320, 12);
    strip(0, 12, 12, 216);
    strip(308, 12, 12, 216);
  }
  // A thin wash of the original message paper. Use the unframed interior
  // only, at native pitch. Keep the irregular silhouettes at the margins.
  if (auto *grain = tex_.get("Picture", "メッセウインドウ")) {
    C2D_ImageTint tint{};
    C2D_AlphaImageTint(&tint, 0.62f);
    if (grain->origW == 320 && grain->origH == 80) {
      auto sub = TexCache3DS::subRect(*grain, 10, 4, 300, 72);
      C2D_Image img{const_cast<C3D_Tex *>(&grain->tex), &sub};
      for (int y : {12, 84, 156})
        C2D_DrawImageAt(img, 10, y, 0.035f, &tint);
      // Match the untextured margin to the mean grain. Keep the native torn
      // silhouette intact and avoid a bright rectangular seam at the cut.
      constexpr u32 edge = C2D_Color32(51, 38, 27, 29);
      for (int y : {0, 228})
        C2D_DrawRectSolid(0, y, 0.036f, 320, 12, edge);
      for (int x : {0, 310})
        C2D_DrawRectSolid(x, 12, 0.036f, 10, 216, edge);
    }
  }
  // One warm wash across the entire sheet, including the torn margins.
  C2D_DrawRectSolid(0, 0, 0.039f, 320, 240, C2D_Color32(64, 46, 33, 18));
  C2D_DrawRectangle(0, 0, 0.04f, 320, 50, kEdgeShade, kEdgeShade,
                    kEdgeShadeClear, kEdgeShadeClear);
  C2D_DrawRectangle(0, 176, 0.04f, 320, 64, kEdgeShadeClear, kEdgeShadeClear,
                    kEdgeShade, kEdgeShade);
}

void Renderer3DS::drawRule(int x, int y, int width, float z) {
  constexpr u32 light = C2D_Color32(94, 68, 45, 38);
  int mid = x + width / 2;
  C2D_DrawLine(x, y, light, mid - 6, y, kBorderOuter, 1, z);
  C2D_DrawLine(mid + 6, y, kBorderOuter, x + width, y, light, 1, z);
  C2D_DrawTriangle(mid - 4, y, kBorderOuter, mid, y - 2, kInk, mid, y + 2, kInk, z);
  C2D_DrawTriangle(mid + 4, y, kBorderOuter, mid, y - 2, kInk, mid, y + 2, kInk, z);
}

void Renderer3DS::drawBookPanel(float x, float y, float w, float h, bool recessed, float depth) {
  if (!recessed) {
    // Subtle warm drop shadow
    C2D_DrawRectSolid(x + 1.5f, y + 2.0f, depth - 0.005f, w, h, kDropShadow);
    C2D_DrawRectangle(x, y, depth, w, h, kPaperCardTop, kPaperCardTop, kPaperCardBot,
                      kPaperCardBot);
    // Inset top highlight
    C2D_DrawRectSolid(x + 1.0f, y + 1.0f, depth + 0.003f, w - 2.0f, 1.0f, kHighlight);
    drawRectFrame(x, y, w, h, 1.0f, kBorderOuter, depth + 0.006f);
  } else {
    C2D_DrawRectangle(x, y, depth, w, h, kPaperRecessed, kPaperRecessed, kPaperBase, kPaperBase);
    // Subtle inset top shadow line
    C2D_DrawRectSolid(x + 1.0f, y + 1.0f, depth + 0.003f, w - 2.0f, 1.0f,
                      C2D_Color32(0x6E, 0x58, 0x3E, 0x3A));
    drawRectFrame(x, y, w, h, 1.0f, kBorderInner, depth + 0.006f);
  }
}

void Renderer3DS::drawBookButton(float x, float y, float w, float h, const std::string &label,
                                 bool selected, bool enabled, uint8_t fam, uint8_t px, float depth) {
  u32 ink = selected ? kAccent : (enabled ? kInk : kInkDisabled);
  C2D_DrawRectSolid(x, y, depth, w, h, selected ? kPaperCardBot : kPaperRecessed);
  drawRectFrame(x, y, w, h, 1, ink, depth + 0.01f);
  if (selected)
    C2D_DrawRectSolid(x + 3, y + h - 4, depth + 0.02f, w - 6, 2, ink);
  drawTextCentered(x + w / 2, y + (h - font_.lineHeight(fam, px)) / 2, w - 4,
                   ink, fam, px, label, depth + 0.03f);
}

void Renderer3DS::drawMeterBar(float x, float y, float w, float h, int cur, int maxVal, u32 fillCol,
                               u32 lowCol, float depth) {
  float ratio = maxVal > 0 ? std::clamp(float(cur) / maxVal, 0.0f, 1.0f) : 0;
  float filled = std::round(w * ratio);
  C2D_DrawRectSolid(x, y, depth, w, h, kBarTrack);
  if (filled > 0) {
    u32 ink = ratio <= 0.25f ? lowCol : fillCol;
    C2D_DrawRectSolid(x, y, depth + 0.002f, filled, h, ink);
    C2D_DrawLine(x, y + h, ink, x + filled, y + h - 1, kBarTrack, 1, depth + 0.004f);
  }
}

void Renderer3DS::drawHeaderRibbon(const ruina::pres::SceneView &sv, const std::string &title,
                                  bool showGold) {
  drawRule(13, 31, 294, 0.18f);
  const int base = 24, small = base - font_.baseline(0, 12);
  int available = showGold ? 164 : 238;
  if (sv.mode == ruina::pres::SceneMode::Explore && sv.dayCount > 0 && !sv.mapName.empty()) {
    auto day = sv.language == ruina::pres::Language::Ja ? std::to_string(sv.dayCount) + "日目"
                                                       : "第" + std::to_string(sv.dayCount) + "日";
    drawTextRight(193, small, 66, kInkSoft, 0, 12, day, 0.24f);
    available = 110;
  }
  auto size = font_.measureWidth(headingFamily(), 16, title) <= available ? 16 : 12;
  drawTextSmart(17, base - font_.baseline(headingFamily(), size), available, kInk, headingFamily(), size, font_.fitLine(headingFamily(), size, title, available), 1, 0.24f);
  if (showGold)
    drawTextRight(257, small, 62, kInkSoft, 0, 12, std::to_string(sv.gold) + " G", 0.24f);
  auto tag = pickLang(sv.language, "L 中文", "L 日本語", "L 对照");
  if (sv.pressed.is(Control::Language))
    C2D_DrawRectSolid(266, 8, 0.20f, 42, 20, kAccentSoft);
  drawTextCentered(288, small, 48, kAccent, 0, 12, tag, 0.24f);
}

void Renderer3DS::drawDiagOverlay(const DiagOverlayInfo &diag) {
  if (!diag.visible)
    return;
  C2D_DrawRectSolid(6.0f, 6.0f, 0.90f, 308.0f, 168.0f, C2D_Color32(0x10, 0x0E, 0x14, 0xE6));
  drawRectFrame(6.0f, 6.0f, 308.0f, 168.0f, 1.0f, kFocus, 0.91f);
  char line1[128], line2[128], line3[128], line4[128];
  std::snprintf(line1, sizeof(line1), "DIAG [%s / %s]  FPS: %.1f", diag.modelName, diag.tier,
                double(diag.fps));
  std::snprintf(line2, sizeof(line2), "AUDIO: %s  blk=%lu  und=%lu  bgm=%s",
                diag.audio.backend, static_cast<unsigned long>(diag.audio.submittedBlocks),
                static_cast<unsigned long>(diag.audio.underruns),
                diag.audio.activeBgm.empty() ? "-" : diag.audio.activeBgm.c_str());
  std::snprintf(line3, sizeof(line3), "TEX: %.2f / %.2f MiB (%u cached)",
                double(diag.texBytes) / (1024.0 * 1024.0),
                double(diag.texBudget) / (1024.0 * 1024.0), unsigned(diag.texCount));
  std::snprintf(line4, sizeof(line4), "FONT: %.2f / %.2f MiB (%u pages)",
                double(diag.fontBytes) / (1024.0 * 1024.0),
                double(diag.fontBudget) / (1024.0 * 1024.0), unsigned(diag.fontPages));
  drawTextSmart(12.0f, 12.0f, 296.0f, kFocus, 0, 12, line1, 1, 0.94f);
  drawTextSmart(12.0f, 32.0f, 296.0f, kWhiteWarm, 0, 12, line2, 1, 0.94f);
  drawTextSmart(12.0f, 52.0f, 296.0f, kWhiteWarm, 0, 12, line3, 1, 0.94f);
  drawTextSmart(12.0f, 72.0f, 296.0f, kWhiteWarm, 0, 12, line4, 1, 0.94f);
  std::snprintf(line1, sizeof(line1), "P50 %u P95 %u P99 %u switch %u ms",
                diag.p50, diag.p95, diag.p99, diag.transition);
  drawTextSmart(12, 112, 296, kWhiteWarm, 0, 12, line1, 1, .94f);
  std::snprintf(line1, sizeof(line1), "Heap %u KiB   Linear free %u KiB", diag.heap/1024, diag.linear/1024);
  drawTextSmart(12, 132, 296, kWhiteWarm, 0, 12, line1, 1, .94f);
  std::snprintf(line1, sizeof(line1), "NDSP %08x CSND %08x", unsigned(diag.audio.ndspRc), unsigned(diag.audio.csndRc));
  drawTextSmart(12, 152, 296, kWhiteWarm, 0, 12, line1, 1, .94f);
  std::snprintf(line1, sizeof(line1), "SE errors %lu    Release SELECT+R to hide",
                static_cast<unsigned long>(diag.audio.seErrors));
  drawTextSmart(12.0f, 92.0f, 296.0f, kBorderInner, 0, 12, line1, 1, 0.94f);
}

void Renderer3DS::drawTileFromChipset(const TexEntry *cs, uint16_t tileId, uint32_t tick, float x,
                                      float y, float scale, float depth, float alpha) {
  if (!cs || tileId == 10000)
    return;
  constexpr int water[] = {0, 1, 2, 1};
  int anim = water[(tick / 18u) % 4u];
  int col = -1, row = -1;
  if (tileId >= 5000 && tileId < 5096) {
    int idx = int(tileId - 5000);
    col = 12 + (idx % 6);
    row = idx / 6;
  } else if (tileId >= 5096 && tileId < 5144) {
    int idx = int(tileId - 5096);
    col = 18 + (idx % 6);
    row = idx / 6;
  } else if (tileId >= 10001 && tileId < 10048) {
    int idx = int(tileId - 10000);
    col = 18 + (idx % 6);
    row = 8 + (idx / 6);
  } else if (tileId >= 10048 && tileId < 10144) {
    int idx = int(tileId - 10048);
    col = 24 + (idx % 6);
    row = idx / 6;
  } else if (tileId < 1000) {
    col = anim;
    row = 4;
  } else if (tileId < 2000) {
    col = 3 + anim;
    row = 4;
  } else if (tileId < 3000) {
    col = anim;
    row = 12;
  } else if (tileId < 3150) {
    col = 3 + int(tileId - 3000) / 50;
    row = 4 + int((tick / 6u) % 4u);
  } else if (tileId >= 4000 && tileId < 4600) {
    C2D_ImageTint tint{};
    if (alpha < 1.f)
      C2D_AlphaImageTint(&tint, alpha);
    for (int q = 0; q < 4; ++q) {
      const auto src = ruina::platform3ds::tiles::quadrant(tileId, q);
      if (src.x + 8 > cs->origW || src.y + 8 > cs->origH)
        return;
      auto sub = TexCache3DS::subRect(*cs, src.x, src.y, 8, 8);
      C2D_Image image{const_cast<C3D_Tex *>(&cs->tex), &sub};
      C2D_DrawImageAt(image, x + (q % 2) * 8 * scale, y + (q / 2) * 8 * scale,
                      depth, alpha < 1.f ? &tint : nullptr, scale, scale);
    }
    return;
  }
  if (col < 0 || row < 0 || col * 16 + 16 > cs->origW || row * 16 + 16 > cs->origH)
    return;
  Tex3DS_SubTexture sub = TexCache3DS::subRect(*cs, col * 16, row * 16, 16, 16);
  C2D_Image img{const_cast<C3D_Tex *>(&cs->tex), &sub};
  C2D_ImageTint tint{};
  if (alpha < 1.f)
    C2D_AlphaImageTint(&tint, alpha);
  C2D_DrawImageAt(img, x, y, depth, alpha < 1.f ? &tint : nullptr, scale, scale);
}

void Renderer3DS::drawCharSprite(const std::string &name, int charIdx, uint8_t dir, uint8_t pat,
                                 bool translucent, float x, float y, float scale, float depth, int opacity) {
  if (name.empty())
    return;
  const TexEntry *cs = tex_.get("CharSet", name);
  if (!cs || cs->origW < 288 || cs->origH < 256)
    return;
  int blockCol = std::clamp(charIdx, 0, 7) % 4;
  int blockRow = std::clamp(charIdx, 0, 7) / 4;
  int rowDir = std::clamp<int>(dir, 0, 3);
  int colPat = std::clamp<int>(pat, 0, 2);
  int px = blockCol * 72 + colPat * 24;
  int py = blockRow * 128 + rowDir * 32;
  Tex3DS_SubTexture sub = TexCache3DS::subRect(*cs, px, py, 24, 32);
  C2D_Image img{const_cast<C3D_Tex *>(&cs->tex), &sub};
  float dx = x - 4.0f * scale;
  float dy = y - 16.0f * scale;
  if (translucent || opacity < 255) {
    C2D_ImageTint tint{};
    C2D_AlphaImageTint(&tint, (translucent ? 0.55f : 1.0f) * opacity / 255.0f);
    C2D_DrawImageAt(img, dx, dy, depth, &tint, scale, scale);
  } else {
    C2D_DrawImageAt(img, dx, dy, depth, nullptr, scale, scale);
  }
}

void Renderer3DS::drawFacePortrait(const ruina::pres::FaceView &face, float x, float y, float size,
                                   float depth) {
  if (face.name.empty())
    return;
  const TexEntry *fs = tex_.get("FaceSet", face.name);
  if (!fs || fs->origW < 192 || fs->origH < 192)
    return;
  int idx = std::clamp(face.index, 0, 15);
  int px = (idx % 4) * 48;
  int py = (idx / 4) * 48;
  Tex3DS_SubTexture sub = TexCache3DS::subRect(*fs, px, py, 48, 48);
  C2D_Image img{const_cast<C3D_Tex *>(&fs->tex), &sub};
  float sc = size / 48.0f;
  float sx = face.flip ? -sc : sc;
  float drawX = face.flip ? (x + size) : x;
  C2D_DrawImageAt(img, drawX, y, depth, nullptr, sx, sc);
}

void Renderer3DS::drawRuinaWindowSkin(const std::string &sysName, uint8_t bgType, float x, float y,
                                      float w, float h, float depth, u32 outPalette20[20],
                                      u32 &outTextCol, u32 &outShadowCol, bool &outLightBg) {
  const bool whiteTextSkin = isWhiteTextSkinName(sysName);
  const bool transparentBox = (bgType == 1);

  if (transparentBox || whiteTextSkin) {
    // High-contrast dark ink translucent scrim for cutscenes / transparent boxes / white-text skins
    for (int i = 0; i < 20; ++i)
      outPalette20[i] = kRuinaDarkBgPalette[i];
    outTextCol = kWhiteWarm;
    outShadowCol = kDarkShadow;
    outLightBg = false;

    u32 topBg = transparentBox ? C2D_Color32(0x0E, 0x0C, 0x14, 0xB8)
                               : C2D_Color32(0x14, 0x11, 0x1A, 0xDC);
    u32 botBg = transparentBox ? C2D_Color32(0x16, 0x12, 0x1C, 0xCC)
                               : C2D_Color32(0x1E, 0x18, 0x22, 0xE6);
    C2D_DrawRectangle(x, y, depth, w, h, topBg, topBg, botBg, botBg);
    drawRectFrame(x, y, w, h, 1.0f, C2D_Color32(0xC9, 0xA2, 0x27, transparentBox ? 0x68 : 0xB8),
                  depth + 0.008f);
    if (!transparentBox) {
      drawRectFrame(x + 2.5f, y + 2.5f, w - 5.0f, h - 5.0f, 0.8f,
                    C2D_Color32(0x8E, 0x72, 0x4E, 0x88), depth + 0.009f);
      drawCornerBrackets(x, y, w, h, 7.0f, kFocus, depth + 0.010f);
    }
    return;
  }

  // Authentic Ruina Parchment Skin with true RM2k 9-slice frame and dark ink typography!
  const TexEntry *sys = !sysName.empty() ? tex_.get("System", sysName) : nullptr;
  if (!sys)
    sys = tex_.get("System", "\xE5\xBB\x83\xE9\x83\xBD\xE3\x82\xB7\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xA0"); // 廃都システム

  if (sys && sys->origW >= 64 && sys->origH >= 32) {
    for (int i = 0; i < 20; ++i)
      outPalette20[i] = kRuinaParchmentPalette[i];
    outTextCol = kRuinaParchmentPalette[0];
    outShadowCol = C2D_Color32(0xF6, 0xEE, 0xDC, 0x78); // subtle warm letterpress highlight
    outLightBg = true;

    // Subtle outer drop shadow to lift the parchment window off the scene
    C2D_DrawRectSolid(x + 2.0f, y + 2.0f, depth - 0.004f, w, h, C2D_Color32(0x0A, 0x08, 0x0C, 0x70));

    // Tiled parchment woodgrain background from System (0,0,32,32) — preserves authentic pixel grain
    C2D_ImageTint bgTint{};
    // A stable paper undercoat stops bright/dark scenery changing the grain
    // and text contrast between the dialogue window and the battle strip.
    C2D_DrawRectSolid(x + 4, y + 4, depth - 0.001f, w - 8, h - 8, kPaperBase);
    C2D_AlphaImageTint(&bgTint, 0.76f);
    const float bx0 = x + 4.0f;
    const float by0 = y + 4.0f;
    const float bwTot = std::max(1.0f, w - 8.0f);
    const float bhTot = std::max(1.0f, h - 8.0f);
    for (float ty = 0.0f; ty < bhTot; ty += 32.0f) {
      int th = int(std::min(32.0f, bhTot - ty));
      for (float tx = 0.0f; tx < bwTot; tx += 32.0f) {
        int tw = int(std::min(32.0f, bwTot - tx));
        Tex3DS_SubTexture tileSub = TexCache3DS::subRect(*sys, 0, 0, tw, th);
        C2D_Image tileImg{const_cast<C3D_Tex *>(&sys->tex), &tileSub};
        C2D_DrawImageAt(tileImg, bx0 + tx, by0 + ty, depth, &bgTint, 1.0f, 1.0f);
      }
    }

    // 9-slice border from System (32,0,32,32): 8x8 corners + 16x8 / 8x16 edges
    auto blitPart = [&](int sx, int sy, int sw, int sh, float dx, float dy, float dw, float dh) {
      Tex3DS_SubTexture sub = TexCache3DS::subRect(*sys, sx, sy, sw, sh);
      C2D_Image im{const_cast<C3D_Tex *>(&sys->tex), &sub};
      C2D_DrawImageAt(im, dx, dy, depth + 0.006f, nullptr, dw / float(sw), dh / float(sh));
    };
    const float cs = 8.0f;
    float midW = std::max(1.0f, w - cs * 2.0f);
    float midH = std::max(1.0f, h - cs * 2.0f);
    // 4 edges
    blitPart(40, 0, 16, 8, x + cs, y, midW, cs);                 // Top
    blitPart(40, 24, 16, 8, x + cs, y + h - cs, midW, cs);       // Bottom
    blitPart(32, 8, 8, 16, x, y + cs, cs, midH);                 // Left
    blitPart(56, 8, 8, 16, x + w - cs, y + cs, cs, midH);        // Right
    // 4 corners
    blitPart(32, 0, 8, 8, x, y, cs, cs);                         // TL
    blitPart(56, 0, 8, 8, x + w - cs, y, cs, cs);                // TR
    blitPart(32, 24, 8, 8, x, y + h - cs, cs, cs);               // BL
    blitPart(56, 24, 8, 8, x + w - cs, y + h - cs, cs, cs);      // BR
    return;
  }

  // Crafted fallback when System texture is unavailable: deep slate gamebook plate + gold double rule
  for (int i = 0; i < 20; ++i)
    outPalette20[i] = kRuinaDarkBgPalette[i];
  outTextCol = kWhiteWarm;
  outShadowCol = kDarkShadow;
  outLightBg = false;
  C2D_DrawRectangle(x, y, depth, w, h, C2D_Color32(0x18, 0x15, 0x20, 0xE6),
                    C2D_Color32(0x18, 0x15, 0x20, 0xE6), C2D_Color32(0x22, 0x1D, 0x28, 0xEC),
                    C2D_Color32(0x22, 0x1D, 0x28, 0xEC));
  drawRectFrame(x, y, w, h, 1.5f, kFocus, depth + 0.008f);
  drawRectFrame(x + 3.0f, y + 3.0f, w - 6.0f, h - 6.0f, 0.8f, kBorderInner, depth + 0.009f);
  drawCornerBrackets(x, y, w, h, 8.0f, kWhiteWarm, depth + 0.010f);
}

void Renderer3DS::drawPagingArrow(const std::string &sysName, float cx, float y, uint32_t tick,
                                  bool lightBg, float depth) {
  float bob = std::sin(float(tick) * 0.16f) * 1.8f;
  float ay = std::floor(y + bob + 0.5f);
  const TexEntry *sys = !sysName.empty() ? tex_.get("System", sysName) : nullptr;
  if (sys && sys->origW >= 64 && sys->origH >= 32) {
    // RM2k down-arrow sprite in System skin is at (40, 16, 16, 8)
    Tex3DS_SubTexture sub = TexCache3DS::subRect(*sys, 40, 16, 16, 8);
    C2D_Image img{const_cast<C3D_Tex *>(&sys->tex), &sub};
    C2D_DrawImageAt(img, cx - 8.0f, ay, depth, nullptr, 1.0f, 1.0f);
    return;
  }
  u32 col = lightBg ? kAccent : kFocus;
  C2D_DrawTriangle(cx - 5.0f, ay, col, cx + 5.0f, ay, col, cx, ay + 5.5f, col, depth);
}

// Both screens share one camera. Map artwork, fog and markers are all in
// 16-pixel world coordinates, including on maps larger than the viewport.
void Renderer3DS::drawMapTerrain(const ruina::pres::SceneView &sv, float x, float eye) {
  const auto *para = tex_.get("Panorama", sv.parallaxName);
  const auto *cs = tex_.get("ChipSet", sv.chipsetName);
  C2D_DrawRectSolid(x, 0, 0.09f, 320, 240, C2D_Color32(22, 19, 25, 255));
  if (para && para->origW && para->origH) {
    // Crop each axis independently. Only backgrounds explicitly set to loop
    // wrap at the end. Small, non-looping backgrounds retain their fitted size.
    auto offset = [&](int start, int world, int size, int view, bool loop, int speed) {
      if (!loop)
        return (size <= view || world <= view) ? 0 : start * (size - view) / (world - view);
      auto n = (int64_t(start) / 2 - int64_t(sv.tick) * speed / 4) % size;
      return int(n < 0 ? n + size : n);
    };
    int w = para->origW, h = para->origH;
    int u = offset(sv.seenBounds.minWx, int(sv.mapWidth) * 16, w, 320,
                   sv.parallaxLoopX, sv.parallaxAutoX ? sv.parallaxSx : 0);
    u = sv.stereo.panoramaColumn(u, w, sv.parallaxLoopX, eye);
    int v = offset(sv.seenBounds.minWy, int(sv.mapHeight) * 16, h, 240,
                   sv.parallaxLoopY, sv.parallaxAutoY ? sv.parallaxSy : 0);
    int vw = sv.parallaxLoopX ? 320 : std::min(320, w);
    int vh = sv.parallaxLoopY ? 240 : std::min(240, h);
    for (int py = 0, sy = v; py < vh; sy = 0) {
      int dh = std::min(h - sy, vh - py);
      for (int px = 0, sx = u; px < vw; sx = 0) {
        int dw = std::min(w - sx, vw - px);
        auto sub = TexCache3DS::subRect(*para, sx, sy, dw, dh);
        C2D_Image img{const_cast<C3D_Tex *>(&para->tex), &sub};
        C2D_DrawImageAt(img, x + px, py, 0.10f, nullptr, 320.0f / vw, 240.0f / vh);
        px += dw;
      }
      py += dh;
    }
  }
  x -= sv.seenBounds.minWx % 16;
  const int dy = sv.seenBounds.minWy % 16;
  int cols = sv.visibleCols, rows = sv.visibleRows;
  if (cols <= 0 || rows <= 0 || int(sv.visibleLowerTiles.size()) < cols * rows)
    return;
  const bool dungeon = sv.chipsetName == "廃都迷宮チップセット";
  auto paper = [&](int c, int r) {
    if (!dungeon || c < 0 || r < 0 || c >= cols || r >= rows)
      return false;
    int id = sv.visibleLowerTiles[r * cols + c];
    // Only these cells of the dungeon atlas are solid #ffebd7. 5141-43
    // are transparent replacements, so they must never paint over a discovery.
    return (id >= 5096 && id <= 5119) || (id >= 5132 && id <= 5140);
  };
  bool compass = !sv.pureMode && dungeon && cols >= 6 && rows >= 7;
  for (int r = 0; r < rows; ++r) {
    for (int c = 0; c < cols;) {
      int id = sv.visibleLowerTiles[r * cols + c];
      if (!paper(c, r)) {
        if (c >= 1 && c <= 5 && r >= 2 && r <= 6)
          compass = false;
        if (!(dungeon && id >= 5141 && id <= 5143))
          drawTileFromChipset(cs, id, sv.tick, x + c * 16, (r * 16 - dy), 1, 0.20f);
        ++c;
        continue;
      }
      // One opaque run instead of adjacent subtextures sampled at half pixels.
      int begin = c++;
      while (paper(c, r))
        ++c;
      float left = x + begin * 16, width = (c - begin) * 16;
      C2D_DrawRectSolid(left, (r * 16 - dy), 0.20f, width, 16, C2D_Color32(255, 235, 215, 255));
      if (!sv.pureMode) {
        constexpr u32 ink = C2D_Color32(83, 54, 37, 38);
        constexpr u32 fade = C2D_Color32(83, 54, 37, 0);
        const int y = r * 16 - dy;
        if (begin > 0)
          C2D_DrawRectangle(left, y, .205f, 6, 16, ink, fade, ink, fade);
        if (c < cols)
          C2D_DrawRectangle(left + width - 6, y, .205f, 6, 16, fade, ink, fade, ink);
        for (int j = begin; j < c; ++j) {
          if (r > 0 && !paper(j, r - 1))
            C2D_DrawRectangle(x + j * 16, y, .205f, 16, 6, ink, ink, fade, fade);
          if (r + 1 < rows && !paper(j, r + 1))
            C2D_DrawRectangle(x + j * 16, y + 10, .205f, 16, 6, fade, fade, ink, ink);
        }
      }
    }
  }
  if (compass)
    drawCompass(x + 55, 69 - dy, 0.21f);
}

void Renderer3DS::drawEventLayer(const ruina::pres::SceneView &sv, float origin,
                                 uint8_t layer, float depth) {
  using Marker = ruina::pres::EventSpriteView::Marker;
  const TexEntry *tiles = nullptr;
  // Smooth, non-vanishing rim around the original animated ink.
  const float pulse = .5f - .5f * std::cos(float((sv.animationTick + 6) % 48) * (6.2831853f / 48));
  for (const auto &e : sv.eventSprites) {
    if (e.layer != layer) continue;
    float x = e.x * 16 - sv.seenBounds.minWx + e.offsetX;
    float y = e.y * 16 - sv.seenBounds.minWy + e.offsetY;
    if (x < -24 || x > 328 || y < -32 || y > 248) continue;
    x += origin;
    if (auto tile = e.tileId()) {
      if (!tiles) tiles = tex_.get("ChipSet", sv.chipsetName);
      drawTileFromChipset(tiles, tile, sv.tick, x, y, 1, depth,
                          (e.translucent ? .55f : 1.f) * e.opacity / 255.f);
      continue;
    }
    const bool enhance = !sv.pureMode && e.marker != Marker::None &&
                         !e.translucent && e.opacity == 255;
    const float cx = x + e.markerX, cy = y + e.markerY;
    if (enhance) {
      const u32 halo = C2D_Color32(255, u8(205 + 48 * pulse), u8(110 + 110 * pulse),
                                   u8(110 + 145 * pulse));
      // Stepped edges keep the outline crisp on the native pixel grid.
      C2D_DrawRectSolid(cx - 5, cy - 3, depth, 10, 7, halo);
      C2D_DrawRectSolid(cx - 3, cy - 5, depth, 6, 11, halo);
      C2D_DrawRectSolid(cx - 4, cy - 2, depth, 8, 5, kInk);
      C2D_DrawRectSolid(cx - 3, cy - 3, depth, 6, 7, kInk);
      C2D_DrawRectSolid(cx - 2, cy - 4, depth, 4, 9, kInk);
    }
    drawCharSprite(e.charName, e.charIndex, e.dir, e.frame(sv.animationTick),
                   e.translucent, x, y, 1.f, depth, e.opacity);
    if (enhance)
      C2D_DrawRectSolid(cx - 2, cy - 1, depth, 4, 3, C2D_Color32(255, 248, 188, u8(180 * pulse)));
    if (enhance && e.marker == Marker::Alert) {
      // Only the original exclamation frames' sheet slots get this accent.
      const float top = cy - 8 - (pulse > .75f ? 1 : 0);
      C2D_DrawRectSolid(cx + 3, top - 1, depth, 4, 11, kWhiteWarm);
      C2D_DrawRectSolid(cx + 4, top, depth, 2, 6, kAccent);
      C2D_DrawRectSolid(cx + 4, top + 7, depth, 2, 2, kAccent);
    }
  }
}

void Renderer3DS::drawUpperTiles(const ruina::pres::SceneView &sv, float x, float depth) {
  const auto *cs = tex_.get("ChipSet", sv.chipsetName);
  if (!cs || int(sv.visibleUpperTiles.size()) < sv.visibleCols * sv.visibleRows)
    return;
  for (int r = 0; r < sv.visibleRows; ++r)
    for (int c = 0; c < sv.visibleCols; ++c) {
      auto id = sv.visibleUpperTiles[r * sv.visibleCols + c];
      if (id != 10000)
        drawTileFromChipset(cs, id, sv.tick, x + 16 * c - sv.seenBounds.minWx % 16, r * 16 - sv.seenBounds.minWy % 16, 1, depth);
    }
}

void Renderer3DS::drawCompass(float x, float y, float z) {
  constexpr u32 ink = C2D_Color32(109, 80, 57, 132);
  constexpr u32 pale = C2D_Color32(142, 106, 77, 70);
  constexpr u32 red = C2D_Color32(143, 58, 39, 192);
  constexpr float step = 3.14159265f / 16;
  for (int i = 0; i < 32; ++i) {
    float u = std::sin(i * step), v = -std::cos(i * step);
    float a = std::sin((i + 1) * step), b = -std::cos((i + 1) * step);
    C2D_DrawLine(x + u * 16, y + v * 16, pale, x + a * 16, y + b * 16, pale, 1, z);
    if (i % 4)
      continue;
    float h = (i % 8) ? 12 : 22, w = (i % 8) ? 2 : 4;
    C2D_DrawTriangle(x, y, ink, x + h*u, y + h*v, i == 0 ? red : ink,
                     x - w*v, y + w*u, i == 0 ? red : ink, z + 0.001f);
    C2D_DrawLine(x + h*u, y + h*v, ink, x + w*v, y - w*u, pale, 1, z + 0.002f);
  }
  C2D_DrawCircleSolid(x, y, z + 0.003f, 3, kPaperBase);
  C2D_DrawCircleSolid(x, y, z + 0.004f, 2, red);
  drawTextCentered(x, y - 38, 16, ink, headingFamily(), 12, "N", z + 0.005f);
}

// =================================================================================
// TOP SCREEN RENDERER (400 x 240, Game Viewport x=40..359, 5-Layer Stereo Parallax)
// =================================================================================
void Renderer3DS::renderTopEye(C3D_RenderTarget *target, const ruina::pres::SceneView &sv,
                               float eyeSign) {
  const uint8_t famBody = uint8_t(sv.fontFamily);
  const float shakeX = float(sv.shakeOffsetX);
  const float bgOff = eyeSign * sv.stereo.backgroundTotal * 0.5f;
  // A full-bleed map has no horizontal margin for a fractional eye shift.
  // Keep it and its markers aligned to physical pixel centres on both eyes.
  const float mapOff = shakeX;
  const float chrOff = mapOff;
  // Rank follows the feet, not the animation. A hit never changes the depth
  // of a monster or separates it from its contour and target cursor.
  std::array<float, 32> enemyX{};
  const float fgOff = eyeSign * sv.stereo.foregroundWeatherTotal * 0.5f + shakeX;
  const float uiOff = 0.0f; // UI & text strictly ZERO parallax (zero ghosting)

  C2D_TargetClear(target, kWingOuter);
  C2D_SceneBegin(target);

  if (sv.mode == ruina::pres::SceneMode::Gallery && !sv.menu.previewPicture.empty()) {
    if (auto *art = tex_.get("Picture", sv.menu.previewPicture)) {
      const int x = (400 - art->origW) / 2, y = (240 - art->origH) / 2;
      C2D_Image img{const_cast<C3D_Tex *>(&art->tex), &art->baseSub};
      C2D_DrawImageAt(img, x, y, 0.15f);
      if (!sv.pureMode && y > 2)
        drawRectFrame(x - 2, y - 2, art->origW + 4, art->origH + 4, 1, kWingRule, 0.16f);
      return;
    }
  }

  std::array<float, 32> halfHeights{};
  auto drawEffect = [&](float depth) {
    // The map and battle event interpreter keep their own clock. An
    // ordinary weapon / spell can draw only during the committed action.
    auto *clip = sv.battle.playback.active ? sv.battle.playback.clip : ruina::media::find(sv.effectId);
    if (clip && sv.effectId && sv.effectFrame < clip->frames && clip->sheet[0]) {
      const auto *sheet = tex_.get("Battle", clip->sheet);
      auto drawClip = [&](float cx, float cy, float halfHeight) {
        if (!sheet) return;
        if (!sv.effectGlobal) cy += (clip->position - 1) * halfHeight;
        for (int j = 0; j < clip->count; ++j) {
          auto &c = clip->cells[j];
          if (c.frame != sv.effectFrame || c.tile < 0 || c.trans >= 100) continue;
          int x = (c.tile % 5) * 96, y = (c.tile / 5) * 96;
          if (x + 96 > sheet->origW || y + 96 > sheet->origH) continue;
          auto sub = TexCache3DS::subRect(*sheet,x,y,96,96);
          C2D_Image img{const_cast<C3D_Tex *>(&sheet->tex), &sub};
          C2D_ImageTint tint{};
          auto channel = [](int n) { return u8(std::clamp(n * 255 / 200,0,255)); };
          float tone = std::max({std::abs(c.r-100),std::abs(c.g-100),std::abs(c.b-100),std::abs(c.gray-100)}) * 0.005f;
          C2D_PlainImageTint(&tint,C2D_Color32(channel(c.r),channel(c.g),channel(c.b),
                             u8(255*(100-c.trans)/100)),tone);
          float scale = c.zoom * 0.01f;
          float fx = cx + c.x - 48 * scale;
          // Offset only small, independent light cells inside the safe area.
          if (sv.battle.active && fx > 50 && fx + 96 * scale < 350 && scale <= 1.25f)
            fx += fgOff - shakeX;
          C2D_DrawImageAt(img,fx,cy+c.y-48*scale,depth,&tint,scale,scale);
        }
      };
      if (sv.effectGlobal) drawClip(200 + shakeX, sv.battle.active ? 80 : 120, 0);
      else if (!sv.battle.active)
        drawClip(48 + shakeX + int(sv.playerX)*16 - sv.seenBounds.minWx,
                 int(sv.playerY)*16 - sv.seenBounds.minWy,16);
      else for (size_t i = 0; i < sv.battle.enemies.size(); ++i) {
        const auto &foe = sv.battle.enemies[i];
        if (!foe.present || (sv.effectTarget >= 0 && int(i) != sv.effectTarget)) continue;
        drawClip(i < enemyX.size() ? enemyX[i] : (foe.screenX ? 40+foe.screenX : 96+int(i)*68) + chrOff,
                 foe.screenY ? foe.screenY : 116,
                 i < halfHeights.size() ? halfHeights[i] : 24.0f);
      }
    }
  };

  // --- Layer 1..4: Main 320x240 Game World ---
  if (sv.titleBackdrop || sv.mode == ruina::pres::SceneMode::Title) {
    const TexEntry *titleTex = sv.gameOver ? tex_.get("GameOver", sv.gameoverGraphicName)
                                             : tex_.get("Title", sv.titleGraphicName);
    if (!titleTex)
      titleTex = tex_.get("Title", "\xE5\xBB\x83\xE9\x83\xBD\xE3\x82\xBF\xE3\x82\xA4\xE3\x83\x88\xE3\x83\xAB"); // 廃都タイトル
    if (titleTex) {
      C2D_Image img{const_cast<C3D_Tex *>(&titleTex->tex), &titleTex->baseSub};
      // The original cover sits behind the binding. Fill its exposed edge
      // with the outermost column, never stretch or crop the lettering.
      const float tOff = sv.gameOver ? 0.f : std::round(.68f * bgOff);
      if (tOff != 0.f) {
        auto strip = TexCache3DS::subRect(*titleTex, tOff > 0 ? 0 : titleTex->origW - 1,
                                          0, 1, titleTex->origH);
        C2D_Image edge{const_cast<C3D_Tex *>(&titleTex->tex), &strip};
        C2D_DrawImageAt(edge, tOff > 0.f ? 40.f : 360.f + tOff, 0.f, 0.10f, nullptr,
                        std::abs(tOff), 240.f / float(titleTex->origH));
      }
      C2D_DrawImageAt(img, 40.0f + tOff, 0.0f, 0.10f, nullptr,
                      320.0f / float(titleTex->origW), 240.0f / float(titleTex->origH));
    } else {
      C2D_DrawRectangle(40.0f, 0.0f, 0.10f, 320.0f, 240.0f, C2D_Color32(0x1E, 0x18, 0x1E, 0xFF),
                        C2D_Color32(0x1E, 0x18, 0x1E, 0xFF), C2D_Color32(0x10, 0x0E, 0x14, 0xFF),
                        C2D_Color32(0x10, 0x0E, 0x14, 0xFF));
      drawTextCentered(200.0f, 96.0f, 280.0f, kPaperTop, headingFamily(), 16,
                       "廃都物語  ·  废都物语", 0.25f, kDarkShadow);
    }
  } else if (sv.battle.active) {
    // Layer 1: Battle Backdrop (dark atmospheric backdrop, never washed-out white paper!)
    const TexEntry *bd = tex_.get("Backdrop", sv.battle.backdropName);
    if (bd) {
      C2D_Image img{const_cast<C3D_Tex *>(&bd->tex), &bd->baseSub};
      // Separate backdrop from actors without resampling the original art.
      // Continue the outermost texel under the side seam to avoid bright gaps.
      const float offset = std::round(bgOff) + shakeX;
      if (offset != 0 && bd->origW == 320 && bd->origH) {
        auto strip = TexCache3DS::subRect(*bd, offset > 0 ? 0 : 319, 0, 1, bd->origH);
        C2D_Image edge{const_cast<C3D_Tex *>(&bd->tex), &strip};
        C2D_DrawImageAt(edge, offset > 0 ? 40.f : 360.f + offset, 0.f, 0.10f, nullptr,
                        std::abs(offset), 1.f);
      }
      C2D_DrawImageAt(img, 40.0f + offset, 0.0f, 0.10f);
    } else {
      C2D_DrawRectangle(40.0f, 0.0f, 0.10f, 320.0f, 240.0f, C2D_Color32(0x1C, 0x17, 0x20, 0xFF),
                        C2D_Color32(0x1C, 0x17, 0x20, 0xFF), C2D_Color32(0x0E, 0x0C, 0x12, 0xFF),
                        C2D_Color32(0x0E, 0x0C, 0x12, 0xFF));
    }

    const auto &play = sv.battle.playback;
    const int hitAge = play.age - play.impact;
    const auto *animation = play.active ? play.clip : ruina::media::find(sv.effectId);
    const ruina::media::Timing *flash = nullptr;
    if (animation && sv.effectId)
      for (int i = 0; i < animation->timings; ++i) {
        const auto &cue = animation->cues[i];
        if (cue.scope == 1 && cue.frame <= sv.effectFrame && sv.effectFrame - cue.frame < 2)
          flash = &cue;
      }
    // Layer 3: Battle Monsters + Target Contour Brackets on SAME plane (chrOff)
    for (size_t i = 0; i < sv.battle.enemies.size(); ++i) {
      const auto &e = sv.battle.enemies[i];
      if (!e.present)
        continue;
      const TexEntry *mon = tex_.get("Monster", e.hue ? e.battlerName + "#" + std::to_string(e.hue % 360) : e.battlerName);
      float cx = (e.screenX > 0 ? 40.0f + float(e.screenX) : (96.0f + float(i) * 68.0f)) + chrOff;
      float cy = e.screenY > 0 ? float(e.screenY) : 116.0f;
      float bw = mon ? float(mon->origW) : 48.0f;
      float bh = mon ? float(mon->origH) : 48.0f;
      if (i < halfHeights.size()) {
        halfHeights[i] = bh * 0.5f;
        if (cx - chrOff - bw * .5f >= 48 && cx - chrOff + bw * .5f <= 352)
          cx += eyeSign * .5f * sv.stereo.enemyPlane(cy + bh * .5f);
        enemyX[i] = cx;
      }
      float dx = cx - std::floor(bw * 0.5f);
      float dy = std::floor(cy - bh * 0.5f + 0.5f);

      const bool struck = play.active && play.target == int(i);
      const bool acting = play.active && play.attacker == int(i);
      const bool lit = flash && (sv.effectTarget < 0 || sv.effectTarget == int(i));
      using Stroke = ruina::pres::BattlePlayback::Stroke;
      const bool spell = play.stroke == Stroke::Spell;
      if (acting && play.age < 12) {
        const int step = std::min(play.age, 12 - play.age);
        dy += !sv.pureMode && spell ? -(step / 2) : std::round(step * .6f);
      }
      if (struck && !sv.pureMode && (e.hitFlash || play.missed)) {
        // Dodge towards the stage centre. Magic lifts the silhouette, while
        // physical impacts push it back along the direction of the strike.
        const int kick = play.recoil();
        if (spell && !play.missed && !play.guarded)
          dy -= kick;
        else {
          const bool left = (e.screenX > 0 ? 40 + e.screenX : 96 + int(i) * 68) < 200;
          const int direction = play.missed ? (left ? 1 : -1) : (left ? -1 : 1);
          dx += direction * kick;
        }
      }
      if (mon) {
        C2D_Image img{const_cast<C3D_Tex *>(&mon->tex), &mon->baseSub};
        if (struck && play.defeated && hitAge >= 6) {
          C2D_ImageTint tint{};
          float alpha = 1.0f - std::clamp((hitAge - 6) / float(std::max(1, play.duration - play.impact - 7)), 0.0f, 1.0f);
          C2D_AlphaImageTint(&tint, alpha);
          C2D_DrawImageAt(img, dx, dy, 0.30f, &tint, 1.0f, 1.0f);
        } else if (lit || e.hitFlash || (acting && play.age < 5)) {
          C2D_ImageTint tint{};
          if (lit) {
            auto color = C2D_Color32(flash->r*255/31, flash->g*255/31, flash->b*255/31, 255);
            float power = (2 - sv.effectFrame + flash->frame) * flash->power / 62.0f;
            C2D_PlainImageTint(&tint, color, power);
          } else {
            const u32 light = !sv.pureMode && e.hitFlash && play.guarded ?
                C2D_Color32(173,204,222,255) : kWhiteWarm;
            const float strength = e.hitFlash ? std::max(.14f, .69f - hitAge * .105f) : .32f;
            C2D_PlainImageTint(&tint, light, strength);
          }
          C2D_DrawImageAt(img, dx, dy, 0.30f, &tint, 1.0f, 1.0f);
        } else {
          C2D_DrawImageAt(img, dx, dy, 0.30f, nullptr, 1.0f, 1.0f);
        }
      } else {
        C2D_DrawRectSolid(dx, dy, 0.30f, bw, bh,
                          e.previewed ? kAccent : C2D_Color32(0x46, 0x3E, 0x4E, 0xEE));
      }

      if (struck && !sv.pureMode && play.pulse() && !play.missed &&
          (play.weakness || play.critical || play.guarded || (spell && e.hitFlash))) {
        const int pulse = play.pulse();
        const float space = 2.f + (8 - pulse) * .65f;
        const auto color = play.guarded ? C2D_Color32(173,204,222,pulse*25) :
                           C2D_Color32(241,201,120,pulse*25);
        drawCornerBrackets(dx - space, dy - space, bw + space * 2, bh + space * 2,
                           2 + pulse * .65f, color, 0.34f);
      }

      if (e.previewed) {
        // Refined gold-crimson target contour + bobbing target chevron on SAME chrOff plane
        drawRectFrame(dx - 3.0f, dy - 3.0f, bw + 6.0f, bh + 6.0f, 1.2f,
                      C2D_Color32(0xC9, 0xA2, 0x27, 0xCC), 0.34f);
        drawCornerBrackets(dx - 4.0f, dy - 4.0f, bw + 8.0f, bh + 8.0f, 9.0f, kFocus, 0.35f);
        float bob = std::sin(float(sv.animationTick) * 0.13f) * 2.5f;
        float ay = std::max(8.0f, dy - 12.0f + bob);
        C2D_DrawTriangle(cx - 6.0f, ay, kAccent, cx + 6.0f, ay, kAccent, cx, ay + 7.0f, kFocus,
                         0.36f);
      }

    }
    drawEffect(0.365f);
    if (play.active && play.impacted && !play.number.empty() && play.target >= 0 &&
        play.target < int(sv.battle.enemies.size())) {
      // The number stays on the UI plane, above the effect and below the window.
      const auto &e = sv.battle.enemies[play.target];
      float x = e.screenX ? 40 + e.screenX : 96 + play.target * 68;
      float y = e.screenY ? e.screenY : 116;
      if (play.target < int(halfHeights.size())) y -= halfHeights[play.target] * 0.5f;
      float rise = sv.pureMode ? 0.0f :
          std::floor(12.0f * (1.0f - std::pow(1.0f - std::min(1.0f, hitAge / 12.0f), 2.0f)) + 0.5f);
      u32 color = play.tone == ruina::pres::ReportTone::Recovery
                      ? C2D_Color32(162,255,193,255) : play.guarded ? C2D_Color32(190,221,243,255) :
                        play.critical || play.weakness ? kFocus : kWhiteWarm;
      drawTextCentered(std::clamp(x, 92.0f, 308.0f), std::clamp(y-6, 20.0f, 130.0f)-rise,
                       102, color, famBody, 16, play.number, 0.37f, kDarkShadow);
    }
    // Original battle paintings occupy 320x160. The remaining 80 rows
    // belong to the system window, aligned identically for both eyes.
    if ((sv.mode == ruina::pres::SceneMode::Battle || sv.mode == ruina::pres::SceneMode::Backlog) && !sv.hasMessage) {
      u32 palette[20]{}, ink = kWhiteWarm, shadow = kDarkShadow;
      bool paper = false;
      drawRuinaWindowSkin(sv.systemSkinName, 0, 40, 160, 320, 80, 0.40f,
                          palette, ink, shadow, paper);
      const auto &b = sv.battle;
      if (play.active) {
        const bool hurt = play.tone == ruina::pres::ReportTone::Harm;
        if (hurt && play.pulse() && !play.number.empty() && !play.guarded && !sv.pureMode) {
          C2D_DrawRectSolid(40,160,0.41f,320,80,C2D_Color32(155,25,22,8*play.pulse()));
        }
        int px = sv.fontSize;
        while (px > 12 && font_.countWrappedLines(292, famBody, px, play.line) > 3)
          px -= 2;
        int lines = std::clamp(font_.countWrappedLines(292, famBody, px, play.line), 1, 3);
        int top = 200 - int(font_.lineHeight(famBody, px)) * lines / 2;
        u32 color = play.terminal || play.critical || play.weakness ? (paper ? kAccent : kFocus) : ink;
        drawTextSmart(54, top, 292, color, famBody, px,
                      play.line, 3, 0.43f, paper ? 0 : shadow);
      } else if (b.activeActorIdx < sv.party.size()) {
        const auto &p = sv.party[b.activeActorIdx];
        u32 accent = paper ? kAccent : kFocus;
        if (!p.faceName.empty()) {
          drawFacePortrait({p.faceName, p.faceIndex, false, false}, 54, 176, 48, 0.42f);
          drawRectFrame(53, 175, 50, 50, 1, paper ? kBorderOuter : kFocus, 0.43f);
        }
        const int namePx = font_.measureWidth(headingFamily(), 14, p.name) <= 167 ? 14 : 12;
        drawTextSmart(113, namePx == 14 ? 168 : 170, 167, ink, headingFamily(), namePx,
                      p.displayName(font_, headingFamily(), namePx, 167), 1, 0.43f);
        drawTextRight(346, 170, 65, accent, 0, 12, "Lv " + std::to_string(p.level), 0.43f);
        std::string status = p.stateNames.empty() ? p.title : p.stateNames.front();
        if (b.targetingParty && b.previewTarget >= 0 && b.previewTarget < int(sv.party.size())) {
          const auto &target = sv.party[b.previewTarget];
          status = target.name;
          if (!target.stateNames.empty())
            status += "  " + target.stateNames.front();
        } else if (b.selectingTarget && b.previewTarget >= 0 && b.previewTarget < int(b.enemies.size())) {
          status = b.enemies[b.previewTarget].label;
        }
        if (b.selectingTarget) {
          auto action = b.actionName.empty() ? pickLang(sv.language, "攻击", "攻撃") : b.actionName;
          drawTextSmart(113, 191, 232, ink, famBody, 12, action, 1, 0.43f);
          drawTextSmart(113, 210, 232, accent, famBody, 12, "→ " + status, 1, 0.43f);
        } else {
          drawTextSmart(113, 190, 232, p.stateNames.empty() ? ink : accent, famBody, 12, status, 1, 0.43f);
          auto meter = [&](int x, const char *name, int cur, int max, u32 tone) {
            drawTextSmart(x, 209, 106, ink, 0, 12, std::string(name) + " " + std::to_string(cur) +
                          "/" + std::to_string(max), 1, 0.43f);
            drawMeterBar(x, 226, 104, 2, cur, max, tone, tone, 0.44f);
          };
          meter(113, "HP", p.hp, p.maxHp, p.hp * 4 <= p.maxHp ? kHpLow : kHpFill);
          meter(241, "MP", p.sp, p.maxSp, kMpFill);
        }
      }
    }
  } else {
    // Explore / Message / Choice / MapExpanded / Menu / Credits
    if (shakeX != 0) {
      const u32 edge = C2D_Color32(29, 24, 22, 255);
      C2D_DrawRectSolid(shakeX > 0 ? 40.f : 360.f + shakeX, 0, .08f, std::abs(shakeX), 240, edge);
    }
    drawMapTerrain(sv, 40.0f + mapOff, eyeSign);

    drawEventLayer(sv, 40.f + chrOff, 0, 0.26f);
    drawEventLayer(sv, 40.f + chrOff, 1, 0.30f);

    // Player sprite + Classic White Exploration Cursor Box
    if (sv.playerVisible && sv.mapWidth > 0 && sv.mapHeight > 0) {
      float pxMap = 40.0f + float(int(sv.playerX) * 16 - sv.seenBounds.minWx + sv.playerOffsetX) + mapOff;
      float py = float(int(sv.playerY) * 16 - sv.seenBounds.minWy + sv.playerOffsetY);
      const bool cursor = sv.mode == ruina::pres::SceneMode::Explore ||
                          sv.mode == ruina::pres::SceneMode::MapExpanded ||
                          sv.mode == ruina::pres::SceneMode::MapAnnotate;
      // The default hero sheet is itself a white box. Its walking frames
      // shift by one pixel, producing a second, vibrating edge under ours.
      const bool box = sv.playerCharset == "廃都キャラクター" && sv.playerCharIndex == 0;
      if (!sv.playerCharset.empty() && !(cursor && box)) {
        drawCharSprite(sv.playerCharset, sv.playerCharIndex, uint8_t(sv.playerDir), uint8_t(sv.playerPattern), false,
                       pxMap, py, 1.0f, 0.32f);
      }
      // Classic White Exploration Box sits strictly on the mapPaper stereo plane (EXPERIENCE.md §4)
      if (cursor && (box || sv.playerCharset.empty())) {
        drawRectFrame(pxMap - 1.0f, py - 1.0f, 18.0f, 18.0f, 1.0f,
                      kDarkShadow, 0.335f);
        u8 alpha = sv.pureMode ? 0xFF
                               : u8(215 + int(40.0f * (0.5f + 0.5f * std::sin(float(sv.tick) * 0.14f))));
        drawRectFrame(pxMap, py, 16.0f, 16.0f, 2.f, C2D_Color32(0xFF, 0xFF, 0xFF, alpha), 0.34f);
      }
    }

    drawUpperTiles(sv, 40.0f + mapOff, 0.36f);
    drawEventLayer(sv, 40.f + chrOff, 2, 0.38f);

    // World::pictures is ordered by id. Avoid sorting/allocating per eye.
    for (size_t idx = 0; idx < sv.activePictures.size(); ++idx) {
        const auto &pic = sv.activePictures[idx];
        float alpha = std::clamp(1.0f - pic.topTrans / 100.0f, 0.0f, 1.0f);
        if (alpha <= 0.0f)
          continue;
        float scale = float(std::max(0, pic.magnify)) / 100.0f;
        if (!scale)
          continue;
        float z = 0.40f + float(idx) * 0.001f;
        // These two original 640x480 pictures contain one opaque RGB value.
        // Their masks must still obey MovePicture size, position and opacity.
        if ((pic.name == "一色黒" || pic.name == "一色白") &&
            pic.toneR == 100 && pic.toneG == 100 && pic.toneB == 100) {
          u8 v = pic.name == "一色黒" ? 0 : 255;
          C2D_DrawRectSolid(std::round(40 + pic.x - 320 * scale), std::round(pic.y - 240 * scale),
                            z, 640 * scale, 480 * scale, C2D_Color32(v, v, v, u8(alpha * 255)));
          continue;
        }
        const TexEntry *ptex = tex_.get("Picture", pic.name);
        if (!ptex)
          continue;
        float pw = float(ptex->origW) * scale;
        float ph = float(ptex->origH) * scale;
        // Full-width illustrations with no bleed remain on safe 0-parallax plane (EXPERIENCE.md §4)
        // Keep caption plates and edge-to-edge pictures on the reading plane.
        const bool caption = pic.id == 25 || pic.id == 20;
        const float side = std::min(float(pic.x), 320.f - float(pic.x)) - pw * .5f;
        float depthMix = std::clamp(std::min(side / 12.f, (300.f - pw) / 24.f), 0.f, 1.f);
        float pOff = caption ? 0.f : shakeX + (fgOff - shakeX) * depthMix * depthMix * (3 - 2 * depthMix);
        float dx = std::floor(40.0f + float(pic.x) - pw * 0.5f + pOff + 0.5f);
        float dy = std::floor(float(pic.y) - ph * 0.5f + 0.5f);
        // The original HUD instructions centre an 18/26-pixel plate at
        // y=8. Keep its border inside the LCD without moving scene artwork.
        if ((pic.id == 25 && pic.name.rfind("EXP", 0) == 0) ||
            (pic.id == 20 && pic.name.rfind("ダンジョン名・", 0) == 0))
          dy = std::max(1.0f, dy);
        C2D_Image img{const_cast<C3D_Tex *>(&ptex->tex), &ptex->baseSub};
        bool hasTone = (pic.toneR != 100 || pic.toneG != 100 || pic.toneB != 100);
        // The touch screen keeps the full sheet. Show only the focused original crop here.
        if (!sv.pureMode && !sv.portraitSheet.empty() && pic.name == sv.portraitSheet &&
            sv.choices.size() == 4 && ptex->origW == 192 && ptex->origH == 48 &&
            alpha >= 0.99f && !hasTone && scale == 1.0f) {
          int selected = std::clamp(sv.choiceFocus, 0, 3);
          for (int i = 0; i < 4; ++i)
            if (sv.pressed.is(Control::Choice, sv.choices[i].id))
              selected = i;
          auto crop = TexCache3DS::subRect(*ptex, 48 * selected, 0, 48, 48);
          img.subtex = &crop;
          C2D_DrawImageAt(img, dx + 72, dy, z);
          continue;
        }
        if (alpha < 0.99f || hasTone) {
          u8 r = u8(std::clamp(pic.toneR * 255 / 100, 0, 255));
          u8 g = u8(std::clamp(pic.toneG * 255 / 100, 0, 255));
          u8 b = u8(std::clamp(pic.toneB * 255 / 100, 0, 255));
          u8 a = u8(std::clamp(int(alpha * 255.0f), 0, 255));
          C2D_ImageTint tint{};
          if (hasTone)
            C2D_PlainImageTint(&tint, C2D_Color32(r, g, b, a), 0.35f);
          else
            C2D_AlphaImageTint(&tint, alpha);
          C2D_DrawImageAt(img, dx, dy, z, &tint, scale, scale);
        } else {
          C2D_DrawImageAt(img, dx, dy, z, nullptr, scale, scale);
        }
    }

    // Subtle Foreground Weather (Rain=1 / Snow=2) on fgOff plane, disabled in pureMode
    if (sv.weatherType > 0 && sv.weatherStrength > 0) {
      int count = std::clamp(sv.weatherStrength * 10, 8, 30);
      for (int i = 0; i < count; ++i) {
        float wx = 44.0f + std::fmod(float(i * 47 + sv.tick * (sv.weatherType == 1 ? 3 : 1)), 312.0f) + fgOff;
        float wy = std::fmod(float(i * 31 + sv.tick * (sv.weatherType == 1 ? 7 : 2)), 236.0f);
        if (sv.weatherType == 1) {
          C2D_DrawLine(wx, wy, C2D_Color32(0xC8, 0xDC, 0xEE, 0x60), wx - 2.0f, wy + 7.0f,
                       C2D_Color32(0xC8, 0xDC, 0xEE, 0x30), 1.0f, 0.45f);
        } else {
          C2D_DrawCircleSolid(wx, wy, 0.45f, 1.5f, C2D_Color32(0xF4, 0xF6, 0xFF, 0x88));
        }
      }
    }
  }

  if (!sv.battle.active) drawEffect(0.455f);
  // --- Screen Tone / Fade / Flash Overlays (clipped to 320x240 game viewport) ---
  // Apply the scene tint underneath every transition frame, including the last.
  const int low = std::min({sv.screenToneR, sv.screenToneG, sv.screenToneB, 100});
  const int high = std::max({sv.screenToneR, sv.screenToneG, sv.screenToneB, 100});
  const int strength = std::max(100 - low, high - 100);
  if (strength) {
    auto channel = [&](int value) {
      return u8(std::clamp(128 + (value - 100) * 128 / strength, 0, 255));
    };
    C2D_DrawRectSolid(40, 0, .465f, 320, 240,
        C2D_Color32(channel(sv.screenToneR), channel(sv.screenToneG), channel(sv.screenToneB),
                    u8(std::min(255, strength * 255 / 100))));
  }
  if (sv.screenToneS < 100) {
    // A neutral veil approximates desaturation on the fixed-function target.
    const int gray = std::clamp((sv.screenToneR + sv.screenToneG + sv.screenToneB) / 3, 0, 200);
    C2D_DrawRectSolid(40, 0, .47f, 320, 240, C2D_Color32(gray, gray, gray,
        u8(std::clamp(100 - sv.screenToneS, 0, 100) * 17 / 10)));
  }
  if (sv.fade) {
    const float phase = sv.fade / 255.f;
    const u32 black = C2D_Color32(0, 0, 0, 255);
    if (sv.fadeType == 8) {
      const float x = std::ceil(160 * phase), y = std::ceil(120 * phase);
      C2D_DrawRectSolid(40, 0, .48f, 320, y, black);
      C2D_DrawRectSolid(40, 240 - y, .48f, 320, y, black);
      C2D_DrawRectSolid(40, y, .48f, x, 240 - y * 2, black);
      C2D_DrawRectSolid(360 - x, y, .48f, x, 240 - y * 2, black);
    } else if (sv.fadeType == 18) {
      const float amplitude = std::sin(phase * 3.14159265f) * 28;
      for (int y = 0; y < 240; y += 3) {
        const float wave = amplitude * std::sin(y * .11f + phase * 14);
        const float end = std::clamp(320 * phase + wave, 0.f, 320.f);
        C2D_DrawRectSolid(40, y, .48f, end, 3, black);
      }
    } else {
      C2D_DrawRectSolid(40, 0, .48f, 320, 240, C2D_Color32(0,0,0,sv.fade));
    }
  }
  if (sv.flashAlpha > 0) {
    C2D_DrawRectSolid(40.0f, 0.0f, 0.485f, 320.0f, 240.0f,
                      C2D_Color32(sv.flashR, sv.flashG, sv.flashB, sv.flashAlpha));
  }

  // --- Side 40px Wings (flush to screen edges, covering any parallax bleed) ---
  if (sv.pureMode) {
    C2D_DrawRectSolid(0.0f, 0.0f, 0.50f, 40.0f, 240.0f, C2D_Color32(0x0B, 0x0A, 0x0D, 0xFF));
    C2D_DrawRectSolid(360.0f, 0.0f, 0.50f, 40.0f, 240.0f, C2D_Color32(0x0B, 0x0A, 0x0D, 0xFF));
  } else {
    C2D_DrawRectangle(0.0f, 0.0f, 0.50f, 40.0f, 240.0f, kWingOuter, kWingInner, kWingOuter,
                      kWingInner);
    C2D_DrawRectangle(360.0f, 0.0f, 0.50f, 40.0f, 240.0f, kWingInner, kWingOuter, kWingInner,
                      kWingOuter);
    if (!sv.mapExpanded && !sv.annotationWriting) {
    // Subtle antique bronze seam hairlines framing the 320x240 plate
    C2D_DrawRectSolid(39.0f, 0.0f, 0.52f, 1.0f, 240.0f, kWingRule);
    C2D_DrawRectSolid(360.0f, 0.0f, 0.52f, 1.0f, 240.0f, kWingRule);

    // The same split rule and lozenge as the touch page. Independent
    // rails give the book a recessed edge even on a flat title illustration.
    if (!sv.screenFaded && (sv.titleBackdrop || sv.battle.active || sv.exploring)) {
      const float z = 0.53f;
      const float lift = eyeSign * sv.stereo.foregroundWeatherTotal * .5f;
      const bool cover = sv.titleBackdrop && !sv.gameOver && !sv.hasMessage;
      const int pulse = sv.appliedTicks ? sv.appliedTicks / 3 :
          cover ? (12 - sv.focusAge) / 2 : sv.arrivalTicks ? sv.arrivalTicks / 4 : sv.battle.playback.pulse();
      const u32 metal = pulse ? kFocus : kWingRule;
      for (int side : {-1, 1}) {
        float x = 200 + side * 169 + lift;
        C2D_DrawRectSolid(x, 9, z, 1, 99 - pulse, kWingRule);
        C2D_DrawRectSolid(x, 132 + pulse, z, 1, 99 - pulse, kWingRule);
        if (cover) {
          const float pin = 200 + side * 181 + eyeSign * sv.stereo.mapPaperTotal * .5f;
          const float arc = std::sin(float(sv.bindingTick % 240) * .02617994f);
          for (int dir : {-1, 1}) {
            const float tip = 120.f + dir * (11 + pulse + arc * 2.f);
            C2D_DrawTriangle(pin - 3, 120, kWingRule, pin + 3, 120, kWingRule,
                             pin, tip, kWingText, z);
            C2D_DrawRectSolid(pin, dir < 0 ? 52 : 144, z, 1, 44, kWingRule);
          }
          C2D_DrawCircleSolid(pin, 120, z + .002f, 1.5f, kFocus);
        }
        const float h = 4.f + pulse * .35f;
        C2D_DrawTriangle(x - 2, 120, metal, x, 120 - h, metal, x, 120 + h, metal, z);
        C2D_DrawTriangle(x + 2, 120, metal, x, 120 - h, metal, x, 120 + h, metal, z);
      }
    }

    }
    // Subtle single-side location tag ONLY during normal Explore (auto-hidden in cutscenes/title/battle)
    std::string wingLbl = !sv.mapName.empty() ? sv.mapName : sv.chapterName;
    // The Chinese header and the Japanese marginal title form a pair.
    if (auto slash = wingLbl.find(" / "); slash != std::string::npos)
      wingLbl.resize(slash);
    const bool nameCard = std::any_of(sv.activePictures.begin(), sv.activePictures.end(),
        [](const auto &pic) {
          return pic.id == 20 && pic.topTrans < 100 && pic.name.rfind("ダンジョン名・", 0) == 0;
        });
    if (!nameCard && sv.mode == ruina::pres::SceneMode::Explore && sv.exploring && !sv.screenFaded && !sv.hasMessage && !wingLbl.empty()) {
      // Quiet vertical column of up to 8 characters on the left wing
      size_t pos = 0;
      float wy = 26.0f;
      int charsDrawn = 0;
      while (pos < wingLbl.size() && charsDrawn < 10 && wy < 210.0f) {
        uint8_t c0 = uint8_t(wingLbl[pos]);
        size_t len = (c0 < 0x80) ? 1 : ((c0 & 0xE0) == 0xC0 ? 2 : ((c0 & 0xF0) == 0xE0 ? 3 : 4));
        len = std::min(len, wingLbl.size() - pos);
        std::string ch = wingLbl.substr(pos, len);
        pos += len;
        if (ch == " " || ch == "\n" || ch == "\r")
          continue;
        drawTextCentered(20.0f, wy, 28.0f, kWingText, headingFamily(), 12, ch, 0.54f);
        wy += 16.0f;
        ++charsDrawn;
      }
    }
  }

  // Keep the touch canvas at 1:1. The LCD wings hold the pen and return hints.
  if (sv.mapExpanded && !sv.pureMode) {
    bool jp = sv.language == ruina::pres::Language::Ja;
    const char *tool = sv.annotationTool == ruina::pres::PenTool::Line ? (jp ? "自由線" : "自由画线") :
                       sv.annotationTool == ruina::pres::PenTool::Circle ? (jp ? "中心から" : "圆心起笔") :
                       sv.annotationTool >= ruina::pres::PenTool::Doubt ? ruina::pres::stampLabel(sv.annotationTool) :
                       (jp ? "消しゴム" : "橡皮擦");
    const char *left = sv.annotationWriting ? tool
                                             : (jp ? "移動" : "点按移动");
    const char *right = sv.annotationWriting ? (jp ? "道具切替" : "切换工具")
                                              : (jp ? "もう一度" : "再点调查");
    auto margin = [&](int cx, const std::string &s, const char *key, const char *action) {
      int y = 34;
      for (size_t i = 0; i < s.size(); i += 3, y += 17)
        drawTextCentered(cx, y, 28, kWingText, headingFamily(), 12, s.substr(i, 3), 0.54f);
      drawRectFrame(cx - 9, 165, 18, 18, 1, kWingRule, 0.53f);
      drawTextCentered(cx, 166, 16, kWingText, 0, 12, key, 0.54f);
      drawTextCentered(cx, 190, 37, kWingText, 0, 12, action, 0.54f);
    };
    margin(20, left, sv.annotationWriting ? "A" : "X", jp ? "メモ" : "落笔");
    if (sv.annotationWriting)
      margin(380, right, "X", jp ? "切替" : "切换");
    else
      margin(380, right, "B", jp ? "戻る" : "收起");
  }

  // --- Layer 5: Dialogue Window & FaceSet (STRICTLY ZERO PARALLAX: uiOff == 0.0f) ---
  if (sv.hasMessage) {
    const float winX = 44.0f + uiOff;
    const float winW = 312.0f;
    const bool dual = sv.language == ruina::pres::Language::Bilingual;
    const bool partnerPage = dual && (sv.mode == ruina::pres::SceneMode::Message ||
        (sv.mode == ruina::pres::SceneMode::Backlog && !sv.previousBattle && !sv.backlogScroll));
    const bool split = dual && !partnerPage && !sv.messageJaText.empty() &&
                       !sv.messageZhText.empty() && sv.messageJaText != sv.messageZhText;
    const int bodyWidth = sv.activeFace.name.empty() ? 290 : 236;
    const auto pair = partnerPage && sv.mode == ruina::pres::SceneMode::Message
        ? font_.pairedPage(sv.messageJaText, sv.messageZhText, bodyWidth, famBody, sv.dialoguePage)
        : Font3DS::ParallelPage{};
    const auto &mainText = pair.count > 1 ? pair.ja : partnerPage ? sv.messageJaText : sv.messageVisibleText;
    const auto &mainSpans = partnerPage ? sv.messageJaSpans : sv.messageSpans;
    uint8_t px = pair.count > 1 ? 12 : sv.fontSize;
    auto rows = [&](uint8_t size, const std::string &s) {
      return font_.countWrappedLines(bodyWidth, famBody, size, s);
    };
    // Reserve a real baseline for the last line and the page turn marker.
    // Most prompts retain the 80-pixel RM window. Long text grows inward.
    while (px > 12 && rows(px, mainText) * font_.lineHeight(famBody, px) > 156)
      px -= 2;
    int lines = std::max(1, rows(px, mainText));
    int jaRows = split ? rows(12, sv.messageJaText) : 0;
    int zhRows = split ? rows(12, sv.messageZhText) : 0;
    int textH = split ? (jaRows + zhRows) * font_.lineHeight(famBody, 12) + 4 :
                        lines * font_.lineHeight(famBody, px);
    float winH = std::clamp(float(textH + Layout::dialoguePadding), 78.0f, 232.0f);
    float winY = sv.messagePosition == 0 ? 4.0f :
                 sv.messagePosition == 1 ? std::floor((240 - winH) / 2) : 236 - winH;

    u32 palette20[20];
    u32 textCol = kWhiteWarm;
    u32 shadowCol = kDarkShadow;
    bool lightBg = false;
    drawRuinaWindowSkin(sv.systemSkinName, sv.messageBgType, winX, winY, winW, winH, 0.60f,
                        palette20, textCol, shadowCol, lightBg);

    // Optional speaker nameplate perched cleanly on top edge of dialogue box
    if (!sv.speaker.empty() && (winY >= 18.f || winY + winH <= 225.f)) {
      float spW = std::clamp(font_.measureWidth(headingFamily(), 12, sv.speaker) + 20.0f, 64.0f, 160.0f);
      float spX = sv.activeFace.rightSide ? (winX + winW - spW - 10.0f) : (winX + 10.0f);
      float spY = (winY >= 18.0f) ? (winY - 15.0f) : (winY + winH - 2.0f);
      u32 plateTop = lightBg ? kPaperCardTop : C2D_Color32(0x1E, 0x18, 0x24, 0xEC);
      u32 plateBot = lightBg ? kPaperRecessed : C2D_Color32(0x14, 0x10, 0x1A, 0xF2);
      C2D_DrawRectangle(spX, spY, 0.64f, spW, 17.0f, plateTop, plateTop, plateBot, plateBot);
      drawRectFrame(spX, spY, spW, 17.0f, 1.0f, lightBg ? kBorderOuter : kFocus, 0.65f);
      drawTextCentered(spX + spW * 0.5f, spY + 1.5f, spW - 8.0f, lightBg ? kAccent : kFocus,
                       headingFamily(), 12, font_.fitLine(headingFamily(), 12, sv.speaker, spW - 8), 0.67f, lightBg ? 0 : kDarkShadow);
    }

    float textX = winX + 11.0f;
    float textW = winW - 22.0f;
    if (!sv.activeFace.name.empty()) {
      float fx = sv.activeFace.rightSide ? (winX + winW - 58.0f) : (winX + 10.0f);
      float fy = winY + 15.0f;
      // Subtle recessed portrait frame
      C2D_DrawRectSolid(fx - 2.0f, fy - 2.0f, 0.625f, 52.0f, 52.0f,
                        lightBg ? C2D_Color32(0xC2, 0xB0, 0x90, 0xFF)
                                : C2D_Color32(0x0A, 0x08, 0x0E, 0xD0));
      drawRectFrame(fx - 2.0f, fy - 2.0f, 52.0f, 52.0f, 1.0f, lightBg ? kBorderOuter : kFocus,
                    0.64f);
      drawFacePortrait(sv.activeFace, fx, fy, 48.0f, 0.635f);
      if (!sv.activeFace.rightSide)
        textX = winX + 66.0f;
      textW = winW - 76.0f;
    }

    const float textY = winY + 9.0f;
    if (split) {
      u32 jaPal[20];
      std::copy_n(palette20, 20, jaPal);
      jaPal[0] = lightBg ? kInkSoft : kPaperTop;
      drawSpansSmart(textX, textY, textW, sv.messageJaSpans, jaPal, jaPal[0], shadowCol,
                     famBody, 12, jaRows, 0.68f);
      float divY = textY + font_.lineHeight(famBody, 12) * jaRows + 1;
      C2D_DrawRectSolid(textX, divY, 0.65f, textW, 1, kBorderInner);
      drawSpansSmart(textX, divY + 3, textW, sv.messageZhSpans, palette20, textCol, shadowCol,
                     famBody, 12, std::min(zhRows, int((winY + winH - divY - 8) / font_.lineHeight(famBody,12))), 0.68f);
    } else {
      int limit = int((winH - Layout::dialoguePadding) / font_.lineHeight(famBody, px));
      if (pair.count == 1 && !mainSpans.empty())
        drawSpansSmart(textX, textY, textW, mainSpans, palette20, textCol, shadowCol, famBody,
                       px, limit, 0.68f);
      else
        drawTextSmart(textX, textY, textW, textCol, famBody, px, mainText, limit, 0.68f,
                      shadowCol, palette20);
    }

    // Animated paging arrow when waiting for player confirm
    if (sv.mode == ruina::pres::SceneMode::Message && sv.messageWaitingKey) {
      drawPagingArrow(sv.systemSkinName, winX + winW * 0.5f, winY + winH - 15.0f, sv.animationTick, lightBg,
                      0.70f);
    }

    // RM2k \$ Gold Window at top-right of game viewport when requested
    if (sv.showGoldWindow) {
      float gx = 258.0f + uiOff;
      float gy = (sv.messagePosition == 0) ? 88.0f : 8.0f;
      u32 gPal[20];
      u32 gTxt = kInk, gShad = 0;
      bool gLight = true;
      drawRuinaWindowSkin(sv.systemSkinName, 0, gx, gy, 98.0f, 28.0f, 0.62f, gPal, gTxt, gShad,
                          gLight);
      std::string gStr = std::to_string(sv.gold) + " G";
      drawTextRight(gx + 88.0f, gy + 7.0f, 80.0f, gTxt, 0, 12, gStr, 0.68f, gShad);
    }
  }
}

// =================================================================================
// BOTTOM SCREEN RENDERERS (320 x 240 Hand-Drawn Parchment Gamebook UI)
// =================================================================================

void Renderer3DS::drawIndexRow(const ruina::pres::SceneView &sv,
                               const ruina::pres::MenuEntryView &item, int index,
                               ruina::pres::Rect r, uint8_t family, bool centered) {
  const bool down = sv.pressed.is(Control::Row, index);
  const bool focus = down || (item.selected && sv.pressed.control != Control::Row);
  const u32 ink = !item.enabled ? kInkDisabled : focus ? kAccent : kInk;
  const int y = r.y + (down ? 1 : 0);
  if (focus) {
    const int ease = sv.pureMode || down ? 0 : (12 - sv.focusAge) * (12 - sv.focusAge) / 36;
    const int margin = centered ? 51 - ease : 2 + ease;
    const int x = r.x + margin, w = r.w - margin * 2;
    C2D_DrawRectangle(x, y + 1, 0.20f, w, r.h - 3, kAccentSoft, kEdgeShadeClear,
                      kAccentSoft, kEdgeShadeClear);
    const int cy = y + r.h / 2;
    C2D_DrawTriangle(x + 5, cy - 4, kAccent, x + 5, cy + 4, kAccent, x + 11, cy, kAccent, 0.22f);
    if (centered)
      C2D_DrawTriangle(x + w - 5, cy - 4, kAccent, x + w - 5, cy + 4, kAccent,
                       x + w - 11, cy, kAccent, 0.22f);
    C2D_DrawRectSolid(x, y + r.h - 1, 0.21f, w, 1, kBorderInner);
  } else if (!sv.pureMode) {
    const int inset = centered ? 53 : 8;
    C2D_DrawRectSolid(r.x + inset, r.y + r.h - 1, 0.18f, r.w - 2 * inset, 1,
                      C2D_Color32(112, 85, 52, 58));
  }
  const int suffixWidth = item.suffix.empty() ? 0 :
      int(font_.measureWidth(family, 12, item.suffix)) + 13;
  const int nameWidth = r.w - 24 - suffixWidth;
  uint8_t px = centered ? (index < 2 && item.enabled ? 16 : 14) : sv.fontSize;
  if (font_.measureWidth(family, px, item.label) > nameWidth)
    px = 12;
  const float ty = y + std::floor((r.h - font_.lineHeight(family, px)) / 2);
  if (centered)
    drawTextCentered(160, ty, r.w - 24, ink, family, px, item.label, 0.26f);
  else
    drawTextSmart(r.x + 18, ty, nameWidth, ink, family, px,
                  font_.fitLine(family, px, item.label, nameWidth), 1, 0.26f);
  if (suffixWidth)
    drawTextRight(r.x + r.w - 11, y + 6, suffixWidth, focus ? kAccent : kInkSoft,
                  family, 12, item.suffix, 0.26f);
}

void Renderer3DS::renderBottomTitle(const ruina::pres::SceneView &sv, uint8_t famBody) {
  drawHeaderRibbon(sv, pickLang(sv.language, "废都物语", "廃都物語", "廃都物語 · 废都物语"), false);
  if (!sv.pureMode) {
    drawCompass(41, 73, 0.20f);
    const int stroke = 5 + (12 - sv.focusAge) / 2;
    const int y = 73 + int(std::round(2.f * std::sin(float(sv.bindingTick % 240) * .02617994f)));
    C2D_DrawTriangle(277, y, kBorderInner, 283, y, kBorderInner, 280, y - stroke, kAccent, 0.21f);
    C2D_DrawTriangle(277, y, kBorderInner, 283, y, kBorderInner, 280, y + stroke, kAccent, 0.21f);
    drawCornerBrackets(69, 34, 182, 80, 8, kBorderInner, 0.19f);
    drawRule(66, 116, 188, 0.21f);
  }
  for (int i = 0; i < int(sv.menu.items.size()) && i < 6; ++i)
    drawIndexRow(sv, sv.menu.items[i], i, Layout::titleRect(i), headingFamily(), true);
  drawTextCentered(160, 199, 276, kInkSoft, famBody, 12, sv.menu.detail, 0.26f);
  drawTextCentered(160, 215, 276, kInkSoft, famBody, 12,
                   pickLang(sv.language, "A 确认     L 语言", "A 決定     L 言語",
                            "A 決定/确认     L 言語/语言"), 0.26f);
}

void Renderer3DS::renderBottomExplore(const ruina::pres::SceneView &sv, uint8_t body) {
  const bool jp = sv.language == ruina::pres::Language::Ja;
  if (!sv.exploring) {
    // Short script waits and fades must not flash the exploration shortcuts.
    drawHeaderRibbon(sv, sv.mapName.empty() ? (jp ? "廃都物語" : "废都物语") : sv.mapName, false);
    if (!sv.previousText.empty())
      drawTextSmart(24, 66, 272, kInkSoft, body, 14, sv.previousText, 5, 0.25f);
    if (!sv.pureMode)
      drawRule(66, 194, 188, 0.20f);
    return;
  }
  auto title = sv.mapName.empty() ? (jp ? "旅の手帳" : "冒险手册") : sv.mapName;
  if (sv.language == ruina::pres::Language::Bilingual && title.find(" / ") != std::string::npos)
    title = title.substr(title.find(" / ") + 3);
  drawHeaderRibbon(sv, title, true);
  if (sv.arrivalTicks && !sv.pureMode) {
    const int length = 146 - (sv.arrivalTicks * sv.arrivalTicks) / 4;
    const auto color = C2D_Color32(142, 62, 42, 8 * sv.arrivalTicks);
    C2D_DrawRectSolid(160 - length, 30, .245f, length * 2, 1, color);
  }
  auto num = [](int n, int total) { return std::to_string(n) + "/" + std::to_string(total); };
  auto panel = Layout::kPartyQueueRect;
  if (sv.pressed.is(Control::Party))
    C2D_DrawRectSolid(panel.x, panel.y, 0.16f, panel.w, panel.h, kAccentSoft);
  int count = std::min<int>(4, sv.party.size());
  for (int i = 0; i < count; ++i) {
    const auto &p = sv.party[i];
    const auto level = "Lv " + std::to_string(p.level);
    const auto state = p.stateNames.empty() ? std::string() : p.stateNames.front();
    const auto hp = num(p.hp, p.maxHp), mp = num(p.sp, p.maxSp);
    const auto health = p.hp * 4 <= p.maxHp ? kHpLow : kInk;
    int h = panel.h / count, y = panel.y + i * h;
    int portrait = count == 1 ? 48 : count == 2 ? 34 : count == 3 ? 24 : 18;
    int fy = y + (h - portrait) / 2;
    int x = 18;
    if (!p.faceName.empty()) {
      drawFacePortrait({p.faceName, p.faceIndex, false, false}, x, fy, portrait, 0.21f);
      drawRectFrame(x - 1, fy - 1, portrait + 2, portrait + 2, 1, kInkSoft, 0.22f);
      if (count == 1 && !sv.pureMode)
        drawCornerBrackets(x - 4, fy - 4, portrait + 8, portrait + 8, 7, kBorderInner, 0.23f);
      x += portrait + (count == 1 ? 14 : 7);
    }
    if (i > 0)
      C2D_DrawRectSolid(17, y - 1, 0.19f, 286, 1, kAccentSoft);
    if (count == 1) {
      uint8_t size = font_.measureWidth(headingFamily(), 16, p.name) <= 158 ? 16 : 12;
      drawTextSmart(x, 37, 158, kInk, headingFamily(), size,
                    p.displayName(font_, headingFamily(), size, 158), 1, 0.25f);
      drawTextRight(303, 40, 92, kInkSoft, body, 12, level, 0.25f);
      drawTextSmart(x, 59, 132, kInkSoft, body, 12, font_.fitLine(body, 12, p.title, 132), 1, 0.25f);
      drawTextRight(303, 59, 94, kAccent, body, 12, state, 0.25f);
      for (int j = 0; j < 2; ++j) {
        int left = x + j * 118;
        drawTextSmart(left, 80, 26, j ? kMpFill : kHpFill, 0, 12, j ? "MP" : "HP", 1, 0.25f);
        drawTextRight(left + 104, 80, 76, j ? kInk : health, 0, 12, j ? mp : hp, 0.25f);
        drawMeterBar(left, 101, 104, 3, j ? p.sp : p.hp, j ? p.maxSp : p.maxHp,
                     j ? kMpFill : kHpFill, j ? kMpFill : kHpLow, 0.24f);
      }
    } else {
      const int ty = y + (count == 2 ? 3 : (h - 18) / 2);
      const int nameY = ty - (body == 1 ? 2 : 0);
      const bool alert = !state.empty() || p.hp <= 0;
      const int nameW = 115 - x;
      drawTextSmart(x, nameY, nameW, kInk, body, 12,
                    p.displayName(font_, body, 12, nameW), 1, 0.25f);
      drawTextRight(150, ty, 33, kInkSoft, 0, 12, level, 0.25f);
      drawTextRight(227, ty, 73, health == kHpLow ? health : kHpFill, 0, 12, "HP " + hp, 0.25f);
      drawTextRight(303, ty, 73, kMpFill, 0, 12, "MP " + mp, 0.25f);
      if (count == 2) {
        const int width = 152 - x;
        drawTextSmart(x, nameY + 18, width, alert ? kAccent : kInkSoft, body, 12,
                      font_.fitLine(body, 12, state.empty() ? p.title : state, width), 1, 0.25f);
      } else if (alert) {
        C2D_DrawRectSolid(x - 7, y + 2, 0.26f, 5, 6, kAccent);
      }
      const int barY = count == 2 ? ty + 25 : y + h - 4;
      const int barH = count == 2 ? 3 : 2;
      drawMeterBar(156, barY, 71, barH, p.hp, p.maxHp, kHpFill, kHpLow, 0.24f);
      drawMeterBar(232, barY, 71, barH, p.sp, p.maxSp, kMpFill, kMpFill, 0.24f);
    }
  }
  if (!count)
    drawTextCentered(160, 64, 268, kInkSoft, body, 14, jp ? "仲間なし" : "暂无队员", 0.25f);

  auto info = Layout::kInfoBarRect;
  if (sv.pressed.is(Control::Party, 1) || sv.pressed.is(Control::History)) {
    const auto hit = sv.pressed.bounds;
    C2D_DrawRectSolid(hit.x, hit.y, .19f, hit.w, hit.h, kAccentSoft);
  }
  C2D_DrawRectSolid(info.x, info.y, 0.16f, info.w, info.h, C2D_Color32(141, 89, 61, 23));
  if (!sv.statusBanner.empty()) {
    const int width = sv.pureMode ? 0 : (12 - sv.focusAge) * 11;
    if (width) C2D_DrawRectSolid(160 - width, info.y + 1, 0.23f, width * 2, 1, kBorderInner);
    drawTextCentered(160, info.y + 4, 286, kAccent, body, 12,
                     font_.fitLine(body, 12, sv.statusBanner, 286), 0.26f);
  } else {
    const auto help = jp ? "SELECT  操作案内" : "SELECT  操作说明";
    drawTextSmart(18, info.y + 4, 195, sv.pressed.is(Control::History) ? kAccent : kInkSoft,
                  body, 12, help, 1, 0.25f);
    drawTextRight(302, info.y + 4, 76, kAccent, body, 12,
                  sv.canMenu ? (jp ? "仲間を見る" : "查看队伍") : "", 0.25f);
  }

  const char *labels[] = {"道具", jp ? "特技" : "技能", jp ? "装備" : "装备",
                          jp ? "Y  地図" : "Y  地图", sv.canSave ? (jp ? "記録" : "存档")
                                                                : (jp ? "読込" : "读档"),
                          jp ? "履歴" : "回看"};
  for (int i = 0; i < 6; ++i) {
    auto r = Layout::handbookEntryRect(i);
    bool enabled = sv.canMenu || i == 3 || i == 5;
    bool down = sv.pressed.is(Control::Entry, i);
    int cy = r.y + r.h / 2;
    if (down)
      C2D_DrawRectSolid(r.x, r.y, 0.20f, r.w, r.h, kAccentSoft);
    if (r.x > 12)
      C2D_DrawRectSolid(r.x - 2, cy - 7, 0.21f, 1, 14, kBorderInner);
    u32 ink = !enabled ? kInkDisabled : (down || i == 3) ? kAccent : kInk;
    if (sv.pureMode) {
      drawTextCentered(r.x + r.w / 2, r.y + 6 + down, r.w - 6, ink, body, 14, labels[i], 0.26f);
    } else {
      indexMark(r.x + 10, cy - 8 + down, i, ink);
      auto label = i == 3 ? (jp ? "地図" : "地图") : labels[i];
      drawTextSmart(r.x + 33, cy - 9 + down, 55, ink, headingFamily(), 14, label, 1, 0.26f);
      if (i == 3) {
        std::string n = "Y";
        drawTextRight(r.x + 89, cy - 7 + down, 24, kInkSoft, body, 12, n, 0.26f);
      }
    }
  }
  drawRule(14, 210, 292, 0.20f);
  if (sv.canMenu) {
    const char *shortcuts[] = {jp ? "メニュー" : "主菜单", jp ? "設定" : "设置", jp ? "画廊" : "画廊"};
    for (int j=0;j<3;++j) {
      auto zone = Layout::handbookEntryRect(6+j);
      drawTextCentered(zone.x+48,215,92,sv.pressed.is(Control::Entry,6+j)?kAccent:kInk,
                       body,12,shortcuts[j],0.26f);
    }
  } else if (!sv.pureMode) {
    std::string hint = sv.canInvestigate ? (jp ? "A  調べる" : "A  调查")
                       : (jp ? "十字キー  移動" : "方向键  移动");
    if (sv.shiftEnabled)
      hint += sv.shiftMenu ? (jp ? "    R  サブ" : "    R  副菜单") :
                             (jp ? "    R  仲間" : "    R  队伍");
    if (sv.canMenu)
      hint += jp ? "    B  メニュー" : "    B  菜单";
    drawTextCentered(160, 213, 292, sv.canInvestigate ? kAccent : kInkSoft, body, 12, hint, 0.26f);
  }
}

void Renderer3DS::renderBottomExpandedMap(const ruina::pres::SceneView &sv, uint8_t famBody) {
  drawMapTerrain(sv, 0);
  drawEventLayer(sv, 0, 0, 0.22f);
  drawEventLayer(sv, 0, 1, 0.23f);
  drawUpperTiles(sv, 0, 0.24f);
  drawEventLayer(sv, 0, 2, 0.28f);

  if (lampShade(sv) > 0)
    C2D_DrawRectSolid(0, 0, 0.29f, 320, 240, C2D_Color32(0, 0, 0, u8(255*lampShade(sv))));
  // Classic exploration focus box at player position
  if (sv.playerVisible) {
    float px = float(int(sv.playerX) * 16 - sv.seenBounds.minWx + sv.playerOffsetX);
    float py = float(int(sv.playerY) * 16 - sv.seenBounds.minWy + sv.playerOffsetY);
    if (!sv.playerCharset.empty() && !(sv.playerCharset == "廃都キャラクター" && !sv.playerCharIndex))
      drawCharSprite(sv.playerCharset, sv.playerCharIndex, uint8_t(sv.playerDir),
                     uint8_t(sv.playerPattern), false, px, py, 1.f, .34f);
    else {
      drawRectFrame(px - 1.0f, py - 1.0f, 18.0f, 18.0f, 1.0f, kAccent, 0.34f);
      drawRectFrame(px, py, 16.0f, 16.0f, 2.0f, kWhiteWarm, 0.35f);
    }
  }

  // Handwritten user annotations (crimson quill ink strokes)
  // Reserve space for the pen and controls even on a heavily marked page.
  size_t remainingInk = 2048;
  size_t remainingStrokes = sv.annotations.size();
  size_t labelBytes = 96;
  for (const auto &st : sv.annotations) {
    const size_t allowance = remainingInk / remainingStrokes--;
    u32 inkCol = (st.tool == ruina::pres::PenTool::Circle) ? kFocusDark : kAccent;
    if (st.points.size() < 2)
      continue;
    const size_t segments = st.points.size() - 1;
    const size_t count = std::min(segments, allowance);
    remainingInk -= count;
    size_t prev = 0;
    for (size_t j = 1; j <= count; ++j) {
      const size_t i = count == segments ? j : j * segments / count;
      float x0 = float(st.points[prev].wx - sv.seenBounds.minWx);
      float y0 = float(st.points[prev].wy - sv.seenBounds.minWy);
      float x1 = float(st.points[i].wx - sv.seenBounds.minWx);
      float y1 = float(st.points[i].wy - sv.seenBounds.minWy);
      if (x0 != x1 || y0 != y1) {
        C2D_DrawLine(x0, y0, inkCol, x1, y1, inkCol, 2.5f, 0.42f);
      } else if (st.points.size() == 2) {
        C2D_DrawRectSolid(x0 - 1, y0 - 1, 0.42f, 3, 3, inkCol);
      }
      prev = i;
    }
    if (!st.label.empty() && st.label.size() <= labelBytes) {
      labelBytes -= st.label.size();
      float lx = float(st.points.front().wx - sv.seenBounds.minWx);
      float ly = float(st.points.front().wy - sv.seenBounds.minWy) - 14.0f;
      drawTextSmart(lx, std::max(4.0f, ly), 96.0f, inkCol, famBody, 12, st.label, 1, 0.45f,
                    C2D_Color32(0xFA, 0xF4, 0xE6, 0xCC));
    }
  }

  // Fine outer frame on map canvas
  drawRectFrame(1.0f, 1.0f, 318.0f, 238.0f, 1.5f, kBorderOuter, 0.46f);

  // Annotation toolbar & physical key pen crosshair (exact ViewportTransform rects)
  if (sv.annotationWriting) {
    for (int i = 0; i < 5; ++i) {
      auto bounds = Layout::stampRect(i);
      auto tool = ruina::pres::PenTool(i + 3);
      drawBookButton(bounds.x, bounds.y, bounds.w, bounds.h, ruina::pres::stampLabel(tool),
                     sv.annotationTool == tool, true, famBody, 14, 0.56f);
    }
    float kx = float(sv.keyPenCursor.first - sv.seenBounds.minWx);
    float ky = float(sv.keyPenCursor.second - sv.seenBounds.minWy);
    C2D_DrawLine(kx - 6.0f, ky, kAccent, kx + 6.0f, ky, kAccent, 1.5f, 0.52f);
    C2D_DrawLine(kx, ky - 6.0f, kAccent, kx, ky + 6.0f, kAccent, 1.5f, 0.52f);
    C2D_DrawCircleSolid(kx, ky, 0.53f, 2.0f, kFocus);

    const auto &rLine = ruina::pres::ViewportTransform::kAnnToolLineRect;
    const auto &rCirc = ruina::pres::ViewportTransform::kAnnToolCircleRect;
    const auto &rEras = ruina::pres::ViewportTransform::kAnnToolEraserRect;
    const auto &rUndo = ruina::pres::ViewportTransform::kAnnUndoRect;
    const auto &hide = Layout::kAnnHideRect;
    drawBookButton(hide.x, hide.y, hide.w, hide.h,
                   sv.inkHidden ? pickLang(sv.language, "显示", "表示", "表/显") : pickLang(sv.language, "隐藏", "隠す", "隠/隐"),
                   sv.inkHidden, true, famBody, 12, 0.56f);
    drawBookButton(float(rLine.x), float(rLine.y), float(rLine.w), float(rLine.h),
                   pickLang(sv.language, "线", "線", "線/线"),
                   sv.annotationTool == ruina::pres::PenTool::Line, true, famBody, 12, 0.56f);
    drawBookButton(float(rCirc.x), float(rCirc.y), float(rCirc.w), float(rCirc.h),
                   pickLang(sv.language, "圈", "円", "円/圈"),
                   sv.annotationTool == ruina::pres::PenTool::Circle, true, famBody, 12, 0.56f);
    drawBookButton(float(rEras.x), float(rEras.y), float(rEras.w), float(rEras.h),
                   pickLang(sv.language, "擦", "消", "消/擦"),
                   sv.annotationTool == ruina::pres::PenTool::Eraser, true, famBody, 12, 0.56f);
    drawBookButton(float(rUndo.x), float(rUndo.y), float(rUndo.w), float(rUndo.h),
                   pickLang(sv.language, "撤销", "戻す", "戻/撤"), false, true, famBody, 12, 0.56f);
  }

  if (!sv.annotationWriting && sv.mapTarget.first >= 0) {
    int x = sv.mapTarget.first * 16 - sv.seenBounds.minWx;
    int y = sv.mapTarget.second * 16 - sv.seenBounds.minWy;
    drawCornerBrackets(x - 2, y - 2, 20, 20, 6, kAccent, 0.51f);
  }
  auto dr = sv.annotationWriting ? Layout::kDoneButtonRect : sv.penRect;
  if (dr.w) {
    auto label = sv.annotationWriting ? pickLang(sv.language, "B 完成", "B 完了", "B 完成")
                                      : pickLang(sv.language, "X  落笔", "X  メモ", "X  落笔");
    drawBookButton(dr.x, dr.y, dr.w, dr.h, label,
                   sv.annotationWriting || sv.pressed.is(Control::Pen), true, famBody, 12, 0.56f);
  }
}

void Renderer3DS::renderBottomMessage(const ruina::pres::SceneView &sv, uint8_t body) {
  using ruina::pres::Language;
  const bool dual = sv.language == Language::Bilingual;
  const bool jp = sv.language == Language::Ja;
  const bool quiet = !dual && (sv.pureMode || sv.screenFaded || sv.messageBgType);
  if (quiet) {
    if (!sv.pureMode)
      C2D_DrawRectSolid(0, 0, 0.12f, 320, 240, C2D_Color32(28, 20, 16, 108));
    const auto tag = Layout::kLanguageRect;
    drawBookButton(tag.x, tag.y, tag.w, tag.h, jp ? "L 日本語" : "L 中文",
                   sv.pressed.is(Control::Language), true, 0, 12, .26f);
    drawTextCentered(77, 166, 124, kPaperTop, body, 12, jp ? "Y  履歴" : "Y  回看", 0.26f);
    drawTextCentered(222, 166, 134, kPaperTop, body, 12, jp ? "A  次へ" : "A  继续", 0.26f);
    return;
  }
  const bool previous = !dual && !sv.previousText.empty() && !sv.pureMode;
  const auto pair = dual ? font_.pairedPage(sv.messageJaText, sv.messageZhText,
                                      sv.activeFace.name.empty() ? 290 : 236, body, sv.dialoguePage)
                         : Font3DS::ParallelPage{};
  std::string title = dual ? "中文译文" : previous ? (jp ? "前の一節" : "前文") :
               !sv.mapName.empty() ? sv.mapName : jp ? "物語" : "废都物语";
  if (pair.count > 1)
    title += "   ← " + std::to_string(pair.index + 1) + "/" + std::to_string(pair.count) + " →";
  drawHeaderRibbon(sv, title, false);
  auto r = sv.pressed.bounds;
  bool down = sv.pressed.is(Control::Advance);
  const bool nextDown = down && r.y == Layout::kNext.y;
  if (down)
    C2D_DrawRectSolid(r.x, r.y, 0.17f, r.w, r.h, kAccentSoft);
  const auto &excerpt = dual ? sv.messageZhText : sv.previousText;
  const bool reading = dual || previous;
  if (reading) {
    auto px = sv.fontSize;
    while (px > 12 && font_.countWrappedLines(282, body, px, excerpt) *
                       font_.lineHeight(body, px) > 96)
      px -= 2;
    int n = int(98 / font_.lineHeight(body, px));
    if (pair.count > 1)
      drawTextSmart(19, 42, 282, kInk, body, 12, pair.zh, int(98 / font_.lineHeight(body, 12)), 0.26f);
    else if (dual && !sv.messageZhSpans.empty())
      drawSpansSmart(19, 42, 282, sv.messageZhSpans, kRuinaParchmentPalette,
                     kInk, 0, body, px, n, 0.26f);
    else
      drawTextSmart(19, 42, 282, kInkSoft, body, px, excerpt.empty() ? sv.messageJaText : excerpt,
                    n, 0.26f);
  } else if (!sv.pureMode) {
    if (!sv.activeFace.name.empty()) {
      drawFacePortrait(sv.activeFace, 136, 59, 48, 0.22f);
      drawRectFrame(135, 58, 50, 50, 1, kBorderOuter, 0.24f);
    } else {
      drawCompass(160, 93, 0.21f);
    }
  }
  drawRule(18, 146, 284, 0.22f);
  bool history = sv.pressed.is(Control::History);
  if (history)
    C2D_DrawRectSolid(12, 150, 0.20f, 132, 52, kAccentSoft);
  drawTextCentered(77, 166 + history, 124, history ? kAccent : kInk, headingFamily(), 14,
                   jp ? "Y   履歴" : "Y   回看", 0.26f);
  auto next = sv.messageWaitingKey ? (jp ? "A   次へ" : "A   继续") :
                                     (jp ? "A   全文表示" : "A   显示全文");
  drawTextCentered(222, 165 + nextDown, 134, kAccent, headingFamily(), 16, next, 0.26f);
  C2D_DrawRectSolid(145, 159, 0.22f, 1, 33, kBorderInner);
  int sx = 288 + int((sv.animationTick / 24) % 2);
  C2D_DrawTriangle(sx, 171, kAccent, sx, 179, kAccent, sx + 6, 175, kAccent, 0.24f);
  drawRule(18, 204, 284, 0.22f);
  drawTextCentered(160, 212, 288, kInkSoft, body, 12,
                   jp ? "R 長押しで早送り     L 言語" : "按住 R 快进     L 切换语言", 0.26f);
}

void Renderer3DS::renderBottomChoice(const ruina::pres::SceneView &sv, uint8_t body) {
  const auto *sheet = sv.portraitSheet.empty() ? nullptr : tex_.get("Picture", sv.portraitSheet);
  const bool faces = !sv.portraitSheet.empty();
  auto heading = faces ? pickLang(sv.language, "选择头像", "顔を選ぶ") :
                         pickLang(sv.language, "选择", "選択", "選択 · 选择");
  if (sv.mapId == 2 && sv.choices.size() == 4 && sv.choices[0].labelJa.find("賢者の弟子") != std::string::npos)
    heading = pickLang(sv.language, "出身会影响故事的开端", "生まれで物語の始まりが変わる");
  drawHeaderRibbon(sv, heading, false);
  for (int i = 0; i < int(sv.choices.size()) && i < 4; ++i) {
    auto r = Layout::choiceRect(i, int(sv.choices.size()), faces);
    const auto &ch = sv.choices[i];
    bool down = sv.pressed.is(Control::Choice, ch.id);
    bool focus = down || (sv.pressed.control != Control::Choice && i == sv.choiceFocus);
    if (faces) {
      int x = r.x + 10, y = r.y + 9 + down;
      if (sheet && sheet->origW == 192 && sheet->origH == 48) {
        auto sub = TexCache3DS::subRect(*sheet, i * 48, 0, 48, 48);
        C2D_Image img{const_cast<C3D_Tex *>(&sheet->tex), &sub};
        C2D_DrawImageAt(img, x, y, 0.21f);
        drawRectFrame(x - 1, y - 1, 50, 50, 1, kBorderOuter, 0.22f);
        if (focus)
          drawCornerBrackets(x - 5, y - 5, 58, 58, 10, kAccent, 0.24f);
      }

      if (focus)
        C2D_DrawTriangle(x + 19, y + 67, kAccent, x + 29, y + 67, kAccent,
                         x + 24, y + 62, kAccent, 0.25f);
      continue;
    }
    int mid = r.y + r.h / 2 + down;
    if (focus) {
      C2D_DrawRectangle(r.x, r.y + 2, 0.18f, r.w, r.h - 4, kAccentSoft, kEdgeShadeClear,
                        kAccentSoft, kEdgeShadeClear);
      if (!sv.pureMode)
        drawCornerBrackets(r.x, r.y + 2, r.w, r.h - 4, 5, kAccent, 0.20f);
      C2D_DrawTriangle(21, mid - 5, kAccent, 21, mid + 5, kAccent, 28, mid, kAccent, 0.21f);
    }
    if (!sv.pureMode)
      C2D_DrawLine(34, r.y + r.h, kBorderInner, 300, r.y + r.h, kEdgeShadeClear, 1, 0.19f);
    auto ink = !ch.enabled ? kInkDisabled : focus ? kAccent
             : (ch.colorIndex && ch.colorIndex < 20 ? kRuinaParchmentPalette[ch.colorIndex] : kInk);
    bool pair = sv.language == ruina::pres::Language::Bilingual &&
                !ch.labelZh.empty() && ch.labelZh != ch.labelJa;
    auto line = [&](const std::string &text, int y, int px, u32 color) {
      if (font_.measureWidth(body, px, text) > 266)
        px = 12;
      drawTextSmart(35, y - font_.lineHeight(body, px) / 2, 266, color, body, px, font_.fitLine(body, px, text, 266), 1, 0.26f);
    };
    if (pair) {
      const int ja = int(font_.lineHeight(body, 12));
      const int zh = int(font_.lineHeight(body, 14));
      const int start = r.y + (r.h - ja - zh) / 2 + down;
      line(ch.labelJa, start + ja / 2, 12, kInkSoft);
      line(ch.labelZh, start + ja + zh / 2, 14, ink);
    } else if (font_.measureWidth(body, 12, ch.label) > 266) {
      drawTextSmart(35, mid - font_.lineHeight(body, 12), 266, ink, body, 12, ch.label, 2, 0.26f);
    } else {
      line(ch.label, mid, sv.fontSize, ink);
    }
  }
  std::string guide = faces ? "←→   A" : "↑↓   A";
  guide += pickLang(sv.language, " 确认", " 決定", " 決定/确认");
  if (sv.canCancelChoice)
    guide += pickLang(sv.language, "   B 取消", "   B 戻る", "   B 戻る/取消");
  drawTextCentered(118, 214, 222, kInkSoft, body, 12, guide, 0.26f);
  const auto history = Layout::kChoiceHistory;
  drawBookButton(history.x, history.y, history.w, history.h,
                 pickLang(sv.language, "Y 回看", "Y 履歴", "Y 履歴/回看"),
                 sv.pressed.is(Control::History), true, body, 12, .28f);
}

void Renderer3DS::renderBottomSaveLoad(const ruina::pres::SceneView &sv, uint8_t famBody) {
  const auto &menu = sv.menu;
  const std::string tabs[] = {pickLang(sv.language, "保存", "セーブ"),
                              pickLang(sv.language, "读取", "ロード")};
  for (int i = 0; i < 2; ++i) {
    auto r = Layout::saveTabRect(i);
    bool active = i == menu.tabIndex;
    if (menu.saveOnly && i)
      continue;
    if (menu.loadOnly && !i) {
      drawTextCentered(70, 12, 116, kInkSoft, famBody, 12,
                       pickLang(sv.language, "冒险记录", "冒険の記録"), 0.24f);
      continue;
    }
    drawTextCentered(r.x + r.w / 2, r.y + 3 + sv.pressed.is(Control::Tab, i), r.w - 4,
                     active ? kAccent : kInkSoft, headingFamily(), 14, tabs[i], 0.24f);
    C2D_DrawRectSolid(r.x, 31, 0.20f, r.w, active ? 2 : 1, active ? kAccent : kBorderInner);
  }
  const char *lang = sv.language == ruina::pres::Language::Zh ? "L 中"
                     : sv.language == ruina::pres::Language::Ja ? "L 日" : "L 双";
  drawTextCentered(290, 12 + sv.pressed.is(Control::Language), 42, kInkSoft, 0, 12, lang, 0.26f);
  for (int i = 0; i < int(menu.items.size()) && i < 6; ++i) {
    auto r = Layout::saveSlotRect(i);
    const auto &it = menu.items[i];
    const auto &entry = menu.archive[i];
    const bool down = sv.pressed.is(Control::Row, i);
    const bool focus = down || (it.selected && sv.pressed.control != Control::Row);
    if (down)
      ++r.y;
    C2D_DrawRectSolid(r.x, r.y, 0.18f, r.w, r.h,
                      down ? kPaperRecessed : focus ? kPaperSelectedTop : kPaperCardBot);
    drawRectFrame(r.x, r.y, r.w, r.h, 1, focus ? kAccent : kBorderInner, 0.20f);
    if (focus)
      C2D_DrawRectSolid(r.x, r.y, 0.21f, 3, r.h, kAccent);
    const u32 ink = !it.enabled ? kInkDisabled : focus ? kAccent : kInk;
    const bool numbered = i != 5;
    if (numbered && focus)
      C2D_DrawRectSolid(r.x + 7, r.y + 3, 0.22f, 24, 17, kAccent);
    const float timeW = font_.measureWidth(0, 12, entry.duration);
    drawTextSmart(r.x + 11, r.y + 4, r.w - 23 - timeW,
                  numbered && focus ? kPaperSelectedTop : ink, 0, 12, it.label, 1, 0.26f);
    drawTextRight(r.x + r.w - 8, r.y + 4, timeW + 1, kInkSoft, 0, 12, entry.duration, 0.26f);
    uint8_t px = font_.measureWidth(famBody, 14, entry.place) > 134 ? 12 : 14;
    const u32 placeInk = entry.damaged ? kAccent : entry.duration.empty() && !focus ? kInkSoft : ink;
    drawTextSmart(r.x + 9, r.y + 22, 134, placeInk, famBody, px,
                  font_.fitLine(famBody, px, entry.place, 134), 1, 0.26f);
  }
  drawTextCentered(160, 181, 300, kInk, famBody, 12, menu.detail, 0.26f);
  C2D_DrawRectSolid(12, 199, 0.20f, 296, 1, kBorderInner);
  auto back = Layout::kSaveCancel;
  drawTextCentered(back.x + back.w / 2, 209 + sv.pressed.is(Control::Back), back.w,
                   kInk, famBody, 12, menu.awaitingConfirm ? pickLang(sv.language, "B 取消", "B 戻る", "B 戻る/取消")
                                                          : pickLang(sv.language, "B 返回", "B 戻る", "B 戻る/返回"), 0.26f);
  if (menu.awaitingConfirm) {
    auto ok = Layout::kSaveAccept;
    if (sv.pressed.is(Control::Accept))
      ++ok.y;
    C2D_DrawRectSolid(ok.x, ok.y, 0.22f, ok.w, ok.h, kAccent);
    const auto target = menu.focusIndex == 5 ? pickLang(sv.language, "快速", "クイック", "Q")
                                             : "0" + std::to_string(menu.focusIndex + 1);
    const auto prompt = "A  " + menu.confirmPrompt + "  " + target;
    const int px = font_.measureWidth(headingFamily(), 14, prompt) <= ok.w - 8 ? 14 : 12;
    drawTextCentered(ok.x + ok.w / 2, ok.y + (ok.h - font_.lineHeight(headingFamily(), px)) / 2,
                     ok.w - 8, kPaperSelectedTop, headingFamily(), px, prompt, 0.26f);
  } else {
    auto hint = (menu.loadOnly || menu.saveOnly) ? pickLang(sv.language, "A 选择", "A 選択")
                              : pickLang(sv.language, "X 切换存读   A 选择", "X 切替   A 選択",
                                         "X 切替/切换   A 選択/选择");
    drawTextRight(303, 209, 206, kInkSoft, famBody, 12, hint, 0.26f);
  }
}

void Renderer3DS::renderBottomMenu(const ruina::pres::SceneView &sv, uint8_t famBody) {
  std::string hdr = !sv.menu.header.empty()
                        ? sv.menu.header
                        : pickLang(sv.language, "主菜单", "メニュー");
  drawHeaderRibbon(sv, hdr, !sv.titleBackdrop);

  const bool isSettings = (sv.menu.category == ruina::pres::TabCategory::Settings);
  const int maxVisible = Layout::kMenuRows;
  const int total = int(sv.menu.items.size());
  const int scroll = Layout::listStart(sv.menu.focusIndex, total, maxVisible, sv.menu.scrollAnchor);
  if (sv.mode == ruina::pres::SceneMode::Shop && sv.menu.awaitingConfirm) {
    drawTextSmart(16, 34, 164, kAccent, 0, 12, sv.menu.detail, 1, 0.24f);
  } else if (!sv.menu.switchHint.empty()) {
    const auto hit = Layout::kMenuSwitch;
    if (sv.pressed.is(Control::Tab))
      C2D_DrawRectSolid(hit.x, hit.y, .21f, hit.w, hit.h, kAccentSoft);
    drawTextSmart(16, 34, 164, kAccent, famBody, 12,
                  font_.fitLine(famBody, 12, sv.menu.switchHint, 164), 1, 0.24f);
  } else
    drawTextSmart(16, 34, 164, kInkSoft, famBody, 12,
                  pickLang(sv.language, "A 确认", "A 決定", "A 決定/确认"), 1, 0.24f);
  const auto back = Layout::kMenuBack;
  drawTextCentered(back.x + back.w / 2, 34 + sv.pressed.is(Control::Back), back.w,
                   kInk, famBody, 12, pickLang(sv.language, "B 返回", "B 戻る", "B 返回"), 0.24f);
  if (total > maxVisible)
    drawTextRight(305, 34, 56, kInkSoft, 0, 12,
                  std::to_string(sv.menu.focusIndex + 1) + " / " + std::to_string(total), 0.24f);

  if (total == 0) {
    drawBookPanel(12.0f, 62.0f, 296.0f, 118.0f, true, 0.20f);
    drawTextCentered(160.0f, 112.0f, 260.0f, kInkSoft, headingFamily(), 14,
                     pickLang(sv.language, "— 暂无可用条目 —", "— 項目がありません —"), 0.26f);
  } else {
    for (int i = 0; i < maxVisible && (scroll + i) < total; ++i) {
      const auto &item = sv.menu.items[size_t(scroll + i)];
      drawIndexRow(sv, item, scroll + i, Layout::menuItemRect(i), famBody, false);
    }
    if (total > maxVisible) {
      float trackH = float(maxVisible * Layout::menuItemRect(0).h);
      float thumbH = std::max(14.0f, trackH * maxVisible / total);
      float thumbY = 52 + (trackH - thumbH) * scroll / (total - maxVisible);
      C2D_DrawRectSolid(310, 52, 0.22f, 2, trackH, kBarTrack);
      C2D_DrawRectSolid(310, thumbY, 0.24f, 2, thumbH, kAccent);
    }
  }
  bool confirm = !sv.menu.confirmPrompt.empty();
  float drY = 194.0f;
  drawRule(14, int(drY), 292, 0.22f);
  if (sv.appliedTicks && !sv.pureMode) {
    const int length = 12 + (18 - sv.appliedTicks) * 7;
    C2D_DrawRectSolid(160 - length, drY, .24f, length * 2, 2,
                      C2D_Color32(39, 106, 79, 13 * sv.appliedTicks));
  }
  if (confirm) {
    auto ok = Layout::kShopAccept, cancel = Layout::kShopCancel;
    for (int i = 0; i < 2; ++i) {
      const auto r = i ? Layout::kShopPlus : Layout::kShopMinus;
      const bool down = sv.pressed.is(Control::Tab, i+1);
      C2D_DrawRectSolid(r.x+1, r.y+4, .24f, r.w-2, 28, down ? kPaperRecessed : kPaperCardBot);
      drawRectFrame(r.x+1, r.y+4, r.w-2, 28, 1, kBorderInner, .25f);
      drawTextCentered(r.x + r.w/2, r.y + 8 + down, 30, kAccent, 0, 14, i ? "+" : "-", .28f);
    }
    C2D_DrawRectSolid(ok.x+2, ok.y+4, .24f, ok.w-4, 28, kAccent);
    const int px = font_.measureWidth(0, 14, sv.menu.confirmPrompt) <= ok.w-10 ? 14 : 12;
    drawTextCentered(ok.x + ok.w / 2, ok.y + (ok.h-font_.lineHeight(0,px))/2 + sv.pressed.is(Control::Accept),
                     ok.w - 10, kPaperSelectedTop, 0, px, sv.menu.confirmPrompt, 0.28f);
    drawTextCentered(cancel.x + cancel.w / 2, cancel.y + 8 + sv.pressed.is(Control::Back),
                     cancel.w - 6, kInk, headingFamily(), sv.language == ruina::pres::Language::Bilingual ? 12 : 14,
                     pickLang(sv.language, "B 取消", "B 戻る", "B 戻る/取消"), 0.28f);
  } else if (sv.menu.hasGearStats && sv.statusBanner.empty()) {
    // Fixed columns keep the original value still while comparing two items.
    static constexpr const char *labels[] = {"攻", "防", "魔", "速"};
    C2D_DrawRectSolid(159, 200, .24f, 1, 35, kBorderInner);
    for (int i = 0; i < 4; ++i) {
      const int left = (i & 1) ? 171 : 17, y = 198 + (i / 2) * 19;
      const int change = sv.menu.gearDelta[i];
      drawTextSmart(left, y, 36, kInkSoft, 0, 12, labels[i], 1, .28f);
      drawTextRight(left + 72, y, 36, kInk, 0, 12,
                    std::to_string(sv.menu.gearStats[i]), .28f);
      if (change) {
        const auto tint = change > 0 ? C2D_Color32(37, 91, 70, 255) : kAccent;
        const auto value = (change > 0 ? "+" : "") + std::to_string(change);
        drawTextRight(left + 127, y, 48, tint, 0, 12, value, .28f);
      }
    }
  } else if (isSettings && sv.menu.focusIndex >= 0 && sv.menu.focusIndex < int(sv.menu.items.size()) &&
             (sv.menu.items[sv.menu.focusIndex].id == 5 || sv.menu.items[sv.menu.focusIndex].id == 3)) {
    // Mode help must fit even with the largest text preference.
    const auto &row = sv.menu.items[sv.menu.focusIndex];
    drawTextSmart(16, drY + 3, 288, kInk, famBody, 12,
                  !row.enabled && !row.disabledReason.empty() ? row.disabledReason : sv.menu.detail, 2, 0.28f);
  } else if (isSettings) {
    // Live typography preview using the user's ACTUAL selected fontFamily & fontSize (12/14/16px)!
    drawTextSmart(16.0f, drY + 7.0f, 288.0f, kInk, famBody, sv.fontSize,
                  !sv.menu.detail.empty() ? sv.menu.detail
                                          : "「废都物语」　1234 G",
                  1, 0.28f);
  } else {
    std::string note;
    for (const auto &it : sv.menu.items) {
      if (it.selected && !it.enabled && !it.disabledReason.empty()) {
        note = it.disabledReason;
        break;
      }
    }
    if (note.empty())
      note = sv.menu.detail;
    if (note.empty())
      note = pickLang(sv.language, "↑↓ 选择    L 语言", "↑↓ 選択    L 言語",
                      "↑↓ 選択/选择    L 言語/语言");
    const bool shortNote = font_.countWrappedLines(288, famBody, 14, note) == 1;
    drawTextSmart(16, drY + (shortNote ? 8 : 3), 288, kInk, famBody, shortNote ? 14 : 12,
                  note, 2, 0.28f);
  }
}

void Renderer3DS::renderBottomBacklog(const ruina::pres::SceneView &sv, uint8_t famBody) {
  const bool jp = sv.language == ruina::pres::Language::Ja;
  if (sv.pressed.is(Control::History) || sv.pressed.is(Control::Back)) {
    const auto box = sv.pressed.bounds;
    C2D_DrawRectSolid(box.x, box.y, .21f, box.w, box.h, kAccentSoft);
  }
  if (sv.lastBattleAvailable) {
    const auto r = Layout::kLastBattle;
    drawTextCentered(r.x + r.w / 2, 212, r.w, kAccent, famBody, 12,
                     sv.previousBattle ? (jp ? "X  戻る" : "X  返回")
                                       : (jp ? "X  前の戦闘" : "X  上场战报"), 0.26f);
    drawTextCentered(Layout::kFooterRect.x + Layout::kFooterRect.w / 2, 212, Layout::kFooterRect.w, kInkSoft, famBody, 12,
                     jp ? "B / Y  閉じる" : "B / Y  关闭", 0.26f);
  }
  if (sv.guideOpen) {
    drawHeaderRibbon(sv, jp ? "旅の手帳" : "冒险手册", false);
    const char *zh[] = {"方向键  移动白框     A  调查", "Y  展开地图，点按移动，再点调查",
                        "X  地图落笔     R  隐藏批注", "对话中按 Y 回看，战斗中按 Y 看战报"};
    const char *ja[] = {"十字キー  移動     A  調べる", "Y  地図を開く   タッチで移動、再度で調査",
                        "X  地図にメモ     R  メモを隠す", "Y  会話や戦闘の履歴を読む"};
    for (int i = 0; i < 4; ++i)
      drawTextSmart(19, 39 + 23 * i, 282, kInk, famBody, 14, jp ? ja[i] : zh[i], 1, 0.25f);
    drawRule(16, 133, 288, 0.2f);
    std::string exp = (jp ? "今回の経験点  " : "本次探索经验  ") + std::to_string(sv.ttexp);
    if (sv.ttexpGoal > 0)
      exp += " / " + std::to_string(sv.ttexpGoal);
    drawTextSmart(19, 142, 210, kInk, famBody, 14, exp, 1, 0.25f);
    drawTextRight(300, 142, 76, kAccent, famBody, 14, "SP " + std::to_string(sv.spRemaining), 0.25f);
    drawTextSmart(19, 165, 282, kInkSoft, famBody, 12,
                  jp ? "町に戻るまでの経験点が TTEXP。目標を超えるとボーナス SP を得る。" :
                       "回镇前累积的经验称为 TTEXP。超过目标值，可获得额外 SP。", 2, 0.25f);
    drawRule(16, 207, 288, 0.22f);
    if (!sv.lastBattleAvailable)
      drawTextCentered(160, 212, 288, kInkSoft, famBody, 12, jp ? "B / SELECT  閉じる" : "B / SELECT  收起", 0.26f);
    return;
  }
  drawHeaderRibbon(sv, sv.previousBattle ? (jp ? "前の戦闘" : "上场战报") : sv.battle.active ? (jp ? "戦闘履歴" : "战报") :
                   pickLang(sv.language, "已读对话回看", "既読ログ", "既読 · 回看"), false);

  if (sv.backlogLines.empty()) {
    drawTextCentered(160, 105, 260, kInkSoft, headingFamily(), 14,
                     pickLang(sv.language, "暂无记录", "記録なし"), 0.26f);
  } else {
    const std::string &text = sv.backlogLines.front();
    const uint8_t px = sv.fontSize;
    const float lineHeight = std::max(1.f, float(font_.lineHeight(famBody, px)));
    std::vector<size_t> starts;
    int lines = font_.countWrappedLines(282, famBody, px, text, 0x7fffffff, false, &starts);
    while (lines > 1 && starts[lines - 1] == text.size()) --lines;
    const int room = lines * lineHeight > 164 ? 142 : 164;
    const auto page = ruina::pres::HistoryPage::at(lines, int(room / lineHeight), sv.backlogPage);
    const int inset = std::clamp((room - int(page.rows * lineHeight)) / 4, 0, 14);
    const size_t first = starts[page.first];
    const size_t end = page.first + page.rows < lines ? starts[page.first + page.rows] : text.size();
    drawTextSmart(19, 39 + inset, 282, kInk, famBody, px, text.substr(first, end - first),
                  std::max(1, page.rows), 0.26f);
    if (page.count > 1) {
      drawRule(21, 192, 63, 0.22f);
      drawRule(236, 192, 63, 0.22f);
      const auto label = std::to_string(page.index + 1) + " / " + std::to_string(page.count);
      drawTextCentered(160, 184, 146, kAccent, famBody, 12,
                       (jp ? "←  ページ " : "←  翻页 ") + label + "  →", 0.26f);
    }
    if (sv.historyCount > 1) {
      int offset = 140 * (sv.historyCount - 1 - sv.backlogScroll) / (sv.historyCount - 1);
      C2D_DrawRectSolid(308, 41, 0.23f, 1, 158, kAccentSoft);
      C2D_DrawRectSolid(307, 41 + offset, 0.24f, 2, 18, kAccent);
    }
    drawTextRight(254, 10, 84, kInkSoft, 0, 12,
                  std::to_string(sv.historyCount - sv.backlogScroll) + " / " +
                  std::to_string(sv.historyCount), 0.26f);
  }
  drawRule(16, 207, 288, 0.22f);
  if (sv.lastBattleAvailable)
    return;
  drawTextCentered(160, 212, 288, kInkSoft, famBody, 12,
                   pickLang(sv.language, "↑↓ 翻阅   L 对照语言   B / Y 关闭",
                            "↑↓ スクロール   L 言語切替   B / Y 閉じる",
                            "↑↓   L 言語/语言   B / Y 閉じる/关闭"), 0.26f);
}

void Renderer3DS::renderBottomNameInput(const ruina::pres::SceneView &sv, uint8_t famBody) {
  drawHeaderRibbon(sv,
                   !sv.nameInput.prompt.empty()
                       ? sv.nameInput.prompt
                       : pickLang(sv.language, "铭刻名讳", "名前入力"),
                   false);

  const auto &nv = sv.nameInput;
  // Share the active candidate atlas with the preview while composing.
  auto nameFamily = nv.pinyin ? famBody : headingFamily();
  uint8_t nameSize = nv.pinyin ? 14 : 16;
  if (font_.measureWidth(nameFamily, nameSize, nv.currentName) > 296)
    nameSize = 12;
  drawTextCentered(160, nv.pinyin ? Layout::nameTop : 34, 296, kAccent, nameFamily,
                   nameSize, nv.currentName, 0.26f);
  if (nv.pinyin) {
    std::string status = nv.spelling.empty() ? "拼音  lv 吕" : nv.spelling;
    if (nv.spelling != nv.completion)
      status += " → " + nv.completion;
    drawTextCentered(84, Layout::spellingTop, 142, kInkSoft, 0, 12, status, 0.26f);
    drawTextRight(302, Layout::spellingTop, 145, kInkSoft, 0, 12,
                  "剩余 " + std::to_string(nv.bytesRemaining / 3) + " 字    " +
                      std::to_string(nv.candidatePage + 1) + "/" + std::to_string(nv.candidateCount),
                  0.26f);
    C2D_DrawRectSolid(15, 125, 0.22f, 290, 1, kPaperRecessed);
  }
  for (int i = 0; i < int(sv.nameInput.gridChars.size()) && i < 50; ++i) {
    auto r = Layout::nameCell(i);
    bool down = sv.pressed.is(Control::Letter, i);
    bool focus = down || (sv.pressed.control != Control::Letter &&
                          i == sv.nameInput.cursorRow * 10 + sv.nameInput.cursorCol);
    if (down)
      ++r.y;
    if (focus) {
      C2D_DrawRectSolid(r.x, r.y, 0.24f, 28, 27, down ? kPaperRecessed : kPaperSelectedTop);
      drawRectFrame(r.x, r.y, 28, 27, 1, kAccent, 0.26f);
    }
    bool action = i >= 48 || (nv.pinyin && (i == 18 || i == 19 || i == 39));
    drawTextCentered(r.x + 14, r.y + 4, 27, focus || action ? kAccent : kInk,
                     nv.pinyin && action ? 0 : famBody, action ? 12 : 14, nv.gridChars[i], 0.28f);
  }
  auto r = Layout::kCharset;
  drawTextCentered(r.x + r.w / 2, r.y + 6 + sv.pressed.is(Control::Charset), r.w, kAccent, 0, 12,
                   pickLang(sv.language, "Y 换页 ", "Y 文字種 ", "Y ") +
                       std::to_string(nv.charsetPage + 1) + "/" + std::to_string(nv.charsetCount), 0.26f);
  drawTextRight(302, 212, 182, kInkSoft, 0, 12,
                pickLang(sv.language, "B 退格    START 确定", "B 消去    START 決定",
                         "B DEL    START OK"), 0.26f);
}

void Renderer3DS::renderBottomCredits(const ruina::pres::SceneView &sv, uint8_t famBody) {
  drawHeaderRibbon(sv, pickLang(sv.language, "制作与鸣谢", "クレジット"), false);
  drawBookPanel(14.0f, 40.0f, 292.0f, 166.0f, false, 0.20f);
  drawCornerBrackets(18.0f, 44.0f, 284.0f, 158.0f, 8.0f, kFocusDark, 0.22f);
  drawTextRight(253, 10, 70, kInkSoft, 0, 12, "v2.0 RC5", 0.26f);
  drawTextCentered(160.0f, 56.0f, 268.0f, kAccent, headingFamily(), 16, "廃都物語  ·  废都物语",
                   0.26f);
  drawTextCentered(160.0f, 82.0f, 268.0f, kInk, headingFamily(), 12, "原作  枯草章吉 (Ruina v1.21)",
                   0.26f);
  drawTextCentered(160.0f, 106.0f, 268.0f, kInkSoft, famBody, 12,
                   pickLang(sv.language, "Nintendo 3DS 版",
                            "Nintendo 3DS 版", Layout::portCredit),
                   0.26f);
  drawTextCentered(160.0f, 128.0f, 268.0f, kInkSoft, famBody, 12,
                   "Noto Sans SC / Noto Serif SC", 0.26f);
  drawTextCentered(160, 148, 268, kInkSoft, famBody, 12, "SIL Open Font License 1.1", 0.26f);
  drawTextCentered(160.0f, 170.0f, 268.0f, kInkSoft, famBody, 12,
                   pickLang(sv.language, "L 切换语言　　Y 展开地图",
                            "L 言語切替　　Y 地図を開く", Layout::featureCredit),
                   0.26f);
  drawTextCentered(160.0f, 214.0f + sv.pressed.is(Control::Back), 296.0f, kInkSoft, famBody, 12,
                   pickLang(sv.language, "按 A 或 B 返回标题", "A / B でタイトルへ戻る"), 0.26f);
}

void Renderer3DS::renderBottomHandbook(C3D_RenderTarget *target, const ruina::pres::SceneView &sv,
                                       const DiagOverlayInfo &diag) {
  const uint8_t famBody = uint8_t(sv.fontFamily);
  C2D_TargetClear(target, kPaperBase);
  C2D_SceneBegin(target);

  // Error mode: calm high-contrast crimson-seal recovery card
  if (sv.mode == ruina::pres::SceneMode::Error || !sv.errorCode.empty()) {
    drawParchmentPageBg(true);
    drawBookPanel(14.0f, 22.0f, 292.0f, 196.0f, false, 0.20f);
    drawRectFrame(14.0f, 22.0f, 292.0f, 196.0f, 2.0f, kAccent, 0.24f);
    drawTextCentered(160.0f, 38.0f, 272.0f, kAccent, headingFamily(), 16,
                     font_.isReady() ? pickLang(sv.language, "发生错误", "エラーが発生しました") : "ERROR", 0.28f);
    drawTextCentered(160.0f, 68.0f, 272.0f, kInk, 0, 14, sv.errorCode, 0.28f);
    drawTextSmart(26.0f, 102.0f, 268.0f, kInkSoft, famBody, 12, sv.statusBanner, 5, 0.28f);
    drawDiagOverlay(diag);
    return;
  }

  if (sv.gameOver) {
    C2D_DrawRectSolid(0, 0, 0.1f, 320, 240, C2D_Color32(0,0,0,255));
    drawTextCentered(290, 10, 48, kPaperTop, 0, 12, "L", 0.3f);
    drawTextCentered(160, 110, 280, kPaperTop, famBody, 14,
                     pickLang(sv.language, "A  返回标题", "A  タイトルへ"), 0.3f);
    return;
  }
  // Full-screen expanded touch map / annotation canvas
  if (sv.mode == ruina::pres::SceneMode::MapExpanded ||
      sv.mode == ruina::pres::SceneMode::MapAnnotate) {
    renderBottomExpandedMap(sv, famBody);
    drawDiagOverlay(diag);
    return;
  }

  if (sv.mode == ruina::pres::SceneMode::Battle) {
    constexpr u32 coal = C2D_Color32(38, 33, 29, 255);
    C2D_DrawRectSolid(0, 0, .02f, 320, 240, coal);
    if (!sv.pureMode) {
      if (auto *leaf = tex_.get("Native", "battle_paper")) {
        C2D_Image image{const_cast<C3D_Tex *>(&leaf->tex), &leaf->baseSub};
        C2D_DrawImageAt(image, 0, 0, .03f);
      }
    }
  } else
    drawParchmentPageBg(sv.pureMode);
  // The handbook stays under the map's lamp while reading, browsing or saving.
  // Battle paintings and title art have their own light, independent of map pictures.
  if (!sv.pureMode && !sv.titleBackdrop && !sv.battle.active) {
    const float shade = lampShade(sv);
    if (shade > 0)
      C2D_DrawRectSolid(0, 0, 0.09f, 320, 240, C2D_Color32(43, 31, 24, u8(111 * shade)));
  }

  switch (sv.mode) {
  case ruina::pres::SceneMode::Title:
    renderBottomTitle(sv, famBody);
    break;
  case ruina::pres::SceneMode::SaveLoad:
    renderBottomSaveLoad(sv, famBody);
    break;
  case ruina::pres::SceneMode::Menu:
  case ruina::pres::SceneMode::Gallery:
  case ruina::pres::SceneMode::Shop:
    renderBottomMenu(sv, famBody);
    break;
  case ruina::pres::SceneMode::Backlog:
    renderBottomBacklog(sv, famBody);
    break;
  case ruina::pres::SceneMode::Choice:
    if (!sv.choices.empty())
      renderBottomChoice(sv, famBody);
    else
      renderBottomMessage(sv, famBody);
    break;
  case ruina::pres::SceneMode::Message:
    renderBottomMessage(sv, famBody);
    break;
  case ruina::pres::SceneMode::Battle:
    renderBottomBattle(sv, famBody);
    break;
  case ruina::pres::SceneMode::Number: {
    drawHeaderRibbon(sv, pickLang(sv.language, "输入数字", "数値入力"), false);
    int value = sv.numberValue;
    for (int i = 0; i < sv.numberDigits; ++i, value /= 10) {
      auto r = Layout::numberCell(i, sv.numberDigits, 0);
      bool selected = i == sv.numberCursor;
      int x = r.x + r.w / 2;
      u32 ink = selected ? kAccent : kInkSoft;
      if (selected)
        C2D_DrawRectSolid(r.x + 2, r.y, 0.17f, r.w - 4, 112, kAccentSoft);
      C2D_DrawTriangle(x-5, 70, ink, x+5, 70, ink, x, 64, ink, 0.24f);
      C2D_DrawTriangle(x-5, 125, ink, x+5, 125, ink, x, 131, ink, 0.24f);
      drawTextCentered(x, 87, 36, ink, famBody, 16, std::to_string(value % 10), 0.25f);
    }
    auto r = Layout::kNumberAccept;
    if (sv.pressed.is(Control::Accept))
      ++r.y;
    drawBookButton(r.x, r.y, r.w, r.h, pickLang(sv.language, "A  确定", "A  決定"),
                   true, true, famBody, 14, 0.26f);
    drawTextCentered(160, 211, 286, kInkSoft, famBody, 12,
                     pickLang(sv.language, "←→ 选位    ↑↓ 调整", "←→ 桁    ↑↓ 数字", "←→   ↑↓"), 0.26f);
    break;
  }
  case ruina::pres::SceneMode::NameInput:
    renderBottomNameInput(sv, famBody);
    break;
  case ruina::pres::SceneMode::Credits:
    renderBottomCredits(sv, famBody);
    break;
  case ruina::pres::SceneMode::Explore:
  default:
    renderBottomExplore(sv, famBody);
    break;
  }

  drawDiagOverlay(diag);
}

} // namespace ruina::platform3ds
