#pragma once
#include "experience.hpp"
#include "vm.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ruina::media { struct Clip; }

namespace ruina::pres {

// Borrowed pointers refer to immutable data compiled in scene_view.cpp.
const media::Clip *actionClip(const VM &vm, const BattleLogEvent &event);

enum class SceneMode : uint8_t {
  Title = 0,
  Explore = 1,
  MapExpanded = 2,
  MapAnnotate = 3,
  Message = 4,
  Choice = 5,
  Battle = 6,
  Shop = 7,
  Menu = 8,
  Backlog = 9,
  Gallery = 10,
  SaveLoad = 11,
  Error = 12,
  NameInput = 13,
  Credits = 14,
  Number = 15,
};

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(int px, int py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
  }
};

struct ViewportTransform {
  static constexpr int kTopWidth = 400;
  static constexpr int kTopHeight = 240;
  static constexpr int kTopGameX = 40;
  static constexpr int kTopGameW = 320;
  static constexpr int kTopGameH = 240;

  static constexpr int kBottomWidth = 320;
  static constexpr int kBottomHeight = 240;

  static constexpr Rect kHeaderRect{8, 8, 304, 24};
  static constexpr Rect kPartyQueueRect{12, 32, 296, 84};
  static constexpr Rect kGuide{12, 116, 206, 28};
  static constexpr Rect kInfoBarRect{12, 116, 296, 28};
  static constexpr Rect kLastBattle{8, 207, 142, 29};
  static constexpr Rect kFooterRect{154, 207, 158, 29};
  static constexpr Rect kFullFooter{8, 207, 304, 29};
  static constexpr Rect kViewParty{218, 116, 90, 28};
  static constexpr Rect kFullMapRect{0, 0, 320, 240};
  static constexpr Rect stampRect(int i) { return {8 + 38 * i, 6, 34, 28}; }
  static int stampAt(int x, int y) {
    for (int i = 0; i < 5; ++i)
      if (stampRect(i).contains(x, y))
        return i;
    return -1;
  }
  static constexpr Rect kDoneButtonRect{248, 206, 64, 28};
  static constexpr Rect kAnnToolLineRect{8, 206, 44, 28};
  static constexpr Rect kAnnToolCircleRect{56, 206, 44, 28};
  static constexpr Rect kAnnToolEraserRect{104, 206, 44, 28};
  static constexpr Rect kAnnHideRect{200, 206, 44, 28};
  static constexpr Rect kAnnUndoRect{152, 206, 44, 28};

  // Top row: items, skills, equipment. Bottom row: map, history, archive.
  static constexpr Rect handbookEntryRect(int index) {
    if (index >= 6) return {12 + (index-6)*100,211,96,28};
    int column = index == 4 ? 2 : index == 5 ? 1 : index % 3;
    return {12 + column * 100, 144 + (index / 3) * 33, 96, 32};
  }

  // Park the pen away from the cursor. The first cave event is at (16,13).
  static Rect penRect(const VM &vm);

