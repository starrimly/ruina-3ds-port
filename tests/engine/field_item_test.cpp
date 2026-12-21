#include "vm.hpp"
#include "field_items.hpp"
#include "field_skills.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

using namespace ruina;

namespace {
std::string readFile(const char *path) {
  std::ifstream file(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

void settle(VM &vm) {
  for (int i = 0; i < 300 && (vm.wait == Wait::Run || vm.wait == Wait::Time); ++i)
    vm.tick();
  check(vm.wait != Wait::Run && vm.wait != Wait::Time, "field event timed out");
}

void confirm(VM &vm, int choice = -1) {
  Input in;
  in.token = vm.token;
  in.confirm = true;
  in.choice = choice;
  vm.tick(in);
  settle(vm);
}

void use(VM &vm, int id) {
  const int hero = vm.w.hero();
  check(vm.canUseFieldSwitch(id), "unavailable item");
  vm.setOverlayPaused(true);
  check(vm.runMainMenuAction(0, hero, hero, id), "field use failed");
  check(!vm.runMainMenuAction(0, hero, hero, id), "double use");
  vm.setOverlayPaused(false);
  settle(vm);
}

void fieldSkills(const VM &base) {
  int count = 0;
  for (int sid = 1; sid <= 430; ++sid) {
    if (!fieldSkillSwitch(sid))
      continue;
    ++count;
    check(base.skillUsableInBattle(sid) == (sid == 408),
          "Japanese field and battle occasion flags");
  }
  check(count == 19 && !fieldSkillSwitch(39) && !fieldSkillSwitch(403) &&
        !fieldSkillSwitch(410), "field, passive and battle-only skills");
  for (int sid : {8, 10}) {
    VM vm = base;
    constexpr int actor = 6;
    auto &caster = vm.w.actors.at(actor);
    check(caster.skills.count(sid) && !vm.canUseFieldSkill(actor, sid),
          "actor 6 knows recipe but is not in party");
    vm.w.party = {vm.w.hero(), actor};
    const int sw = sid == 8 ? 45 : 50;
    const U destination = sid == 8 ? 13 : 19;
    const int sp = caster.values[3];
    check(vm.canUseFieldSkill(actor, sid) && !vm.skillUsableInBattle(sid),
          "cooking and synthesis are field skills");
    vm.w.sw(sw) = 1;
    check(!vm.runMainMenuAction(2, actor, 0, sid), "pending field switch reused");
    vm.w.sw(sw) = 0;
    caster.states.insert(1);
    check(!vm.runMainMenuAction(2, actor, 0, sid), "KO skill user");
    caster.states.erase(1);
    vm.setOverlayPaused(true);
    check(vm.runMainMenuAction(2, actor, 0, sid) && vm.w.sw(sw) &&
          !vm.runMainMenuAction(2, actor, 0, sid), "one targetless switch dispatch");
    vm.setOverlayPaused(false);
    settle(vm);
    check(vm.w.map == destination && vm.wait == Wait::End && !vm.w.sw(sw) &&
          !vm.w.canMenu && caster.values[3] == sp, "original crafting map, switch reset and MP");
    check(vm.w.var(51) == int(base.w.map) && vm.w.var(52) == int(base.w.x) &&
          vm.w.var(53) == int(base.w.y), "crafting return coordinates");
    if (sid == 8) {
      check(vm.w.var(57) == 25, "actor 6 cooking variant");
      Input right;
      right.token = vm.token;
      right.dir = 2;
      vm.tick(right);
      settle(vm);
    }
    confirm(vm);
    if (vm.wait == Wait::Text)
      confirm(vm);
    check(vm.wait == Wait::Choice, "original exit prompt");
    confirm(vm, 0);
    check(vm.w.map == base.w.map && vm.w.x == base.w.x && vm.w.y == base.w.y &&
          vm.wait == Wait::End && vm.w.canMenu, "crafting return to original position");
  }
  VM vm = base;
  int actor = vm.w.hero();
  auto &a = vm.w.actors.at(actor);
  a.skills.insert({4, 39, 403});
  a.values[3] = 3;
  check(!vm.runMainMenuAction(2, actor, 0, 4) && !vm.w.sw(27) &&
        !vm.runMainMenuAction(2, actor, actor, 39) && !vm.w.sw(153) &&
        !vm.runMainMenuAction(2, actor, actor, 403) &&
        !vm.runMainMenuAction(2, actor, 0, 10), "cost, occasion, passive and learning checks");
  a.values[14] = 783;
  check(vm.runMainMenuAction(2, actor, 0, 4) && a.values[3] == 1 &&
        vm.w.sw(27), "field spell honors half MP cost");
  std::cout << "Actor 6 cooking and synthesis, both map returns and field skill guards passed\n";
}
} // namespace

int main() try {
  const auto boot = readFile("work/bake/boot.bin"), pages = readFile("work/bake/pages.bin"),
             identity = readFile("work/bake/identity.bin");
  VM vm(boot, pages, identity, 42);
  for (int i = 0; i < 100 && vm.wait != Wait::End; ++i)
    confirm(vm, 0);
  check(vm.w.map == 23 && vm.wait == Wait::End, "natural cave entry");
  fieldSkills(vm);
  const int hero = vm.w.hero();
  const int oil = vm.w.items[14], lamps = vm.w.items[10];
  check(oil >= 1 && lamps == 1 && !vm.w.sw(24), "initial lamp inventory");
  check(!vm.canUseFieldSwitch(-1) && !vm.canUseFieldSwitch(2001) &&
            !vm.canUseFieldSwitch(14), "invalid slot or oil itself");
  vm.w.canMenu = false;
  check(!vm.runMainMenuAction(0, hero, hero, 10), "used lamp from disabled menu");
  vm.w.canMenu = true;

  use(vm, 10);
  check(vm.wait == Wait::Text && vm.lastPage == vm.commonEventPage(114) && !vm.w.sw(23),
        "lamp did not enter original event");
  confirm(vm);
  check(vm.wait == Wait::End && vm.w.sw(24) && vm.w.items[14] == oil - 1 &&
            vm.w.items[10] == lamps, "lamp fuel");
  use(vm, 10);
  check(vm.wait == Wait::Text, "already lit message");
  confirm(vm);
  check(vm.wait == Wait::Choice && vm.choices().size() == 2, "extinguish choice");
  confirm(vm, 1);
  check(vm.wait == Wait::End && !vm.w.sw(24) && vm.w.items[14] == oil - 1, "extinguish");

  vm.w.items[14] = 0;
  use(vm, 10);
  check(vm.wait == Wait::Text && vm.lastPage == vm.commonEventPage(114), "out of fuel message");
  confirm(vm);
  check(vm.wait == Wait::End && !vm.w.sw(24) && vm.w.items[10] == lamps, "out of fuel");

  const U x = vm.w.x, y = vm.w.y;
  use(vm, 20);
  check(vm.w.map == 17 && !vm.w.canMenu && vm.wait == Wait::End, "open notebook");
  confirm(vm);
  check(vm.wait == Wait::Text, "notebook exit prompt");
  confirm(vm);
  check(vm.wait == Wait::Choice, "notebook exit choice");
  confirm(vm, 0);
  check(vm.w.map == 23 && vm.w.x == x && vm.w.y == y && vm.w.canMenu &&
            vm.wait == Wait::End, "return from notebook");

  vm.w.items[11] = 1;
  use(vm, 11);
  for (int i = 0; i < 30 && vm.wait == Wait::End; ++i) {
    vm.tick();
    settle(vm);
  }
  check(vm.wait == Wait::Text && vm.lastPage == vm.commonEventPage(117), "rope fallback");
  confirm(vm);
  check(!vm.w.sw(22) && vm.w.items[11] == 1 && vm.wait == Wait::End, "rope reset");

  // Map 23, event 4. The wall is revealed but the rope is not attached.
  // A new contact page must fire without walking off the point and back.
  vm.w.x = 10;
  vm.w.y = 10;
  vm.w.var(41) = 5; // Required story stage on this event page.
  vm.w.sw(84) = vm.w.sw(120) = 1;
  vm.w.sw(104) = vm.w.sw(119) = 0;
  use(vm, 11);
  check(vm.wait == Wait::Text && vm.lastPage != vm.commonEventPage(117) &&
            !vm.w.sw(22), "stationary rope point did not claim tool");
  confirm(vm);
  check(vm.w.sw(104) && !vm.w.sw(120), "rope point did not resolve");
  for (int i = 0; i < 10 && vm.wait == Wait::Text; ++i)
    confirm(vm);
  check(vm.wait == Wait::End, "rope point return");

  vm.w.items[56] = 2;
  use(vm, 56);
  check(vm.wait == Wait::Text && vm.lastPage == vm.commonEventPage(134) &&
            vm.w.items[56] == 1, "single use sealed chest");
  check(fieldSwitchUses(319) < 0 && fieldSwitchUses(8) < 0 && fieldSwitchUses(13) < 0,
        "battle-only or blank metadata");
  std::cout << "Lamp fuel, extinguish, dark cave, notebook round trip, rope and sealed chest passed\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << "field_item_test failed: " << e.what() << "\n";
  return 1;
}
