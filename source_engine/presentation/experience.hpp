#pragma once
#include "bilingual.hpp"
#include "message.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ruina::pres {

struct HardwareCaps {
  bool isNew3DS = false;
  bool supportsWide = false;
  bool supportsStereo3D = false;
  bool hasZlZr = false;
  std::string modelName = "PC";
};

enum class FontFamily : uint8_t { Sans = 0, Mincho = 1 };

enum class StereoTier : uint8_t { Off = 0, Soft = 1, Standard = 2, Deep = 3 };

enum class TopScreen : uint8_t { Auto = 0, Wide = 1, Standard = 2 };

struct UserPreferences {
  Language language = Language::Zh;
  FontFamily fontFamily = FontFamily::Sans;
  uint8_t fontSize = 14; // 12, 14, 16
  StereoTier stereoTier = StereoTier::Standard;
  bool pureMode = false;
  TopScreen screen = TopScreen::Auto;
  TopScreen displayMode(const HardwareCaps &caps) const {
    if (screen == TopScreen::Wide && caps.supportsWide)
      return TopScreen::Wide;
    if (screen == TopScreen::Auto && caps.supportsStereo3D)
      return TopScreen::Auto;
    return TopScreen::Standard;
  }
  void cycleScreen(const HardwareCaps &caps, int dir = 1) {
    for (int i = 0; i < 3; ++i) {
      screen = TopScreen((int(screen) + (dir < 0 ? 2 : 1)) % 3);
      if (displayMode(caps) == screen)
        return;
    }
  }

  void setFontSize(uint8_t sz);
  std::string serialize() const;
  static bool deserialize(Bytes data, UserPreferences &out);
};

struct LayoutLine {
  std::string text;
  size_t widthPx = 0;
};

struct BilingualPage {
  std::vector<LayoutLine> jaLines;
  std::vector<LayoutLine> zhLines;
};

class TextLayout {
public:
  static size_t codepointWidthPx(const std::string &cp, uint8_t fontSize,
                                 FontFamily family);
  static size_t measureWidthPx(const std::string &utf8, uint8_t fontSize,
                               FontFamily family);
  static std::vector<LayoutLine> wrapLines(const std::string &utf8,
                                           size_t maxWidthPx, uint8_t fontSize,
                                           FontFamily family);
  static std::vector<BilingualPage> paginateBilingual(const std::string &ja,
                                                      const std::string &zh,
                                                      size_t maxWidthPx,
                                                      size_t maxLinesPerPage,
                                                      uint8_t fontSize,
                                                      FontFamily family);
};

struct StereoOffsets {
  bool stereoActive = false;
  float sliderFiltered = 0.0f;
  float backgroundTotal = 0.0f;
  float mapPaperTotal = 0.0f;
  float characterEnemyTotal = 0.0f;
  float foregroundWeatherTotal = 0.0f;
  float uiTextTotal = 0.0f; // Must always be 0.0f

  // Bottom screen, text, and map hit positions always use the central view.
  float enemyPlane(float feetY) const;
  int panoramaColumn(int start, int width, bool wraps, float eye) const;
  float leftEye(float total) const { return stereoActive ? -0.5f * total : 0.0f; }
  float rightEye(float total) const { return stereoActive ? 0.5f * total : 0.0f; }
};

class StereoController {
  bool active_ = false;
  float filtered_ = 0.f, readingMix_ = 0.f;
  static constexpr float kEnterThreshold = 0.06f;
  static constexpr float kExitThreshold = 0.03f;

public:
  void reset() { active_ = false; filtered_ = readingMix_ = 0.f; }
  StereoOffsets compute(const UserPreferences &prefs, const HardwareCaps &caps,
                        float rawSlider, bool reading = false);
  bool isStereoActive() const { return active_; }
};

enum class TabCategory : uint8_t {
  MainMenu = 0,
  Inventory = 1,
  Skills = 2,
  Equip = 3,
  Party = 4,
  SaveLoad = 5,
  Gallery = 6,
  Settings = 7,
};

struct TabState {
  int tabIndex = 0;
  int scrollAnchor = 0;
  int focusId = 0;
  bool pendingConfirm = false; // Must NEVER be restored automatically
};

