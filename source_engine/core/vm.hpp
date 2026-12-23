#pragma once
#include "archive.hpp"
#include <deque>
#include <memory>
#include <set>

namespace ruina {
struct Frame {
  U id, pc;
};
struct ParallelSlot {
  U key = 0; // common event id or map event id
  // A one-frame key edge may precede this interpreter's next poll.
  int bufferedKey = 0;
  U keyToken = 0, keyTick = 0;
  U pageId = 0;
  U waitFrames = 0;
  U stepsTotal = 0;
  U noProgressTicks = 0;
  bool isCommon = false;
  bool active = false;
  std::vector<Frame> frames;
};
struct VisibleEventInfo {
  U id = 0;
  int x = 0, y = 0;
  U trigger = 0, layer = 0, pageId = 0;
  bool actionable = false;
  U visualRow = 0; // 1-based grid row; pageId is the script ID and can be zero.
};
struct EventPageVisual {
  U eventId = 0, pageId = 0;
  uint8_t dir = 2, pattern = 1, animation = 0;
  bool translucent = false;
  int32_t charIndex = 0;
  std::string charName;
};
struct MapVisualInfo {
  U chipsetId = 0;
  bool parallaxFlag = false, loopX = false, loopY = false, autoX = false, autoY = false;
  int8_t sx = 0, sy = 0;
  std::string chipsetName, parallaxName, bgmName, backdropName;
  std::vector<EventPageVisual> pageVisuals;
};
struct ActorVisualInfo {
  int actorId = 0;
  U charIndex = 0, faceIndex = 0;
  std::string charName, faceName;
};
struct EnemyVisualInfo {
  U enemyId = 0;
  int32_t hue = 0;
  std::string battlerName, name;
};
struct SystemVisualInfo {
  std::string titleName, gameoverName, systemName, battletestBg, titleMusic, battleMusic;
};
struct BattleLogEvent {
  enum class Kind : uint8_t {
    ActorAttack = 0,
    ActorSkill = 1,
    ActorItem = 2,
    ActorGuard = 3,
    EnemyAttack = 4,
    EnemySkill = 5,
    EscapeSuccess = 6,
    EscapeFail = 7,
    Victory = 8,
    Defeat = 9,
    ActorFriendlyFire = 10,
    EnemyFriendlyFire = 11,
    StateDamage = 12,
  };
  Kind kind = Kind::ActorAttack;
  int actorId = 0;
  int foeIndex = -1;
  U enemyId = 0;
  int skillOrItemId = 0;
  int value = 0;
  int extra = 0;
  bool defeated = false;
  bool missed = false;
  bool critical = false;
  // Presentation only. The interpreter still commits a complete round atomically.
  int allyTarget = 0; // positive actor ID, -1 for the entire party
  int healedFoe = -1;
  // For the display only. Capture the actual capped gains, costs and revivals
  // at this action, before later combatants change the same resources.
  struct Vitals { int actor = 0, hp = 0, mp = 0; };
  std::array<Vitals, 4> partyAfter{};
  // Evidence from the action itself. Do not infer resistances from damage.
  enum class Stroke : uint8_t { Normal, Swift, Heavy, Spell };
  Stroke stroke = Stroke::Normal;
  bool guarded = false, weakness = false;
  std::vector<int> changes{}; // applied condition IDs, negative when removed
};
struct TroopMemberVisual {
  U enemyId = 0;
  int x = 0, y = 0;
  bool hidden = false;
};
struct Effect {
  U op;
  std::string text;
  std::vector<int> args;
};
struct Actor {
  std::array<int, 15> values{};
  std::array<int, 6> bonus{};
  std::set<int> skills, states;
};
struct World {
  std::map<int, Actor> actors;
  U map = 0, x = 0, y = 0, seed = 1, draws = 0;
  std::array<int32_t, 5001> vars{};
  std::array<uint8_t, 5001> switches{};
  std::array<int, 2001> items{};
  std::map<int, std::string> names, titles;
  std::vector<int> party;
  std::map<int, Effect> faces, pictures, settings;
  bool canSave = true;
  bool visible = true;
  bool canMenu = true;
  int dir = 2; // RM2k facing: 0 up, 1 right, 2 down, 3 left
  int saveCount = 0, battleCount = 0, winCount = 0, defeatCount = 0,
      escapeCount = 0;
  struct Timer {
    int frames = 0;
    bool running = false, visible = false, inBattle = false;
  };
  std::array<Timer, 2> timers{};
  Effect bgm{}, memorizedBgm{};
  std::map<std::pair<U, int>, std::pair<int, int>> eventPos; // (map,event)
  int gold=0;int speed = 4;
  std::map<std::pair<int, int>, int> tiles;
  std::deque<int> route;
  int hero() const {
    check(!party.empty(), "empty party");
    return party.front();
  }
  int32_t &var(int i) {
    check(i > 0 && i < int(vars.size()), "variable id");
    return vars[i];
  }
  uint8_t &sw(int i) {
    check(i > 0 && i < int(switches.size()), "switch id");
    return switches[i];
  }
  int random(int a, int b) {
    check(a <= b, "rng bounds");
    seed = seed * 1664525u + 1013904223u;
    ++draws;
    return int(int64_t(a) + int64_t(seed % (uint64_t(int64_t(b) - a) + 1)));
  }
};
enum class Wait {
  Run, Text, Choice, Name, Time, End, Title, Battle, Shop, Number, Key, SaveMenu
};
struct Input {
  bool language = false, confirm = false, cancel = false;
  int choice = -1, dir = -1, target = -1, number = 0, key = 0, skill = 0;
  U token = 0;
  std::string name;
};
struct Option {
  int id;
  U pc;
  std::string text;
};
class VM {
  friend struct Save;
  Bytes identity;
  Archive boot, pages;
  std::map<U, std::vector<Command>> cache;
  std::vector<Option> options;
  int cancel = 0, actor = 0;
  U remaining = 0, busy = 0;
  uint64_t bgmClock60 = 0;
  struct PictureMotion {
    std::vector<int> start;
    int elapsed, duration;
  };
  std::map<int, PictureMotion> pictureMotions;
  const std::vector<Command> &page(U id) {
    auto it = cache.find(id);
    if (it == cache.end())
      it = cache.emplace(id, parse(pages.get(id))).first;
    return it->second;
  }
  void push(U id) {
    check(stack.size() < 64, "call depth");
    page(id);
    stack.push_back({id, 0});
  }
  void pause(Wait mode) {
    wait = mode;
    ++token;
    busy = 0;
  }
  static Effect effect(const Command &c) {
    Effect e{c.op, std::string(c.text), {}};
    for (U i = 0; i < c.args.size() / 4; i++)
      e.args.push_back(c.arg(i));
    return e;
  }
  std::set<U> erased;
  U currentEvent = 0;
  bool explore(Input, U fieldSwitch = 0);
  bool passable(U x, U y, int bit);
  int terrainAt(U x, U y);
  bool routeStep(int op, int param);
  void transfer(U map, U x, U y);
  void gainExp(int actor, int64_t exp);
  void refreshStats(int actor);
  void setLevel(int actor, int level);
  U callingEvent() const;
  std::pair<int, int> where(int id);
  std::vector<int> actorsOf(const Command &c);
  int startAuto();
  void syncParallelSlots();
  void tickParallelSlots();
  std::vector<U> autoCommon;
  std::vector<U> parallelCommon;
  bool autoScanned = false;
  bool waitMove = false;
  bool overlayPaused = false;
  int numVar = 0, numDigits = 0, keyVar = 0;
  unsigned keyMask = 0;
  std::vector<Frame> *execStack = nullptr;
  U *execWaitFrames = nullptr;
  bool execIsParallel = false;
  bool execYielded = false;
  void branch(const Command &c, bool yes);
  bool partyAllDead() const;
  void checkMapDefeat();
  void execute(const Command &c);
  bool checkTroopPages();
  void finishBattle();
  bool turn(Input in);
  void encounter(const Command&);
  void battleBranch(U,U);
  void variables(const Command &c);
  bool test(const Command &c);

public:
  static U pageOwner(const Archive &boot, U map, U pageId);
  struct Shop {
    int type = 0;
    std::vector<int> items;
  } shop;
  struct BattleModifiers {
    std::array<int, 4> stats{};
    std::map<int, int> resistance;
  };
  struct Foe {
    BattleModifiers modifiers;
    U enemy = 0;
    int hp = 0, maxHp = 0, sp = 0, maxSp = 0;
    bool hidden = false, escaped = false, defeated = false;
    bool guarding = false, charged = false;
    std::set<int> states;
    std::map<int, int> stateTurns;
    bool present() const { return !hidden && !escaped && hp > 0; }
  };
  struct Battle {
    U troop = 0, depth = 0;
    int round = 0, out = 0, in = 0, lose = 0, escape = 0, escapeAttempts = 0;
    bool preemptive = false, settled = false, active = false, abort = false;
    size_t baseStack = 0, actorIdx = 0;
    std::string backdrop;
    Effect music{}, memorizedMusic{};
    struct Plan {
      int actor = 0, action = 0, target = -1, id = 0;
    };
    std::vector<Plan> plans;
    std::set<size_t> ranPages;
    std::map<int, BattleModifiers> modifiers;
    std::map<int, std::map<int, int>> actorStateTurns;
    std::vector<Foe> foes;
    std::vector<BattleLogEvent> turnLogs;
    uint32_t foeHitFlashMask = 0;
    int lastAnimId = 0, lastAnimTarget = -1;
    int totalHp() const {
      int sum = 0;
      for (const auto &f : foes)
        if (f.present())
          sum += f.hp;
      return sum;
    }
    int presentCount() const {
      int n = 0;
      for (const auto &f : foes)
        if (f.present())
          ++n;
      return n;
    }
  } fight;
  Battle::Plan guestPlan(int actor);
  World w;
  std::vector<Frame> stack;
  std::vector<ParallelSlot> parallelSlots;
  std::vector<Effect> effects;
  std::map<U, U> hits;
  Wait wait = Wait::Run;
  U token = 0, language = 0, ticks = 0, lastPage = 0, lastPC = 0, lastOp = 0;
  // RPG_RT.emt subtree rooted at 50. Same-map teleports do not rebuild a floor.
  static bool randomFloor(U map) {
    return (map >= 50 && map <= 69) || map == 71 || map == 72;
  }
  U floorSerial = 0;
  void bindMapInstance() {
    mapInstanceId = randomFloor(w.map) ? 0x80000000u | (++floorSerial & 0x7fffffffu)
                                      : w.map + 1;
  }
  U mapInstanceId = 1, parallelQuota = 32, parallelSlices = 0, parallelLoops = 0;
  std::string text;
  // Ephemeral visual effect state driven by RM2k commands (not serialized into RUIN v1 save stream)
  int screenToneR = 100, screenToneG = 100, screenToneB = 100, screenToneS = 100;
  int screenToneStartR = 100, screenToneStartG = 100, screenToneStartB = 100, screenToneStartS = 100;
  int screenToneTargetR = 100, screenToneTargetG = 100, screenToneTargetB = 100, screenToneTargetS = 100;
  int screenToneTotal = 0, screenToneRem = 0;
  struct Motion {
    std::deque<int> steps;
    int dir = -1, graphic = -1, speed = 4, opacity = 255;
    int dx = 0, dy = 0, left = 0, duration = 1;
    bool locked = false, through = false, animate = true;
    U visualRow = 0;
  };
  struct Camera {
    int x = 0, y = 0, sx = 0, sy = 0, tx = 0, ty = 0, left = 0, duration = 1;
    int lockX = -1, lockY = -1;
  };
  struct Footstep {
    static constexpr int frames(bool fast) { return fast ? 3 : 6; }
    int fromX = 0, fromY = 0, left = 0, duration = 1, foot = 0;
    int offset(int from, int remaining) const {
      int pixels = from * std::max(0, remaining);
      return (pixels + (pixels < 0 ? -duration / 2 : duration / 2)) / duration;
    }
    int x() const { return offset(fromX, left - 1); }
    int y() const { return offset(fromY, left - 1); }
    void begin(int dx, int dy, bool fast) {
      // tick() already decremented left. Start at the last drawn pixel
      // even when a quick turn interrupts an unfinished step.
      fromX = offset(fromX, left) - 16 * dx;
      fromY = offset(fromY, left) - 16 * dy;
      duration = left = frames(fast);
      foot ^= 1;
    }
  };
  struct Show {
    Footstep walk;
    Camera camera;
    Motion hero;
    std::map<int, Motion> actors;
    int animation = 0, target = 0, frame = 0;
    bool battle = false, global = false, gameOver = false;
    int fadeType = 0, fadeLeft = 0, fadeDuration = 1;
    int victory = 0;
  } show;
  void animationFrame();
  void moveEvents();
  bool moving() const;
  int transition(int slot) const;
  void reveal(int slot);
  bool screenFaded = false;
  uint8_t flashR = 0, flashG = 0, flashB = 0, flashAlpha = 0;
  int flashTotal = 0, flashRem = 0;
  int shakePower = 0, shakeSpeed = 0, shakeRem = 0, shakeOffsetX = 0;
  std::set<int> playerRenamedActors;
  // Borrowed script strings have the same lifetime as pages. Never cache player input.
  struct LegacyNames {
    std::set<int> input;
    std::set<std::pair<int, Bytes>> assigned;
  };
  mutable std::shared_ptr<const LegacyNames> legacyNames;
  int numberDigits() const { return wait == Wait::Number ? numDigits : 0; }
  int nameInputActor() const { return wait == Wait::Name ? actor : 0; }
  int liveKeyState = 0;
  bool canCancelChoice() const { return wait == Wait::Choice && cancel > 0; }
  const std::vector<Option> &choices() const { return options; }
  bool isOverlayPaused() const { return overlayPaused; }
  void setOverlayPaused(bool paused) { overlayPaused = paused; }
  void updateVisualTimers();
  int pictureValue(int id, const Effect &picture, size_t index, int fallback) const;
  std::pair<U, U> mapDimensions() const;
  std::pair<int, int> cameraOrigin(bool walking) const;
  bool isTilePassable(U x, U y, int dir) const;
  bool hasMap(U id) const;
  void enterMapClean(U map, U x, U y);
  std::vector<U> allMapIds() const;
  std::vector<U> allCommonEventIds() const;
  U commonEventPage(U id) const;
  void invokeCommonEvent(U id);
  int itemPrice(int itemId) const;
  // A zero base price marks non-tradable items. A base price of one is distinct.
  bool counterAt(int x, int y) const;
  bool canSell(int id) const {
    return shop.type != 1 && id > 0 && id < int(w.items.size()) &&
           w.items[id] > 0 && itemPrice(id) > 0;
  }
  bool targetsWholeParty(int itemId) const {
    if (itemType(itemId) != 6)
      return false;
    try {
      return word(boot.get(85000 + itemId), 4) != 0;
    } catch (const std::exception &) {
      return false;
    }
  }
  int itemType(int itemId) const;
  bool partyHasItem(int item) const;
  bool usesTwoWeapons(int actorId) const;
  bool fixedEquipment(int actorId) const;
  bool canLearnOrGrow(int actorId, int item) const;
  bool canEquip(int actorId, int slot, int id) const;
  int displacedHand(int actorId, int slot, int id) const;
  std::array<int, 4> itemStatBonus(int itemId) const;
  int actorEffectiveStat(int actorId, int statIdx) const;
  int attackSpCost(int actor) const;
  int skillSpCost(int skillId, int actor = 0) const;
  int skillScope(int skillId) const;
  bool skillUsableInBattle(int skillId, int actor = 0) const;
  bool itemUsableInBattle(int itemId) const;
  int remainingBattleItems(int itemId) const;
  int battleActorStat(int actor, int idx) const;
  int battleScope(int action, int id) const;
  bool battleAllyAllowed(int action, int id, int slot) const;
  bool canUseFieldSwitch(int itemId) const;
  bool canUseFieldSkill(int actorId, int skillId) const;
  std::string mapName(U mapId) const;
  std::string itemName(int itemId) const;
  std::string itemDesc(int itemId) const;
  std::string skillName(int skillId) const;
  std::string skillDesc(int skillId) const;
  std::string stateName(int stateId) const;
  std::string actorTitle(int actorId) const;
  std::vector<VisibleEventInfo> visibleEvents() const;
  // Page graphics never depend on switches. Share the immutable decoded map
  // across frames and VM copies, replacing it only on a map change.
  mutable std::shared_ptr<const MapVisualInfo> visualMap;
  mutable U visualMapId = 0;
  const MapVisualInfo &mapVisualInfo(U mapId) const;
  ActorVisualInfo actorVisualInfo(int actorId) const;
  EnemyVisualInfo enemyVisualInfo(U enemyId) const;
  SystemVisualInfo systemVisualInfo() const;
  std::vector<TroopMemberVisual> troopVisuals(U troopId) const;
  bool mapTileLayers(U mapId, std::vector<uint16_t> &outLower,
                     std::vector<uint16_t> &outUpper, U x0 = 0, U y0 = 0,
                     U cols = 0, U rows = 0) const;
  bool runMainMenuAction(int kind, int actorId, int targetId, int itemOrSkillId);
  VM(Bytes b, Bytes p, Bytes identity, U seed)
      : identity(identity), boot(b, "RUBOOT", identity),
        pages(p, "RUEVENT", identity) {
    auto s = boot.get(1);
    check(s.size() == 20 && word(s, 16) == crc(p), "page revision");
    w.map = word(s);
    w.x = word(s, 4);
    w.y = word(s, 8);
    w.seed = seed;
    auto size = boot.get(30000 + w.map);
    check(w.x < word(size) && w.y < word(size, 4), "spawn");
    boot.each([&](U k, Bytes v) {
      if (k > 20000 && k < 30000)
        w.names[k - 20000] = v;
      if (k > 40000 && k < 50000) {
        check(v.size() >= 60 && v.size() % 4 == 0, "actor data");
        auto &a = w.actors[k - 40000];
        for (U i = 0; i < 15; i++)
          a.values[i] = int32_t(word(v, i * 4));
        for (U i = 60; i < v.size(); i += 4)
          a.skills.insert(word(v, i));
      }
    });
    push(word(s, 12));
    for (auto &[id, hero] : w.actors) {
      int level = hero.values[0], hp = hero.values[2], sp = hero.values[3];
      setLevel(id, level);
      hero.values[2] = hp;
      hero.values[3] = sp;
    }
  }
  void tick(Input input = {});
};
} // namespace ruina