  static constexpr Rect kAdvance{12, 34, 296, 112};
  static constexpr Rect kNext{146, 148, 162, 56};
  static constexpr Rect kChoiceHistory{236, 210, 76, 28};
  static constexpr Rect kHistory{12, 148, 133, 56};
  static constexpr Rect kCharset{10, 206, 108, 28};
  static Rect nameCell(int i) { return {15 + (i % 10) * 29, 71 + (i / 10) * 27, 29, 27}; }
  static constexpr Rect kLanguageRect{266, 4, 48, 28};
  static constexpr Rect kBattleBack{240, 3, 72, 28};
  static constexpr Rect kSaveCancel{8, 202, 82, 30};
  static constexpr Rect kSaveAccept{174, 202, 138, 30};
  static constexpr Rect kNumberAccept{75, 165, 170, 38};
  static Rect numberCell(int digit, int count, int row) {
    return {160 + (count - 2 * digit - 2) * 23, 42 + 56 * row, 46, 56};
  }
  static constexpr Rect kMenuSwitch{12, 32, 170, 20};
  static constexpr Rect kMenuBack{184, 32, 64, 20};
  static constexpr Rect kShopMinus{12,195,35,36}, kShopPlus{48,195,35,36};
  static constexpr Rect kShopAccept{84,195,130,36};
  static constexpr Rect kShopCancel{215,195,93,36};
  static constexpr int kMenuRows = 5;
  static constexpr int kBattleRows = 3;
  static constexpr int reportTop(int height) { return 228 - 3 * height; }
  static constexpr int nameTop = 33, spellingTop = 55;
  static constexpr auto portCredit = "Nintendo 3DS  二画面移植 / 双屏移植";
  static constexpr auto featureCredit = "対訳 / 对照    地図メモ / 地图批注";
  static constexpr int dialoguePadding = 29;
  static int listStart(int focus, int count, int rows, int anchor = -1) {
    if (anchor >= 0 && anchor <= focus && focus - anchor < rows)
      return std::min(anchor, std::max(0, count - rows));
    int start = focus - rows / 2;
    if (start + rows > count)
      start = count - rows;
    return start > 0 ? start : 0;
  }
  static Rect titleRect(int i) { return {16, 32 + i * 28, 288, 28}; }
  // RM2k exposes up to four answers. The cancel branch has no row.
  static std::string portraitSheet(const VM &vm);
  static constexpr Rect choiceRect(int i, int count = 4, bool faces = false) {
    if (faces)
      return {16 + 73 * i, 68, 69, 104};
    int step = count <= 2 ? 54 : count == 3 ? 49 : 42;
    return {14, 124 - count * step / 2 + i * step, 292, step - 1};
  }
  static Rect menuItemRect(int i) { return {12, 52 + i * 28, 296, 28}; }
  static Rect saveTabRect(int i) { return {8 + i * 128, 5, 124, 28}; }
  static Rect saveSlotRect(int i) {
    return {8 + (i % 2) * 154, 38 + (i / 2) * 48, 150, 44};
  }
  static Rect battleCommandRect(int i) {
    if (i == 4)
      return {88, 140, 144, 30};
    return {12 + (i % 2) * 150, 74 + (i / 2) * 33, 146, 30};
  }
  static Rect battleAllyRect(int i) { return {12, 72 + i * 28, 296, 28}; }
  static constexpr int battleColumns(int count) { return count > 6 ? 3 : 2; }
  static Rect battleEnemyRect(int i, int count) {
    if (count == 1)
      return {51, 106, 218, 42};
    // Up to ten individual enemy slots in the original troop database.
    if (battleColumns(count) == 3)
      return {12 + (i % 3) * 100, 72 + (i / 3) * 28, 96, 28};
    return {12 + (i % 2) * 150, 77 + (i / 2) * 36, 146, 32};
  }
  static Rect battleListRect(int i) { return {12, 74 + i * 32, 296, 32}; }

  static VisibleWorldRect computeSeenBounds(U mapW, U mapH, U playerX,
                                            U playerY);
  static VisibleWorldRect mapBounds(const VM &vm, bool walking = true);
  static bool bottomTouchToWorldTile(int tx, int ty, const VisibleWorldRect &seen,
                                     int &outTileX, int &outTileY);
};

struct ChoiceView {
  int id = 0;
  std::string label;
  std::string labelJa;
  std::string labelZh;
  uint8_t colorIndex = 0;
  bool enabled = true;
  bool selected = false;
};

struct PartyMemberView {
  int actorId = 0;
  std::string name;
  std::string title;
  std::string faceName;
  int faceIndex = 0;
  int level = 1;
  int exp = 0;
  int hp = 0, maxHp = 1;
  int sp = 0, maxSp = 1;
  std::vector<std::string> stateNames;
  // Filled only for built-in bilingual names, never split a player-entered name.
  std::string shortName;
  template<class Font>
  std::string displayName(const Font &font, uint8_t family, uint8_t px, int width) const {
    if (shortName.empty() || font.measureWidth(family, px, name) <= width)
      return font.fitLine(family, px, name, width);
    return font.fitLine(family, px, shortName, width);
  }
};

struct MenuEntryView {
  int id = 0;
  std::string label;
  std::string disabledReason;
  bool enabled = true;
  bool selected = false;
  std::string suffix{};
};

