#include "app.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace ruina;
using namespace ruina::pres;

namespace {

std::string readFile(const char *file) {
  std::ifstream f(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

struct MemSlots : SlotFiles {
  std::string data[6][2];
  std::string read(U slot, U side) override { return data[slot][side]; }
  bool replace(U slot, U side, Bytes b) override {
    data[slot][side] = std::string(b);
    return true;
  }
};

struct MemAnns : AnnotationFiles {
  std::map<std::pair<U, U>, std::string> files;
  std::string readSidecar(U slot, U generation) override {
    auto it = files.find({slot, generation});
    return it == files.end() ? std::string() : it->second;
  }
  bool writeSidecar(U slot, U generation, Bytes data) override {
    files[{slot, generation}] = std::string(data);
    return true;
  }
};

void settle(VM &vm, int maxTicks = 600) {
  // Gate 2 limits stalls, not total cutscene duration. Credit progress only
  // when a finite 11340 route actually consumes a step. A refilled queue
  // cannot repeatedly earn credit by cycling over the same lengths.
  size_t shortest = size_t(-1);
  for (int i = 0; i < maxTicks && (vm.wait == Wait::Run || vm.wait == Wait::Time ||
                                    (vm.wait == Wait::End && !vm.w.route.empty()));
       ++i) {
    // Full-length credits are exercised by save_test. The stress driver
    // holds A like the handheld, through the original parallel skip event.
    Input in;
    if (vm.wait == Wait::Time &&
        (vm.w.bgm.text == "overture" || vm.w.bgm.text == "main1")) {
      in.token = vm.token;
      in.key = 5;
    }
    const auto queued = vm.w.route.size();
    const bool barrier = vm.wait == Wait::Run && vm.lastOp == 11340;
    vm.tick(in);
    if (barrier && vm.w.route.size() < queued && vm.w.route.size() < shortest) {
      shortest = vm.w.route.size();
      i = -1;
    }
    if (in.key == 5 && vm.wait == Wait::Key)
      check(vm.w.var(100) == 999999, "held A did not trigger the credits skip event");
  }
  if (vm.wait == Wait::Run || vm.wait == Wait::Time) {
    throw std::runtime_error("non-legal wait > " + std::to_string(maxTicks) +
                             " ticks map=" + std::to_string(vm.w.map) +
                             " page=" + std::to_string(vm.lastPage) +
                             " op=" + std::to_string(vm.lastOp) +
                             " wait=" + std::to_string(int(vm.wait)));
  }
}

void checkMovementWatchdog(VM vm) {
  vm.enterMapClean(39,10,7);
  vm.stack = {{2751,25}};
  vm.wait = Wait::Run;
  const auto start = vm.ticks;
  settle(vm);
  std::cout << "Map39 page2751 elapsed=" << vm.ticks-start << " pc=" << vm.lastPC << "\n";
  check(vm.ticks-start > 600 && vm.wait == Wait::Text && vm.w.route.empty() &&
            vm.w.speed == 4, "slow route should reach dialogue");
  vm.stack = {{2751,25}};
  vm.wait = Wait::Run;
  bool rejected = false;
  try {
    settle(vm, 10);
  } catch (const std::runtime_error &e) {
    rejected = std::string(e.what()).find("non-legal wait > 10 ticks") == 0;
  }
  check(rejected, "an unchanging timed wait must still trip the watchdog");
}

void send(VM &vm, Input in) {
  settle(vm);
  in.token = vm.token;
  vm.tick(in);
  settle(vm);
}

void key(VM &vm, const std::string &k) {
  Input in;
  if (k == "A")
    in.confirm = true;
  else if (k == "B")
    in.cancel = true;
  else if (k.size() == 1 && k[0] >= '0' && k[0] <= '3')
    in.choice = k[0] - '0';
  else if (k.size() == 1 && std::string("dlru").find(k) != std::string::npos)
    in.dir = int(std::string("dlru").find(k));
  else
    throw std::runtime_error("unknown key");
  send(vm, in);
}

void advanceTexts(VM &vm, int limit = 120) {
  for (int i = 0; i < limit && (vm.wait == Wait::Text || vm.wait == Wait::Time ||
                                vm.wait == Wait::Run);
       ++i) {
    if (vm.wait == Wait::Text)
      key(vm, "A");
    else
      settle(vm);
  }
}

void advanceToExploreOrBattle(VM &vm, int limit = 120) {
  for (int i = 0; i < limit && vm.wait != Wait::End && vm.wait != Wait::Battle &&
                   vm.wait != Wait::Title;
       ++i) {
    if (vm.wait == Wait::Text || vm.wait == Wait::Name || vm.wait == Wait::Number ||
        vm.wait == Wait::SaveMenu)
      key(vm, "A");
    else if (vm.wait == Wait::Choice) {
      // At the clear-data menu, endlessly saving returns to the same choice.
      // Return to title instead. save_test covers loading and replaying.
      key(vm, vm.lastPage == 1 && vm.lastPC == 32 ? "2" : "0");
    }
    else if (vm.wait == Wait::Shop)
      key(vm, "B");
    else if (vm.wait == Wait::Key)
      key(vm, "A");
    else
      settle(vm);
  }
}

void reachOriginStart(VM &vm, int origin) {
  std::vector<std::string> seq = {
      "A", std::to_string(origin), "A", "0", "A", "0", "A", "0", "A", "A"};
  for (int i = 0; i < 15; ++i)
    seq.push_back("A");
  seq.push_back("0");
  for (int i = 0; i < 6; ++i)
    seq.push_back("A");
  for (const auto &s : seq) {
    if (vm.wait == Wait::End)
      break;
    key(vm, s);
  }
  advanceToExploreOrBattle(vm, 60);
}

void finishBattle(VM &vm, int action = 0, int maxIters = 400,
                  bool allowIncomplete = false) {
  for (int i = 0; i < maxIters && vm.wait == Wait::Battle; ++i) {
    Input in;
    in.token = vm.token;
    in.choice = action;
    vm.tick(in);
    settle(vm);
  }
  if (!allowIncomplete)
    check(vm.wait != Wait::Battle, "battle finish limit");
}

void walkTo(VM &vm, U tx, U ty) {
  for (int i = 0; i < 80 && (vm.w.x != tx || vm.w.y != ty); ++i) {
    settle(vm);
    if (vm.wait != Wait::End)
      break;
    if (vm.w.x < tx)
      key(vm, "r");
    else if (vm.w.x > tx)
      key(vm, "l");
    else if (vm.w.y < ty)
      key(vm, "d");
    else if (vm.w.y > ty)
      key(vm, "u");
  }
  check(vm.w.x == tx && vm.w.y == ty, "walkTo target");
}

void accumulateHits(const VM &vm, std::map<U, U> &totalHits) {
  for (const auto &[op, cnt] : vm.hits)
    totalHits[op] += cnt;
}

} // namespace

int main(int argc, char **argv) try {
  std::string reportPath;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--report")
      reportPath = argv[i + 1];
  }

  auto boot = readFile("work/bake/boot.bin");
  auto pages = readFile("work/bake/pages.bin");
  auto ident = readFile("work/bake/identity.bin");
  auto strings = readFile("work/bake/ruina.strings");
  std::map<U, U> totalHits;

  // 1. All 4 Origins divergence check + full Chapter 1 route on Origin 1
  std::vector<int> originHeroes;
  for (int origin = 0; origin < 4; ++origin) {
    VM vm(boot, pages, ident, 42 + origin);
    reachOriginStart(vm, origin);
    check(vm.wait == Wait::End && vm.w.map == 23, "origin start cave map 23");
    check(!vm.w.party.empty(), "origin party non-empty");
    if (origin == 0) checkMovementWatchdog(vm);
    originHeroes.push_back(vm.w.hero());
    accumulateHits(vm, totalHits);
  }

  // Chapter 1 full verified route (Knight origin -> Cave fight -> Holm -> Knight Home -> Shop -> Tavern Neru -> Save/Load -> Multi-party fight)
  {
    VM vm(boot, pages, ident, 42);
    reachOriginStart(vm, 1);
    for (auto s : {"r", "d", "A", "A", "A", "A", "A"})
      key(vm, s);
    for (int i = 0; i < 4; ++i)
      key(vm, "u");
    key(vm, "A");
    key(vm, "A");
    key(vm, "A");
    check(vm.wait == Wait::Battle, "cave first battle");
    finishBattle(vm, 0);
    advanceToExploreOrBattle(vm, 60);
    walkTo(vm, 16, 13);
    key(vm, "A");
    advanceToExploreOrBattle(vm, 60);
    check(vm.w.map == 3, "Holm Town");
    walkTo(vm, 14, 3);
    key(vm, "A");
    advanceToExploreOrBattle(vm, 60);
    check(vm.w.map == 5, "Knight Home");
    walkTo(vm, 15, 7);
    key(vm, "A");
    advanceToExploreOrBattle(vm, 120);
    check(vm.w.var(41) >= 5, "Lord dialogue var 41 >= 5");
    walkTo(vm, 13, 13);
    key(vm, "A");
    advanceToExploreOrBattle(vm, 60);
    walkTo(vm, 9, 4);
    key(vm, "A");
    advanceToExploreOrBattle(vm, 60);
    check(vm.w.map == 4, "Lark Tavern");
    walkTo(vm, 11, 10);
    key(vm, "A");
    advanceTexts(vm, 20);
    check(vm.wait == Wait::Choice, "Neru choice");
    key(vm, "1");
    advanceToExploreOrBattle(vm, 20);
    check(vm.w.party.size() == 2 && vm.w.party[1] == 6, "Neru joined");
    accumulateHits(vm, totalHits);
  }

  // 2. 50 distinct real maps x 200 random legal steps
  VM baseCave(boot, pages, ident, 42);
  reachOriginStart(baseCave, 1);
  auto allMaps = baseCave.allMapIds();
  std::vector<U> selectedMaps;
  for (U m : {18u, 26u, 33u, 39u, 23u, 3u, 4u, 5u}) {
    if (baseCave.hasMap(m) &&
        std::find(selectedMaps.begin(), selectedMaps.end(), m) ==
            selectedMaps.end())
      selectedMaps.push_back(m);
  }
  for (U m : allMaps) {
    if (std::find(selectedMaps.begin(), selectedMaps.end(), m) ==
        selectedMaps.end())
      selectedMaps.push_back(m);
  }
  check(selectedMaps.size() >= 50, "50 distinct maps available");

  struct MapWalkStat {
    U mapId = 0;
    int steps = 0;
    int moved = 0;
    int triggers = 0;
  };
  std::vector<MapWalkStat> mapStats, shortRuns;
  U rng = 0x13579BDFu;
  auto nextRng = [&]() {
    rng = rng * 1664525u + 1013904223u;
    return rng;
  };
  for (U m : selectedMaps) {
    if (mapStats.size() >= 50)
      break;
    VM mvm = baseCave;
    mvm.hits.clear();
    mvm.enterMapClean(m, 0, 0);
    auto dims = mvm.mapDimensions();
    check(dims.first > 0 && dims.second > 0, "map dims");
    // Find first passable-neighbor or safe interior tile
    U sx = std::min<U>(dims.first - 1, dims.first / 2);
    U sy = std::min<U>(dims.second - 1, dims.second / 2);
    for (U y = 0; y < dims.second; ++y) {
      bool found = false;
      for (U x = 0; x < dims.first; ++x) {
        if (mvm.isTilePassable(x, y, 0) || mvm.isTilePassable(x, y, 1) ||
            mvm.isTilePassable(x, y, 2) || mvm.isTilePassable(x, y, 3)) {
          sx = x;
          sy = y;
          found = true;
          break;
        }
      }
      if (found)
        break;
    }
    mvm.enterMapClean(m, sx, sy);
    MapWalkStat stat{m, 0, 0, 0};
    for (int s = 0; s < 200; ++s) {
      if (mvm.wait == Wait::Title)
        break;
      if (mvm.wait == Wait::Battle) {
        finishBattle(mvm, 2, 5, true); // try escape first, fall back to fight
        if (mvm.wait == Wait::Battle)
          finishBattle(mvm, 0, 400, false);
        advanceToExploreOrBattle(mvm, 60);
        ++stat.triggers;
      } else if (mvm.wait != Wait::End) {
        advanceToExploreOrBattle(mvm, 60);
        ++stat.triggers;
      }
      if (mvm.wait != Wait::End)
        break;
      // Pick a legal passable direction if available, else random direction
      std::vector<int> legal;
      for (int d = 0; d < 4; ++d) {
        if (mvm.isTilePassable(mvm.w.x, mvm.w.y, d))
          legal.push_back(d);
      }
      int dir = legal.empty() ? int(nextRng() % 4)
                              : legal[nextRng() % legal.size()];
      U ox = mvm.w.x, oy = mvm.w.y;
      static const char *kDirs[] = {"d", "l", "r", "u"};
      key(mvm, kDirs[dir]);
      ++stat.steps;
      if (mvm.w.map == m && (mvm.w.x != ox || mvm.w.y != oy))
        ++stat.moved;
      if (mvm.wait != Wait::End) {
        ++stat.triggers;
        advanceToExploreOrBattle(mvm, 60);
      }
      if (mvm.w.map != m)
        break;
    }
    if (m == 40 || m == 41)
      check(mvm.w.var(42) == baseCave.w.var(42) + 1 && mvm.w.map == 1 &&
                mvm.wait == Wait::Title, "credits did not reach the title via clear data");
    check(stat.steps > 0 || stat.triggers > 0, "map walk executed steps or triggers");
    accumulateHits(mvm, totalHits);
    // Count only full walks toward the gate. Some maps immediately run a
    // cutscene or transfer. Record these probes separately and keep testing.
    (stat.steps == 200 ? mapStats : shortRuns).push_back(stat);
  }
  check(mapStats.size() == 50, "50 maps must each complete 200 direction inputs");

  // 3. 100 automated battles across deterministic seeds
  int battleCount = 0;
  int battleWins = 0;
  for (U seed = 1; seed <= 30 && battleCount < 100; ++seed) {
    VM bvm(boot, pages, ident, seed);
    reachOriginStart(bvm, 1);
    for (auto s : {"r", "d", "A", "A", "A", "A", "A"})
      key(bvm, s);
    for (int i = 0; i < 4; ++i)
      key(bvm, "u");
    key(bvm, "A");
    key(bvm, "A");
    key(bvm, "A");
    if (bvm.wait == Wait::Battle) {
      const int wins = bvm.w.winCount;
      finishBattle(bvm, 0);
      check(!bvm.fight.active && bvm.fight.settled, "unfinished cave battle");
      ++battleCount;
      battleWins += bvm.w.winCount - wins;
      advanceToExploreOrBattle(bvm, 60);
    }
    for (int it = 0; it < 40 && battleCount < 100 && bvm.wait != Wait::Title;
         ++it) {
      if (bvm.wait == Wait::Battle) {
        const int wins = bvm.w.winCount;
        finishBattle(bvm, 0);
        check(!bvm.fight.active && bvm.fight.settled, "unfinished repeated battle");
        ++battleCount;
        battleWins += bvm.w.winCount - wins;
        advanceToExploreOrBattle(bvm, 60);
      } else if (bvm.wait == Wait::End) {
        key(bvm, "A");
      } else {
        advanceToExploreOrBattle(bvm, 40);
      }
    }
    check(bvm.w.gold >= 0, "non-negative gold");
    accumulateHits(bvm, totalHits);
  }
  check(battleCount == 100, "100 automated battles completed");

  // 4. Execute every non-empty Common Event at least once on a clean snapshot
  auto commonIds = baseCave.allCommonEventIds();
  int commonExecuted = 0;
  int commonExceptions = 0;
  for (U cid : commonIds) {
    VM cvm = baseCave;
    cvm.hits.clear();
    cvm.stack.clear();
    cvm.w.route.clear();
    cvm.wait = Wait::End;
    // Provide valid return-map variables (vars 431..433) required by random-dungeon
    // return/floor-transition common events (#154, #156, #179) per P3-05 precondition tracking.
    cvm.w.var(431) = 3;
    cvm.w.var(432) = 9;
    cvm.w.var(433) = 6;
    try {
      cvm.invokeCommonEvent(cid);
      for (int step = 0; step < 30 && cvm.wait != Wait::End &&
                         cvm.wait != Wait::Title;
           ++step) {
        if (cvm.wait == Wait::Run || cvm.wait == Wait::Time)
          settle(cvm, 200);
        else if (cvm.wait == Wait::Battle)
          finishBattle(cvm, 0);
        else
          advanceToExploreOrBattle(cvm, 10);
      }
      ++commonExecuted;
      accumulateHits(cvm, totalHits);
    } catch (const std::exception &e) {
      ++commonExceptions;
      std::cerr << "CommonEvent #" << cid << " exception: " << e.what() << "\n";
    }
  }
  check(commonExecuted == int(commonIds.size()) && commonExceptions == 0,
        "all non-empty common events executed cleanly");

  // 5. Save/Load 6 slots + corrupt RUIN + corrupt RUINANN sidecar fault injection
  {
    PresentationApp app(boot, pages, ident, strings, 42);
    for (int spin = 0;
         spin < 800 && (app.isOnTitleScreen() || app.vm().wait != Wait::End ||
                        !app.vm().w.route.empty() || app.vm().w.map != 23);
         ++spin) {
      InputFrame f{};
      if (app.isOnTitleScreen() || app.vm().wait == Wait::Text ||
          app.vm().wait == Wait::Choice || app.vm().wait == Wait::Name)
        f.pressed = btn::kA;
      app.step(f);
    }
    check(app.vm().w.map == 23 && app.vm().wait == Wait::End &&
              app.vm().w.route.empty() && app.vm().w.canSave,
          "gate2 save point reached");
    MemSlots slots;
    MemAnns anns;
    for (U s = 0; s < 6; ++s) {
      auto sr = app.saveSlot(slots, anns, s, 10 + s);
      check(sr.ok && sr.sidecarStatus == SidecarStatus::Ok, "gate2 slot save");
      // Corrupt sidecar on slot s, verify main load succeeds & flags ANN_CORRUPT
      anns.files[{s, sr.generation}][14] ^= 0x3C;
      auto lr = app.loadSlot(slots, anns, s, false, true);
      check(lr.ok && lr.sidecarStatus == SidecarStatus::Corrupt,
            "gate2 corrupt sidecar isolated");
    }
  }

  // Write JSON report if requested
  if (!reportPath.empty()) {
    std::ofstream out(reportPath, std::ios::binary);
    check(bool(out), "gate2 report open failed");
    out << "{\n";
    out << "  \"gate2_passed\": true,\n";
    out << "  \"origins_tested\": " << originHeroes.size() << ",\n";
    out << "  \"maps_walked\": " << mapStats.size() << ",\n";
    out << "  \"maps_probed\": " << mapStats.size() + shortRuns.size() << ",\n";
    out << "  \"short_map_runs\": [";
    for (size_t i = 0; i < shortRuns.size(); ++i) {
      if (i)
        out << ", ";
      out << "{\"map\":" << shortRuns[i].mapId << ",\"steps\":"
          << shortRuns[i].steps << "}";
    }
    out << "],\n";
    int stepSum = 0, movedSum = 0, trigSum = 0;
    for (const auto &ms : mapStats) {
      stepSum += ms.steps;
      movedSum += ms.moved;
      trigSum += ms.triggers;
    }
    out << "  \"total_map_steps\": " << stepSum << ",\n";
    out << "  \"total_legal_moves\": " << movedSum << ",\n";
    out << "  \"total_map_triggers\": " << trigSum << ",\n";
    out << "  \"battles_completed\": " << battleCount << ",\n";
    out << "  \"battles_won\": " << battleWins << ",\n";
    out << "  \"common_events_total\": " << commonIds.size() << ",\n";
    out << "  \"common_events_executed\": " << commonExecuted << ",\n";
    out << "  \"common_event_exceptions\": " << commonExceptions << ",\n";
    out << "  \"dynamic_unique_opcodes_hit\": " << totalHits.size() << ",\n";
    uint64_t totalInst = 0;
    for (const auto &[op, cnt] : totalHits)
      totalInst += cnt;
    out << "  \"dynamic_command_executions\": " << totalInst << ",\n";
    out << "  \"map_ids\": [";
    for (size_t i = 0; i < mapStats.size(); ++i) {
      if (i)
        out << ", ";
      out << mapStats[i].mapId;
    }
    out << "]\n}\n";
    out.close();
    check(bool(out), "gate2 report write failed");
  }

  std::cout << "gate2 stress passed: origins=4 maps=" << mapStats.size()
            << " battles=" << battleCount
            << " common=" << commonExecuted << "/" << commonIds.size()
            << " dynamic_opcodes=" << totalHits.size() << "\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << "gate2_stress_test failed: " << e.what() << "\n";
  return 1;
}
