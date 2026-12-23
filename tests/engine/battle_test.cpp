#include "save.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
using namespace ruina;
namespace {
std::string read(const char *file) {
  std::ifstream f(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}
std::string boot, pages, ident;

void settle(VM &vm) {
  for (int i = 0; i < 10000 && (vm.wait == Wait::Run || vm.wait == Wait::Time);
       i++)
    vm.tick();
  check(vm.wait != Wait::Run && vm.wait != Wait::Time, "settle");
}
void press(VM &vm, const std::string &key) {
  settle(vm);
  Input in;
  in.token = vm.token;
  if (key == "A")
    in.confirm = true;
  else if (key.size() == 1 && key[0] >= '0' && key[0] <= '3')
    in.choice = key[0] - '0';
  else if (key.size() == 1 && std::string("dlru").find(key) != std::string::npos)
    in.dir = int(std::string("dlru").find(key));
  else
    throw std::runtime_error("key");
  vm.tick(in);
  settle(vm);
}
// Reaches the first cave encounter (map 23 at 16,9) through real inputs.
void reach(VM &vm, int origin) {
  std::vector<std::string> keys = {"A", std::to_string(origin), "A", "0", "A",
                                   "0", "A", "0",              "A", "A"};
  for (int i = 0; i < 15; i++)
    keys.push_back("A");
  keys.push_back("0");
  for (int i = 0; i < 6; i++)
    keys.push_back("A");
  for (auto k : {"r", "d", "A", "A", "A", "A", "A"})
    keys.push_back(k);
  for (int i = 0; i < 4; i++)
    keys.push_back("u");
  keys.push_back("A");
  keys.push_back("A");
  keys.push_back("A");
  for (auto &k : keys)
    press(vm, k);
  check(vm.wait == Wait::Battle && vm.w.map == 23, "first encounter");
}
Input attack(VM &vm, int target = -1) {
  Input in;
  in.token = vm.token;
  in.choice = 0;
  in.target = target;
  return in;
}
void finish(VM &vm, int action) {
  for (int i = 0; i < 200 && vm.wait == Wait::Battle; i++) {
    Input in;
    in.token = vm.token;
    in.choice = action;
    vm.tick(in);
  }
  check(vm.wait != Wait::Battle, "battle never ended");
  settle(vm);
}
// Real inputs after the first battle until a wanted troop appears.
bool seek(VM &vm, U troop) {
  for (int i = 0; i < 4000; i++) {
    if (vm.wait == Wait::Title)
      return false;
    if (vm.wait == Wait::Battle) {
      if (vm.fight.troop == troop)
        return true;
      Input in;
      in.token = vm.token;
      in.choice = 0;
      vm.tick(in);
      continue;
    }
    if (vm.wait == Wait::Run || vm.wait == Wait::Time) {
      vm.tick();
      continue;
    }
    Input in;
    in.token = vm.token;
    in.confirm = true;
    in.choice = 0;
    vm.tick(in);
  }
  return false;
}

void command(VM &vm, int action, int id = 0, int target = 0) {
  auto in = attack(vm, target);
  in.choice = action;
  in.skill = id;
  vm.tick(in);
}

int events(const VM &vm, BattleLogEvent::Kind kind) {
  return int(std::count_if(vm.fight.turnLogs.begin(), vm.fight.turnLogs.end(),
                           [=](const auto &log) { return log.kind == kind; }));
}

// Controlled single-round fixtures. The combatants use Japanese database
// records, with HP, level, equipment and initiative overridden where stated.
void mechanics(const VM &base) {
  using Kind = BattleLogEvent::Kind;
  int id = base.w.hero();
  for (U troop : {307u, 265u, 149u, 167u}) {
    for (int hp : {1, 49, 0}) {
      VM vm = base;
      vm.fight.troop = troop;
      vm.fight.ranPages = {0, 2, 3};
      const size_t page = troop == 265 ? 3 : 1;
      vm.fight.ranPages.erase(page);
      vm.w.sw(159) = 1;
      vm.fight.foes.resize(9, vm.fight.foes.front());
      auto &target = vm.fight.foes[troop == 265 ? 7 : 0];
      target.hp = hp;
      target.maxHp = 5000;
      // Returning from an event causes the normal troop-page dispatcher to run.
      vm.fight.baseStack = vm.stack.size();
      Archive events(pages, "RUEVENT", ident);
      vm.stack.push_back({1, U(parse(events.get(1)).size())});
      vm.wait = Wait::Run;
      vm.tick();
      check(bool(vm.fight.ranPages.count(page)) == (hp == 0),
            "zero HP page fired for a live enemy or missed death");
    }
  }
  {
    VM vm = base;
    vm.w.party = {id,17};
    auto &guest = vm.w.actors.at(17);
    guest.states.clear();
    guest.values[2] = guest.values[4];
    command(vm,1);
    check(vm.fight.round == 1 && vm.fight.actorIdx != 1 &&
          std::any_of(vm.fight.turnLogs.begin(),vm.fight.turnLogs.end(),[](const auto &event) {
            return event.actorId == 17 && (event.kind == Kind::ActorAttack || event.kind == Kind::ActorSkill);
          }), "Darim must act without a manual command");
  }
  // R34-05. Give guests the specified Japanese learnings, enough MP,
  // and a durable enemy so a one-hit kill cannot outweigh support.
  for (int guest : {105, 17, 18, 106, 107, 114, 115, 116, 101}) {
    VM vm = base;
    vm.w.party = {id, guest};
    auto &ally = vm.w.actors.at(id);
    auto &actor = vm.w.actors.at(guest);
    actor.values[3] = actor.values[5] = 100;
    ally.values[3] = 0;
    ally.values[5] = 60;
    auto &foe = vm.fight.foes.front();
    foe.hp = foe.maxHp = 9000;
    auto expectSkill = [&](int skill) {
      actor.skills = {skill};
      auto plan = vm.guestPlan(guest);
      check(plan.action == 3 && plan.id == skill, ("guest ignored support skill " + std::to_string(skill)).c_str());
      return plan.target;
    };
    if (guest == 105) {
      expectSkill(301);
      expectSkill(281);
      for (int pid : vm.w.party) vm.fight.modifiers[pid].stats[1] = 999;
      check(vm.guestPlan(guest).action == 0, "defence already capped");
    } else if (guest == 17) {
      check(expectSkill(44) == 0, "restore depleted ally MP");
      ally.values[3] = 60;
      check(vm.guestPlan(guest).action == 0, "MP already full");
    } else if (guest == 18) {
      ally.states.insert(2);
      expectSkill(33);
      ally.states.clear();
      check(vm.guestPlan(guest).action == 0, "avoid redundant cure");
      expectSkill(292);
    } else if (guest == 101) {
      ally.values[2] = 0;
      ally.states.insert(1);
      check(expectSkill(37) == 0, "revive a fallen ally");
    } else {
      expectSkill(guest == 106 ? 293 : guest == 107 ? 291 : guest == 114 ? 384 :
                  guest == 115 ? 381 : 294);
    }
  }
  for (int pid : {17, id}) {
    VM vm = base;
    vm.w.party = {pid};
    if (pid == id) vm.w.actors.at(pid).states.insert(9);
    vm.fight.actorIdx = 1;
    vm.fight.preemptive = true;
    vm.fight.escape = 0;
    command(vm, 2);
    check(!vm.fight.round && vm.fight.active, "escape permission still required");
    vm.fight.escape = 1;
    command(vm, 2);
    check(vm.fight.settled && vm.w.escapeCount == 1, "party escape with no manual actor");
  }
  // Troop 258 restores its own HP until switch 160 turns ON. The third
  // parameter of command 13310 selects OFF (1) or ON (0).
  for (int enabled : {0, 1}) {
    VM vm = base;
    vm.fight.troop = 258;
    vm.fight.round = 1;
    vm.fight.foes.front().hp = 200;
    vm.w.sw(160) = enabled;
    command(vm, 1);
    settle(vm);
    check(vm.fight.foes.front().hp == (enabled ? 200 : 999),
          "troop 258: the staff must stop regeneration");
  }
  { // Fix the engine seed independently of the route to the cave. These
    // constants exercise the port's rounding and Japanese input values.
    VM fixture = base;
    auto &v = fixture.w.actors.at(id).values;
    std::fill(v.begin() + 10, v.end(), 0);
    v[6] = 100;
    v[9] = 4; // same speed as enemy 1, defense 10
    fixture.w.seed = 1; // after initiative: hit 68, variance 93%, crit roll 26/30
    VM normal = fixture;
    command(normal, 0);
    check(normal.fight.out == 44 && normal.fight.foes[0].hp == 955,
          "unarmed (100/2 - 10/4) * 93/100");
    VM impaired = fixture;
    impaired.w.actors.at(id).states = {30};
    command(impaired, 0);
    check(impaired.fight.out == 0 && impaired.fight.foes[0].hp == 999,
          "state 30 halves hit from 90 to 45, same roll misses");
    VM release = fixture;
    release.fight.foes[0].states = {8};
    command(release, 0);
    check(!release.fight.foes[0].states.count(8) &&
          !release.fight.foes[0].stateTurns.count(8), "damage release removes sleep and age");
    for (int stun : {9, 10, 34}) {
      VM skipped = fixture;
      skipped.fight.foes[0].states = {stun};
      command(skipped, 1);
      check(skipped.fight.foes[0].states.count(stun), "preemptive round consumed enemy stun");
      settle(skipped);
      command(skipped, 1);
      check(!skipped.fight.foes[0].states.count(stun), "stun outlasted enemy action");
    }
    VM physical = fixture;
    physical.w.actors.at(id).skills.insert(119);
    command(physical, 3, 119);
    // 35 + 100*10/20 - 10*10/40 = 83, variance +4 (seed 1, third draw modulo 9), slash rank B = 150%.
    check(physical.fight.out == 130 && physical.fight.foes[0].hp == 869,
          "skill physical coefficient, variance, slash rank and flooring");
    VM critical = fixture;
    critical.w.seed = 8; // hit 7, variance 109%, bonus critical roll 133/3000
    auto &gear = critical.w.actors.at(id).values;
    gear[9] = 19;
    gear[10] = 455;
    command(critical, 0);
    check(critical.fight.out == 294, "weapon 455 bonus critical triples 98 damage");
  }
  {
    VM vm = base;
    // Enemy 233 has a guaranteed drop (346), 100 gold and 2000 EXP. Put
    // the inventory one below its cap and exclude a hidden second copy.
    auto &foe = vm.fight.foes[0];
    foe.enemy = 233;
    foe.hp = 1;
    vm.fight.foes.resize(2, foe);
    vm.fight.foes[1].hidden = true;
    vm.w.items[346] = 98;
    vm.w.actors.at(id).values[10] = 403;
    vm.w.actors.at(id).values[6] = 600;
    vm.w.seed = 1;
    command(vm, 0);
    check(vm.fight.settled && vm.w.items[346] == 99 && vm.w.gold == base.w.gold + 100 &&
          vm.w.actors.at(id).values[1] == base.w.actors.at(id).values[1] + 2000 &&
          events(vm, Kind::Victory) == 1 && vm.fight.out == 1, "drop, reward and overkill cap");
  }
  {
    VM vm = base;
    auto &hero = vm.w.actors.at(id);
    hero.values[10] = 414; // two shots, first strike, 80% base hit
    hero.values[9] = 1;
    vm.fight.preemptive = false;
    vm.fight.foes[0].enemy = 1;
    vm.fight.foes[0].hp = vm.fight.foes[0].maxHp = 900;
    command(vm, 0);
    check(events(vm, Kind::ActorAttack) == 2 && events(vm, Kind::EnemyAttack) == 1 &&
          vm.fight.turnLogs.front().kind == Kind::ActorAttack, "first strike and two shots");
  }
  {
    VM vm = base;
    auto &hero = vm.w.actors.at(id);
    hero.values[10] = 415;
    vm.fight.foes.resize(4, vm.fight.foes.front());
    vm.fight.foes[2].hidden = true;
    vm.fight.foes[3].escaped = true;
    check(vm.battleScope(0, 0) == 1, "whip targets every enemy");
    command(vm, 0);
    check(events(vm, Kind::ActorAttack) == 2 && vm.fight.turnLogs[0].foeIndex == 0 &&
          vm.fight.turnLogs[1].foeIndex == 1 && vm.fight.foes[2].hp == 999 &&
          vm.fight.foes[3].hp == 999, "sweep skips inactive enemies");
  }
  {
    VM vm = base;
    auto &hero = vm.w.actors.at(id);
    hero.values[10] = 534;
    hero.values[14] = 783;
    hero.values[3] = 1;
    check(vm.attackSpCost(id) == 2, "preview weapon cost after accessory");
    command(vm, 0);
    check(!vm.fight.round && vm.fight.plans.empty() && hero.values[3] == 1, "no wasted attack on low MP");
    hero.values[3] = 12;
    hero.states.insert(23);
    hero.skills.insert({26, 280});
    check(!vm.skillUsableInBattle(26) && vm.skillUsableInBattle(44) &&
          vm.skillSpCost(280) == 10 && vm.skillSpCost(280, -1) == 20, "silence and cost preview");
    command(vm, 3, 26);
    check(!vm.fight.round && hero.values[3] == 12, "sealed spell spends nothing");
    command(vm, 0);
    check(hero.values[3] == 10, "weapon cost once with accessory");
    hero.states.clear();
    vm.fight.round = 0;
    command(vm, 3, 280);
    check(hero.values[3] == 0 && vm.fight.round == 1, "actual half-cost spell");
  }
  {
    VM vm = base;
    auto &hero = vm.w.actors.at(id);
    hero.states = {2, 26};
    command(vm, 2);
    check(!vm.fight.active && hero.states.empty() && vm.w.escapeCount == 1,
          "escape clears temporary states");
  }
  {
    VM vm = base;
    auto &hero = vm.w.actors.at(id);
    hero.states = {17};
    command(vm, 0);
    check(events(vm, Kind::ActorFriendlyFire) == 1 && vm.fight.foes[0].hp == 999 &&
          vm.fight.turnLogs[0].extra == id, "confusion attacks own side");
    hero.states = {24};
    vm.fight.actorIdx = 0;
    vm.w.items[22] = 1;
    auto round = vm.fight.round;
    command(vm, 4, 22);
    check(vm.fight.round == round && vm.w.items[22] == 1, "forced actor cannot choose an item");
    command(vm, 0);
    check(events(vm, Kind::ActorAttack) == 1, "rage forces a physical attack");
  }
  {
    VM vm = base;
    auto &hero = vm.w.actors.at(id);
    hero.states = {8};
    command(vm, 0);
    check(vm.fight.actorIdx == vm.w.party.size() && !events(vm, Kind::ActorAttack),
          "sleep keeps command index past party");
    Input in;
    in.confirm = true;
    in.token = vm.token;
    vm.tick(in);
    check(vm.fight.round == 2, "A advances a disabled party");
  }
  {
    VM vm = base;
    vm.fight.preemptive = false;
    vm.fight.foes[0].states = {17};
    command(vm, 1);
    check(events(vm, Kind::EnemyFriendlyFire) == 1 && !events(vm, Kind::EnemyAttack),
          "confused enemy attacks its own side");
  }
  {
    VM vm = base;
    vm.fight.preemptive = false;
    vm.fight.foes[0].enemy = 101;
    vm.w.sw(158) = 0;
    command(vm, 1);
    check(vm.w.sw(158) && events(vm, Kind::EnemySkill) == 1 &&
          vm.fight.turnLogs.front().skillOrItemId == 351, "summon activates switch 158");
  }
  {
    VM vm = base;
    // Troop 244's first event restores enemy HP/SP every turn. Its opening
    // message (turn 0 only) must not reappear while testing turns 1 and 2.
    vm.fight.troop = 244;
    vm.fight.preemptive = false;
    auto &foe = vm.fight.foes[0];
    foe.enemy = 192;
    foe.states = {8};
    foe.maxSp = 120;
    for (int i = 1; i <= 2; ++i) {
      foe.hp = foe.sp = 1;
      command(vm, 1);
      settle(vm);
      check(vm.wait == Wait::Battle && vm.fight.round == i && foe.hp == foe.maxHp &&
            foe.sp == foe.maxSp, "periodic troop page executes once each turn");
    }
  }
  {
    VM vm = base;
    vm.fight.preemptive = false;
    auto &foe = vm.fight.foes[0];
    foe.enemy = 127;
    foe.hp = 10;
    foe.sp = 0;
    // Guard and self-destruct have weights 10 and 5. Seed 0 rolls 14.
    vm.w.seed = 0;
    command(vm, 1);
    check(foe.escaped && !foe.defeated && vm.fight.settled && vm.fight.in > 0 &&
          vm.w.gold == base.w.gold, "enemy 127 basic 5 resolves once without a drop");
  }
}

void smokeRecords(const VM &base) {
  int id = base.w.hero();
  int spells = 0, items = 0, enemyRounds = 0;
  for (int sid = 1; sid <= 430; ++sid) {
    if (!base.skillUsableInBattle(sid))
      continue;
    VM vm = base;
    auto &hero = vm.w.actors.at(id);
    hero.skills.insert(sid);
    command(vm, 3, sid);
    check(vm.fight.round == 1 && hero.values[3] >= 0 && hero.values[3] <= hero.values[5] &&
          vm.fight.plans.empty(), "skill smoke round");
    ++spells;
  }
  for (int iid = 1; iid <= 932; ++iid) {
    if (!base.itemUsableInBattle(iid))
      continue;
    VM vm = base;
    vm.w.items[iid] = 1;
    if (vm.battleScope(4, iid) == 3 && !vm.battleAllyAllowed(4, iid, 0)) {
      int dead = id == 2 ? 3 : 2;
      vm.w.party.push_back(dead);
      vm.w.actors.at(dead).states.insert(1);
      vm.w.actors.at(dead).values[2] = 0;
      command(vm, 4, iid, 1);
    } else
      command(vm, 4, iid);
    check(vm.fight.round == 1 && vm.w.items[iid] == 0, "item smoke round");
    ++items;
  }
  for (U enemy = 1; enemy <= 260; ++enemy) {
    for (int mode = 0; mode < 3; ++mode) {
      VM vm = base;
      vm.w.seed = 1 + 73 * enemy + mode;
      vm.fight.preemptive = false;
      auto &foe = vm.fight.foes[0];
      foe.enemy = enemy;
      foe.hp = mode ? 100 : 999;
      foe.maxSp = 999;
      foe.sp = mode == 2 ? 0 : 999;
      vm.w.actors.at(id).values[0] = mode ? 30 : 1;
      command(vm, 1);
      check(vm.fight.round == 1 && foe.sp >= 0 && foe.sp <= foe.maxSp &&
            foe.hp >= 0 && foe.hp <= foe.maxHp, "enemy smoke round");
      ++enemyRounds;
    }
  }
  std::cout << "controlled rounds: " << spells << " skills, " << items << " items, "
            << enemyRounds << " enemy scenarios\n";
  check(spells == 406 && items == 39 && enemyRounds == 780, "Japanese 1.21 battle scope counts");
}
} // namespace

int main() try {
  boot = read("work/bake/boot.bin");
  pages = read("work/bake/pages.bin");
  ident = read("work/bake/identity.bin");

  {
    VM base(boot, pages, ident, 42);
    reach(base, 1);
    base.fight.preemptive = true;
    auto &hero = base.w.actors.at(base.w.hero());
    hero.values[2] = hero.values[3] = hero.values[4] = hero.values[5] = 999;
    auto &foe = base.fight.foes.front();
    foe.hp = foe.maxHp = 999;
    mechanics(base);
    smokeRecords(base);
  }
  { // Real Japanese records, controlled party and initiative in the first encounter.
    VM vm(boot, pages, ident, 42);
    reach(vm, 1);
    check(vm.skillUsableInBattle(26) && vm.skillUsableInBattle(37) &&
              vm.itemUsableInBattle(22) && vm.itemUsableInBattle(45) &&
              !vm.itemUsableInBattle(58) && !vm.itemUsableInBattle(0), "battle availability");
    check(vm.battleScope(4, 22) == 3 && vm.battleScope(4, 45) == 0 &&
              vm.battleScope(4, 46) == 1 && vm.battleScope(4, 319) == -1, "battle item scopes");
    int lead = vm.w.hero(), second = lead == 2 ? 3 : 2;
    vm.w.party = {lead, second};
    auto &a = vm.w.actors.at(lead);
    auto &b = vm.w.actors.at(second);
    a.skills.insert({26, 37, 44});
    a.values[3] = a.values[5] = 99;
    b.values[2] = 1;
    b.values[4] = 80;
    b.values[3] = 0;
    b.values[5] = 50;
    b.states.clear();
    vm.fight.preemptive = true;
    auto send = [&](int action, int id, int target) {
      Input in;
      in.choice = action;
      in.skill = id;
      in.target = target;
      in.token = vm.token;
      vm.tick(in);
    };
    vm.w.items[22] = vm.w.items[58] = 1;
    send(4, 22, 7);
    send(4, 58, 0);
    check(vm.fight.plans.empty() && vm.fight.round == 0, "invalid and field-only item rejected");
    send(4, 22, 1);
    check(vm.remainingBattleItems(22) == 0 && vm.w.items[22] == 1, "last dose reserved");
    send(4, 22, 0);
    check(vm.fight.plans.size() == 1 && vm.fight.actorIdx == 1, "no double booking");
    send(1, 0, -1);
    check(b.values[2] == 52 && vm.w.items[22] == 0 && vm.w.items[58] == 1,
          "medicine went to companion exactly once");
    auto recovered = [&](int key, int type, int amount, int removed = 0) {
      return std::any_of(vm.fight.turnLogs.begin(), vm.fight.turnLogs.end(), [&](const BattleLogEvent &e) {
        return e.skillOrItemId == key && e.actorId == lead && e.allyTarget == second &&
               e.extra == type && e.value == amount && (!removed ||
               std::find(e.changes.begin(), e.changes.end(), -removed) != e.changes.end());
      });
    };
    check(recovered(22, 1, 51), "item report names recipient and actual healing");
    vm.fight.round = 0;
    b.values[2] = 0;
    b.states.insert(1);
    send(3, 26, 1);
    check(vm.fight.plans.empty() && a.values[3] == 99, "normal heal rejects fallen companion");
    send(3, 37, 1);
    check(b.values[2] >= 58 && !b.states.count(1) && a.values[3] == 99 - vm.skillSpCost(37),
          "revival clears KO, with prescribed HP and cost");
    check(recovered(37, 1, b.values[2], 1), "revival reports actual KO removal");
    vm.fight.round = 0;
    send(3, 44, 1);
    send(1, 0, -1);
    check(b.values[3] == 10, "support restores MP to the selected ally");
    check(recovered(44, 2, 10), "MP report distinguishes the resource and recipient");
    vm.fight.round = 0;
    int mp = a.values[3];
    vm.w.items[45] = 1;
    send(4, 45, 0);
    send(1, 0, -1);
    check(!vm.w.items[45] && a.values[3] == mp, "thrown item does not spend caster MP");
    check(std::any_of(vm.fight.turnLogs.begin(), vm.fight.turnLogs.end(), [](const BattleLogEvent &e){
      return e.kind == BattleLogEvent::Kind::ActorItem && e.skillOrItemId == 45 && e.foeIndex == 0;
    }), "thrown item has the selected enemy in the battle report");
  }
  { // Knight wins the cave encounter and is rewarded once.
    VM vm(boot, pages, ident, 42);
    reach(vm, 1);
    check(vm.fight.troop == 1 && vm.fight.foes.size() == 1, "troop 1");
    int exp = vm.w.actors.at(1).values[1];
    finish(vm, 0);
    check(vm.fight.settled && vm.fight.foes[0].defeated, "victory settled");
    check(vm.w.actors.at(1).values[1] == exp + 1 && vm.w.gold == 1,
          "single reward");
  }
  { // Mage loses, then state removal revives with HP 1.
    VM vm(boot, pages, ident, 42);
    reach(vm, 0);
    int id = vm.w.hero();
    finish(vm, 0);
    check(vm.fight.settled, "defeat settled");
    check(vm.w.actors.at(id).values[2] == 1 &&
              !vm.w.actors.at(id).states.count(1),
          "revival at one hp");
    check(vm.w.gold == 0, "no reward on defeat");
  }
  { // Escape from the opening cave encounter takes the escape branch.
    VM vm(boot, pages, ident, 42);
    reach(vm, 0);
    int id = vm.w.hero();
    int exp = vm.w.actors.at(id).values[1];
    finish(vm, 2);
    check(vm.fight.settled && !vm.fight.foes[0].defeated, "escaped");
    check(vm.w.gold == 0 && vm.w.actors.at(id).values[1] == exp, "no loot");
  }
  { // Display requests and stale or illegal input do not advance a round.
    VM vm(boot, pages, ident, 42);
    reach(vm, 1);
    auto round = vm.fight.round;
    auto draws = vm.w.draws;
    Input in = attack(vm);
    in.language = true;
    in.confirm = true;
    vm.tick(in);
    check(vm.language == 1 && vm.fight.round == round && vm.w.draws == draws,
          "language isolated");
    in = attack(vm);
    --in.token;
    vm.tick(in);
    check(vm.fight.round == round && vm.w.draws == draws, "stale token");
    in = attack(vm, 7);
    vm.tick(in);
    check(vm.fight.round == round && vm.w.draws == draws, "bad target");
    in = {};
    in.token = vm.token;
    in.choice = 3;
    vm.tick(in);
    check(vm.fight.round == round && vm.w.draws == draws, "bad action");
  }
  { // Empty equipment and status aging must work without an item 0 row.
    VM vm(boot, pages, ident, 42);
    reach(vm, 1);
    vm.w.actors.at(vm.w.hero()).values[10] = 0;
    vm.tick(attack(vm));
    check(vm.fight.round == 1, "unarmed attack");
  }
  { // Buffs, poison, elemental protection and drain on real Japanese records.
    VM vm(boot, pages, ident, 42);
    reach(vm, 1);
    int id = vm.w.hero();
    auto &hero = vm.w.actors.at(id);
    auto &foe = vm.fight.foes[0];
    vm.fight.preemptive = true;
    foe.hp = foe.maxHp = 100;
    foe.states.insert(2);
    hero.skills.insert({280, 260, 142});
    hero.values[3] = hero.values[5] = 99;
    auto cast = [&](int sid) {
      auto in = attack(vm, 0);
      in.choice = 3;
      in.skill = sid;
      vm.tick(in);
    };
    int original = vm.battleActorStat(id, 6), raw = hero.values[6];
    cast(280);
    check(vm.battleActorStat(id, 6) == original * 2 && hero.values[6] == raw &&
          hero.values[3] == 79 && foe.hp == 94, "attack buff, poison and cost");
    check(vm.fight.turnLogs.back().foeIndex == 0 && vm.fight.turnLogs.back().value == 6,
          "poison loss missing from battle log");
    hero.states.insert(26);
    check(vm.battleActorStat(id, 6) == original, "attack penalty");
    hero.states.clear();
    cast(260);
    const auto &r = vm.fight.modifiers.at(id).resistance;
    check(r.at(21) == 1 && r.at(23) == 1, "fire and lightning protection");
    foe.hp = 3;
    hero.values[2] = 10;
    vm.fight.preemptive = true;
    vm.fight.round = 0;
    cast(142);
    check(foe.defeated && hero.values[2] == 13 && !vm.fight.active &&
          vm.battleActorStat(id, 6) == original, "drain capped and buffs expire");
  }
  { // Three independent enemies and exact targeting (public event 10).
    bool found = false;
    for (U seed = 1; seed < 40 && !found; seed++) {
      VM vm(boot, pages, ident, seed);
      reach(vm, 1);
      finish(vm, 0);
      if (!seek(vm, 2))
        continue;
      found = true;
      check(vm.fight.foes.size() == 3, "three foes");
      for (auto &f : vm.fight.foes)
        check(f.hp == 8 && !f.hidden, "fresh foes");
      auto round = vm.fight.round;
      auto draws = vm.w.draws;
      vm.tick(attack(vm, 3));
      check(vm.fight.round == round && vm.w.draws == draws, "range target");
      vm.tick(attack(vm, 2));
      check(vm.fight.round == round + 1, "round advanced");
      check(vm.fight.foes[0].hp == 8 && vm.fight.foes[1].hp == 8,
            "only the chosen foe is hurt");
      int exp = vm.w.actors.at(1).values[1];
      int gold = vm.w.gold;
      for (int i = 0; i < 200 && vm.wait == Wait::Battle; i++) {
        int pick = -1;
        for (size_t k = 0; k < vm.fight.foes.size(); k++)
          if (vm.fight.foes[k].present())
            pick = int(k);
        if (pick < 0)
          break;
        vm.tick(attack(vm, pick));
      }
      int defeated = 0;
      for (auto &f : vm.fight.foes)
        defeated += f.defeated;
      if (vm.fight.settled && vm.w.actors.at(1).values[2] > 0 && defeated == 3) {
        check(vm.w.actors.at(1).values[1] == exp + 3 && vm.w.gold == gold + 3,
              "three rewards");
      }
    }
    check(found, "troop 2 reachable");
  }
  { // Hidden dummy member: untargetable, never rewarded, enemies may flee.
    bool found = false, fled = false;
    for (U seed = 1; seed < 80 && !(found && fled); seed++) {
      VM vm(boot, pages, ident, seed);
      reach(vm, 1);
      finish(vm, 0);
      if (!seek(vm, 3))
        continue;
      found = true;
      check(vm.fight.foes.size() == 3 && vm.fight.foes[2].hidden, "hidden");
      auto round = vm.fight.round;
      auto draws = vm.w.draws;
      vm.tick(attack(vm, 2));
      check(vm.fight.round == round && vm.w.draws == draws, "hidden target");
      int exp = vm.w.actors.at(1).values[1];
      int gold = vm.w.gold;
      finish(vm, 0);
      check(vm.fight.foes[2].hp == 10 && !vm.fight.foes[2].defeated,
            "dummy untouched");
      int defeated = 0, escaped = 0;
      for (auto &f : vm.fight.foes) {
        defeated += f.defeated;
        escaped += f.escaped;
      }
      if (vm.w.actors.at(1).values[2] > 0 && vm.fight.presentCount() == 0) {
        check(vm.w.actors.at(1).values[1] == exp + 2 * defeated,
              "only defeated bats pay");
        check(vm.w.gold == gold, "bats carry no gold");
        fled = fled || escaped > 0;
      }
    }
    check(found, "troop 3 reachable");
    check(fled, "a bat fled and paid nothing");
  }
  std::cout << "single and multi enemy battles, targets, flight, settlement "
               "passed\n";
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
