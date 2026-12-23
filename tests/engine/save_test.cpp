#include "save.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
using namespace ruina;
struct FakeDisk : SlotFiles {
  std::string files[6][2];
  int fault = 0;
  bool clearDamaged(U slot, U side) override {
    files[slot][side].clear();
    return true;
  }
  std::string read(U slot, U side) override { return files[slot][side]; }
  bool replace(U slot, U side, Bytes data) override {
    if (fault == 1)
      return false;
    files[slot][side] = data.substr(0, fault == 2 ? 100 : data.size());
    return true;
  }
};
std::string read(const char *file) {
  std::ifstream f(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}
template <class F> void refused(F fn) {
  try {
    fn();
  } catch (const std::exception &) {
    return;
  }
  throw std::runtime_error("unexpected success");
}
void putWord(std::string &bytes, size_t pos, U n) {
  for (int i = 0; i < 4; ++i)
    bytes.at(pos + i) = char((n >> (8 * i)) & 255);
}
void reseal(std::string &bytes) {
  putWord(bytes, 8, U(bytes.size()));
  putWord(bytes, bytes.size() - 4, crc(Bytes(bytes).substr(0, bytes.size() - 4)));
}

void testMapEffects(VM &vm, const std::string &original) {
  auto run = [&](U page, U pc) {
    vm.stack = {{page, pc}};
    vm.wait = Wait::Run;
    vm.tick();
  };
  auto roundTrip = [&] {
    Save::restore(vm, Save::serialize(vm, 0, 1, 0), 0);
  };
  const Effect town{11720, "背景・ホルムの町2", {0, 0, 0, 0, 0, 0}};
  vm.w.settings[11720] = town;
  vm.w.settings[11070] = {11070, "", {1, 1}};
  vm.w.eventPos[{31, 18}] = {18, 13};
  vm.w.eventPos[{23, 4}] = {4, 5};
  vm.w.tiles[{0, 102}] = 141;
  vm.w.tiles[{0, 141}] = 102;
  vm.w.tiles[{0, 97}] = 143;
  roundTrip();
  check(vm.w.eventPos.size() == 1 && vm.w.eventPos.count({23, 4}),
        "saved event positions crossed map instances");
  check(!vm.w.tiles.count({0, 102}) && vm.w.tiles.at({0, 97}) == 143,
        "old preview or discovered tile restored incorrectly");
  check(!vm.w.settings.count(11720) && vm.w.settings.count(11070),
        "old town panorama leaked into waterfall cave save");
  vm.enterMapClean(3, 9, 6);
  check(vm.w.eventPos.empty(), "clean map retained moved NPCs");
  vm.w.settings[11720] = town;
  roundTrip();
  check(vm.w.settings.at(11720).text == town.text, "lost valid town panorama");
  run(72, 2); // Transfer followed immediately by Change Parallax.
  check(vm.w.map == 12 && vm.w.settings.at(11720).text == "背景・港2", "port panorama");
  vm.w.eventPos[{12, 1}] = {10, 19};
  run(515, 17);
  check(vm.w.map == 12 && vm.w.y == 20 && vm.w.settings.at(11720).text == "背景・港2" &&
            vm.w.eventPos.count({12, 1}),
        "same-map teleport reset panorama");
  run(493, 280);
  check(vm.w.eventPos.empty(), "moved NPC persisted across transfer");
  check(vm.w.map == 3 && !vm.w.settings.count(11720) && vm.w.settings.count(11070),
        "transfer retained panorama or discarded weather");
  vm.w.settings[11720] = town;
  vm.enterMapClean(23, 15, 12);
  check(!vm.w.settings.count(11720), "clean map retained panorama");

  Save::restore(vm, original, 5);
  vm.screenToneS = 37;
  vm.screenToneR = 124;
  Save::restore(vm, Save::serialize(vm, 5, 1, 0), 5);
  check(vm.screenToneS == 37 && vm.screenToneR == 124, "tone round trip");
  Save::restore(vm, original, 5);
  check(vm.screenToneS == 100, "legacy tone reset");
  std::vector<uint16_t> initial, shown, upper;
  check(vm.mapTileLayers(23, initial, upper), "read cave tiles");
  run(1303, 18); // Distant pillar preview, wait for input, then restore fog.
  check(vm.wait == Wait::Key && vm.mapTileLayers(23, shown, upper) &&
            std::count(shown.begin(), shown.end(), 5141) == 45, "pillar preview");
  run(1303, 20);
  check(vm.mapTileLayers(23, shown, upper) && shown == initial, "pillar preview left fog open");
  Save::restore(vm, original, 5);
  vm.w.tiles[{0, 102}] = 143; // Already discovered before the preview.
  run(1303, 18);
  run(1303, 20);
  check(vm.w.tiles.at({0, 102}) == 143, "preview hid discovered tiles");
  Save::restore(vm, original, 5);
}

void testNames(VM &vm, const std::string &plain) {
  check(word(plain, 4) == 1 && vm.playerRenamedActors.empty(), "default v1");
  const int hero = vm.w.hero();
  const auto scriptName = vm.w.names.at(hero);
  FakeDisk slots;
  Save::write(slots, vm, 0, 3);
  vm.w.names.at(hero) = "旅人甲";
  vm.playerRenamedActors.insert(hero);
  Save::write(slots, vm, 1, 7);
  const auto named = slots.files[1][1];
  check(word(named, 4) == 2 && Save::inspect(vm, named, 1, 1).playSeconds == 7,
        "custom save preview");
  vm.screenFaded = true;
  vm.screenToneR = 0;
  vm.screenToneRem = vm.flashRem = vm.shakeRem = 60;
  vm.flashAlpha = 250;
  vm.shakeOffsetX = -2;
  vm.liveKeyState = 5;
  vm.shop.items = {2};
  Save::load(slots, vm, 0);
  check(vm.w.names.at(hero) == scriptName && vm.playerRenamedActors.empty() &&
            Save::serialize(vm, 5, 2, 20) == plain, "cross-slot name leak");
  check(!vm.screenFaded && vm.screenToneR == 100 && !vm.screenToneRem &&
            !vm.flashAlpha && !vm.flashRem && !vm.shakeRem && !vm.shakeOffsetX &&
            !vm.liveKeyState && vm.shop.items.empty(), "stale slot state");
  Save::load(slots, vm, 1);
  check(vm.w.names.at(hero) == "旅人甲" && vm.playerRenamedActors == std::set<int>{hero} &&
            Save::serialize(vm, 1, 1, 7) == named, "custom name round trip");

  // Reconstruct the old format by removing the one-entry name trailer.
  auto legacy = named;
  legacy.erase(legacy.size() - 12, 8);
  putWord(legacy, 4, 1);
  reseal(legacy);
  vm.playerRenamedActors.clear();
  Save::restore(vm, legacy, 1);
  check(vm.playerRenamedActors == std::set<int>{hero} && vm.w.names.at(hero) == "旅人甲",
        "legacy custom name");
  vm.w.names.at(hero) = scriptName;
  Save::write(slots, vm, 1, 9);
  Save::load(slots, vm, 0);
  Save::load(slots, vm, 1);
  check(vm.playerRenamedActors.count(hero) && vm.w.names.at(hero) == scriptName,
        "matching literal must remain player-supplied");

  auto &broken = slots.files[1][0];
  putWord(broken, broken.size() - 8, 9999);
  reseal(broken);
  Save::load(slots, vm, 0);
  refused([&] { Save::inspect(vm, broken, 1, 0); });

  check(slots.files[1][1] == named, "bad head replaced last usable generation");
  U seconds = 0;
  refused([&] { Save::load(slots, vm, 1, false, &seconds); });
  check(!seconds && vm.playerRenamedActors.empty() && vm.w.names.at(hero) == scriptName,
        "invalid name extension mutated live slot");
  check(Save::load(slots, vm, 1, true, &seconds) == 1 && seconds == 7 &&
            vm.w.names.at(hero) == "旅人甲", "invalid payload recovery");
  check(Save::write(slots, vm, 1, 11) == 2 && slots.files[1][1] == named &&
            Save::load(slots, vm, 1) == 2, "repair invalid payload");
  auto duplicate = named;
  putWord(duplicate, duplicate.size() - 12, 2);
  duplicate.insert(duplicate.size() - 4, named.substr(named.size() - 8, 4));
  reseal(duplicate);
  refused([&] { Save::restore(vm, duplicate, 1); });
  auto truncated = named;
  truncated.erase(truncated.size() - 8, 4);
  reseal(truncated);
  refused([&] { Save::restore(vm, truncated, 1); });
  check(Save::serialize(vm, 1, 1, 7) == named, "extension failure mutated world");
  Save::restore(vm, plain, 5);
  std::cout << "legacy and explicit names, slot isolation, bad payload recovery passed\n";
}

void testScriptSave(VM &vm, Bytes pages, Bytes identity) {
  const auto original = Save::serialize(vm, 5, 2, 20);
  const int previous = vm.w.saveCount;
  // Execute every original 11910 at its recorded instruction boundary.
  // These are isolated command tests, not playthroughs of the endings.
  Archive events(pages, "RUEVENT", identity);
  int total = 0;
  events.each([&](U page, Bytes bytes) {
    auto code = parse(bytes);
    for (U pc = 0; pc < code.size(); ++pc) {
      if (code[pc].op != 11910)
        continue;
      Save::restore(vm, original, 5);
      vm.w.canSave = false;
      refused([&] { Save::serialize(vm, 0, 1, 0); });
      vm.stack.push_back({page, pc});
      vm.wait = Wait::Run;
      vm.tick();
      check(vm.wait == Wait::SaveMenu, "missed script save");
      const auto file = Save::serialize(vm, 0, 1, 25);
      check(word(file, 4) == 3 && Save::inspect(vm, file, 0, 1).playSeconds == 25,
            "script save preview");
      Save::restore(vm, file, 0);
      check(vm.w.saveCount == previous + 1 && !vm.w.canSave && vm.wait == Wait::Run &&
                vm.stack.size() == 1 && vm.stack[0].id == page && vm.stack[0].pc == pc + 1,
            "script save position");
      ++total;
    }
  });
  check(total == 12, "unexpected script save inventory");

  // An actual map event owns both its event ID and the selected branch.
  auto requestSave = [&]() {
    Save::restore(vm, original, 5);
    vm.enterMapClean(40, 0, 0);
    vm.w.sw(20) = 1;
    vm.w.canSave = false;
    vm.wait = Wait::Run;
    vm.tick();
    check(vm.wait == Wait::Choice, "map 40 choice");
    Input choice;
    choice.token = vm.token;
    choice.confirm = true;
    choice.choice = vm.lastPage == 2757 ? 2 : 1;
    vm.tick(choice);
    check(vm.wait == Wait::SaveMenu, "map 40 missing save request");
  };
  requestSave();
  Input cancel;
  cancel.token = vm.token;
  cancel.cancel = true;
  vm.tick(cancel);
  check(vm.w.saveCount == previous && vm.wait != Wait::SaveMenu && !vm.w.canSave,
        "cancelled script save counted or unlocked");
  requestSave();
  Input input;
  input.confirm = true;
  FakeDisk disk;
  disk.fault = 1;
  refused([&] { Save::write(disk, vm, 1, 7); });
  check(vm.w.saveCount == previous && vm.wait == Wait::SaveMenu, "failed script save counted");
  disk.fault = 0;
  vm.w.names.at(vm.w.hero()) = "旅人甲";
  vm.playerRenamedActors.insert(vm.w.hero());
  Save::write(disk, vm, 1, 7);
  check(vm.w.saveCount == previous, "count before acknowledgement");
  auto &file = disk.files[1][1];
  check(word(file, file.size() - 20) == 1, "event ID not retained");
  auto broken = file;
  putWord(broken, broken.size() - 8, 1);
  reseal(broken);
  refused([&] { Save::inspect(vm, broken, 1, 1); });
  refused([&] { Save::restore(vm, broken, 1); });
  check(vm.wait == Wait::SaveMenu, "bad PC mutated live event");
  input.token = vm.token;
  vm.tick(input);
  check(vm.w.saveCount == previous + 1 && vm.wait != Wait::SaveMenu, "save acknowledgement");
  const U page = vm.lastPage, pc = vm.lastPC, hits = vm.hits[11910];
  const Wait after = vm.wait;
  Save::load(disk, vm, 1);
  check(vm.playerRenamedActors.count(vm.w.hero()) && !vm.w.canSave, "script permissions");
  vm.tick();
  check(vm.w.saveCount == previous + 1 && vm.wait == after &&
            vm.lastPage == page && vm.lastPC == pc && vm.hits[11910] == hits,
        "script replayed the save or resumed at a different instruction");

  // Map 28 page 1801 calls common event 20, which can open its own menu.
  Save::restore(vm, original, 5);
  vm.enterMapClean(28, 0, 0);
  vm.stack = {{1801, 39}, {3891, 192}};
  vm.wait = Wait::Run;
  vm.tick();
  const auto nested = Save::serialize(vm, 4, 1, 12);
  vm.stack.front().pc = 1;
  refused([&] { Save::serialize(vm, 4, 1, 12); });
  broken = nested;
  putWord(broken, broken.size() - 16, 1);
  reseal(broken);
  refused([&] { Save::restore(vm, broken, 4); });
  Save::restore(vm, nested, 4);
  check(vm.stack.size() == 2 && vm.stack.front().pc == 39 && vm.stack.back().pc == 193,
        "script return address");
  vm.stack.clear();
  vm.wait = Wait::SaveMenu;
  refused([&] { Save::serialize(vm, 4, 1, 12); });
  Save::restore(vm, original, 5);
  std::cout << "12 script save points, map 40 resume, nested calls and malformed PCs passed\n";
}

void testEventWaits(VM &vm, const std::string &original) {
  auto start = [&](U page, U pc) {
    Save::restore(vm, original, 5);
    vm.w.sw(79) = vm.w.sw(5) = 0;
    vm.stack = {{page, pc}};
    vm.wait = Wait::Run;
    vm.tick();
  };
  // The tutor's dialogue should start only after all three steps, including
  // the restoration of the previous walk speed.
  start(248, 28);
  const int speed = vm.w.speed;
  check(vm.wait == Wait::Run && vm.lastPC == 29 && vm.w.route.size() == 3,
        "did not yield at the movement barrier");
  vm.tick();
  check(vm.wait == Wait::Run && vm.w.speed == speed - 1, "route speed");
  vm.tick();
  check(vm.wait == Wait::Run && vm.w.route.size() == 1, "dialogue too early");
  check(vm.show.hero.left == (128 >> (speed-1)), "speed duration");
  for (int i=1;i<(128 >> (speed-1));++i) {
    vm.tick();
    check(vm.wait == Wait::Run && vm.w.route.size() == 1,"early movement release");
  }
  vm.tick();
  check(vm.wait == Wait::Text && vm.lastPC == 30 && vm.w.speed == speed &&
            vm.w.route.empty(), "dialogue after movement");
  start(2549, 43);
  Input press;
  press.token = vm.token;
  press.confirm = true;
  vm.tick(press);
  press.confirm = false;
  press.dir = 1;
  vm.tick(press);
  check(vm.wait == Wait::Key && vm.token == press.token && !vm.w.var(18),
        "disabled confirm or direction accepted");
  press.dir = -1;
  press.cancel = true;
  vm.tick(press);
  check(vm.wait == Wait::Text && vm.lastPC == 47, "allowed cancel ignored");
  start(226, 81);
  press = {};
  press.token = vm.token;
  press.key = 7;
  vm.tick(press);
  check(vm.wait == Wait::Key && !vm.w.var(18), "disabled Shift accepted");
  press.key = 0;
  press.dir = 2;
  vm.tick(press);
  check(vm.wait == Wait::Text && vm.w.var(18) == 3, "direction key ignored");
  // The invisible guardian's reveal page reads HP and MP from the first
  // slot while the troop interpreter is running, before revealing slot 2.
  Save::restore(vm, original, 5);
  vm.fight.active = true;
  vm.fight.foes.resize(2);
  for (auto &foe : vm.fight.foes) {
    foe.enemy = 140;
    foe.hp = 387;
    foe.maxHp = 600;
    foe.sp = 43;
    foe.maxSp = 80;
  }
  vm.fight.foes[1].hidden = true;
  vm.stack = {{3721, 0}};
  vm.wait = Wait::Run;
  vm.tick();
  check(vm.wait == Wait::Time && vm.show.animation, "guardian animation wait");
  for (int i = 0; i < 180 && vm.wait == Wait::Time; ++i)
    vm.tick();
  check(vm.wait == Wait::Text && vm.w.var(102) == 387 && vm.w.var(104) == 43 &&
            !vm.fight.foes[1].hidden, "troop event could not read enemy HP/MP");
  Save::restore(vm, original, 5);
  // Real map 31 battle scene. The diagonal step contributes to both axes.
  vm.enterMapClean(31,1,1);
  vm.w.eventPos[{31,18}] = {5,6};
  vm.stack = {{2003,61}};
  vm.wait = Wait::Run;
  vm.tick();
  check(vm.moving(), "NPC motion must not finish in the issuing tick");
  for (int i = 0; i < 70 && vm.moving(); ++i) vm.updateVisualTimers();
  check(!vm.moving() && vm.w.eventPos.at({31,18}) == std::make_pair(8,5) &&
            vm.show.actors.at(18).graphic > 0 && vm.show.actors.at(18).dir == 1,
        "map 31 diagonal motion, costume and facing");
  Save::restore(vm, original, 5);
  check(vm.show.actors.empty(), "stale motion after loading");
  vm.stack = {{2762,101}};
  vm.wait = Wait::Run;
  vm.tick();
  check(vm.wait == Wait::Time && vm.show.camera.ty == 320, "credit pan wait");
  for (int i = 0; i < 40; ++i) vm.updateVisualTimers();
  check(vm.show.camera.y == 160, "credit pan midway");
  for (int i = 0; i < 40; ++i) vm.updateVisualTimers();
  check(vm.show.camera.y == 320 && !vm.show.camera.left, "credit pan complete");
  Save::restore(vm, original, 5);
  vm.stack = {{97,281}};
  vm.wait = Wait::Run;
  vm.tick();
  check(vm.wait == Wait::Time && vm.show.animation == 110 && !vm.show.battle,
        "map wind spell wait");
  for (int i = 0; i < 48; ++i) vm.updateVisualTimers();
  check(!vm.show.animation, "map animation completion");
  for (U pc : {14u,45u}) {
    Save::restore(vm, original, 5);
    vm.stack = {{1296,pc}};
    vm.wait = Wait::Run;
    vm.tick();
    check(vm.wait == Wait::Title && vm.show.gameOver == (pc == 14),
          "Game Over and Return to Title must be distinct");
  }
  Save::restore(vm, original, 5);
  std::cout << "movement barrier and script key masks passed\n";
}

// Late-game fixtures, not complete playthroughs from a new game.
// From there all movement, waits, branches, map transfers, save prompts
// and replay setup are executed by the original Japanese event pages.
void testClearFiles(VM &vm, const std::string &original, Bytes boot, Bytes pages, Bytes identity) {
  for (int scenario = 0; scenario < 3; ++scenario) {
    const bool good = scenario != 1;
    const bool skip = scenario == 2;
    const int clears = skip ? 3 : 0;
    Save::restore(vm, original, 5);
    auto &w = vm.w;
    if (good) {
      vm.enterMapClean(3, 1, 3);
      w.var(41) = 505;
      w.sw(1069) = 1;
    } else {
      // Start on the active final gate. Synthetic capped party and healing
      // stock, with no changes to the troop, its HP or its event counters.
      vm.enterMapClean(38, 10, 1);
      w.sw(741) = w.sw(744) = w.sw(750) = w.sw(756) = 1;
      w.var(41) = 370;
      w.items[29] = 90;
      w.party = {3, 5, 6};
      w.var(5) = 5;
      w.var(6) = 6;
      for (int id : w.party)
        for (int i = 2; i <= 9; ++i)
          w.actors.at(id).values[i] = 999;
    }
    check(!w.sw(20), "debug selection must be off");
    w.var(42) = clears;
    w.gold = 151;
    w.var(26) = 105;
    w.items[201] = 11;
    w.items[202] = 7;
    w.actors.at(120).skills.insert(410);
    w.actors.at(86).skills.insert(106);
    if (good) {
      w.actors.at(5).bonus[0] = 7;
      w.actors.at(5).values[4] += 7;
    }
    const int hero = w.hero();
    bool leave = false, finalKey = false;
    int cueFrames = 0, endStage = 0;
    std::set<std::string> cards;
    for (int i = 0; i < 23000 && vm.wait != Wait::SaveMenu; ++i) {
      Input in;
      in.token = vm.token;
      in.confirm = vm.wait == Wait::Text || vm.wait == Wait::End ||
                   vm.wait == Wait::Choice || vm.wait == Wait::Key;
      if (vm.wait == Wait::Battle) {
        check(!good && vm.fight.troop == 180, "unexpected battle at final gate");
        in.choice = vm.fight.actorIdx == 0 && w.items[29] ? 4 :
                    vm.fight.round < 4 ? 1 : 0;
        in.skill = 29;
        in.target = 0;
      }
      if (vm.wait == Wait::Choice) {
        if (vm.lastPage == 79 && vm.lastPC == 4)
          leave = true;
        else
          check(vm.lastPage == 1 && vm.lastPC == 32, "unexpected ending choice");
        in.choice = 0; // Leave town, then Save clear data.
      }
      if (w.bgm.text == (good ? "main1" : "overture")) {
        ++cueFrames;
        endStage = std::max(endStage, w.var(460));
        for (auto &[id, picture] : w.pictures)
          if (picture.text.compare(0, 3, good ? "EDB" : "EDA") == 0)
            cards.insert(picture.text);
        if (skip && vm.wait == Wait::Time)
          in.key = 5;
      }
      if (vm.wait == Wait::Key) {
        check(vm.lastPage == (good ? 2764u : 2758u), "wrong ending key page");
        finalKey = true;
      }
      vm.tick(in);
    }
    check(vm.wait == Wait::SaveMenu && vm.lastPage == 1 && vm.lastPC == 34 &&
              leave == good && finalKey, "ending did not open clear-data save");
    if (!good) {
      check(vm.fight.settled && vm.fight.abort && w.var(308) == 10 &&
                w.var(155) > w.var(308) && w.var(155) == vm.fight.round,
            "final battle periodic counter or true ending branch");
      std::cout << "Final gate -> troop 180 -> 40, turns=" << w.var(155) << "\n";
    }
    check(w.var(42) == clears + 1 && bool(w.sw(1080)) == good &&
              w.sw(916 + hero), "ending and origin flags");
    if (skip)
      check(cueFrames < 300, "hold did not skip the credits");
    else {
      const int expected = good ? 7246 : 12350;
      check(cueFrames >= expected && cueFrames <= expected + 6, "MIDI end time");
      check(endStage >= (good ? 61 : 62) && cards.size() >= (good ? 10u : 20u),
            "missing parallel credits cards");
    }
    FakeDisk disk;
    Save::write(disk, vm, 3, 733);
    const int saves = w.saveCount + 1;
    std::cout << (good ? "Good" : "True") << " ending, credits frames=" << cueFrames
              << " cards=" << cards.size() << " stage=" << endStage << "\n";
    VM next(boot, pages, identity, 91);
    for (int option = 0; option < 3; ++option) {
      U duration = 0;
      Save::load(disk, next, 3, false, &duration);
      auto &nw = next.w;
      check(duration == 733 && nw.saveCount == saves && next.wait == Wait::Run &&
                next.stack.size() == 1 && next.stack.back().id == 1 &&
                next.stack.back().pc == 35, "clear file should resume after save");
      bool replay = false, inherit = false, chosen = false, companion = false;
      const U forgetBefore = next.hits[10440];
      for (int i = 0; i < 2500 && next.wait != Wait::End; ++i) {
        Input in;
        in.token = next.token;
        in.confirm = next.wait == Wait::Text || next.wait == Wait::Choice ||
                     next.wait == Wait::Name || next.wait == Wait::Key;
        if (next.wait == Wait::Choice) {
          in.choice = 0;
          if (next.lastPage == 1 && next.lastPC == 32) {
            in.choice = 1;
            replay = true;
          } else if (next.lastPage == 1 && next.lastPC == 45) {
            in.choice = option;
            inherit = true;
          } else if (next.lastPage == 2 && next.lastPC == 11) {
            in.choice = option == 2 ? 1 : 0;
            companion = true;
          } else if (next.lastPage == 3 && next.lastPC == 31) {
            chosen = true;
          }
        }
        next.tick(in);
      }
      check(replay && inherit && chosen && companion == (clears >= 3) &&
                next.wait == Wait::End && nw.map == 23 && nw.saveCount == saves &&
                nw.party.size() == 1 && nw.hero() == 3 &&
                nw.var(42) == clears + 1 && nw.var(41) == 1 &&
                !nw.sw(1069) && nw.sw(916 + hero), "replay did not reach the cave");
      check(nw.gold == (option == 1 ? 75 : 0) && nw.var(26) == (option == 0 ? 52 : 0) &&
                nw.items[201] == (option == 0 ? (clears >= 3 ? 5 : 3) : 0) &&
                nw.items[202] == (option == 0 ? (clears >= 3 ? 3 : 2) : 0),
            "replay inheritance amounts");
      check(!nw.actors.at(120).skills.count(410) && !nw.actors.at(86).skills.count(106) &&
                next.hits[10440] - forgetBefore >= 120 * 410 &&
                (!good || nw.actors.at(5).bonus[0] == (companion && option == 2 ? 0 : 7)),
            "skill purge or companion training");
      std::cout << "  replay option=" << option << " clears=" << nw.var(42)
                << " map=" << nw.map << " SP=" << nw.var(26) << " gold=" << nw.gold
                << " marks=" << nw.items[201] << "/" << nw.items[202] << "\n";
    }
  }
  Save::restore(vm, original, 5);
}

// The normal final battle entry is map 38 event 15 (10,1), unlocked by
// page 2741. Use an isolated solo opening party for the defeat case.
void testLastBattle(VM &vm, const std::string &original, bool equipped) {
  Save::restore(vm, original, 5);
  vm.enterMapClean(38, 10, 1);
  auto &w = vm.w;
  w.sw(741) = w.sw(744) = w.sw(750) = 1;
  w.var(41) = 370;
  check(!w.sw(20) && w.party.size() == 1, "boss fixture");
  auto &hero = w.actors.at(w.hero());
  check(!w.items.at(788) && !hero.skills.count(39), "unexpected crystal shard");
  if (equipped)
    hero.values[14] = 788;
  int defeats = w.defeatCount;
  bool fighting = false;
  for (int i = 0; i < 3000 && w.defeatCount == defeats; ++i) {
    Input in;
    in.token = vm.token;
    in.confirm = vm.wait == Wait::Text || vm.wait == Wait::End ||
                 vm.wait == Wait::Choice || vm.wait == Wait::Battle;
    in.choice = 0;
    if (vm.wait == Wait::Battle) {
      check(bool(hero.skills.count(39)) == equipped,
            "final skill must follow shard ownership, even when worn");
      check(vm.fight.troop == 180 && w.var(308) == 10 &&
                w.actors.at(w.hero()).values[2] > 0,
            "periodic troop page returned control to a dead party");
      fighting = true;
    }
    vm.tick(in);
  }
  check(fighting && w.defeatCount == defeats + 1 && !vm.fight.active &&
            w.var(155) >= 1, "battle defeat through troop page");
  Save::restore(vm, original, 5);
}

int main() try {
  auto boot = read("work/bake/boot.bin"), pages = read("work/bake/pages.bin"),
       id = read("work/bake/identity.bin");
  VM vm(boot, pages, id, 42);
  FakeDisk disk;
  refused([&] { Save::write(disk, vm, 5, 10); });
  for (int i = 0; i < 500 && vm.wait != Wait::End; i++) {
    Input in;
    in.token = vm.token;
    in.confirm = true;
    in.choice = 0;
    vm.tick(in);
  }
  check(vm.w.map == 23 && vm.wait == Wait::End, "natural save point");
  if (!vm.w.route.empty())
    refused([&] { Save::write(disk, vm, 0, 1); });
  for (int t = 0; t < 60 && !vm.w.route.empty(); ++t)
    vm.tick();
  check(vm.w.route.empty(), "movement did not finish");
  // The opening can leave a scripted tint. Exercise it separately before
  // constructing the deliberately neutral v1/v2/v3 compatibility fixtures.
  const auto natural = Save::serialize(vm,5,1,0);
  Save::restore(vm,natural,5);
  check(natural == Save::serialize(vm,5,1,0),"opening tone");
  vm.screenToneR = vm.screenToneG = vm.screenToneB = vm.screenToneS = 100;
  vm.screenToneTotal = vm.screenToneRem = 0;
  for (U slot = 0; slot < 6; slot++) {
    Save::write(disk, vm, slot, 10);
    Save::write(disk, vm, slot, 20);
    check(Save::load(disk, vm, slot) == 2, "generation");
    check(Save::serialize(vm, slot, 2, 20) == disk.files[slot][0],
          "save round trip");
  }
  auto original = disk.files[5][0];
  for (int defect = 0; defect < 4; ++defect) {
    Save::restore(vm, original, 5);
    auto &actor = vm.w.actors.at(1);
    if (defect == 0) actor.values[0] = 99;
    if (defect == 1) actor.values[4] = 0;
    if (defect == 2) actor.skills.insert(9000);
    if (defect == 3) actor.states.insert(9000);
    auto invalid = Save::serialize(vm, 5, 2, 20);
    refused([&] { Save::restore(vm, invalid, 5); });
  }
  for (auto trap : {Frame{2160, 71}, Frame{2579, 30}, Frame{3059, 28}, Frame{83, 12}}) {
    Save::restore(vm, original, 5);
    vm.w.party = {2};
    vm.w.actors.at(2).values[2] = 1;
    vm.w.vars[93] = 500;
    vm.stack = {trap};
    vm.wait = Wait::Run;
    vm.tick();
    check(vm.show.gameOver && vm.wait == Wait::Title && vm.stack.empty(),
          "fatal map event did not stop interpreter");
    refused([&] { Save::write(disk, vm, 0, 1); });
    auto x = vm.w.x;
    Input move{};
    move.token = vm.token;
    move.dir = 1;
    vm.tick(move);
    check(vm.wait == Wait::Title && vm.w.x == x, "movement after trap");
  }
  Save::restore(vm, original, 5);
  for (auto pair : {Frame{2741, 289}, Frame{3960, 200}}) {
    vm.w.party = {8};
    vm.w.vars[81] = 8;
    vm.w.actors.at(8).values[2] = 1;
    vm.stack = {pair};
    vm.wait = Wait::Run;
    vm.tick();
    check(!vm.show.gameOver && vm.w.actors.at(8).values[2] > 0,
          "paired immediate revival interrupted");
    Save::restore(vm, original, 5);
  }
  testMapEffects(vm, original);
  testNames(vm, original);
  testScriptSave(vm, pages, id);
  testEventWaits(vm, original);
  testClearFiles(vm, original, boot, pages, id);
  testLastBattle(vm, original, false);
  testLastBattle(vm, original, true);
  vm.language = 2;
  for (size_t i : {0, 4, 12, 24, 56, 512}) {
    auto bad = original;
    bad[i] ^= 1;
    refused([&] { Save::restore(vm, bad, 5); });
    check(Save::serialize(vm, 5, 2, 20) == original, "load mutated world");
  }
  refused([&] { Save::restore(vm, original, 4); });
  disk.fault = 1;
  refused([&] { Save::write(disk, vm, 5, 30); });
  disk.fault = 2;
  refused([&] { Save::write(disk, vm, 5, 30); });
  refused([&] { Save::load(disk, vm, 5); });
  check(Save::load(disk, vm, 5, true) == 2 && vm.language == 2, "recovery");
  disk.files[4][0][65] ^= 1;
  refused([&] { Save::load(disk, vm, 4); });
  check(Save::load(disk, vm, 4, true) == 1, "older generation");
  const auto safe = disk.files[4][1];
  disk.fault = 0;
  check(Save::write(disk, vm, 4, 33) == 2 && disk.files[4][1] == safe &&
            Save::load(disk, vm, 4) == 2, "repair damaged even side");
  disk.files[4][1] = "bad";
  const auto even = disk.files[4][0];
  check(Save::write(disk, vm, 4, 34) == 3 && disk.files[4][0] == even,
        "repair damaged odd side");
  disk.files[4][0] = disk.files[4][1] = "broken";
  refused([&] { Save::write(disk, vm, 4, 35); });
  check(Save::write(disk, vm, 4, 35, true) == 1 && disk.files[4][0].empty() &&
            Save::load(disk, vm, 4) == 1, "confirmed rebuild");
  std::cout << "six slots, corruption, short write, capacity failure, recovery "
               "passed\n";
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
