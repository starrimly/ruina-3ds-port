#include "vm.hpp"
#include "field_items.hpp"
#include "field_skills.hpp"
#include "battle_items.hpp"
namespace ruina {
namespace {
// Index into the chipset flag table (18 lower terrain entries then 144 tiles).
int lowerIndex(int id, const std::map<std::pair<int, int>, int> &tiles) {
  if (id >= 5000)
    id -= 5000;
  else if (id >= 4000)
    return 6 + (id - 4000) / 50;
  else if (id >= 3000)
    return 3 + (id - 3000) / 50;
  else
    return id / 1000;
  check(id >= 0 && id < 144, "tile index");
  auto it = tiles.find({0, id});
  if (it != tiles.end())
    id = it->second;
  check(id >= 0 && id < 144, "tile replacement");
  return id + 18;
}
int upperIndex(int id, const std::map<std::pair<int, int>, int> &tiles) {
  id -= 10000;
  check(id >= 0 && id < 144, "tile index");
  auto it = tiles.find({1, id});
  if (it != tiles.end())
    id = it->second;
  check(id >= 0 && id < 144, "tile replacement");
  return id + 162;
}
} // namespace

bool VM::counterAt(int x, int y) const {
  auto info = boot.get(30000 + w.map);
  const U width = word(info), height = word(info,4);
  if (U(x)>=width || U(y)>=height) return false;
  auto data = boot.get(60000 + w.map);
  U pos = 306 + 2*(x+y*width+width*height);
  int raw = uint8_t(data[pos]) + 256*uint8_t(data[pos+1]);
  return (uint8_t(data[upperIndex(raw,w.tiles)]) & 0x40) != 0;
}

bool VM::passable(U x, U y, int bit) {
  auto info = boot.get(30000 + w.map), data = boot.get(60000 + w.map);
  U width = word(info), height = word(info, 4), cells = width * height;
  check(x < width && y < height, "map size");
  auto raw = [&](int layer) {
    U pos = 306 + 2 * (x + y * width + layer * cells);
    return uint8_t(data[pos]) + 256 * uint8_t(data[pos + 1]);
  };
  int upper = uint8_t(data[upperIndex(raw(1), w.tiles)]);
  return (upper & bit) &&
         (!(upper & 16) || (uint8_t(data[lowerIndex(raw(0), w.tiles)]) & bit));
}

int VM::terrainAt(U x, U y) {
  auto info = boot.get(30000 + w.map), data = boot.get(60000 + w.map);
  U width = word(info), height = word(info, 4);
  check(x < width && y < height, "terrain position");
  U pos = 306 + 2 * (x + y * width);
  int id = uint8_t(data[pos]) + 256 * uint8_t(data[pos + 1]);
  auto terrain = boot.get(35000 + w.map);
  int index = lowerIndex(id, w.tiles);
  check(index >= 0 && U(index) * 2 + 2 <= terrain.size(), "terrain index");
  return uint8_t(terrain[2 * index]) + 256 * uint8_t(terrain[2 * index + 1]);
}

U VM::pageOwner(const Archive &boot, U map, U pageId) {
  const auto rows = boot.get(65000 + map);
  for (size_t off = 0; off + 12 <= rows.size(); off += 12)
    if (word(rows, off + 8) == pageId)
      return word(rows, off);
  return 0;
}

// "This event" follows the innermost map call. Common events inherit it.
// Derive it from the stack, including after loading a script save.
U VM::callingEvent() const {
  const auto &frames = execStack ? *execStack : stack;
  for (auto it = frames.rbegin(); it != frames.rend(); ++it)
    if (U owner = pageOwner(boot, w.map, it->id))
      return owner;
  return currentEvent;
}

std::pair<int, int> VM::where(int id) {
  if (id == 10001)
    return {int(w.x), int(w.y)};
  if (id == 10005)
    id = int(callingEvent());
  auto it = w.eventPos.find({w.map, id});
  if (it != w.eventPos.end())
    return it->second;
  auto info = boot.get(30000 + w.map), data = boot.get(60000 + w.map);
  U offset = 306 + 4 * word(info) * word(info, 4);
  for (size_t i = offset; i + 52 <= data.size(); i += 52)
    if (int(word(data, i)) == id)
      return {int(word(data, i + 4)), int(word(data, i + 8))};
  throw std::runtime_error("unknown event position");
}

int VM::startAuto() {
  if (!autoScanned) {
    boot.each([&](U k, Bytes v) {
      if (k > 15000 && k < 16000 && word(v, 4) && word(v, 12)) {
        if (word(v) == 3)
          autoCommon.push_back(k - 15000);
        else if (word(v) == 4)
          parallelCommon.push_back(k - 15000);
      }
    });
    autoScanned = true;
  }
  for (U id : autoCommon) {
    auto meta = boot.get(15000 + id);
    if (w.sw(int(word(meta, 8)))) {
      currentEvent = 0;
      push(word(meta, 12));
      wait = Wait::Run;
      return 1;
    }
  }
  return 0;
}

std::pair<int, int> VM::cameraOrigin(bool walking) const {
  const auto [mw, mh] = mapDimensions();
  const auto &cam = show.camera;
  const int right = std::max(0, int(mw) - 20) * 16;
  const int bottom = std::max(0, int(mh) - 15) * 16;
  const int x = ((cam.lockX < 0 ? int(w.x) : cam.lockX) - 10) * 16;
  const int y = ((cam.lockY < 0 ? int(w.y) : cam.lockY) - 7) * 16;
  if (walking && show.walk.left && cam.lockX < 0 && cam.lockY < 0 && !cam.x && !cam.y)
    return {std::clamp(x + show.walk.x(), 0, right), std::clamp(y + show.walk.y(), 0, bottom)};
  return {std::clamp(std::clamp(x, 0, right) + cam.x, 0, right),
          std::clamp(std::clamp(y, 0, bottom) + cam.y, 0, bottom)};
}

std::pair<U, U> VM::mapDimensions() const {
  auto info = boot.get(30000 + w.map);
  return {word(info), word(info, 4)};
}

bool VM::isTilePassable(U x, U y, int dir) const {
  if (dir < 0 || dir >= 4)
    return false;
  auto info = boot.get(30000 + w.map), data = boot.get(60000 + w.map);
  U width = word(info), height = word(info, 4), cells = width * height;
  if (x >= width || y >= height)
    return false;
  static constexpr int dx[] = {0, -1, 1, 0}, dy[] = {1, 0, 0, -1};
  U nx = x + dx[dir], ny = y + dy[dir];
  if (nx >= width || ny >= height)
    return false;
  auto passAt = [&](U px, U py, int bit) {
    auto raw = [&](int layer) {
      U pos = 306 + 2 * (px + py * width + layer * cells);
      return uint8_t(data[pos]) + 256 * uint8_t(data[pos + 1]);
    };
    int upper = uint8_t(data[upperIndex(raw(1), w.tiles)]);
    return (upper & bit) &&
           (!(upper & 16) || (uint8_t(data[lowerIndex(raw(0), w.tiles)]) & bit));
  };
  if (!passAt(x, y, 1 << dir) || !passAt(nx, ny, 8 >> dir))
    return false;
  for (const auto &ev : visibleEvents()) {
    if (ev.x == int(nx) && ev.y == int(ny) && ev.layer == 1)
      return false;
  }
  return true;
}

bool VM::hasMap(U id) const {
  bool found = false;
  boot.each([&](U k, Bytes) {
    if (k == 30000 + id)
      found = true;
  });
  return found;
}

std::vector<U> VM::allMapIds() const {
  std::vector<U> ids;
  boot.each([&](U k, Bytes) {
    if (k > 30000 && k < 35000)
      ids.push_back(k - 30000);
  });
  return ids;
}

std::vector<U> VM::allCommonEventIds() const {
  std::vector<U> ids;
  boot.each([&](U k, Bytes v) {
    if (k > 10000 && k < 15000 && v.size() >= 4 && word(v) != 0)
      ids.push_back(k - 10000);
  });
  return ids;
}

U VM::commonEventPage(U id) const {
  auto v = boot.get(10000 + id);
  return v.size() >= 4 ? word(v) : 0;
}

void VM::invokeCommonEvent(U id) {
  U pg = commonEventPage(id);
  if (!pg)
    return;
  currentEvent = 0;
  push(pg);
  wait = Wait::Run;
}

int VM::itemPrice(int itemId) const {
  if (itemId <= 0 || itemId >= int(w.items.size()))
    return 0;
  try {
    return int(word(boot.get(50000 + itemId), 20));
  } catch (const std::exception &) {
    return 0;
  }
}

bool VM::usesTwoWeapons(int actorId) const { return dualWield(actorId); }

bool VM::fixedEquipment(int actorId) const { return actorLocked(actorId); }

bool VM::canLearnOrGrow(int id, int item) const {
  const auto it = w.actors.find(id);
  if (it == w.actors.end() || actorExcluded(item, id) ||
      std::find(w.party.begin(), w.party.end(), id) == w.party.end())
    return false;
  const auto &hero = it->second;
  if (itemType(item) == 7) {
    const int skill = int(word(boot.get(85000 + item), 28));
    return skill > 0 && !hero.skills.count(skill);
  }
  if (itemType(item) == 8) {
    const auto inc = parameterItem(item);
    for (int j = 0; j < 6; ++j)
      if (inc[j] && hero.values[4 + j] < 999 && hero.bonus[j] < 999)
        return true;
  }
  return false;
}

bool VM::canEquip(int actorId, int slot, int id) const {
  if (slot < 0 || slot >= 5 || !w.actors.count(actorId) || actorId <= 0)
    return false;
  if (actorLocked(actorId) || actorExcluded(id, actorId))
    return false;
  if (slot == 1 && dualWield(actorId))
    return itemType(id) == 1 && !twoHanded(id);
  return itemType(id) == slot + 1;
}

int VM::displacedHand(int actorId, int slot, int id) const {
  if (!id || slot > 1)
    return -1;
  const auto &a = w.actors.at(actorId).values;
  if (slot == 0 && twoHanded(id) && a[11])
    return 1;
  if (slot == 1 && twoHanded(a[10]))
    return 0;
  return -1;
}

int VM::itemType(int itemId) const {
  if (itemId <= 0 || itemId >= int(w.items.size()))
    return -1;
  try {
    return int(word(boot.get(50000 + itemId), 0));
  } catch (const std::exception &) {
    return -1;
  }
}

std::array<int, 4> VM::itemStatBonus(int itemId) const {
  std::array<int, 4> out{0, 0, 0, 0};
  if (itemId <= 0 || itemId >= int(w.items.size()))
    return out;
  try {
    auto b = boot.get(50000 + itemId);
    for (int i = 0; i < 4; ++i)
      out[i] = int32_t(word(b, 4 * (i + 1)));
  } catch (const std::exception &) {
  }
  return out;
}

int VM::actorEffectiveStat(int actorId, int statIdx) const {
  auto it = w.actors.find(actorId);
  if (it == w.actors.end() || statIdx < 0 || statIdx >= 10)
    return 0;
  const auto &v = it->second.values;
  int val = v[statIdx];
  if (statIdx >= 6 && statIdx <= 9) {
    for (int j = 10; j < 15; ++j) {
      if (v[j]) {
        auto b = itemStatBonus(v[j]);
        val += b[statIdx - 6];
      }
    }
    val = std::clamp(val, 1, 999);
  }
  return val;
}

int VM::skillSpCost(int skillId, int actor) const {
  if (skillId <= 0)
    return 0;
  try {
    int cost = int(word(boot.get(120000 + skillId), 4));
    if (!actor && fight.active && fight.actorIdx < w.party.size())
      actor = w.party[fight.actorIdx];
    if (actor > 0 && w.actors.count(actor)) {
      const auto &values = w.actors.at(actor).values;
      for (int slot = 11; slot <= 14; ++slot)
        if (halvesSpCost(values[slot]))
          return (cost + 1) / 2;
    }
    return cost;
  } catch (const std::exception &) {
    return 0;
  }
}

int VM::skillScope(int skillId) const {
  if (skillId <= 0)
    return 0;
  try {
    return int(word(boot.get(120000 + skillId), 8));
  } catch (const std::exception &) {
    return 0;
  }
}

bool VM::skillUsableInBattle(int skillId, int actor) const {
  if (skillId <= 0)
    return false;
  try {
    auto sk = boot.get(120000 + skillId);
    if (!actor && fight.active && fight.actorIdx < w.party.size())
      actor = w.party[fight.actorIdx];
    if (actor > 0 && w.actors.count(actor)) {
      for (int st : w.actors.at(actor).states) {
        int threshold = sealedMagicThreshold(st);
        if (threshold && int(word(sk, 20)) >= threshold)
          return false;
      }
    }
    // occasion_battle is the activation switch option, not a gate on normal skills.
    return word(sk) == 0 || (word(sk) == 3 && (word(sk, 32) & 512));
  } catch (const std::exception &) {
    return false;
  }
}

bool VM::itemUsableInBattle(int itemId) const {
  if (itemId <= 0 || itemId >= int(w.items.size()))
    return false;
  try {
    auto item = boot.get(85000 + itemId);
    switch (word(item)) {
    case 6: return battleMedicine(itemId);
    case 9: return skillUsableInBattle(int(word(item, 28)), -1);
    case 10: return word(item, 36) != 0;
    default: return false;
    }
  } catch (const std::exception &) {
    return false;
  }
}

int VM::remainingBattleItems(int id) const {
  if (id <= 0 || id >= int(w.items.size()))
    return 0;
  int available = w.items[id];
  for (const auto &plan : fight.plans)
    if (plan.action == 4 && plan.id == id)
      --available;
  return std::max(0, available);
}

// Same scope numbering as the database. Switch actions have no target.
int VM::battleScope(int action, int id) const {
  if (action == 0) {
    if (fight.active && fight.actorIdx < w.party.size()) {
      const auto &v = w.actors.at(w.party[fight.actorIdx]).values;
      if (attacksAll(v[10]) || attacksAll(v[11]))
        return 1;
    }
    return 0;
  }
  if (action == 4) {
    auto item = boot.get(85000 + id);
    if (word(item) == 6)
      return word(item, 4) ? 4 : 3;
    if (word(item) != 9)
      return -1;
    id = int(word(item, 28));
  }
  auto sk = boot.get(120000 + id);
  return word(sk) == 0 ? int(word(sk, 8)) : -1;
}

bool VM::battleAllyAllowed(int action, int id, int slot) const {
  if (slot < 0 || slot >= int(w.party.size()))
    return false;
  const auto &actor = w.actors.at(w.party[slot]);
  const bool ko = actor.values[2] <= 0 || actor.states.count(1);
  if (action == 4) {
    auto item = boot.get(85000 + id);
    if (word(item) == 6) {
      if (word(item, 24))
        return ko;
      // State IDs in the baked arrays are sorted. Only state 1 revives.
      return !ko || (word(item, 40) && word(item, 44) == 1);
    }
    id = int(word(item, 28));
  }
  auto sk = boot.get(120000 + id);
  return !ko || (!(word(sk, 32) & 256) && word(sk, 44) &&
                 word(sk, 48 + word(sk, 40) * 4) == 1);
}

std::vector<VisibleEventInfo> VM::visibleEvents() const {
  std::vector<VisibleEventInfo> out;
  auto info = boot.get(30000 + w.map), data = boot.get(60000 + w.map);
  U width = word(info), height = word(info, 4);
  if (width > 4096 || height > 4096)
    return out;
  U cells = width * height, offset = 306 + 4 * cells;
  if (data.size() < offset || (data.size() - offset) % 52 != 0)
    return out;
  U last = 0;
  for (size_t i = offset; i < data.size(); i += 52) {
    auto row = data.substr(i, 52);
    auto a = [&](int n) { return int32_t(word(row, 4 * n)); };
    U evId = word(row);
    if (evId == last || erased.count(evId))
      continue;
    if ((a(6) && !w.switches.at(a(6))) || (a(7) && !w.switches.at(a(7))) ||
        (a(8) && w.vars.at(a(8)) < a(11)))
      continue;
    if (a(9) &&
        std::find(w.party.begin(), w.party.end(), a(9)) == w.party.end())
      continue;
    if (a(10) && !partyHasItem(a(10)))
      continue;
    if (a(12) >= 0 && w.timers[0].frames > a(12) * 60)
      continue;
    last = evId;
    int x = a(1), y = a(2);
    auto moved = w.eventPos.find({w.map, int(evId)});
    if (moved != w.eventPos.end()) {
      x = moved->second.first;
      y = moved->second.second;
    }
    U trig = word(row, 12), layer = word(row, 16), pg = word(row, 20);
    // Trigger type controls interaction, not graphics. Even automatic pages
    // and pages without commands can have a visible sprite.
    out.push_back({evId, x, y, trig, layer, pg, pg != 0 && trig == 0,
                   U((i - offset) / 52 + 1)});
  }
  return out;
}

namespace {
bool readStr(Bytes b, size_t &off, std::string &out) {
  if (off + 2 > b.size())
    return false;
  uint16_t len = uint16_t(uint8_t(b[off]) | (uint8_t(b[off + 1]) << 8));
  off += 2;
  if (off + len > b.size())
    return false;
  out.assign(b.data() + off, len);
  off += len;
  return true;
}
} // namespace

const MapVisualInfo &VM::mapVisualInfo(U mapId) const {
  if (visualMap && visualMapId == mapId) return *visualMap;
  auto decoded = std::make_shared<MapVisualInfo>();
  visualMapId = mapId;
  visualMap = decoded;
  auto &mv = *decoded;
  try {
    auto b = boot.get(200000 + mapId);
    if (b.size() < 16)
      return mv;
    mv.chipsetId = word(b, 0);
    mv.parallaxFlag = b[4] != 0;
    mv.loopX = b[5] != 0;
    mv.loopY = b[6] != 0;
    mv.autoX = b[7] != 0;
    mv.autoY = b[8] != 0;
    mv.sx = int8_t(b[9]);
    mv.sy = int8_t(b[10]);
    U pcount = word(b, 12);
    size_t off = 16;
    if (!readStr(b, off, mv.chipsetName) || !readStr(b, off, mv.parallaxName) ||
        !readStr(b, off, mv.bgmName) || !readStr(b, off, mv.backdropName))
      return mv;
    mv.pageVisuals.reserve(pcount);
    for (U i = 0; i < pcount && off + 16 <= b.size(); ++i) {
      EventPageVisual ev;
      ev.eventId = word(b, off);
      ev.pageId = word(b, off + 4);
      ev.dir = uint8_t(b[off + 8]);
      ev.pattern = uint8_t(b[off + 9]);
      ev.translucent = b[off + 10] != 0;
      ev.animation = uint8_t(b[off + 11]);
      ev.charIndex = int32_t(word(b, off + 12));
      off += 16;
      if (!readStr(b, off, ev.charName))
        break;
      mv.pageVisuals.push_back(std::move(ev));
    }
  } catch (const std::exception &) {
  }
  return mv;
}

ActorVisualInfo VM::actorVisualInfo(int actorId) const {
  ActorVisualInfo av;
  av.actorId = actorId;
  try {
    auto b = boot.get(210000 + actorId);
    if (b.size() < 8)
      return av;
    av.charIndex = word(b, 0);
    av.faceIndex = word(b, 4);
    size_t off = 8;
    readStr(b, off, av.charName);
    readStr(b, off, av.faceName);
  } catch (const std::exception &) {
  }
  return av;
}

EnemyVisualInfo VM::enemyVisualInfo(U enemyId) const {
  EnemyVisualInfo ev;
  ev.enemyId = enemyId;
  try {
    auto b = boot.get(220000 + enemyId);
    if (b.size() < 4)
      return ev;
    ev.hue = int32_t(word(b, 0));
    size_t off = 4;
    readStr(b, off, ev.battlerName);
    readStr(b, off, ev.name);
  } catch (const std::exception &) {
  }
  return ev;
}

SystemVisualInfo VM::systemVisualInfo() const {
  SystemVisualInfo sv;
  try {
    auto b = boot.get(230000);
    size_t off = 0;
    readStr(b, off, sv.titleName);
    readStr(b, off, sv.gameoverName);
    readStr(b, off, sv.systemName);
    readStr(b, off, sv.battletestBg);
    readStr(b, off, sv.titleMusic);
    readStr(b, off, sv.battleMusic);
  } catch (const std::exception &) {
  }
  return sv;
}

std::string VM::mapName(U mapId) const {
  try {
    auto b = boot.get(240000 + mapId);
    size_t off = 0;
    std::string s;
    if (readStr(b, off, s))
      return s;
  } catch (const std::exception &) {
  }
  return {};
}

std::string VM::itemName(int itemId) const {
  if (itemId <= 0)
    return {};
  try {
    auto b = boot.get(250000 + itemId);
    size_t off = 0;
    std::string s;
    if (readStr(b, off, s))
      return s;
  } catch (const std::exception &) {
  }
  return {};
}

std::string VM::itemDesc(int itemId) const {
  if (itemId <= 0)
    return {};
  try {
    auto b = boot.get(250000 + itemId);
    size_t off = 0;
    std::string nm, desc;
    if (readStr(b, off, nm) && readStr(b, off, desc))
      return desc;
  } catch (const std::exception &) {
  }
  return {};
}

std::string VM::skillName(int skillId) const {
  if (skillId <= 0)
    return {};
  try {
    auto b = boot.get(260000 + skillId);
    size_t off = 0;
    std::string s;
    if (readStr(b, off, s))
      return s;
  } catch (const std::exception &) {
  }
  return {};
}

std::string VM::skillDesc(int skillId) const {
  if (skillId <= 0)
    return {};
  try {
    auto b = boot.get(260000 + skillId);
    size_t off = 0;
    std::string nm, desc;
    if (readStr(b, off, nm) && readStr(b, off, desc))
      return desc;
  } catch (const std::exception &) {
  }
  return {};
}

std::string VM::stateName(int stateId) const {
  if (stateId <= 0)
    return {};
  try {
    auto b = boot.get(270000 + stateId);
    size_t off = 0;
    std::string s;
    if (readStr(b, off, s))
      return s;
  } catch (const std::exception &) {
  }
  return {};
}

std::string VM::actorTitle(int actorId) const {
  auto it = w.titles.find(actorId);
  if (it != w.titles.end() && !it->second.empty())
    return it->second;
  if (actorId <= 0)
    return {};
  try {
    auto b = boot.get(280000 + actorId);
    size_t off = 0;
    std::string s;
    if (readStr(b, off, s))
      return s;
  } catch (const std::exception &) {
  }
  return {};
}

std::vector<TroopMemberVisual> VM::troopVisuals(U troopId) const {
  std::vector<TroopMemberVisual> out;
  try {
    auto b = boot.get(110000 + troopId);
    if (b.size() < 4)
      return out;
    for (size_t off = 4; off + 16 <= b.size(); off += 16) {
      TroopMemberVisual m;
      m.enemyId = word(b, off);
      m.x = int(int32_t(word(b, off + 4)));
      m.y = int(int32_t(word(b, off + 8)));
      m.hidden = word(b, off + 12) != 0;
      out.push_back(m);
    }
  } catch (const std::exception &) {
  }
  return out;
}

bool VM::mapTileLayers(U mapId, std::vector<uint16_t> &outLower,
                       std::vector<uint16_t> &outUpper, U x0, U y0, U cols, U rows) const {
  outLower.clear();
  outUpper.clear();
  try {
    auto info = boot.get(30000 + mapId), data = boot.get(60000 + mapId);
    U width = word(info), height = word(info, 4);
    U cells = width * height;
    if (width == 0 || height == 0 || width > 4096 || height > 4096 ||
        data.size() < 306 + 4 * cells)
      return false;
    if (!cols) cols = width;
    if (!rows) rows = height;
    if (cols > width || rows > height || x0 > width-cols || y0 > height-rows)
      return false;
    outLower.resize(cols * rows);
    outUpper.resize(cols * rows);
    for (U i = 0, src = y0 * width + x0, col = 0; i < cols * rows; ++i) {
      size_t p0 = 306 + 2 * src;
      size_t p1 = 306 + 2 * (cells + src);
      ++src;
      if (++col == cols) {
        col = 0;
        src += width - cols;
      }
      uint16_t lo = uint16_t(uint8_t(data[p0]) | (uint8_t(data[p0 + 1]) << 8));
      uint16_t hi = uint16_t(uint8_t(data[p1]) | (uint8_t(data[p1 + 1]) << 8));
      if (mapId == w.map && !w.tiles.empty()) {
        if (lo >= 5000 && lo < 5144) {
          auto it = w.tiles.find({0, int(lo - 5000)});
          if (it != w.tiles.end())
            lo = uint16_t(5000 + it->second);
        }
        if (hi >= 10000 && hi < 10144) {
          auto it = w.tiles.find({1, int(hi - 10000)});
          if (it != w.tiles.end())
            hi = uint16_t(10000 + it->second);
        }
      }
      outLower[i] = lo;
      outUpper[i] = hi;
    }
    return true;
  } catch (const std::exception &) {
    return false;
  }
}

bool VM::canUseFieldSwitch(int itemId) const {
  if (!w.canMenu || wait != Wait::End || !stack.empty() || w.party.empty() ||
      itemId <= 0 || itemId >= int(w.items.size()) || w.items[itemId] <= 0 ||
      fieldSwitchUses(itemId) < 0 || itemType(itemId) != 10)
    return false;
  try {
    auto item = boot.get(85000 + itemId);
    const U sw = word(item, 32);
    return word(item) == 10 && sw > 0 && sw < w.switches.size() && !w.switches[sw];
  } catch (const std::exception &) {
    return false;
  }
}

bool VM::canUseFieldSkill(int actorId, int skillId) const {
  if (!w.canMenu || fight.active || wait != Wait::End || !stack.empty() || skillId <= 0 ||
      std::find(w.party.begin(), w.party.end(), actorId) == w.party.end())
    return false;
  const auto it = w.actors.find(actorId);
  if (it == w.actors.end() || it->second.values[2] <= 0 || it->second.states.count(1) ||
      !it->second.skills.count(skillId) || it->second.values[3] < skillSpCost(skillId, actorId))
    return false;
  try {
    const auto skill = boot.get(120000 + skillId);
    if (word(skill) == 3) {
      const U sw = U(fieldSkillSwitch(skillId));
      return sw && sw < w.switches.size() && word(skill, 36) == sw && !w.switches[sw];
    }
    // Ordinary field actions must be able to restore HP, MP, or states.
    const U flags = word(skill, 32);
    return word(skill) == 0 && word(skill, 8) >= 2 && word(skill, 8) <= 4 &&
           ((flags & 3) || (!(flags & 256) && word(skill, 44))) &&
           skillUsableInBattle(skillId, actorId);
  } catch (const std::exception &) {
    return false;
  }
}

bool VM::runMainMenuAction(int kind, int actorId, int targetId, int itemOrSkillId) {
  if (!w.canMenu || wait != Wait::End || !stack.empty())
    return false;
  if (kind == 0) {
    if (itemOrSkillId <= 0 || itemOrSkillId >= int(w.items.size()) || w.items[itemOrSkillId] <= 0)
      return false;
    if (canUseFieldSwitch(itemOrSkillId)) {
      // Let the active map page see the switch before the common fallback.
      // The event itself handles conditions, oil, rope durability and messages.
      const U sw = word(boot.get(85000 + itemOrSkillId), 32);
      w.sw(int(sw)) = 1;
      w.items[itemOrSkillId] -= fieldSwitchUses(itemOrSkillId);
      pause(Wait::Run);
      explore({}, sw);
      return true;
    }
    const int type = itemType(itemOrSkillId);
    if (type == 7 || type == 8) {
      if (!canLearnOrGrow(targetId, itemOrSkillId))
        return false;
      auto &hero = w.actors.at(targetId);
      if (type == 7) {
        hero.skills.insert(int(word(boot.get(85000 + itemOrSkillId), 28)));
      } else {
        const auto inc = parameterItem(itemOrSkillId);
        for (int j = 0; j < 6; ++j)
          hero.bonus[j] = std::min(999, hero.bonus[j] + inc[j]);
        refreshStats(targetId);
      }
      --w.items[itemOrSkillId];
      return true;
    }
    if (itemType(itemOrSkillId) != 6) // medicine/consumable in RM2k
      return false;
    if (!w.actors.count(targetId))
      return false;
    int all = 0, rhpRate = 0, rhp = 30, rspRate = 0, rsp = 0, koOnly = 0, nstate = 0;
    std::vector<int> cureStates;
    try {
      auto it = boot.get(85000 + itemOrSkillId);
      if (it.size() >= 44) {
        all = int(word(it, 4));
        rhpRate = int(word(it, 8));
        rhp = int(word(it, 12));
        rspRate = int(word(it, 16));
        rsp = int(word(it, 20));
        koOnly = int(word(it, 24));
        nstate = int(word(it, 40));
        for (int i = 0; i < nstate && size_t(44 + 4 * i + 4) <= it.size(); ++i)
          cureStates.push_back(int(word(it, 44 + 4 * i)));
      }
    } catch (const std::exception &) {
    }
    std::vector<int> targets = all ? w.party : std::vector<int>{targetId};
    bool anyEffect = false;
    for (int tid : targets) {
      if (!w.actors.count(tid))
        continue;
      auto &a = w.actors.at(tid);
      bool ko = (a.values[2] <= 0 || a.states.count(1) != 0);
      if (koOnly && !ko)
        continue;
      if (ko && !koOnly && std::find(cureStates.begin(), cureStates.end(), 1) == cureStates.end())
        continue;
      int dh = a.values[4] * rhpRate / 100 + rhp;
      int ds = a.values[5] * rspRate / 100 + rsp;
      if (dh > 0 && a.values[2] < a.values[4]) {
        a.values[2] = std::min(a.values[4], a.values[2] + dh);
        anyEffect = true;
      }
      if (ds > 0 && a.values[3] < a.values[5]) {
        a.values[3] = std::min(a.values[5], a.values[3] + ds);
        anyEffect = true;
      }
      for (int st : cureStates) {
        if (a.states.erase(st) > 0) {
          if (st == 1 && a.values[2] <= 0)
            a.values[2] = std::max(1, a.values[4] * rhpRate / 100 + rhp);
          anyEffect = true;
        }
      }
    }
    if (!anyEffect)
      return false;
    --w.items[itemOrSkillId];
    return true;
  }
  if (kind == 2) {
    if (!canUseFieldSkill(actorId, itemOrSkillId))
      return false;
    auto &caster = w.actors.at(actorId);
    const int spCost = skillSpCost(itemOrSkillId, actorId);
    // Switch skills have no target. Dispatch the author's map/common event
    // even when its battle scope is 0, and let that event manage the return.
    if (int sw = fieldSkillSwitch(itemOrSkillId)) {
      caster.values[3] -= spCost;
      w.sw(sw) = 1;
      pause(Wait::Run);
      explore({}, U(sw));
      return true;
    }
    if (!w.actors.count(targetId) ||
        std::find(w.party.begin(), w.party.end(), targetId) == w.party.end())
      return false;
    try {
      auto sk = boot.get(120000 + itemOrSkillId);
      int scope = int(word(sk, 8)),
          power = int(word(sk, 12)), mag = int(word(sk, 20)),
          flags = int(word(sk, 32));
      std::vector<int> targets = (scope == 4) ? w.party
                                              : std::vector<int>{scope == 2 ? actorId : targetId};
      bool anyEffect = false;
      int heal = power + actorEffectiveStat(actorId, 8) * mag / 40;
      for (int tid : targets) {
        if (!w.actors.count(tid))
          continue;
        auto &ally = w.actors.at(tid);
        const int nattr = int(word(sk, 40)), nstate = int(word(sk, 44));
        const bool revives = !(flags & 256) && nstate && word(sk, 48 + 4 * nattr) == 1;
        if (ally.values[2] <= 0 && !revives)
          continue;
        if ((flags & 2) && ally.values[3] < ally.values[5] && heal > 0) {
          ally.values[3] = std::min(ally.values[5], ally.values[3] + heal);
          anyEffect = true;
        }
        if ((flags & 1) && (ally.values[2] > 0 || revives) && ally.values[2] < ally.values[4] && heal > 0) {
          ally.values[2] = std::min(ally.values[4], ally.values[2] + heal);
          anyEffect = true;
        }
        // Positive scopes cure the listed states unless reversal is set.
        if (!(flags & 256)) {
          for (int i = 0; i < nstate; ++i) {
            int st = int(word(sk, 48 + 4 * (nattr + i)));
            if (ally.states.erase(st) > 0) {
              if (st == 1 && ally.values[2] <= 0)
                ally.values[2] = std::clamp(heal, 1, ally.values[4]);
              anyEffect = true;
            }
          }
        }
      }
      if (!anyEffect)
        return false;
      caster.values[3] -= spCost;
      return true;
    } catch (const std::exception &) {
      return false;
    }
  }
  if (kind == 1) {
    // Event commands may still assign equipment to a fixed guest.
    if (actorLocked(actorId))
      return false;
    if (std::find(w.party.begin(), w.party.end(), actorId) == w.party.end())
      return false;
    auto &hero = w.actors.at(actorId);
    if (itemOrSkillId == 0) {
      int slot = targetId;
      if (slot < 0 || slot >= 5)
        return false;
      int &old = hero.values[10 + slot];
      if (!old)
        return false;
      if (w.items[old] >= 99)
        return false;
      ++w.items[old];
      old = 0;
      return true;
    }
    if (itemOrSkillId <= 0 || itemOrSkillId >= int(w.items.size()) || w.items[itemOrSkillId] <= 0)
      return false;
    int t = itemType(itemOrSkillId);
    if (t < 1 || t > 5)
      return false;
    const int slot = t == 1 && dualWield(actorId) && targetId == 1 ? 1 : t - 1;
    if (!canEquip(actorId, slot, itemOrSkillId))
      return false;
    int &old = hero.values[10 + slot];
    const int other = displacedHand(actorId, slot, itemOrSkillId);
    const int returned = other >= 0 ? hero.values[10 + other] : 0;
    if ((old && w.items[old] >= 99) ||
        (returned && w.items[returned] + (returned == old) >= 99))
      return false;
    if (returned) {
      ++w.items[returned];
      hero.values[10 + other] = 0;
    }
    --w.items[itemOrSkillId];
    if (old)
      ++w.items[old];
    old = itemOrSkillId;
    return true;
  }
  return false;
}

bool VM::explore(Input in, U fieldSwitch) {
  auto info = boot.get(30000 + w.map), data = boot.get(60000 + w.map);
  U width = word(info), height = word(info, 4);
  check(width <= 4096 && height <= 4096 && w.x < width && w.y < height,
        "map size");
  U cells = width * height, offset = 306 + 4 * cells;
  check(data.size() >= offset && (data.size() - offset) % 52 == 0,
        "map layout");
  struct Row {
    Bytes raw;
    U id;
    int x, y;
  };
  std::vector<Row> active;
  U last = 0;
  for (size_t i = offset; i < data.size(); i += 52) {
    auto row = data.substr(i, 52);
    auto a = [&](int n) { return int32_t(word(row, 4 * n)); };
    if (word(row) == last || erased.count(word(row)))
      continue;
    if ((a(6) && !w.sw(a(6))) || (a(7) && !w.sw(a(7))) ||
        (a(8) && w.var(a(8)) < a(11)))
      continue;
    if (a(9) &&
        std::find(w.party.begin(), w.party.end(), a(9)) == w.party.end())
      continue;
    if (a(10) && !partyHasItem(a(10)))
      continue;
    if (a(12) >= 0 && w.timers[0].frames > a(12) * 60)
      continue;
    last = word(row);
    int x = a(1), y = a(2);
    auto moved = w.eventPos.find({w.map, int(word(row))});
    if (moved != w.eventPos.end()) {
      x = moved->second.first;
      y = moved->second.second;
    }
    active.push_back({row, word(row), x, y});
  }
  auto start = [&](const Row &r) {
    currentEvent = r.id;
    push(word(r.raw, 20));
    wait = Wait::Run;
  };
  // Tool use can activate a new event-touch page under the stationary
  // cursor. Only dispatch pages gated by the switch just enabled.
  if (fieldSwitch) {
    for (const auto &r : active) {
      if (r.x == int(w.x) && r.y == int(w.y) && word(r.raw, 12) == 2 &&
          word(r.raw, 16) == 0 && word(r.raw, 20) &&
          (word(r.raw, 24) == fieldSwitch || word(r.raw, 28) == fieldSwitch)) {
        start(r);
        return true;
      }
    }
  }
  for (auto &r : active)
    if (word(r.raw, 12) == 3 && word(r.raw, 20)) {
      start(r);
      return true;
    }
  if (startAuto())
    return true;
  bool moved = false;
  if (in.dir >= 0) {
    check(in.dir < 4, "direction");
    static constexpr int dx[] = {0, -1, 1, 0}, dy[] = {1, 0, 0, -1};
    static constexpr int face[] = {2, 3, 1, 0};
    w.dir = face[in.dir];
    U x = w.x + dx[in.dir], y = w.y + dy[in.dir];
    if (x < width && y < height && passable(w.x, w.y, 1 << in.dir) &&
        passable(x, y, 8 >> in.dir)) {
      for (auto &r : active)
        if (r.x == int(x) && r.y == int(y) && word(r.raw, 16) == 1) {
          U tr = word(r.raw, 12);
          if (word(r.raw, 20) && (tr == 1 || tr == 2)) {
            start(r);
            return true;
          }
          return false;
        }
      show.walk.begin(dx[in.dir], dy[in.dir], in.key == 5);
      w.x = x;
      w.y = y;
      moved = true;
    }
  }
  static constexpr int fx[] = {0, 1, 0, -1}, fy[] = {-1, 0, 1, 0};
  int lookX = int(w.x) + fx[w.dir], lookY = int(w.y) + fy[w.dir];
  for (auto &r : active) {
    if (!word(r.raw, 20))
      continue;
    U trigger = word(r.raw, 12), layer = word(r.raw, 16);
    if (in.confirm && trigger == 0 &&
        ((layer != 1 && r.x == int(w.x) && r.y == int(w.y)) ||
         (layer == 1 && r.x == lookX && r.y == lookY))) {
      start(r);
      return true;
    }
    if (moved && r.x == int(w.x) && r.y == int(w.y) &&
        (trigger == 1 || trigger == 2)) {
      start(r);
      return true;
    }
  }
  if (in.confirm && counterAt(lookX,lookY)) {
    for (auto &r : active)
      if (word(r.raw,20) && word(r.raw,12)==0 && word(r.raw,16)==1 &&
          r.x == lookX+fx[w.dir] && r.y == lookY+fy[w.dir]) {
        start(r);
        return true;
      }
  }
  return false;
}
} // namespace ruina