struct BattleEnemyView {
  int index = 0;
  U enemyId = 0;
  std::string label; // Distinguishes duplicates with stable slot index
  std::string battlerName;
  int screenX = 0, screenY = 0;
  int32_t hue = 0;
  int hp = 0, maxHp = 1;
  bool present = false;
  bool previewed = false;
  bool hitFlash = false;
};

struct EventSpriteView {
  enum class Marker { None, Dot, Alert };
  Marker marker = Marker::None;
  int markerX = 0, markerY = 0;
  bool cycle = false;
  uint8_t frame(U tick) const {
    static constexpr uint8_t frames[] = {1, 2, 1, 0};
    return cycle ? frames[(tick / 12) % 4] : pattern;
  }
  int offsetX = 0, offsetY = 0, opacity = 255;
  U id = 0;
  int x = 0, y = 0;
  uint8_t layer = 0;
  uint8_t dir = 2;
  uint8_t pattern = 1;
  bool translucent = false;
  int32_t charIndex = 0;
  std::string charName;

  // RM2k uses the upper chipset when no character sheet is selected.
  // Slot zero is the transparent tile, not an investigation target.
  uint16_t tileId() const {
    return charName.empty() && charIndex > 0 && charIndex < 144
               ? uint16_t(10000 + charIndex) : 0;
  }
};

struct PictureView {
  int id = 0;
  std::string name;
  int x = 160, y = 120;
  int magnify = 100;
  int topTrans = 0;
  bool useAlpha = true;
  int toneR = 100, toneG = 100, toneB = 100, toneS = 100;
  bool scrollWithMap = false;
};

struct FaceView {
  std::string name;
  int index = 0;
  bool rightSide = false;
  bool flip = false;
};

struct SeCue {
  std::string name;
  int volume = 100;
  int tempo = 100;
  int balance = 50;
};

enum class ReportTone { Neutral, Harm, Recovery };

// Starts and limits are computed with the currently loaded font on the device.
// Keep page turning independent of the text log and its reveal boundary.
struct HistoryPage {
  int index = 0, count = 1, first = 0, rows = 1;
  static HistoryPage at(int lines, int height, int turn) {
    const int limit = height > 0 ? height : 1;
    const int count = lines > 0 ? 1 + (lines - 1) / limit : 1;
    const int index = (turn % count + count) % count;
    const int left = lines - index * limit;
    return {index, count, index * limit, left < limit ? left : limit};
  }
};

struct BattlePlayback {
  bool active = false;
  int age = 0, duration = 0;
  const media::Clip *clip = nullptr;
  int clipFrame = -1, impact = 0;
  using Stroke = BattleLogEvent::Stroke;
  Stroke stroke = Stroke::Normal;
  bool guarded = false, weakness = false, missed = false;
  int lead = 0, hold = 0;
  int pauseTicks() const {
    if (missed || terminal || number.empty() || tone == ReportTone::Recovery) return 0;
    return guarded ? 1 : critical ? 3 : weakness || stroke == Stroke::Heavy ? 2 : 0;
  }
  int recoil() const {
    const int phase = 8 - pulse();
    if (phase >= 8 || tone == ReportTone::Recovery) return 0;
    static constexpr int dodge[] = {2, 5, 7, 7, 5, 3, 1, 0};
    static constexpr int tap[] = {2, 1, -1, 0, 0, 0, 0, 0};
    static constexpr int strike[] = {3, 2, 1, -1, -1, 0, 0, 0};
    static constexpr int crush[] = {5, 5, 3, 1, -2, -1, 0, 0};
    if (missed) return dodge[phase];
    if (guarded) return phase < 2 ? 1 : 0;
    if (critical || weakness || stroke == Stroke::Heavy) return crush[phase];
    return stroke == Stroke::Swift ? tap[phase] : strike[phase];
  }
  bool impacted = false;
  int attacker = -1, target = -1; // enemy slots, never database numbers
  int partyTarget = 0;
  std::array<int, 4> previousHp{}, previousSp{};
  int pulse() const {
    if (!active || !impacted || terminal || age < impact) return 0;
    return age - impact < 8 ? 8 - (age - impact) : 0;
  }
  bool critical = false, defeated = false, terminal = false;
  ReportTone tone = ReportTone::Neutral;
  std::string line, number;
};