class TabMemory {
  std::map<std::pair<U, uint8_t>, TabState> states_;

public:
  void save(U generation, TabCategory cat, int tabIndex, int scrollAnchor,
            int focusId);
  // Restores tab/anchor/focus, validating against currently available IDs.
  // Never restores destructive/payment confirmation flags.
  TabState restore(U generation, TabCategory cat,
                   const std::vector<int> &validFocusIds, int maxTabs) const;
  friend class AnnotationStore;
  void advanceGeneration(U previous, U next);
  void rollbackAbove(U generation);
  void clear() { states_.clear(); }
};

struct WorldPoint {
  int16_t wx = 0; // world pixel/subtile coordinates (tile * 16 + sub)
  int16_t wy = 0;
};

enum class PenTool : uint8_t { Line = 0, Circle = 1, Eraser = 2, Doubt, Danger, Clue, Cleared, Key };
inline const char *stampLabel(PenTool tool) {
  constexpr const char *labels[] = {"?", "!", "★", "×", "钥"};
  return tool >= PenTool::Doubt && tool <= PenTool::Key ? labels[int(tool) - 3] : "";
}

struct AnnotationStroke {
  U mapId = 0;
  U mapInstanceId = 0;
  U saveGeneration = 0;
  PenTool tool = PenTool::Line;
  std::string label; // Optional short tag (e.g. "Key", "Trap")
  std::vector<WorldPoint> points;
};

struct VisibleWorldRect {
  int minWx = 0, minWy = 0;
  int maxWx = 0, maxWy = 0;
};

enum class SidecarStatus : uint8_t {
  Ok = 0,
  NotFound = 1,
  Corrupt = 2,
  GenerationMismatch = 3,
  IoError = 4,
};

struct AnnotationFiles {
  virtual std::string readSidecar(U slot, U generation) = 0;
  virtual bool writeSidecar(U slot, U generation, Bytes data) = 0;
  virtual std::string readGallery() { return {}; }
  virtual bool writeGallery(Bytes) { return false; }
  virtual ~AnnotationFiles() = default;
};

class AnnotationStore {
  std::vector<AnnotationStroke> strokes_;
  struct Erased {
    size_t index, remaining;
    unsigned gesture;
    AnnotationStroke stroke;
  };
  std::vector<Erased> erased_;
  unsigned gesture_ = 0;
  bool writingMode_ = false;
  PenTool activeTool_ = PenTool::Line;
  int16_t cursorWx_ = 0, cursorWy_ = 0;
  bool keyPenDown_ = false;

public:
  bool isWritingMode() const { return writingMode_; }
  void setWritingMode(bool on);
  PenTool tool() const { return activeTool_; }
  void setTool(PenTool t) { activeTool_ = t; liftPen(); }
  void liftPen() { keyPenDown_ = false; ++gesture_; }
  std::pair<int16_t, int16_t> keyCursor() const { return {cursorWx_, cursorWy_}; }
  void setKeyCursor(int16_t wx, int16_t wy, const VisibleWorldRect &seenBounds);
  void moveKeyCursor(int dx, int dy, bool penHeld, U mapId, U mapInstanceId,
                     U generation, const VisibleWorldRect &seenBounds);

  static std::vector<WorldPoint> circlePath(WorldPoint center, WorldPoint edge,
                                            const VisibleWorldRect &seenBounds);
  // Add stroke strictly clipped to seenBounds; ignores snap/points outside visible bounds.
  bool addStroke(U mapId, U mapInstanceId, U saveGeneration, PenTool tool,
                 const std::vector<WorldPoint> &rawPoints,
                 const VisibleWorldRect &seenBounds,
                 const std::string &shortLabel = {});
  bool eraseNear(U mapId, U mapInstanceId, U saveGeneration, WorldPoint pt,
                 int radiusPx);
  bool undo(U mapId, U mapInstanceId, U saveGeneration);
  void rollbackAboveGeneration(U generation);
  void clear() {
    strokes_.clear();
    erased_.clear();
  }

  std::vector<AnnotationStroke> strokesFor(U mapId, U mapInstanceId,
                                           U saveGeneration) const;
  size_t totalStrokes() const { return strokes_.size(); }

  void advanceGeneration(U previous, U next);
  std::string serializeSidecar(U slot, U generation, U activeInstance = 0,
                               U savedAt = 0, const TabMemory *tabs = nullptr) const;
  static U savedTime(Bytes prefix, U slot, U generation);
  SidecarStatus loadSidecar(Bytes data, U expectedSlot, U expectedGeneration,
                            U loadedMap = 0, U loadedInstance = 0, TabMemory *tabs = nullptr);
};

} // namespace ruina::pres
