#pragma once
#include "scene_view.hpp"
#include <cstdint>
#include <deque>
#include <vector>

namespace ruina::pres {

namespace btn {
constexpr uint32_t kA = 1u << 0;
constexpr uint32_t kB = 1u << 1;
constexpr uint32_t kX = 1u << 2;
constexpr uint32_t kY = 1u << 3;
constexpr uint32_t kL = 1u << 4;
constexpr uint32_t kR = 1u << 5;
constexpr uint32_t kStart = 1u << 6;
constexpr uint32_t kSelect = 1u << 7;
constexpr uint32_t kUp = 1u << 8;
constexpr uint32_t kDown = 1u << 9;
constexpr uint32_t kLeft = 1u << 10;
constexpr uint32_t kRight = 1u << 11;
} // namespace btn

enum class TouchPhase : uint8_t { None = 0, Down = 1, Hold = 2, Up = 3 };

struct InputFrame {
  U tick = 0;
  uint32_t pressed = 0;
  uint32_t held = 0;
  TouchPhase touchPhase = TouchPhase::None;
  int tx = -1, ty = -1;
  float slider3d = 0.0f;
  U layoutId = 0;
};

enum class IntentKind : uint8_t {
  None = 0,
  CycleLanguage = 1,
  VmStep = 2,
  OpenMainMenu = 3,
  OpenSubMenu = 4,
  OpenBacklog = 5,
  OpenHandbookTab = 6,
  ToggleExpandMap = 7,
  EnterAnnotation = 8,
  ExitAnnotation = 9,
  TogglePureMode = 10,
  CycleFontSize = 11,
  CycleFontFamily = 12,
  CycleStereoTier = 13,
  MenuNavigate = 14,
  MenuConfirm = 15,
  MenuCancel = 16,
  BacklogScroll = 17,
  BacklogClose = 18,
  BattlePreviewCommand = 19,
  BattlePreviewTarget = 20,
  BattleCommit = 21,
  BattleCancelTarget = 22,
  AnnotationSetTool = 23,
  AnnotationUndo = 24,
  AnnotationEraseAt = 25,
  NameInputAction = 26,
  BattleNavigate = 27,
  SaveTab = 28,
  ToggleInk = 29,
  ToggleReport = 30,
};

struct Intent {
  U sessionGen = 1;
  U waitToken = 0;
  IntentKind kind = IntentKind::None;
  int dir = -1;        // 0 down, 1 left, 2 right, 3 up
  bool confirm = false;
  bool cancel = false;
  int choice = -1;
  int target = -1;
  int skill = 0;
  int key = 0;
  int value = -1;
  bool fastSkip = false;
};

class InputRouter {
  bool requireTouchRelease_ = false;
  bool touchOriginValid_ = false;
  bool scrolling_ = false;
  SceneMode repeatMode_ = SceneMode::Title;
  int repeatDir_ = -1;
  unsigned repeatDelay_ = 0;
  U repeatMapInstance_ = 0;
  Press press_{};
  SceneMode originMode_{};
  U originSession_ = 0, originToken_ = 0, originLayout_ = 0;
  int touchDownX_ = -1, touchDownY_ = -1;
  VisibleWorldRect touchDownBounds_{};
  int lastHeldX_ = -1, lastHeldY_ = -1;

  // Map touch path state
  bool hasPendingTile_ = false;
  U pendingMapId_ = 0;
  U pendingMapInstance_ = 0;
  int pendingTileX_ = -1, pendingTileY_ = -1;
  std::deque<int> queuedDirs_;

  // Battle multi-step selection state
  int commandFocus_ = 0; // 0 Attack, 1 Skill, 2 Guard, 3 Escape, 4 Item
  bool selectingSkill_ = false;
  bool selectingItem_ = false;
  int skillItemFocus_ = 0;
  int selectedSkillOrItemId_ = 0;
  bool selectingTarget_ = false, targetingParty_ = false;
  int previewId_ = -1;
  int pendingAction_ = 0; // core battle action: 0 Attack, 1 Guard, 2 Escape, 3 Skill, 4 Item
  int previewTarget_ = -1;
  bool finalBlockedStep_ = false;
  int armedCommand_ = -1, armedRow_ = -1;
  int armedEnemy_ = -1;

  // Annotation active drag points
  std::vector<WorldPoint> activeStrokePts_;

  bool computePath(const VM &vm, int targetX, int targetY);
  std::vector<int> activeActorBattleSkills(const VM &vm) const;
  std::vector<int> battleItems(const VM &vm) const;

public:
  const std::vector<WorldPoint> &strokePreview() const { return activeStrokePts_; }
  bool drawingStroke() const { return touchOriginValid_ && !activeStrokePts_.empty(); }
  bool languageRelease(const InputFrame &f) const {
    return f.touchPhase == TouchPhase::Up && pressed().is(Control::Language) &&
           press_.bounds.contains(f.tx >= 0 ? f.tx : lastHeldX_, f.ty >= 0 ? f.ty : lastHeldY_);
  }
  Press pressed() const { return touchOriginValid_ && !scrolling_ ? press_ : Press{}; }
  void notifyResume() {
    repeatDir_ = -1;
    armedEnemy_ = -1;
    requireTouchRelease_ = true;
    touchOriginValid_ = false;
    queuedDirs_.clear();
    hasPendingTile_ = false;
    activeStrokePts_.clear();
  }

  void clearMapQueue() {
    queuedDirs_.clear();
    hasPendingTile_ = false;
  }

  void resetBattleSelection() {
    armedCommand_ = armedRow_ = -1;
    commandFocus_ = 0;
    selectingSkill_ = false;
    selectingItem_ = false;
    skillItemFocus_ = 0;
    selectedSkillOrItemId_ = 0;
    selectingTarget_ = targetingParty_ = false;
    previewId_ = -1;
    pendingAction_ = 0;
    previewTarget_ = -1;
    armedEnemy_ = -1;
  }

  int battleCommandFocus() const { return commandFocus_; }
  bool isSelectingBattleSkill() const { return selectingSkill_; }
  bool isSelectingBattleItem() const { return selectingItem_; }
  int battleSkillItemFocus() const { return skillItemFocus_; }
  bool isSelectingBattleTarget() const { return selectingTarget_; }
  bool targetingParty() const { return targetingParty_; }
  int selectedBattleId() const { return selectedSkillOrItemId_; }
  int pendingBattleAction() const { return pendingAction_; }
  int previewBattleTarget() const { return previewTarget_; }
  std::pair<int, int> mapTarget() const {
    return hasPendingTile_ ? std::make_pair(pendingTileX_, pendingTileY_) : std::make_pair(-1, -1);
  }
  bool hasQueuedMapSteps() const { return !queuedDirs_.empty(); }

  // Produce at most one authoritative Intent per frame.
  Intent route(const InputFrame &rawFrame, const VM &vm, SceneMode mode,
               U sessionGen, bool mapExpanded, bool annotationWriting,
               PenTool annotationTool, bool messageRevealed,
               std::vector<WorldPoint> *outFinishedStroke = nullptr,
               const MenuView *menu = nullptr, const SceneView *displayed = nullptr);
};

} // namespace ruina::pres