struct BattleView {
  BattlePlayback playback;
  bool active = false;
  int round = 0;
  size_t activeActorIdx = 0;
  std::array<int, 4> activeStats{};
  int attackCost = 0;
  bool canAttack = true, attackAll = false;
  int commandFocus = 0;
  bool selectingTarget = false, targetingParty = false;
  bool hasSkills = false, hasItems = false;
  std::vector<bool> partyTargets;
  std::string actionName, actionDetail;
  bool selectingSkill = false;
  bool selectingItem = false;
  int pendingAction = 0; // 0 Attack, 1 Guard, 2 Escape, 3 Skill, 4 Item
  int previewTarget = -1;
  int skillItemFocus = 0;
  bool canEscape = true;
  int activeAnimId = 0;
  int activeAnimTarget = -1;
  std::string backdropName;
  std::vector<BattleEnemyView> enemies;
  std::vector<MenuEntryView> skillItems;
  std::array<ReportTone, 3> reportTones{};
  std::vector<std::string> recentReports; // up to 3 lines
};

struct ArchiveEntryView {
  std::string place;
  std::string duration;
  bool damaged = false;
};

struct MenuView {
  int scrollAnchor = -1;
  bool open = false;
  TabCategory category = TabCategory::MainMenu;
  int tabIndex = 0;
  int focusIndex = 0;
  bool awaitingConfirm = false;
  bool loadOnly = false, saveOnly = false;
  std::array<ArchiveEntryView, 6> archive{};
  bool hasGearStats = false;
  std::array<int, 4> gearStats{}, gearDelta{};
  std::string header;
  std::string detail;
  std::string confirmPrompt;
  std::string previewPicture;
  std::string switchHint;
  std::vector<MenuEntryView> items;
};

struct NameInputView {
  bool active = false;
  int actorId = 0;
  std::string currentName;
  std::string prompt;
  int cursorRow = 0;
  int cursorCol = 0;
  int charsetPage = 0, charsetCount = 5;
  int bytesRemaining = 0;
  bool pinyin = false;
  std::string spelling, completion;
  int candidatePage = 0, candidateCount = 0;
  std::vector<std::string> gridChars;
};

enum class Control { None, Party, Pen, Language, Row, Tab, Back, Accept, Command, Enemy, Ally, BattleRow, Choice, Entry, Letter, Charset, Advance, History };
struct Press {
  Control control = Control::None;
  int index = 0;
  Rect bounds{};
  bool is(Control c, int i = 0) const { return control == c && index == i; }
};

struct SceneView {
  Press pressed;
  bool titleBackdrop = false;
  U tick = 0, animationTick = 0;
  U sessionGen = 1;
  U waitToken = 0;
  SceneMode mode = SceneMode::Explore;
  Language language = Language::Zh;
  FontFamily fontFamily = FontFamily::Sans;
  uint8_t fontSize = 14;
  StereoTier stereoTier = StereoTier::Standard;
  bool pureMode = false;
  bool overlayPaused = false;
  bool mapExpanded = false;
  bool exploring = false;
  bool canCancelChoice = false;
  bool canInvestigate = false;
  bool shiftMenu = false, shiftEnabled = false;
  int supplies = 0, skills = 0;
  int numberValue = 0, numberCursor = 0, numberDigits = 0;
  Rect penRect{};
  std::pair<int, int> mapTarget{-1, -1};
  bool annotationWriting = false;
  PenTool annotationTool = PenTool::Line;

  U mapId = 0;
  U mapInstanceId = 1;
  U mapWidth = 0, mapHeight = 0;
  std::string mapName;
  std::string chapterName;
  U playerX = 0, playerY = 0;
  int playerDir = 2;
  int playerOffsetX = 0, playerOffsetY = 0, playerPattern = 1;
  bool playerVisible = true;
  int gold = 0;
  int ttexp = 0;
  int ttexpPct = 0, ttexpGoal = 0;
  int spRemaining = 0;
  int dayCount = 0;
  bool canMenu = true;
  bool canSave = true;
  VisibleWorldRect seenBounds{};
  std::vector<VisibleEventInfo> visibleEvents;

