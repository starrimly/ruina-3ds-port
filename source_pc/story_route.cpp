// Input-only scripted route runner. Uses the same core and baked data as the
// handheld.
#include "save.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <queue>
#include <sstream>
using namespace ruina;
std::string read(const std::string &name) {
  std::ifstream f("work/bake/" + name + ".bin", std::ios::binary);
  check(bool(f), "missing bake");
  return {std::istreambuf_iterator<char>(f), {}};
}
struct Play {
  VM &v;
  std::ostream &log;
  std::string recent, puzzleAnswer;
  const char *cacheFile = nullptr;
  Play(VM &vm, std::ostream &trace) : v(vm), log(trace) {}
  int count = 0, transitionFrames = 0;
  void status(std::ostream &o) {
    auto &w = v.w;
    o << "m" << w.map << " " << w.x << "," << w.y << " s" << w.var(41) << " w"
      << int(v.wait) << " p" << v.lastPage << ":" << v.lastPC << " t" << v.ticks
      << " b" << w.winCount << "/" << w.battleCount << " " << w.gold << "G";
    for (int id : w.party) {
      auto &a = w.actors.at(id);
      o << " " << id << "L" << a.values[0] << "(" << a.values[2] << "/"
        << a.values[4] << "," << a.values[3] << ")";
    }
    if (v.wait == Wait::Battle)
      o << " battle" << v.fight.troop << " hp" << v.fight.totalHp();
    if (v.wait == Wait::Choice)
      for (auto &x : v.choices())
        o << " |" << x.id << x.text;
    o << "\n";
  }
  bool tactics = false;
  int escapeFrom = 0;
  std::deque<Input> queue;
  std::map<std::string, std::vector<Input>> plans;
  // Predetermined choices used by the long regression for individual fights.
  // Even these commands are validated and resolved by the game VM.
  int plannedTroop = 0;
  std::deque<Input> scripted;
  void plan() {
    if (plannedTroop && int(v.fight.troop) == plannedTroop) {
      check(!scripted.empty() && v.fight.round == 0, "empty or late plan");
      queue.swap(scripted);
      plannedTroop = 0;
      return;
    }
    std::ostringstream tag;
    tag << v.w.draws << "." << v.fight.troop << "." << v.fight.round;
    for (auto id : v.w.party) {
      tag << "." << id;
      for (auto j : v.w.actors.at(id).values)
        tag << "." << j;
    }
    for (auto &f : v.fight.foes)
      tag << "." << f.enemy << "." << f.hp;
    tag << "." << v.w.items[22];
    auto label = tag.str();
    auto &best = plans[label];
    if (best.empty()) {
      int high = INT32_MIN;
      std::vector<int> enemies;
      for (int i = 0; i < int(v.fight.foes.size()); ++i)
        if (v.fight.foes[i].present())
          enemies.push_back(i);
      std::stable_sort(enemies.begin(), enemies.end(), [&](int i, int j) {
        return v.fight.foes[i].hp < v.fight.foes[j].hp;
      });
      U seed = 421;
      auto pick = [&](int n) {
        seed = seed * 1664525 + 1013904223;
        return int((seed >> 7) % n);
      };
      for (int k = 0; k < 64; k++) {
        VM clone = v;
        std::vector<Input> trial;
        int index = 0;
        do {
          auto &bt = clone.fight;
          Input a;
          a.token = clone.token;
          a.choice = 0;
          if (bt.actorIdx < clone.w.party.size()) {
            int id = clone.w.party[bt.actorIdx];
            auto &h = clone.w.actors.at(id);
            int which = k == 0 ? 0
                        : k % 4 == 0
                            ? pick(int(enemies.size()))
                            : (index / ((k % 3) + 1)) % int(enemies.size());
            a.target = enemies[which];
            std::vector<int> spells;
            for (int sid : h.skills)
              if (clone.skillUsableInBattle(sid) &&
                  clone.skillSpCost(sid) <= h.values[3] &&
                  clone.battleScope(3, sid) >= 0 &&
                  clone.battleScope(3, sid) <= 1)
                spells.push_back(sid);
            if (!spells.empty() && k > 0 && pick(4)) {
              a.choice = 3;
              a.skill = spells[pick(int(spells.size()))];
            }
            if (k > 8 && pick(12) == 0)
              a.choice = 1;
            if (k > 8 && clone.remainingBattleItems(22) > 0 && pick(7) == 0) {
              int t = 0;
              for (int ally : clone.w.party) {
                auto &val = clone.w.actors.at(ally).values;
                if (val[2] > 0 && val[4] - val[2] >= 22) {
                  a.choice = 4;
                  a.target = t;
                  a.skill = 22;
                  break;
                }
                ++t;
              }
            }
          }
          if (bt.troop == 29 && bt.actorIdx < clone.w.party.size() &&
              clone.w.actors.at(clone.w.party[bt.actorIdx]).skills.count(410)) {
            a.choice = 3;
            a.skill = 410;
            a.target = -1;
          }
          trial.push_back(a);
          clone.tick(a);
          index++;
        } while (clone.wait == Wait::Battle &&
                 clone.fight.round == v.fight.round && index < 6);
        if (index >= 6)
          continue;
        int score = 0;
        for (int id : v.w.party) {
          auto &h = clone.w.actors.at(id);
          auto &start = v.w.actors.at(id);
          score += 4 * (h.values[2] - start.values[2]) +
                   3 * (h.values[3] - start.values[3]);
          if (!h.values[2])
            score -= 200;
          score -= int(h.states.size()) * 10;
        }
        for (int j : enemies) {
          auto &f = clone.fight.foes[j];
          score += 3 * (v.fight.foes[j].hp - f.hp) + (f.hp <= 0 ? 36 : 0);
        }
        score -= 70 * (v.w.items[22] - clone.w.items[22]);
        if (score > high) {
          high = score;
          best = trial;
        }
        if (clone.fight.presentCount() == 0 && k > 1 && high > 0)
          break;
      }
      check(!best.empty(), "no executable order");
      if (cacheFile) {
        std::ofstream f(cacheFile, std::ios::app);
        f << label << " " << best.size();
        for (auto &a : best)
          f << " " << a.choice << " " << a.target << " " << a.skill;
        f << "\n";
      }
    }
    queue.assign(best.begin(), best.end());
  }
  void cached() {
    if (!cacheFile)
      return;
    std::ifstream f(cacheFile);
    std::string tag;
    int n;
    while (f >> tag >> n) {
      check(n > 0 && n < 6, "bad order length");
      auto &v = plans[tag];
      v.resize(n);
      for (auto &a : v)
        f >> a.choice >> a.target >> a.skill;
    }
  }
  void step(Input a = {}) {
    // R28 plays explicit 11010/11020 fades, including those during the
    // multi-cycle endurance run. Keep the old interpreter budget independent
    // of these extra presentation frames and bound their total separately.
    if (v.wait == Wait::Time && v.show.fadeLeft && (v.lastOp == 11010 || v.lastOp == 11020))
      ++transitionFrames;
    if (++count - transitionFrames > 4900000 || transitionFrames > 1800000)
      throw std::runtime_error("run limit");
    a.token = v.token;
    log << "@" << v.ticks << " " << int(v.wait) << " " << a.confirm << " "
        << a.cancel << " " << a.dir << " " << a.choice << " " << a.target << " "
        << a.skill << " " << a.key << " " << a.number << "\n";
    const bool inBattle = v.fight.active;
    const int before = v.fight.round;
    v.tick(a);
    // Trace only the live VM. Tactics can evaluate many discarded copies.
    if (log && v.fight.active && !inBattle) {
      // Include inputs to opening troop events which can change HP or visibility
      // before the first manual command. These are observations, not overrides.
      log << "conditions " << v.w.battleCount << " " << v.w.var(42) << " "
          << v.w.var(43) << " " << int(v.w.sw(751)) << " " << int(v.w.sw(1110)) << "\n";
      log << "encounter " << v.w.battleCount << " troop " << v.fight.troop;
      for (const auto &foe : v.fight.foes)
        log << " " << foe.enemy << "," << foe.hp << "," << foe.sp << "," << foe.hidden;
      log << "\n";
    }
    if (log && inBattle && (v.fight.round != before || !v.fight.active)) {
      log << (v.fight.round != before ? "round " : "settle ")
          << v.w.battleCount << " " << v.fight.troop << " " << v.fight.round;
      for (int id : v.w.party) {
        const auto &stats = v.w.actors.at(id).values;
        log << " a" << id << "," << stats[2] << "," << stats[3];
      }
      for (const auto &f : v.fight.foes)
        log << " f" << f.enemy << "," << f.hp << "," << f.sp << "," << f.hidden;
      for (const auto &e : v.fight.turnLogs)
        log << " x" << int(e.kind) << "," << e.actorId << "," << e.foeIndex
            << "," << e.enemyId << "," << e.skillOrItemId << "," << e.value
            << "," << e.extra << "," << e.defeated << "," << e.missed
            << "," << e.critical;
      log << "\n";
    }
  }
  void next(bool fight = true) {
    int k = 0;
    while (true) {
      if (++k > 24000)
        throw std::runtime_error("idle limit");
      Input a;
      switch (v.wait) {
      case Wait::Run:
      case Wait::Time:
        break;
      case Wait::Name:
        if (v.nameInputActor() == 28)
          a.name = puzzleAnswer;
        [[fallthrough]];
      case Wait::Text:
        log << "text " << v.text << "\n";
        recent = v.text;
        a.confirm = true;
        break;
      case Wait::End:
        if (v.w.route.empty())
          return;
        break;
      case Wait::Battle: {
        if (!fight)
          return;
        if (v.fight.round > 150)
          throw std::runtime_error("battle limit");
        if (escapeFrom == int(v.fight.troop) && v.fight.escape &&
            v.fight.plans.empty()) {
          a.choice = 2;
          break;
        }
        if (tactics) {
          if (queue.empty())
            plan();
          a = queue.front();
          queue.pop_front();
          break;
        }
        int best = -1;
        for (int i = 0; i < int(v.fight.foes.size()); i++)
          if (v.fight.foes[i].present() &&
              (best < 0 || v.fight.foes[best].hp > v.fight.foes[i].hp))
            best = i;
        a.choice = 0;
        a.target = best;
        break;
      }
      default:
        return;
      }
      step(a);
    }
  }
  std::vector<int> paths() {
    auto [width, height] = v.mapDimensions();
    std::vector<int> prev(width * height, -1);
    std::queue<int> q;
    int s = v.w.y * width + v.w.x;
    prev[s] = 4;
    q.push(s);
    int delta[] = {int(width), -1, 1, -int(width)};
    while (!q.empty()) {
      int p = q.front();
      q.pop();
      for (int d = 0; d < 4; d++) {
        int j = p + delta[d];
        if (j < 0 || j >= int(prev.size()) || prev[j] != -1)
          continue;
        if (!v.isTilePassable(p % width, p / width, d))
          continue;
        prev[j] = d;
        q.push(j);
      }
    }
    return prev;
  }
  bool go(int x, int y) {
    auto [width, height] = v.mapDimensions();
    check(x >= 0 && y >= 0 && x < int(width) && y < int(height),
          "out of bounds");
    auto prev = paths();
    int delta[] = {int(width), -1, 1, -int(width)};
    int s = v.w.y * width + v.w.x, cur = y * width + x;
    std::vector<int> rev;
    while (cur != s) {
      int dir = prev[cur];
      if (dir < 0)
        return false;
      rev.push_back(dir);
      cur -= delta[dir];
    }
    U m = v.w.map;
    while (!rev.empty()) {
      Input in;
      in.dir = rev.back();
      rev.pop_back();
      step(in);
      next();
      if (v.wait != Wait::End || v.w.map != m)
        return false;
    }
    return v.w.x == U(x) && v.w.y == U(y);
  }
  void describe() {
    status(std::cout);
    if (v.wait == Wait::End) {
      auto prev = paths();
      auto [width, height] = v.mapDimensions();
      for (auto &e : v.visibleEvents())
        if (e.pageId && e.x >= 0 && e.y >= 0 && e.x < int(width) &&
            e.y < int(height) && prev[e.y * width + e.x] >= 0)
          std::cout << e.id << "(" << e.x << "," << e.y << ")"
                    << (e.trigger ? "!" : "") << " ";
      std::cout << "\n";
    }
    if (!recent.empty())
      std::cout << recent << "\n";
  }
  void run(std::string key) {
    Input a;
    log << "# " << key << " ";
    status(log);
    if (key[0] == 'V' || key[0] == 'E') {
      int id, value;
      check(sscanf(key.c_str() + 1, "%d,%d", &id, &value) == 2,
            "expected Vvar,value or Eactor,exp");
      check((key[0] == 'V' ? v.w.var(id) : v.w.actors.at(id).values[1]) ==
                value,
            "unexpected story variable or EXP");
      return;
    }
    if (key[0] == 'F') {
      int id, value;
      char trailing;
      check(sscanf(key.c_str() + 1, "%d,%d%c", &id, &value, &trailing) == 2 &&
                (value == 0 || value == 1),
            "expected Fswitch,0 or Fswitch,1");
      check(int(v.w.sw(id)) == value, "unexpected story switch");
      return;
    }
    if (key[0] == 'G') {
      check(v.w.items.at(std::stoi(key.substr(1))) > 0, "missing item");
      return;
    }
    if (key[0] == 'Z') {
      puzzleAnswer = key.substr(1);
      return;
    }
    if (key[0] == 'X') {
      escapeFrom = std::stoi(key.substr(1));
      return;
    }
    if (key[0] == 'H') {
      check(!plannedTroop && scripted.empty() && queue.empty() && tactics,
            "plan pending or tactics off");
      plannedTroop = std::stoi(key.substr(1));
      check(plannedTroop > 0, "invalid troop");
      return;
    }
    if (key[0] == 'C') {
      check(plannedTroop &&
                sscanf(key.c_str() + 1, "%d,%d,%d", &a.choice, &a.target,
                       &a.skill) == 3 &&
                a.choice >= 0 && a.choice <= 4,
            "invalid order");
      scripted.push_back(a);
      return;
    }
    if (key == "TOWN_RELOAD") {
      check(v.w.map == 3 && v.wait == Wait::End && v.w.canSave && v.w.canMenu,
            "town menu save required");
      const auto data = Save::serialize(v, 3, 1, 733);
      Save::restore(v, data, 3);
      check(Save::serialize(v, 3, 1, 733) == data, "town save round trip changed");
      next();
      return;
    }
    if (key == "RELOAD") {
      check(v.wait == Wait::SaveMenu, "save prompt required");
      auto data = Save::serialize(v, 3, 1, 733);
      Save::restore(v, data, 3);
      next();
      return;
    }
    if (key == "T") {
      tactics = true;
      return;
    }
    if (key == "?") {
      describe();
      return;
    }
    if (key == "I") {
      for (int i = 1; i < int(v.w.items.size()); ++i)
        if (v.w.items[i])
          std::cout << i << v.itemName(i) << "x" << v.w.items[i] << " ";
      std::cout << "\n";
      return;
    }
    if (key == "P") {
      for (auto id : v.w.party) {
        auto &h = v.w.actors.at(id);
        std::cout << id << v.w.names.at(id) << " ";
        for (auto u : h.values)
          std::cout << u << " ";
        for (auto s : h.skills)
          std::cout << s << v.skillName(s) << " ";
        std::cout << "\n";
      }
      return;
    }
    if (key == "A")
      a.confirm = true;
    else if (key == "B")
      a.cancel = true;
    else if (key[0] == 'K')
      a.key = std::stoi(key.substr(1));
    else if (key[0] == 'N') {
      a.number = std::stoi(key.substr(1));
      a.confirm = true;
    } else if (key[0] == 'W') {
      for (int j = std::stoi(key.substr(1)); j > 0; j--)
        step();
      next();
      return;
    } else if (key[0] == '@' || key[0] == '~' || key[0] == 'e') {
      int x = -1, y = -1;
      if (key[0] == 'e') {
        for (auto &e : v.visibleEvents())
          if (e.id == U(std::stoi(key.substr(1)))) {
            x = e.x;
            y = e.y;
          }
      } else
        sscanf(key.c_str() + 1, "%d,%d", &x, &y);
      check(v.wait == Wait::End, "not walking");
      check(go(x, y), "blocked");
      if (key[0] == '~')
        return;
      a.confirm = true;
    } else if (key[0] == 'i' || key[0] == 'q' || key[0] == 's') {
      int id = 0, p = 0, t = 0;
      sscanf(key.c_str() + 1, "%d,%d,%d", &id, &p, &t);
      if (!p)
        p = v.w.hero();
      check(v.runMainMenuAction(key[0] == 'i'   ? 0
                                : key[0] == 's' ? 2
                                                : 1,
                                p, t ? t : p, id),
            "menu action");
      next();
      return;
    } else if (key[0] == '+' || key[0] == '-') {
      check(v.wait == Wait::Shop, "not shopping");
      a.choice = key[0] == '+' ? 0 : 1;
      a.number = 1;
      sscanf(key.c_str() + 1, "%d,%d", &a.target, &a.number);
    } else if (key[0] == 'v' || key[0] == 'f') {
      int n = std::stoi(key.substr(1));
      std::cout << key << "=" << (key[0] == 'v' ? v.w.var(n) : int(v.w.sw(n)))
                << " ";
      return;
    } else if (key.size() == 1 &&
               std::string("dlru").find(key) != std::string::npos)
      a.dir = int(std::string("dlru").find(key));
    else if (key[0] == '=') {
      check(v.w.map == U(std::stoi(key.substr(1))), "map mismatch");
      return;
    } else {
      check(v.wait == Wait::Choice, "not a choice");
      a.choice = std::stoi(key);
      check(std::any_of(
                v.choices().begin(), v.choices().end(),
                [&](auto &c) { return c.id == a.choice && a.choice != 4; }),
            "bad choice");
    }
    step(a);
    next();
  }
};
int main(int argc, char **argv) try {
  check(argc >= 2 && argc <= 4, "usage: story_route INPUT [TRACE [CACHE]]");
  std::ifstream file(argv[1]);
  check(bool(file), "cannot open route");
  std::ofstream trace;
  if (argc >= 3) {
    trace.open(argv[2]);
    check(bool(trace), "cannot write trace");
  }
  std::ostream sink(nullptr);
  auto b = read("boot"), p = read("pages"), i = read("identity");
  VM vm(b, p, i, 42);
  Play play(vm, argc >= 3 ? trace : sink);
  if (argc >= 4) {
    play.cacheFile = argv[3];
    play.cached();
  }
  std::string key, line;
  int stage = -1, pos = 0;
  try {
    play.next();
    while (std::getline(file, line)) {
      auto hash = line.find('#');
      if (hash != std::string::npos)
        line.resize(hash);
      int repeat = 1;
      if (!line.empty() && line[0] == '*') {
        repeat = std::stoi(line.substr(1));
        check(repeat >= 1 && repeat < 10000, "bad repeat count");
        line = line.substr(line.find(' '));
      }
      for (int n = 0; n < repeat; ++n) {
        std::istringstream input(line);
        while (input >> key) {
          ++pos;
          play.run(key);
          if (vm.w.var(41) != stage) {
            stage = vm.w.var(41);
            std::cout << "input " << pos << " ";
            play.status(std::cout);
          }
        }
      }
    }
    check(play.scripted.empty() && !play.plannedTroop && play.queue.empty(),
          "unused orders");
    check(pos > 0 && file.eof(), "empty or unreadable route");
  } catch (const std::exception &e) {
    std::cout << "STOP " << pos << " " << key << " " << e.what() << "\n";
    play.describe();
    return 1;
  }
  std::cout << "completed " << pos << " inputs, " << play.count << " ticks, "
            << play.transitionFrames << " transition frames, " << vm.hits.size() << " opcodes\n";
  play.status(std::cout);
  play.status(trace);
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
