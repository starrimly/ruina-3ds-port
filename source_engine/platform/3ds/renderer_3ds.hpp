#pragma once

#include "audio_mixer.hpp"
#include "font_3ds.hpp"
#include "scene_view.hpp"
#include "tex_cache_3ds.hpp"
#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#include <cstddef>
#include <string>

namespace ruina::platform3ds {

struct DiagOverlayInfo {
  bool visible = false;
  const char *modelName = "3DS";
  const char *tier = "Compact";
  AudioDiag audio{};
  size_t texBytes = 0;
  size_t texBudget = 0;
  size_t texCount = 0;
  size_t fontBytes = 0;
  size_t fontBudget = 0;
  size_t fontPages = 0;
  unsigned p50 = 0, p95 = 0, p99 = 0, transition = 0, heap = 0, linear = 0;
  float fps = 60.0f;
};

class Renderer3DS {
  TexCache3DS &tex_;
  Font3DS &font_;
  C2D_TextBuf fallbackBuf_ = nullptr;

  // Text helpers
  void drawFallbackText(float x, float y, float scale, u32 color, const std::string &s);
  void drawTextSmart(float x, float y, float maxW, u32 color, uint8_t fam, uint8_t px,
                     const std::string &utf8, int maxLines = 16, float depth = 0.68f,
                     u32 shadowColor = 0, const u32 *palette20 = nullptr);
  void drawTextCentered(float cx, float y, float maxW, u32 color, uint8_t fam, uint8_t px,
                        const std::string &utf8, float depth = 0.68f, u32 shadowColor = 0);
  void drawTextRight(float rightX, float y, float maxW, u32 color, uint8_t fam, uint8_t px,
                     const std::string &utf8, float depth = 0.68f, u32 shadowColor = 0);
  void drawSpansSmart(float x, float y, float maxW,
                      const std::vector<ruina::pres::ColoredSpan> &spans,
                      const u32 *palette20, u32 defaultColor, u32 shadowColor,
                      uint8_t fam, uint8_t px, int maxLines, float depth);

  // Hand-drawn gamebook primitives
  void drawRectFrame(float x, float y, float w, float h, float t, u32 color, float depth = 0.55f);
  void drawCornerBrackets(float x, float y, float w, float h, float len, u32 color, float depth);
  void drawParchmentPageBg(bool pureMode);
  void drawBookPanel(float x, float y, float w, float h, bool recessed, float depth);
  void drawIndexRow(const ruina::pres::SceneView &sv, const ruina::pres::MenuEntryView &item,
                    int index, ruina::pres::Rect r, uint8_t family, bool centered);
  void drawBookButton(float x, float y, float w, float h, const std::string &label,
                      bool selected, bool enabled, uint8_t fam, uint8_t px, float depth);
  void drawMeterBar(float x, float y, float w, float h, int cur, int maxVal, u32 fillCol,
                    u32 lowCol, float depth);
  void drawHeaderRibbon(const ruina::pres::SceneView &sv, const std::string &title,
                        bool showGold);
  void drawDiagOverlay(const DiagOverlayInfo &diag);

  // Original RM2k world & skin primitives
  void drawTileFromChipset(const TexEntry *cs, uint16_t tileId, uint32_t tick, float x, float y,
                           float scale, float depth, float alpha = 1.f);
  void drawEventLayer(const ruina::pres::SceneView &sv, float origin, uint8_t layer, float depth);
  void drawCharSprite(const std::string &name, int charIdx, uint8_t dir, uint8_t pat,
                      bool translucent, float x, float y, float scale, float depth, int opacity = 255);
  void drawFacePortrait(const ruina::pres::FaceView &face, float x, float y, float size,
                        float depth);
  void drawRuinaWindowSkin(const std::string &sysName, uint8_t bgType, float x, float y, float w,
                           float h, float depth, u32 outPalette20[20], u32 &outTextCol,
                           u32 &outShadowCol, bool &outLightBg);
  void drawPagingArrow(const std::string &sysName, float cx, float y, uint32_t tick,
                       bool lightBg, float depth);
  void drawMapTerrain(const ruina::pres::SceneView &sv, float x, float eye = 0.f);
  void drawUpperTiles(const ruina::pres::SceneView &sv, float x, float depth);
  void drawCompass(float x, float y, float depth);
  void drawRule(int x, int y, int width, float depth);

  // Bottom screen mode renderers
  void renderBottomTitle(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomExplore(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomExpandedMap(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomMessage(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomChoice(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomBattle(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomMenu(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomSaveLoad(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomBacklog(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomNameInput(const ruina::pres::SceneView &sv, uint8_t famBody);
  void renderBottomCredits(const ruina::pres::SceneView &sv, uint8_t famBody);

public:
  Renderer3DS(TexCache3DS &tex, Font3DS &font);
  ~Renderer3DS();

  void clearFallbackBuf();
  void renderTopEye(C3D_RenderTarget *target, const ruina::pres::SceneView &sv, float eyeSign);
  void renderBottomHandbook(C3D_RenderTarget *target, const ruina::pres::SceneView &sv,
                            const DiagOverlayInfo &diag);
};

} // namespace ruina::platform3ds