  // Visual & audio snapshot for 3DS hardware rendering (populated cleanly from boot.bin/VM state)
  std::string titleGraphicName, gameoverGraphicName, systemSkinName;
  std::string chipsetName, parallaxName;
  bool parallaxLoopX = false, parallaxLoopY = false, parallaxAutoX = false, parallaxAutoY = false;
  int8_t parallaxSx = 0, parallaxSy = 0;
  int visibleTileX0 = 0, visibleTileY0 = 0, visibleCols = 0, visibleRows = 0;
  std::vector<uint16_t> visibleLowerTiles, visibleUpperTiles;
  std::string playerCharset;
  int playerCharIndex = 0;
  std::vector<EventSpriteView> eventSprites;
  std::vector<PictureView> activePictures;
  FaceView activeFace;
  int screenToneR = 100, screenToneG = 100, screenToneB = 100, screenToneS = 100;
  bool screenFaded = false, gameOver = false;
  int fade = 0, fadeType = 0;
  int effectId = 0, effectFrame = 0, effectTarget = 0;
  bool effectGlobal = false;
  uint8_t flashR = 0, flashG = 0, flashB = 0, flashAlpha = 0;
  int shakeOffsetX = 0;
  int weatherType = 0, weatherStrength = 0;
  std::string bgmName;
  // One-shot script edges. Negative means no stop, zero means stop now.
  int bgmFadeOutMs = -1;
  bool bgmRemember = false, bgmRecall = false, bgmBattleLayer = false;
  bool bgmPlayEvent = false;
  int bgmVolume = 100, bgmTempo = 100, bgmBalance = 50, bgmFadeMs = 0;
  std::vector<SeCue> seCues;

  StereoOffsets stereo;

  bool hasMessage = false;
  uint8_t messageBgType = 0;    // 10120: 0=normal window skin, 1=transparent
  uint8_t messagePosition = 2;  // 10120: 0=top, 1=middle, 2=bottom
  std::string speaker;
  std::string messageVisibleText;
  std::string messageJaText;
  std::string messageZhText;
  std::vector<ColoredSpan> messageSpans;
  std::vector<ColoredSpan> messageJaSpans;
  std::vector<ColoredSpan> messageZhSpans;
  int dialoguePage = 0;
  bool messageFullyRevealed = false;
  bool messageWaitingKey = false;
  bool showGoldWindow = false;
  TranslationStatus messageStatus = TranslationStatus::Missing;
  int choiceFocus = 0;
  bool guideOpen = false, inkHidden = false;
  bool lastBattleAvailable = false, previousBattle = false;
  std::string portraitSheet, previousText;
  std::vector<ChoiceView> choices;

  std::vector<PartyMemberView> party;
  BattleView battle;
  MenuView menu;
  NameInputView nameInput;
  int backlogScroll = 0, historyCount = 0, backlogPage = 0;
  int focusAge = 0, appliedTicks = 0, arrivalTicks = 0;
  U bindingTick = 0;
  std::vector<std::string> backlogLines;
  std::vector<AnnotationStroke> annotations;
  std::pair<int16_t, int16_t> keyPenCursor{0, 0};

  std::string statusBanner;
  std::string errorCode;
};

// Localize and clean Ruina MapInfo name (strips leading 2 digits and hides cutscene/internal maps).
std::string resolveMapDisplayName(const VM &vm, const BilingualStore &store,
                                  U mapId, Language lang);

void sceneMusic(SceneView &,const VM &,SceneMode,bool);
Effect resultMusic(const VM &vm, bool gameOver);
SceneView buildSceneView(const VM &vm, const BilingualStore &store,
                         const UserPreferences &prefs,
                         const StereoOffsets &stereo, SceneMode mode,
                         U sessionGen, const MessageInstance *activeMsg,
                         int choiceFocus, const BattleView &battleView,
                         const MenuView &menuView, const NameInputView &nameInput,
                         const ReadLog &readLog, int backlogScroll,
                         const AnnotationStore &annotations, bool mapExpanded,
                         const std::string &statusBanner,
                         const std::string &errorCode);

} // namespace ruina::pres
