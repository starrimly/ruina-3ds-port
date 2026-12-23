#include "save.hpp"
#include <memory>
namespace ruina {
namespace {
// R31 and earlier persisted Change Parallax across transfers. The save has
// no source map, so only remove known misplaced overrides from JA 1.21.
// Use the destination of any preceding transfer, not the event's home map.
bool misplacedPanorama(U map, Bytes name) {
  if (name == "廃都タイトル2") return map != 2;
  if (name == "背景・ホルムの町2") return map != 3;
  if (name == "背景・港2") return map != 12;
  if (name == "背景・世界地図" || name == "背景・世界地図2") return map != 20;
  if (name == "背景・大廃墟") return map != 29;
  if (name == "背景・巨人の塔1" || name == "背景・巨人の塔1-2") return map != 34;
  if (name == "メッセウインドウ黒") return map != 39 && map != 40;
  if (name == "EDA08") return map != 40;
  if (name == "背景・潜入01" || name == "背景・潜入02" || name == "背景・潜入03")
    return map != 45;
  if (name == "背景・ランダム4溶岩" || name == "背景・ランダム5空洞")
    return map < 57 || map > 59;
  return false;
}

void repairMapEffects(World &w) {
  // Retain the saved scene, but never replay positions from previous visits.
  for (auto it = w.eventPos.begin(); it != w.eventPos.end();) {
    if (it->first.first != w.map)
      it = w.eventPos.erase(it);
    else
      ++it;
  }
  auto panorama = w.settings.find(11720);
  if (panorama != w.settings.end() && misplacedPanorama(w.map, panorama->second.text))
    w.settings.erase(panorama);

  // An old completed preview left both forward and reverse substitutions.
  // The reverse entry on its own is valid. Never change discovered chips (143).
  auto reverse = w.tiles.find({0, 141});
  if (reverse == w.tiles.end())
    return;
  auto clearPreview = [&](int chip) {
    auto it = w.tiles.find({0, chip});
    if (it != w.tiles.end() && it->second == 141)
      w.tiles.erase(it);
  };
  if (w.map == 23 && reverse->second == 102) clearPreview(102);
  if (w.map == 30 && reverse->second == 97) clearPreview(97);
  if (w.map == 47 && reverse->second == 101) {
    clearPreview(104);
    clearPreview(101);
  }
}

struct Writer {
  std::string out;
  void number(U n) {
    for (int i = 0; i < 4; i++) {
      out.push_back(char(n & 255));
      n >>= 8;
    }
  }
  void str(Bytes b) {
    number(b.size());
    out += b;
  }
  void effect(const Effect &e) {
    number(e.op);
    str(e.text);
    number(e.args.size());
    for (int x : e.args)
      number(x);
  }
};
struct Reader {
  Bytes b;
  U number() {
    U n = word(b);
    b.remove_prefix(4);
    return n;
  }
  int integer() { return int32_t(number()); }
  U bounded(U max) {
    U n = number();
    check(n <= max, "save range");
    return n;
  }
  std::string str() {
    U n = bounded(4096);
    check(n <= b.size(), "short string");
    std::string s(b.substr(0, n));
    b.remove_prefix(n);
    return s;
  }
  Effect effect() {
    Effect e{number(), str(), {}};
    for (U i = bounded(256); i; i--)
      e.args.push_back(integer());
    return e;
  }
};
U header(Bytes data, U slot, Bytes identity) {
  check(slot < 6 && data.size() >= 60 && data.size() <= 1024 * 1024 &&
            data.substr(0, 4) == "RUIN",
        "save size");
  check((word(data, 4) >= 1 && word(data, 4) <= 5) && word(data, 8) == data.size() &&
            word(data, 12) == slot && word(data, 16),
        "save header");
  check(data.substr(24, 32) == identity &&
            word(data, data.size() - 4) == crc(data.substr(0, data.size() - 4)),
        "save integrity");
  return word(data, 16);
}
// Old saves persisted the literal name, but not whether it came from the
// player. Only consider actors actually targeted by the name input command.
// A name also used by the database or an event remains localizable.
std::set<int> legacyRenames(const VM &vm, const Archive &boot, const Archive &pages, const World &w) {
  std::set<int> renamed;
  for (const auto &[id, name] : w.names) {
    if (name.empty() || name.size() > 48 || name == boot.get(20000 + id))
      continue;
    if (!vm.legacyNames) {
      auto index = std::make_shared<VM::LegacyNames>();
      constexpr U assignName = 10610, inputName = 10740;
      Writer assign, input;
      assign.number(assignName);
      input.number(inputName);
      pages.each([&](U, Bytes page) {
        if (page.find(assign.out) == Bytes::npos && page.find(input.out) == Bytes::npos)
          return;
        for (const auto &command : parse(page)) {
          if (command.op == inputName)
            index->input.insert(command.arg(0));
          else if (command.op == assignName)
            index->assigned.emplace(command.arg(0), command.text);
        }
      });
      vm.legacyNames = std::move(index);
    }
    if (vm.legacyNames->input.count(id) && !vm.legacyNames->assigned.count({id, name}))
      renamed.insert(id);
  }
  return renamed;
}

// Only the foreground interpreter can suspend on Open Save Menu. Check
// every return address against this revision's immutable event bytecode.
void checkSaveStack(const Archive &boot, const Archive &pages, U map, U event,
                    const std::vector<Frame> &stack) {
  check(!stack.empty() && stack.size() <= 64 && event <= 9999, "save stack depth");
  auto mapPage = [&](U id, U ev, U pg) {
    auto rows = boot.get(65000 + map);
    for (size_t off = 0; off + 12 <= rows.size(); off += 12)
      if (word(rows, off + 8) == id && (!ev || word(rows, off) == ev) &&
          (!pg || word(rows, off + 4) == pg))
        return true;
    return false;
  };
  if (event)
    check(mapPage(stack.front().id, event, 0), "saved current event");
  for (size_t i = 0; i < stack.size(); ++i) {
    const auto &frame = stack[i];
    if (U owner = VM::pageOwner(boot, map, frame.id))
      event = owner;
    auto code = parse(pages.get(frame.id));
    check(frame.pc && frame.pc <= code.size(), "saved event pc");
    const auto &cmd = code[frame.pc - 1];
    if (i + 1 == stack.size()) {
      check(cmd.op == 11910, "not a script save");
      break;
    }
    check(cmd.op == 12330, "saved call site");
    const U child = stack[i + 1].id;
    if (cmd.arg(0) == 0) {
      check(word(boot.get(10000 + cmd.arg(1))) == child, "saved common call");
    } else if (cmd.arg(0) == 1) {
      const U ev = cmd.arg(1) == 10005 ? event : U(cmd.arg(1));
      check(mapPage(child, ev, cmd.arg(2)), "saved map call");
    } else {
      // Variables used by an indirect call may have changed in its callee.
      check(cmd.arg(0) == 2 && mapPage(child, 0, 0), "saved indirect call");
    }
  }
}

void checkPlayerName(const World &w, int id) {
  auto it = w.names.find(id);
  check(w.actors.count(id) && it != w.names.end() && !it->second.empty() &&
            it->second.size() <= 48, "saved player name");
}
} // namespace
std::string Save::serialize(const VM &vm, U slot, U gen, U seconds) {
  auto &w = vm.w;
  const bool scripted = vm.wait == Wait::SaveMenu;
  check(gen && slot < 6 && w.route.empty(), "save forbidden");
  if (scripted) {
    check(!vm.fight.active && !vm.execIsParallel && !vm.stack.empty() &&
              vm.lastOp == 11910 && vm.lastPage == vm.stack.back().id &&
              vm.lastPC + 1 == vm.stack.back().pc &&
              w.saveCount >= 0 && w.saveCount < INT32_MAX,
          "script save forbidden");
    checkSaveStack(vm.boot, vm.pages, w.map, vm.currentEvent, vm.stack);
  } else {
    check(w.canSave && vm.wait == Wait::End && vm.stack.empty(), "save forbidden");
  }
  Writer payload;
  auto n = [&](U v) { payload.number(v); };
  n(w.map);
  n(w.x);
  n(w.y);
  n(w.seed);
  n(w.draws); n(w.gold);
  n(w.visible);
  n(w.speed);
  n(w.canMenu);
  n(w.dir);
  // This snapshot resumes after a successful write. The live VM increments
  // separately on confirmation, only after the storage readback succeeds.
  for (int c : {w.saveCount + int(scripted), w.battleCount, w.winCount, w.defeatCount,
                w.escapeCount})
    n(c);
  for (auto &t : w.timers) {
    n(t.frames);
    n(t.running);
    n(t.visible);
    n(t.inBattle);
  }
  payload.effect(w.bgm);
  payload.effect(w.memorizedBgm);
  n(w.eventPos.size());
  for (auto &[k, p] : w.eventPos) {
    n(k.first);
    n(k.second);
    n(p.first);
    n(p.second);
  }
  for (auto x : w.vars)
    n(x);
  for (auto x : w.switches)
    n(x);
  for (auto x : w.items)
    n(x);
  auto list = [&](auto &v) {
    n(v.size());
    for (auto x : v)
      n(x);
  };
  list(w.party);
  list(vm.erased);
  n(w.actors.size());
  for (auto &[id, a] : w.actors) {
    n(id);
    for (auto x : a.values)
      n(x);
    for (auto x : a.bonus)
      n(x);
    list(a.skills);
    list(a.states);
  }
  for (auto names : {&w.names, &w.titles}) {
    n(names->size());
    for (auto &[id, s] : *names) {
      n(id);
      payload.str(s);
    }
  }
  for (auto table : {&w.faces, &w.pictures, &w.settings}) {
    n(table->size());
    for (auto &[key, e] : *table) {
      n(key);
      payload.effect(e);
    }
  }
  n(w.tiles.size());
  for (auto &[k, v] : w.tiles) {
    n(k.first);
    n(k.second);
    n(v);
  }
  // Keep the original v1 bytes for ordinary saves. Version 2 appends only
  // the player-assigned IDs, in canonical set order, inside the same CRC.
  const bool renamed = !vm.playerRenamedActors.empty();
  const bool tinted = vm.screenToneR != 100 || vm.screenToneG != 100 ||
                      vm.screenToneB != 100 || vm.screenToneS != 100 || vm.screenToneRem;
  if (renamed || scripted || tinted) {
    for (int id : vm.playerRenamedActors)
      checkPlayerName(w, id);
    list(vm.playerRenamedActors);
  }
  if (scripted) {
    n(w.canSave);
    n(vm.screenFaded);
    n(vm.currentEvent);
    n(vm.stack.size());
    for (auto frame : vm.stack) {
      n(frame.id);
      n(frame.pc);
    }
  }
  if (tinted) {
    for (int channel : {vm.screenToneR,vm.screenToneG,vm.screenToneB,vm.screenToneS,
                        vm.screenToneStartR,vm.screenToneStartG,vm.screenToneStartB,vm.screenToneStartS,
                        vm.screenToneTargetR,vm.screenToneTargetG,vm.screenToneTargetB,vm.screenToneTargetS,
                        vm.screenToneTotal,vm.screenToneRem}) n(channel);
  }
  Writer file;
  file.out = "RUIN";
  file.number(tinted ? (scripted ? 5 : 4) : scripted ? 3 : renamed ? 2 : 1);
  file.number(60 + payload.out.size());
  file.number(slot);
  file.number(gen);
  file.number(seconds);
  file.out += vm.identity;
  file.out += payload.out;
  file.number(crc(file.out));
  return file.out;
}
SavePreview Save::decodeChecked(const VM &source, Bytes data, U gen, VM *target) {
  Reader r{data.substr(56, data.size() - 60)};
  auto tmp = std::make_unique<World>();
  World &w = *tmp;
  w.map = r.bounded(9999);
  auto dims = source.boot.get(30000 + w.map);
  w.x = r.number();
  w.y = r.number();
  check(w.x < word(dims) && w.y < word(dims, 4), "saved position");
  w.seed = r.number();
  w.draws = r.number();w.gold=r.bounded(999999);
  w.visible = r.bounded(1);
  w.speed = r.bounded(6);
  check(w.speed > 0, "speed");
  w.canMenu = r.bounded(1);
  w.dir = r.bounded(3);
  for (int *c : {&w.saveCount, &w.battleCount, &w.winCount, &w.defeatCount,
                 &w.escapeCount}) {
    *c = r.integer();
    check(*c >= 0, "saved counter");
  }
  for (auto &t : w.timers) {
    t.frames = r.integer();
    check(t.frames >= 0 && t.frames <= 6000 * 60, "saved timer");
    t.running = r.bounded(1);
    t.visible = r.bounded(1);
    t.inBattle = r.bounded(1);
  }
  w.bgm = r.effect();
  w.memorizedBgm = r.effect();
  for (U i = r.bounded(4096); i; i--) {
    U m = r.bounded(9999);
    int ev = r.bounded(9999);
    int px = r.integer(), py = r.integer();
    check(px >= 0 && px < 4096 && py >= 0 && py < 4096 &&
              w.eventPos.emplace(std::make_pair(m, ev), std::make_pair(px, py))
                  .second,
          "saved event position");
  }
  for (auto &x : w.vars) {
    x = r.integer();
    check(x >= -999999 && x <= 999999, "saved variable");
  }
  for (auto &x : w.switches)
    x = r.bounded(1);
  for (auto &x : w.items)
    x = r.bounded(99);
  for (U i = r.bounded(4); i; i--) {
    int id = r.bounded(9999);
    check(source.w.actors.count(id) &&
              std::find(w.party.begin(), w.party.end(), id) == w.party.end(),
          "saved party");
    w.party.push_back(id);
  }
  auto set = [&](auto &v) {
    for (U i = r.bounded(4096); i; i--) {
      U id = r.bounded(9999);
      check(id && v.insert(id).second, "saved set");
    }
  };
  std::set<U> erased;
  set(erased);
  check(r.number() == source.w.actors.size(), "actor count");
  for (size_t i = 0; i < source.w.actors.size(); i++) {
    int id = r.bounded(9999);
    check(source.w.actors.count(id) && !w.actors.count(id), "actor id");
    auto &a = w.actors[id];
    for (auto &x : a.values)
      x = r.integer();
    for (auto &x : a.bonus) {
      x = r.integer();
      check(x >= -999 && x <= 999, "actor bonus");
    }
    check(a.values[0] >= 1 && a.values[0] <= int(word(source.boot.get(75000 + id), 12)) &&
              a.values[4] > 0 && a.values[2] >= 0 &&
              a.values[3] >= 0,
          "actor range");
    for (int k = 10; k < 15; k++)
      if (a.values[k]) {
        check(a.values[k] > 0 && a.values[k] < 2001, "gear");
        source.boot.get(50000 + a.values[k]);
      }
    set(a.skills);
    set(a.states);
    for (int skill : a.skills)
      source.boot.get(120000 + skill);
    for (int state : a.states)
      source.boot.get(130000 + state);
  }
  for (auto names : {&w.names, &w.titles}) {
    for (U i = r.bounded(9999); i; i--) {
      int id = r.bounded(9999);
      check(w.actors.count(id) && names->emplace(id, r.str()).second,
            "name id");
    }
  }
  check(w.names.size() == w.actors.size(), "missing actor");
  for (auto table : {&w.faces, &w.pictures, &w.settings}) {
    for (U i = r.bounded(4096); i; i--) {
      int id = r.bounded(2000000);
      check(table->emplace(id, r.effect()).second, "duplicate effect");
    }
  }
  for (U i = r.bounded(288); i; i--) {
    int layer = r.bounded(1), old = r.bounded(143), v = r.bounded(143);
    check(w.tiles.emplace(std::make_pair(layer, old), v).second,
          "duplicate tile");
  }
  std::set<int> renamed;
  const bool tinted = word(data,4) >= 4;
  const bool scripted = word(data, 4) == 3 || word(data,4) == 5;
  if (word(data, 4) == 2 || scripted || tinted) {
    U count = r.bounded(U(w.actors.size()));
    check(tinted || scripted || (count && r.b.size() == count * 4), "saved name count");
    for (; count; --count) {
      int id = r.bounded(9999);
      checkPlayerName(w, id);
      check(renamed.insert(id).second, "duplicate player name");
    }
  }
  std::vector<Frame> stack;
  U event = 0;
  bool faded = false;
  if (scripted) {
    check(w.saveCount > 0, "saved script counter");
    w.canSave = r.bounded(1);
    faded = r.bounded(1);
    event = r.bounded(9999);
    for (U i = r.bounded(64); i; --i)
      stack.push_back({r.number(), r.number()});
    checkSaveStack(source.boot, source.pages, w.map, event, stack);
  }
  int tone[14]{};
  if (tinted) {
    for (int i=0;i<12;++i) tone[i] = r.bounded(200);
    tone[12] = r.bounded(6000000);
    tone[13] = r.bounded(tone[12]);
  }
  check(r.b.empty(), "trailing save data");
  SavePreview preview{gen, word(data, 20), w.map, U(w.gold), w.party.empty() ? 0 : w.party.front()};
  if (word(data, 4) == 1)
    renamed = legacyRenames(source, source.boot, source.pages, w);
  if (!target)
    return preview;
  repairMapEffects(w);
  VM &vm = *target;
  // Finish all validation before changing the live game, including its
  // transient visual and input state.
  vm.playerRenamedActors = std::move(renamed);
  vm.w = std::move(w);
  vm.show = {};
  vm.erased = std::move(erased);
  vm.fight = {};
  vm.shop = {};
  vm.options.clear();
  vm.cancel = vm.actor = vm.numVar = vm.numDigits = vm.keyVar = vm.liveKeyState = 0;
  vm.keyMask = 0;
  vm.remaining = 0;
  vm.bgmClock60 = 0;
  vm.waitMove = false;
  vm.execStack = nullptr;
  vm.execWaitFrames = nullptr;
  vm.execIsParallel = vm.execYielded = false;
  vm.screenToneR = vm.screenToneG = vm.screenToneB = vm.screenToneS = 100;
  vm.screenToneStartR = vm.screenToneStartG = vm.screenToneStartB = vm.screenToneStartS = 100;
  vm.screenToneTargetR = vm.screenToneTargetG = vm.screenToneTargetB = vm.screenToneTargetS = 100;
  vm.screenToneTotal = vm.screenToneRem = 0;
  if (tinted) {
    int i = 0;
    for (auto channel : {&vm.screenToneR,&vm.screenToneG,&vm.screenToneB,&vm.screenToneS,
                         &vm.screenToneStartR,&vm.screenToneStartG,&vm.screenToneStartB,&vm.screenToneStartS,
                         &vm.screenToneTargetR,&vm.screenToneTargetG,&vm.screenToneTargetB,&vm.screenToneTargetS,
                         &vm.screenToneTotal,&vm.screenToneRem}) *channel = tone[i++];
  }
  vm.screenFaded = faded;
  vm.flashR = vm.flashG = vm.flashB = vm.flashAlpha = 0;
  vm.flashTotal = vm.flashRem = 0;
  vm.shakePower = vm.shakeSpeed = vm.shakeRem = vm.shakeOffsetX = 0;
  vm.text.clear();
  vm.effects.clear();
  vm.pictureMotions.clear();
  vm.stack = std::move(stack);
  vm.parallelSlots.clear();
  vm.overlayPaused = false;
  vm.bindMapInstance();
  vm.currentEvent = event;
  vm.pause(scripted ? Wait::Run : Wait::End);
  return preview;
}
U Save::restore(VM &vm, Bytes data, U slot) {
  return decodeChecked(vm, data, header(data, slot, vm.identity), &vm).generation;
}
SavePreview Save::inspect(const VM &vm, Bytes data, U slot, U side) {
  const auto preview = decodeChecked(vm, data, header(data, slot, vm.identity), nullptr);
  check((preview.generation & 1) == side, "generation");
  return preview;
}
U Save::write(SlotFiles &io, const VM &vm, U slot, U seconds, bool confirmRebuild) {
  check(slot < 6, "slot");
  U newest = 0, damaged = 0;
  for (U i = 0; i < 2; i++) {
    auto b = io.read(slot, i);
    if (!b.empty()) {
      // Even a file with a matching CRC may have a bad event stack. Never
      // overwrite the sole resumable generation on the strength of its header.
      try {
        newest = std::max(inspect(vm, b, slot, i).generation, newest);
      } catch (const std::runtime_error &) {
        damaged |= 1u << i;
      }
    }
  }
  check(newest || !damaged || confirmRebuild, "confirm damaged slot rebuild");
  check(newest + 1 != 0, "generation exhausted");
  U gen = newest + 1;
  auto data = serialize(vm, slot, gen, seconds);
  inspect(vm, data, slot, gen & 1);
  check(io.replace(slot, gen & 1, data) && io.read(slot, gen & 1) == data,
        "write verification");
  // Generation one always occupies side one. Retire stale data only after readback.
  if (!newest && (damaged & 1))
    io.clearDamaged(slot, 0);
  return gen;
}
U Save::load(SlotFiles &io, VM &vm, U slot, bool recover, U *playSeconds) {
  check(slot < 6, "slot");
  std::string best;
  U newest = 0;
  for (U i = 0; i < 2; i++) {
    auto b = io.read(slot, i);
    if (b.empty())
      continue;
    try {
      U g = header(b, slot, vm.identity);
      check((g & 1) == i, "generation");
      if (g > newest) {
        newest = g;
        best = std::move(b);
      }
    } catch (const std::runtime_error &) {
      if (!recover)
        throw;
    }
  }
  check(newest, "no generation");
  U gen;
  try {
    gen = decodeChecked(vm, best, newest, &vm).generation;
  } catch (const std::runtime_error &) {
    // A valid header and CRC cannot guarantee a valid world. Explicit
    // recovery may still use the other, older generation.
    if (!recover)
      throw;
    const U side = (newest & 1) ^ 1;
    best = io.read(slot, side);
    U previous = header(best, slot, vm.identity);
    check(previous < newest && (previous & 1) == side, "generation");
    gen = decodeChecked(vm, best, previous, &vm).generation;
  }
  if (playSeconds)
    *playSeconds = word(best, 20);
  return gen;
}
} // namespace ruina
