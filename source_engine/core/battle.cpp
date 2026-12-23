#include "vm.hpp"
#include "battle_items.hpp"
namespace ruina {
namespace {
int resourcePercent(int value, int maximum) {
  return value <= 0 || maximum <= 0 ? 0 : std::max(1, value * 100 / maximum);
}

// 1 prevents acting. 2 and 3 replace commands with involuntary attacks.
int restriction(const Archive &boot, const std::set<int> &states) {
  int forced = 0;
  for (int st : states) {
    int r = int(word(boot.get(130000 + st), 4));
    if (r == 1)
      return 1;
    if (r)
      forced = std::max(forced, r);
  }
  return forced;
}
int accuracy(const std::set<int> &states, int hit) {
  int ratio = 100;
  for (int st : states)
    ratio = std::min(ratio, hitRatio(st));
  return hit * ratio / 100;
}
template <typename Predicate>
bool armorHas(const Actor &hero, Predicate matches) {
  return std::any_of(hero.values.begin() + 11, hero.values.begin() + 15, matches);
}
void clearBattleStates(const Archive &boot, Actor &hero) {
  for (auto it = hero.states.begin(); it != hero.states.end();) {
    if (*it != 1 && !word(boot.get(130000 + *it)))
      it = hero.states.erase(it);
    else
      ++it;
  }
}
void nextRound(const Archive &boot, VM::Battle &fight) {
  ++fight.round;
  // Page scripts can suspend on a message and resume several times within a turn.
  // Rearm periodic and switch-triggered pages only on the next actual turn.
  if (fight.ranPages.empty())
    return;
  auto data = boot.get(115000 + fight.troop);
  for (auto it = fight.ranPages.begin(); it != fight.ranPages.end();) {
    auto off = *it * 64;
    U flags = word(data, off + 4);
    if ((flags & 3) || ((flags & 8) && word(data, off + 24)))
      it = fight.ranPages.erase(it);
    else
      ++it;
  }
}
int actorAttr(const Archive &boot, const Actor &hero, int idx) {
  int val = hero.values[idx];
  for (int j = 10; j < 15; j++)
    if (hero.values[j])
      val += int32_t(word(boot.get(50000 + hero.values[j]), 4 * (idx - 5)));
  return std::clamp(val, 1, 999);
}
int enemyStat(const Archive &boot, U enemyId, int idx) {
  return int(word(boot.get(100000 + enemyId), idx * 4));
}
int adjustedStat(const Archive &boot, int base, int bonus, int index, const std::set<int> &states) {
  int value = std::clamp(base + bonus, 1, 999);
  for (int st : states) {
    auto state = boot.get(130000 + st);
    if (word(state, 44) & (1u << index))
      return std::clamp(word(state, 40) ? value * 2 : value / 2, 1, 999);
  }
  return value;
}
int foeStat(const Archive &boot, const VM::Foe &foe, int idx) {
  return adjustedStat(boot, enemyStat(boot, foe.enemy, idx), foe.modifiers.stats[idx - 2],
                      idx - 2, foe.states);
}
int adjustedRank(int base, const VM::BattleModifiers &mods, int attr) {
  auto it = mods.resistance.find(attr);
  return std::clamp(base + (it == mods.resistance.end() ? 0 : it->second), 0, 4);
}
template <typename BaseStat>
void modify(VM::BattleModifiers &mods, int sid, Bytes sk, int amount, int sign, BaseStat base) {
  for (int i = 0; i < 4; ++i)
    if (word(sk, 32) & (4u << i)) {
      const int original = base(i);
      mods.stats[i] = std::clamp(mods.stats[i] + sign * amount, -(original / 2), original);
    }
  if (changesResistance(sid))
    for (U i = 0; i < word(sk, 40); ++i) {
      auto &change = mods.resistance[word(sk, 48 + 4 * i)];
      change = std::clamp(change + sign, -1, 1);
    }
}
bool itemHasState(Bytes item, int state) {
  for (U j = 0; j < word(item, 40); ++j)
    if (word(item, 44 + j * 4) == U(state))
      return true;
  return false;
}
template <typename Rank>
int attributeFactor(const Archive &boot, Bytes attrs, Rank rank) {
  int rates[] = {-1, -1};
  for (size_t i = 0; i < attrs.size(); i += 4) {
    int k = int(word(attrs, i));
    auto a = boot.get(90000 + k);
    int r = rank(k);
    check(r >= 0 && r < 5 && word(a) < 2, "attribute rank");
    auto &rate = rates[word(a)];
    rate = std::max(rate, int(int32_t(word(a, 4 + 4 * r))));
  }
  return (rates[0] < 0 ? 100 : rates[0]) * (rates[1] < 0 ? 100 : rates[1]);
}
int foeFactor(const Archive &boot, const VM::Foe &foe, Bytes attrs) {
  const int ranks = enemyStat(boot, foe.enemy, 12);
  return attributeFactor(boot, attrs, [&](int k) {
    int rank = k <= ranks ? enemyStat(boot, foe.enemy, 12 + k) : 2;
    return adjustedRank(rank, foe.modifiers, k);
  });
}
struct Weapons {
  std::array<int, 2> ids{};
  int hit = 0, critical = 0, cost = 0;
  bool all = false, twice = false, sure = false;
  std::string attrs;
  Weapons(const Archive &boot, const Actor &hero) {
    for (int slot = 0; slot < 2; ++slot) {
      int id = hero.values[10 + slot];
      if (!id || word(boot.get(50000 + id)) != 1)
        continue;
      ids[slot] = id;
      auto weapon = boot.get(80000 + id);
      hit = std::max(hit, int(word(weapon)));
      critical = std::max(critical, int(word(weapon, 4)));
      cost += weaponSpCost(id);
      all |= attacksAll(id);
      twice |= attacksTwice(id);
      sure |= ignoresEvasion(id);
      attrs.append(weapon.substr(8));
    }
    if (!ids[0] && !ids[1])
      hit = 90;
    if (cost && armorHas(hero, halvesSpCost))
      cost = (cost + 1) / 2;
  }
};
} // namespace

int VM::attackSpCost(int actor) const {
  return Weapons(boot, w.actors.at(actor)).cost;
}

int VM::battleActorStat(int actor, int idx) const {
  check(idx >= 6 && idx <= 9, "invalid battle stat");
  const auto &hero = w.actors.at(actor);
  auto it = fight.modifiers.find(actor);
  int bonus = fight.active && it != fight.modifiers.end() ? it->second.stats[idx - 6] : 0;
  return adjustedStat(boot, actorAttr(boot, hero, idx), bonus, idx - 6, hero.states);
}

bool VM::checkTroopPages() {
  if (!fight.active || fight.abort)
    return false;
  Bytes pagesData;
  try {
    pagesData = boot.get(115000 + fight.troop);
  } catch (const std::runtime_error &) {
    return false;
  }
  for (size_t off = 0, idx = 0; off + 64 <= pagesData.size(); off += 64, ++idx) {
    if (fight.ranPages.count(idx))
      continue;
    auto g = [&](int i) { return int32_t(word(pagesData, off + i * 4)); };
    U pageId = U(g(0));
    int fmask = g(1);
    bool ok = true;
    if ((fmask & 1) && !w.sw(g(2)))
      ok = false;
    if (ok && (fmask & 2) && !w.sw(g(3)))
      ok = false;
    if (ok && (fmask & 4) && w.var(g(4)) < g(5))
      ok = false;
    if (ok && (fmask & 8)) {
      int a = g(6), b = g(7);
      ok = a == 0 ? fight.round == b
                  : (fight.round >= b && (fight.round - b) % a == 0);
    }
    if (ok && (fmask & 16)) {
      int hpSum = 0, maxSum = 0;
      for (int id : w.party) {
        hpSum += w.actors.at(id).values[2];
        maxSum += w.actors.at(id).values[4];
      }
      int fat = maxSum > 0 ? (maxSum - hpSum) * 100 / maxSum : 0;
      ok = fat >= g(8) && fat <= g(9);
    }
    if (ok && (fmask & 32)) {
      int ei = g(10);
      if (ei < 0 || ei >= int(fight.foes.size()) || !fight.foes[ei].maxHp)
        ok = false;
      else {
        int pct = resourcePercent(fight.foes[ei].hp, fight.foes[ei].maxHp);
        ok = pct >= g(11) && pct <= g(12);
      }
    }
    if (ok && (fmask & 64)) {
      int aid = g(13);
      if (!w.actors.count(aid) || !w.actors.at(aid).values[4])
        ok = false;
      else {
        int pct = resourcePercent(w.actors.at(aid).values[2], w.actors.at(aid).values[4]);
        ok = pct >= g(14) && pct <= g(15);
      }
    }
    if (!ok)
      continue;
    fight.ranPages.insert(idx);
    push(pageId);
    wait = Wait::Run;
    return true;
  }
  return false;
}

void VM::finishBattle() {
  check(!fight.settled, "double battle settlement");
  fight.settled = true;
  reveal(5);
  fight.active = false;
  for (int id : w.party)
    clearBattleStates(boot, w.actors.at(id));
  if (fight.abort) {
    if (fight.escape == 2 || fight.lose == 1)
      battleBranch(20713, fight.depth);
    wait = Wait::Run;
    text.clear();
    return;
  }
  bool anyAlive = false;
  for (int id : w.party)
    if (w.actors.at(id).values[2] > 0)
      anyAlive = true;
  if (!anyAlive) {
    fight.turnLogs.push_back({BattleLogEvent::Kind::Defeat, 0, -1, 0, 0, 0, 0, false});
    ++w.defeatCount;
    for (int id : w.party) {
      w.actors.at(id).states.clear();
      w.actors.at(id).states.insert(1);
    }
    if (!fight.lose) {
      show.gameOver = true;
      pause(Wait::Title);
      return;
    }
    battleBranch(20712, fight.depth);
    wait = Wait::Run;
    text.clear();
    return;
  }
  ++w.winCount;
  show.victory = 180;
  int64_t totalExp = 0;
  int totalGold = 0;
  for (auto &f : fight.foes) {
    if (!f.defeated)
      continue;
    auto enemy = boot.get(100000 + f.enemy);
    totalExp += int(word(enemy, 24));
    int g = int(word(enemy, 28));
    totalGold += g;
    w.gold = std::min(999999, w.gold + g);
    int dropId = int(word(enemy, 32)), dropProb = int(word(enemy, 36));
    if (dropId && w.random(1, 100) <= dropProb) {
      auto &count = w.items.at(dropId);
      count = std::min(99, count + 1);
    }
  }
  fight.turnLogs.push_back(
      {BattleLogEvent::Kind::Victory, 0, -1, 0, 0, int(totalExp), totalGold, false});
  for (int id : w.party)
    if (w.actors.at(id).values[2] > 0)
      gainExp(id, totalExp);
  if (fight.escape == 2 || fight.lose == 1)
    battleBranch(20710, fight.depth);
  wait = Wait::Run;
  text.clear();
}

void VM::encounter(const Command &c) {
  check(c.arg(0) == 0 && c.arg(1) > 0 && c.arg(1) < 10000, "dynamic encounter");
  auto troop = boot.get(110000 + c.arg(1));
  check(troop.size() >= 20 && (troop.size() - 4) % 16 == 0 &&
            !w.party.empty() && w.party.size() <= 4,
        "unsupported encounter shape");
  fight = {};
  fight.troop = U(c.arg(1));
  fight.depth = c.depth;
  if (c.arg(2) == 1)
    fight.backdrop = c.text;
  // Keep battle-specific changes separate from the field track to resume.
  if (auto it = w.settings.find(1066000); it != w.settings.end()) {
    fight.music = it->second;
    if (!fight.music.args.empty())
      fight.music.args.erase(fight.music.args.begin());
  } else {
    fight.music = {11510, systemVisualInfo().battleMusic, {0, 90, 100, 50}};
  }
  fight.escape = c.arg(3);
  fight.lose = c.arg(4);
  fight.preemptive = c.arg(5) != 0;
  fight.active = true;
  show.victory = 0;
  reveal(3);
  fight.baseStack = stack.size();
  check(fight.escape >= 0 && fight.escape <= 2 && fight.lose >= 0 &&
            fight.lose <= 1,
        "battle flags");
  for (size_t off = 4; off < troop.size(); off += 16) {
    Foe f;
    f.enemy = word(troop, off);
    f.hidden = word(troop, off + 12) != 0;
    auto enemy = boot.get(100000 + f.enemy);
    f.maxHp = f.hp = int(word(enemy, 0));
    f.maxSp = f.sp = int(word(enemy, 4));
    check(f.hp > 0, "enemy hp");
    fight.foes.push_back(f);
  }
  check(fight.presentCount() > 0, "no visible enemy");
  ++w.battleCount;
  while (fight.actorIdx < w.party.size() &&
         (actorAutomatic(w.party[fight.actorIdx]) ||
          w.actors.at(w.party[fight.actorIdx]).values[2] <= 0 ||
          restriction(boot, w.actors.at(w.party[fight.actorIdx]).states)))
    ++fight.actorIdx;
  text = c.text;
  if (checkTroopPages())
    return;
  pause(Wait::Battle);
}

// Choose on the committed turn, never while rendering the command menu.
// Estimate the fraction of current enemy HP or missing ally HP affected.
VM::Battle::Plan VM::guestPlan(int id) {
  const auto &actor = w.actors.at(id);
  const int atk = battleActorStat(id, 6), spi = battleActorStat(id, 8);
  const int maxMP = std::max(1, actor.values[5]);
  Weapons weapon(boot, actor);
  Battle::Plan best{id, 1, -1, 0};
  double high = -1;
  auto consider = [&](int sid) {
    const Bytes sk = sid ? boot.get(120000 + sid) : Bytes{};
    if (sid && (word(sk) || !skillUsableInBattle(sid, id) ||
                skillSpCost(sid, id) > actor.values[3]))
      return;
    if (!sid && weapon.cost > actor.values[3])
      return;
    int scope = sid ? int(word(sk, 8)) : int(weapon.all);
    int flags = sid ? int(word(sk, 32)) : 1;
    int phys = sid ? int(word(sk, 16)) : 10;
    int mag = sid ? int(word(sk, 20)) : 0;
    int power = sid ? int(word(sk, 12)) : 0;
    int amount = power + atk * phys / 20 + spi * mag / 40;
    double cost = sid ? double(word(sk, 4)) / maxMP : 0;
    bool group = scope == 1 || scope == 4;
    int target = -1;
    double score = 0;
    auto add = [&](int pos, double value) {
      if (value < 0) return;
      if (group) score += value;
      if (target < 0 || (!group && value > score)) {
        target = pos;
        if (!group) score = value;
      }
    };
    // Only count effects that can still change the target. Evaluate support
    // deterministically so inspecting more skills does not advance the RNG.
    const int states = sid ? int(word(sk, 44)) : 0;
    auto stateAt = [&](int j) { return int(word(sk, 48 + 4 * (word(sk, 40) + j))); };
    if (scope <= 1 && ((flags & 63) || states)) {
      bool first = true;
      for (size_t i = 0; i < fight.foes.size(); ++i) {
        const auto &enemy = fight.foes[i];
        if (!enemy.present()) continue;
        int hit = amount;
        if (!(flags & 128))
          hit -= foeStat(boot, enemy, 3) * phys / 40 + foeStat(boot, enemy, 4) * mag / 80;
        Bytes attr = sid ? sk.substr(48, word(sk, 40) * 4) : Bytes(weapon.attrs);
        hit = std::max(0, hit) * foeFactor(boot, enemy, attr) / 10000;
        double value = 0;
        if (flags & 1) {
          value = hit >= enemy.hp ? 1.5 : double(hit) / enemy.hp;
          value = std::max(0.0, value - cost / 4);
          if (first) value = value * 1.5 + 0.5;
        }
        if (hit > 0) {
          for (int stat = 0; stat < 4; ++stat) {
            if (!(flags & (4 << stat))) continue;
            int room = enemyStat(boot, enemy.enemy, stat + 2) / 2 + enemy.modifiers.stats[stat];
            if (room > 0) value += 1.5 + 0.5 * std::min(room, hit) / room;
          }
        }
        // A damaging skill already competes on expected damage. Do not
        // score a secondary ailment as a second full action.
        if (states && !(flags & (256 | 1))) {
          auto ranks = boot.get(105000 + enemy.enemy);
          for (int j = 0; j < states; ++j) {
            int st = stateAt(j);
            if (enemy.states.count(st)) continue;
            int rank = st <= int(word(ranks)) ? int(word(ranks, 4 * st)) : 2;
            int chance = int(word(boot.get(130000 + st), 4 * (2 + rank)));
            if (chance) value += 1.25 + 0.9 * chance * word(sk, 28) / 10000.0;
          }
        }
        if (!sid && value > 0) value = 1.5 * value + w.random(0, 99) / 100.0;
        add(int(i), value);
        first = false;
      }
    } else if (scope >= 2) {
      for (size_t i = 0; i < w.party.size(); ++i) {
        if ((scope == 2 && w.party[i] != id) || !battleAllyAllowed(3, sid, int(i))) continue;
        const int pid = w.party[i];
        const auto &ally = w.actors.at(pid);
        const auto &v = ally.values;
        if (!v[2]) {
          add(int(i), 6.0 + power / 1000.0);
          continue;
        }
        double value = 0;
        if (flags & 1) value += double(std::min(amount, v[4] - v[2])) / v[4];
        // Give MP to a depleted ally. For a single-target transfer, keep
        // enough mana for another action instead of exhausting the caster.
        if ((flags & 2) && pid != id && v[5] > 0 && v[3] * 4 <= v[5] && amount > 0 &&
            (group || actor.values[3] - skillSpCost(sid, id) >= (maxMP + 3) / 4))
          value += 1.1 + double(v[5] - v[3]) / v[5];
        // Dedicated cures compete on ailments. Combined heals compete
        // on HP restored, so incidental cleansing is not counted twice.
        if (!(flags & 256) && !(flags & 1))
          for (int j = 0; j < states; ++j)
            if (ally.states.count(stateAt(j))) value += 2.5;
        auto mods = fight.modifiers.find(pid);
        for (int stat = 0; stat < 4; ++stat) {
          if (!(flags & (4 << stat)) || amount <= 0) continue;
          int bonus = mods == fight.modifiers.end() ? 0 : mods->second.stats[stat];
          int base = actorAttr(boot, ally, stat + 6);
          int room = std::min(base, 999 - base) - bonus;
          if (room > 0) value += 1.8 + 0.6 * std::min(room, amount) / room;
        }
        add(int(i), value - cost / 8);
      }
    }
    if (target < 0 || (sid && score <= 0)) return;
    if (sid && (flags & 1)) score += w.random(0, 99) / 100.0;
    if (score > high || (!sid && score == high)) {
      high = score;
      best = {id, sid ? 3 : 0, target, sid};
    }
  };
  for (int sid : actor.skills) consider(sid);
  consider(0);
  return best;
}

bool VM::turn(Input in) {
  check(fight.active && !fight.settled, "battle not active");
  bool failedEscape = false;
  auto canAct = [&](int aid) {
    auto &h = w.actors.at(aid);
    return !actorAutomatic(aid) && h.values[2] > 0 && !restriction(boot, h.states);
  };
  while (fight.actorIdx < w.party.size() && !canAct(w.party[fight.actorIdx]))
    ++fight.actorIdx;
  if (in.cancel) {
    while (!fight.plans.empty()) {
      const int id = fight.plans.back().actor;
      fight.plans.pop_back();
      auto it = std::find(w.party.begin(),w.party.end(),id);
      if (it != w.party.end() && canAct(id)) {
        fight.actorIdx = size_t(it-w.party.begin());
        break;
      }
    }
    return false;
  }
  size_t acting = fight.actorIdx;
  if (acting == w.party.size()) {
    if (in.choice == 2) {
      if (!fight.escape || !fight.plans.empty()) return false;
      acting = 0;
      while (acting < w.party.size() && w.actors.at(w.party[acting]).values[2] <= 0)
        ++acting;
      if (acting == w.party.size()) return false;
    } else if (in.choice != 0 && !in.confirm) {
      return false;
    }
  }

  if (acting < w.party.size()) {
    int aid = w.party[acting];
    auto &hero = w.actors.at(aid);
    int action = in.choice;
    if (action == -1 && in.confirm)
      action = 0;
    if (action < 0 || action > 4)
      return false;
    if (action == 2 && (!fight.escape || !fight.plans.empty()))
      return false;
    int tgt = in.target;
    if (action == 0) {
      if (hero.values[3] < attackSpCost(aid))
        return false;
      if (tgt >= 0) {
        if (tgt >= int(fight.foes.size()) || !fight.foes[tgt].present())
          return false;
      } else {
        for (size_t i = 0; i < fight.foes.size(); i++)
          if (fight.foes[i].present()) {
            tgt = int(i);
            break;
          }
      }
      check(tgt >= 0, "no target");
    } else if (action == 3 || action == 4) {
      if (action == 3) {
        if (!hero.skills.count(in.skill) || !skillUsableInBattle(in.skill, aid) ||
            hero.values[3] < skillSpCost(in.skill, aid))
          return false;
      } else if (remainingBattleItems(in.skill) <= 0 || !itemUsableInBattle(in.skill)) {
        return false;
      }
      const int scope = battleScope(action, in.skill);
      if (scope == 0 && (tgt < 0 || tgt >= int(fight.foes.size()) || !fight.foes[tgt].present()))
        return false;
      if (scope == 3 && !battleAllyAllowed(action, in.skill, tgt))
        return false;
    }

    if (action == 2) {
      // Party-level escape on first actor.
      fight.out = fight.in = 0;
      nextRound(boot, fight);
      bool escaped = false;
      if (fight.preemptive && fight.round == 1)
        escaped = true;
      else {
        int pSum = 0, pCnt = 0;
        for (int pid : w.party)
          if (w.actors.at(pid).values[2] > 0) {
            pSum += battleActorStat(pid, 9);
            ++pCnt;
          }
        int pAvg = pCnt ? std::max(1, pSum / pCnt) : 1;
        int eSum = 0, eCnt = 0;
        for (auto &f : fight.foes)
          if (f.present()) {
            eSum += foeStat(boot, f, 5);
            ++eCnt;
          }
        int eAvg = eCnt ? std::max(1, eSum / eCnt) : 1;
        int chance = std::clamp(
            150 - (100 * eAvg) / pAvg + 10 * fight.escapeAttempts, 0, 100);
        escaped = w.random(1, 100) <= chance;
      }
      if (escaped) {
        for (int pid : w.party)
          clearBattleStates(boot, w.actors.at(pid));
        fight.turnLogs.clear();
        fight.foeHitFlashMask = 0;
        fight.turnLogs.push_back({BattleLogEvent::Kind::EscapeSuccess, aid, -1, 0, 0, 0, 0, false});
        ++w.escapeCount;
        fight.settled = true;
        fight.active = false;
        wait = Wait::Run;
        text.clear();
        if (fight.escape == 1)
          stack.pop_back();
        else
          battleBranch(20711, fight.depth);
        return true;
      }
      failedEscape = true;
      fight.turnLogs.clear();
      fight.turnLogs.push_back({BattleLogEvent::Kind::EscapeFail, aid, -1, 0, 0, 0, 0, false});
      fight.escapeAttempts++;
      fight.actorIdx = w.party.size();
    } else {
      fight.plans.push_back({aid, action, tgt, in.skill});
      ++fight.actorIdx;
      while (fight.actorIdx < w.party.size() && !canAct(w.party[fight.actorIdx]))
        ++fight.actorIdx;
      if (fight.actorIdx < w.party.size()) {
        pause(Wait::Battle);
        return true;
      }
    }
  }

  // Resolve full round.
  fight.out = fight.in = 0;
  if (!failedEscape)
    fight.turnLogs.clear();
  fight.foeHitFlashMask = 0;
  if (fight.plans.empty() && fight.actorIdx < w.party.size())
    return false;
  if (!failedEscape) {
    nextRound(boot, fight);
    for (int pid : w.party) {
      const auto &a = w.actors.at(pid);
      if (a.values[2] > 0 && restriction(boot, a.states) >= 2)
        fight.plans.push_back({pid, 0, -1, 0});
      else if (actorAutomatic(pid) && a.values[2] > 0 && !restriction(boot, a.states))
        fight.plans.push_back(guestPlan(pid));
    }
  }
  for (auto &f : fight.foes)
    f.guarding = false;

  int avgLevel = 1;
  {
    int sum = 0;
    for (int pid : w.party)
      sum += w.actors.at(pid).values[0];
    avgLevel = std::max(1, sum / int(w.party.size()));
  }
  int partyHpPct = 100;
  {
    int sum = 0, msum = 0;
    for (int pid : w.party) {
      sum += w.actors.at(pid).values[2];
      msum += w.actors.at(pid).values[4];
    }
    partyHpPct = resourcePercent(sum, msum);
  }

  struct EnemyAct {
    size_t fi;
    int kind, basic, skillId, enemyId;
    int switchOn = 0, switchOff = 0;
  };
  auto canCast = [](const Foe &foe, Bytes skill) {
    if (foe.sp < int(word(skill, 4)))
      return false;
    for (int st : foe.states) {
      int limit = sealedMagicThreshold(st);
      if (limit && int(word(skill, 20)) >= limit)
        return false;
    }
    return true;
  };
  std::vector<EnemyAct> enemyActs;
  if (!(fight.preemptive && fight.round == 1)) {
    for (size_t fi = 0; fi < fight.foes.size(); fi++) {
      auto &foe = fight.foes[fi];
      int forced = restriction(boot, foe.states);
      if (!foe.present() || forced == 1)
        continue;
      if (forced) {
        enemyActs.push_back({fi, 0, 0, 0, 0});
        continue;
      }
      auto enemy = boot.get(100000 + foe.enemy);
      int ranks = enemyStat(boot, foe.enemy, 12);
      check(ranks >= 0 && ranks <= 256, "resistance count");
      auto actions = enemy.substr(52 + 4 * ranks);
      check(actions.size() % 52 == 0, "action size");
      std::vector<std::pair<int, Bytes>> choices;
      int highest = 0;
      for (; !actions.empty(); actions.remove_prefix(52)) {
        int cond = int(word(actions, 16)), p1 = int(word(actions, 20)),
            p2 = int(word(actions, 24)), sw = int(word(actions, 28));
        int rating = int(word(actions, 32));
        bool ok = false;
        switch (cond) {
        case 0: ok = true; break;
        case 1: ok = w.sw(sw) != 0; break;
        case 2:
          ok = p1 == 0 ? fight.round == p2
                       : (fight.round >= p2 && (fight.round - p2) % p1 == 0);
          break;
        case 3: {
          int n = fight.presentCount();
          ok = n >= p1 && n <= p2;
          break;
        }
        case 4: {
          int pct = resourcePercent(foe.hp, foe.maxHp);
          ok = pct >= p1 && pct <= p2;
          break;
        }
        case 5: {
          int pct = resourcePercent(foe.sp, foe.maxSp);
          ok = pct >= p1 && pct <= p2;
          break;
        }
        case 6: ok = avgLevel >= p1 && avgLevel <= p2; break;
        case 7: ok = partyHpPct >= p1 && partyHpPct <= p2; break;
        default: check(false, "enemy condition");
        }
        if (!ok || (word(actions) == 1 && !canCast(foe, boot.get(120000 + word(actions, 8)))))
          continue;
        highest = std::max(highest, rating);
        choices.emplace_back(rating, actions.substr(0, 52));
      }
      int total = 0;
      for (auto &[rating, a] : choices) {
        rating = std::max(0, rating - std::max(0, highest - 10));
        total += rating;
      }
      if (total <= 0)
        continue; // Empty dummy rows and fully sealed casters must not abort a battle.
      int roll = w.random(1, total);
      for (auto &[rating, a] : choices)
        if ((roll -= rating) <= 0) {
          int kind = int(word(a, 0)), basic = int(word(a, 4)),
              skId = int(word(a, 8)), enId = int(word(a, 12));
          check(kind >= 0 && kind <= 2, "enemy action type");
          if (kind == 0)
            check(basic >= 0 && basic <= 7, "enemy basic");
          if (kind == 0 && basic == 2)
            foe.guarding = true;
          enemyActs.push_back({fi, kind, basic, skId, enId,
                               word(a, 36) ? int(word(a, 40)) : 0,
                               word(a, 44) ? int(word(a, 48)) : 0});
          break;
        }
    }
  }

  auto stunned = [](const auto &states) {
    return states.count(9) || states.count(10) || states.count(34);
  };
  auto consumeStun = [](auto &states, auto &turns) {
    for (int st : {9, 10, 34}) {
      states.erase(st);
      turns.erase(st);
    }
  };
  struct Slot {
    bool hero;
    size_t idx;
    int initiative;
    bool skipped = false;
  };
  std::vector<Slot> order;
  for (size_t i = 0; i < fight.plans.size(); i++) {
    const auto &plan = fight.plans[i];
    int spd = battleActorStat(plan.actor, 9);
    const auto &v = w.actors.at(plan.actor).values;
    bool first = plan.action == 0 && (strikesFirst(v[10]) || strikesFirst(v[11]));
    order.push_back({true, i, (first ? 125000 : 0) + spd * w.random(100, 125)});
  }
  for (size_t i = 0; i < enemyActs.size(); i++) {
    int es = std::max(1, foeStat(boot, fight.foes[enemyActs[i].fi], 5));
    order.push_back({false, i, es * w.random(100, 125)});
  }
  // No command was selected for a stunned unit. Keep its lost action in
  // initiative order, except for foes excluded by a preemptive round.
  for (int pid : w.party) {
    auto &hero = w.actors.at(pid);
    if (hero.values[2] > 0 && stunned(hero.states))
      order.push_back({true, size_t(pid), battleActorStat(pid, 9) * w.random(100, 125), true});
  }
  if (!(fight.preemptive && fight.round == 1)) {
    for (size_t i = 0; i < fight.foes.size(); ++i) {
      auto &foe = fight.foes[i];
      if (foe.present() && stunned(foe.states))
        order.push_back({false, i, foeStat(boot, foe, 5) * w.random(100, 125), true});
    }
  }
  std::stable_sort(order.begin(), order.end(), [](const Slot &a, const Slot &b) {
    return a.initiative > b.initiative;
  });

  auto damage = [&](int attack, int defense, int hit, int crit, int spd,
                    int targetSpeed, int factor, int bonusCrit, bool ignoresSpeed, bool evade,
                    BattleLogEvent *report = nullptr) {
    int chance = std::clamp(
        ignoresSpeed ? hit : 100 - (100 - hit) * (spd + targetSpeed) / (2 * std::max(1, spd))
                                  - (evade ? 25 : 0), 0, 100);
    if (w.random(1, 100) > chance) {
      if (report)
        report->missed = true;
      return 0;
    }
    int base = std::max(0, attack / 2 - defense / 4);
    int value = base * w.random(80, 120) / 100;
    // Actor/enemy critical_hit_chance is a denominator, weapon critical_hit
    // is a bonus in percentage points (e.g. 455 explicitly says 70%).
    bool critical = bonusCrit ? w.random(1, 100 * std::max(1, crit)) <=
                                    bonusCrit * std::max(1, crit) + (crit ? 100 : 0)
                              : crit > 0 && w.random(1, crit) == 1;
    if (report)
      report->critical = critical;
    if (critical)
      value *= 3;
    return std::clamp(int(int64_t(value) * factor / 10000), 0, 999);
  };

  auto releaseOnDamage = [&](std::set<int> &states, std::map<int, int> &turns) {
    for (auto it = states.begin(); it != states.end();) {
      int chance = int(word(boot.get(130000 + *it), 36));
      if (chance > 0 && w.random(1, 100) <= chance) {
        turns.erase(*it);
        it = states.erase(it);
      } else
        ++it;
    }
  };
  auto hurtActor = [&](int aid, int amount) {
    auto &hero = w.actors.at(aid);
    auto &hp = hero.values[2];
    int loss = std::min(hp, amount);
    hp -= loss;
    fight.in += loss;
    if (!hp) {
      hero.states = {1};
      fight.actorStateTurns.erase(aid);
      fight.modifiers.erase(aid);
    } else if (loss)
      releaseOnDamage(hero.states, fight.actorStateTurns[aid]);
    return loss;
  };
  auto hurtFoe = [&](Foe &foe, int amount) {
    int loss = std::min(foe.hp, amount);
    foe.hp -= loss;
    fight.out += loss;
    if (!foe.hp) {
      foe.defeated = true;
      foe.states = {1};
      foe.stateTurns.clear();
      foe.modifiers = {};
    } else if (loss)
      releaseOnDamage(foe.states, foe.stateTurns);
    return loss;
  };
  std::vector<int> changes;
  auto recordChange = [&](int change) {
    if (std::find(changes.begin(), changes.end(), change) == changes.end())
      changes.push_back(change);
  };
  auto applyStateFoe = [&](Foe &foe, int st, bool cure) {
    if (cure) {
      if (foe.states.erase(st))
        recordChange(-st);
      foe.stateTurns.erase(st);
      return;
    }
    if (foe.hp <= 0)
      return;
    auto stData = boot.get(130000 + st);
    auto sr = boot.get(105000 + foe.enemy);
    int scnt = int(word(sr, 0));
    int rank = st <= scnt ? int(word(sr, 4 * st)) : 2;
    int prob = int(word(stData, 4 * (2 + rank)));
    if (w.random(1, 100) <= prob) {
      if (st == 1) {
        hurtFoe(foe, foe.hp);
        return;
      }
      if (foe.states.insert(st).second)
        recordChange(st);
      foe.stateTurns[st] = 0;
    }
  };
  auto applyStateHero = [&](int aid, int st, bool cure) {
    auto &hero = w.actors.at(aid);
    if (cure) {
      if (hero.states.erase(st))
        recordChange(-st);
      fight.actorStateTurns[aid].erase(st);
      if (st == 1 && hero.values[2] <= 0)
        hero.values[2] = 1;
      return;
    }
    if (hero.values[2] <= 0)
      return;
    auto stData = boot.get(130000 + st);
    int prob = int(word(stData, 4 * (2 + actorStateRank(aid, st))));
    int protection = 0;
    for (int j = 11; j < 15; ++j) {
      int gear = hero.values[j];
      if (equipmentStateChance(gear) && word(boot.get(50000 + gear)) != 1 &&
          itemHasState(boot.get(85000 + gear), st))
        protection = std::max(protection, int(equipmentStateChance(gear)));
    }
    prob = prob * (100 - protection) / 100;
    if (w.random(1, 100) <= prob) {
      if (st == 1) {
        hurtActor(aid, hero.values[2]);
        return;
      }
      if (hero.states.insert(st).second)
        recordChange(st);
      fight.actorStateTurns[aid][st] = 0;
    }
  };
  auto foeGuarding = [&](const Foe &target) {
    return target.guarding && !restriction(boot, target.states);
  };
  auto heroGuarding = [&](int aid) {
    if (restriction(boot, w.actors.at(aid).states))
      return false;
    for (auto &p : fight.plans)
      if (p.actor == aid && p.action == 1)
        return true;
    return false;
  };
  auto aliveHeroes = [&]() {
    std::vector<int> alive;
    for (int pid : w.party)
      if (w.actors.at(pid).values[2] > 0)
        alive.push_back(pid);
    return alive;
  };
  auto heroFactor = [&](int pid, Bytes attrs) {
    const auto &hero = w.actors.at(pid);
    return attributeFactor(boot, attrs, [&](int k) {
      int rank = actorAttributeRank(pid, k);
      for (int j = 11; j < 15; ++j) {
        int id = hero.values[j];
        if (!id || word(boot.get(50000 + id)) == 1)
          continue; // A second weapon is not a shield.
        auto gear = boot.get(80000 + id);
        for (size_t p = 8; p < gear.size(); p += 4)
          if (int(word(gear, p)) == k)
            return adjustedRank(rank + 1, fight.modifiers[pid], k);
      }
      return adjustedRank(rank, fight.modifiers[pid], k);
    });
  };

  auto supportAmount = [&](int base, int variance) {
    const int spread = variance * base / 20;
    return std::max(0, base + (spread ? w.random(-spread, spread) : 0));
  };
  auto useSkillOnFoe = [&](int aid, int skId, Foe &foe, int &factor) {
    auto sk = boot.get(120000 + skId);
    int power = int(word(sk, 12)), phys = int(word(sk, 16)),
        mag = int(word(sk, 20)), var = int(word(sk, 24)),
        hit = int(word(sk, 28)), flags = int(word(sk, 32));
    int nattr = int(word(sk, 40)), nstate = int(word(sk, 44));
    if (w.random(1, 100) > (phys ? accuracy(w.actors.at(aid).states, hit) : hit))
      return false;
    if (flags & 63) {
      int edef = (flags & 128) ? 0 : foeStat(boot, foe, 3);
      int espi = (flags & 128) ? 0 : foeStat(boot, foe, 4);
      int base = power + battleActorStat(aid, 6) * phys / 20 - edef * phys / 40 +
                 battleActorStat(aid, 8) * mag / 40 - espi * mag / 80;
      base = std::max(0, base);
      int spread = var * base / 20;
      int dmg = std::max(0, base + (spread ? w.random(-spread, spread) : 0));
      factor = foeFactor(boot, foe, sk.substr(48, nattr * 4));
      dmg = std::clamp(int(int64_t(dmg) * factor / 10000), 0, 999);
      if (foeGuarding(foe))
        dmg /= 2;
      int hp = flags & 1 ? hurtFoe(foe, dmg) : 0;
      int mp = flags & 2 ? std::min(foe.sp, dmg) : 0;
      foe.sp -= mp;
      if (flags & 64) {
        auto &v = w.actors.at(aid).values;
        v[2] = std::min(v[4], v[2] + hp);
        v[3] = std::min(v[5], v[3] + mp);
      }
      if (!foe.hp)
        return true;
      power = dmg;
    }
    modify(foe.modifiers, skId, sk, power, -1, [&](int i) { return enemyStat(boot, foe.enemy, i + 2); });
    for (int i = 0; i < nstate; i++)
      applyStateFoe(foe, int(word(sk, 48 + 4 * (nattr + i))), (flags & 256) != 0);
    return true;
  };

  auto recordAction = [&](BattleLogEvent event) {
    for (size_t slot = 0; slot < w.party.size() && slot < event.partyAfter.size(); ++slot) {
      const int id = w.party[slot];
      const auto &a = w.actors.at(id).values;
      event.partyAfter[slot] = {id, a[2], a[3]};
    }
    fight.turnLogs.push_back(std::move(event));
  };
  for (auto &s : order) {
    if (aliveHeroes().empty() || fight.presentCount() == 0)
      break;
    if (s.skipped) {
      if (s.hero)
        consumeStun(w.actors.at(int(s.idx)).states, fight.actorStateTurns[int(s.idx)]);
      else
        consumeStun(fight.foes[s.idx].states, fight.foes[s.idx].stateTurns);
      continue;
    }
    if (s.hero) {
      auto plan = fight.plans[s.idx];
      auto &hero = w.actors.at(plan.actor);
      const int forced = restriction(boot, hero.states);
      if (hero.values[2] <= 0 || forced == 1) {
        if (stunned(hero.states))
          consumeStun(hero.states, fight.actorStateTurns[plan.actor]);
        continue;
      }
      if (forced)
        plan.action = 0;
      int spd = battleActorStat(plan.actor, 9);
      if (plan.action == 0) {
        Weapons weapons(boot, hero);
        if (weapons.cost > hero.values[3])
          continue;
        hero.values[3] -= weapons.cost;
        const int attack = battleActorStat(plan.actor, 6);
        const int hit = accuracy(hero.states, weapons.hit);
        const int crit = int(word(boot.get(70000 + plan.actor)));
        if (forced == 3) {
          auto alive = aliveHeroes();
          int pid = alive.size() == 1 ? alive[0] : alive[w.random(0, int(alive.size()) - 1)];
          auto &ally = w.actors.at(pid);
          bool immune = armorHas(ally, preventsCritical);
          BattleLogEvent report{BattleLogEvent::Kind::ActorFriendlyFire, plan.actor, -1, 0, 0, 0, pid};
          int dmg = damage(attack, battleActorStat(pid, 7), hit, immune ? 0 : crit, spd,
                           battleActorStat(pid, 9), heroFactor(pid, weapons.attrs),
                           immune ? 0 : weapons.critical, weapons.sure, armorHas(ally, raisesEvasion), &report);
          if (heroGuarding(pid))
            dmg /= word(boot.get(70000 + pid), 4) ? 4 : 2;
          int loss = hurtActor(pid, dmg);
          report.value = loss;
          report.defeated = !ally.values[2];
          recordAction(report);
          continue;
        }
        // Resolve each sweep against the current list. A follow-up never hits
        // an invisible, escaped, or already defeated target.
        for (int left = weapons.twice ? 2 : 1; left-- && fight.presentCount();) {
          int target = plan.target;
          if (!weapons.all && (forced || target < 0 || target >= int(fight.foes.size()) ||
                              !fight.foes[target].present())) {
            int n = forced ? w.random(1, fight.presentCount()) : 1;
            for (size_t i = 0; i < fight.foes.size(); ++i)
              if (fight.foes[i].present() && !--n) {
                target = int(i);
                break;
              }
          }
          for (int t = 0; t < int(fight.foes.size()); ++t) {
            auto &foe = fight.foes[t];
            if (!foe.present() || (!weapons.all && t != target))
              continue;
            BattleLogEvent report{BattleLogEvent::Kind::ActorAttack, plan.actor, t, foe.enemy};
            const int factor = foeFactor(boot, foe, weapons.attrs);
            int dmg = damage(attack, foeStat(boot, foe, 3), hit, crit, spd, foeStat(boot, foe, 5),
                             factor, weapons.critical, weapons.sure, false, &report);
            bool heavy = false, swift = false;
            for (size_t pos = 0; pos < weapons.attrs.size(); pos += 4) {
              const U attr = word(weapons.attrs, pos);
              heavy |= attr == 3 || attr == 7;
              swift |= attr == 2 || attr == 4;
            }
            using Stroke = BattleLogEvent::Stroke;
            report.stroke = weapons.twice ? Stroke::Swift : heavy ? Stroke::Heavy :
                            swift ? Stroke::Swift : Stroke::Normal;
            report.guarded = foeGuarding(foe) && dmg > 0;
            report.weakness = factor > 10000 && dmg > 0;
            int loss = hurtFoe(foe, foeGuarding(foe) ? dmg / 2 : dmg);
            for (int id : weapons.ids) {
              int chance = equipmentStateChance(id);
              if (!foe.hp || !loss || !chance)
                continue;
              auto item = boot.get(85000 + id);
              for (U i = 0; foe.hp && i < word(item, 40); ++i)
                if (w.random(1, 100) <= chance)
                  applyStateFoe(foe, int(word(item, 44 + 4 * i)), false);
            }
            if (t < 32 && loss)
              fight.foeHitFlashMask |= (1u << t);
            report.value = loss;
            report.defeated = foe.defeated;
            report.changes.swap(changes);
            recordAction(std::move(report));
          }
        }
      } else if (plan.action == 1) {
        recordAction(
            {BattleLogEvent::Kind::ActorGuard, plan.actor, -1, 0, 0, 0, 0, false});
      } else if (plan.action == 3 || plan.action == 4) {
        const bool item = plan.action == 4;
        const auto kind = item ? BattleLogEvent::Kind::ActorItem : BattleLogEvent::Kind::ActorSkill;
        int scope = battleScope(plan.action, plan.id);
        // Recheck after faster actions. A dead target never spends a potion or MP.
        if (scope == 0 && (plan.target < 0 || plan.target >= int(fight.foes.size()) ||
                           !fight.foes[plan.target].present()))
          continue;
        if (scope == 3 && !battleAllyAllowed(plan.action, plan.id, plan.target))
          continue;
        Bytes medicine;
        int sid = plan.id;
        if (item) {
          if (w.items[plan.id] <= 0)
            continue;
          auto it = boot.get(85000 + plan.id);
          --w.items[plan.id];
          if (word(it) == 10) {
            w.sw(int(word(it, 32))) = 1;
            recordAction({kind, plan.actor, -1, 0, plan.id, 0, 3, false});
            continue;
          }
          if (word(it) == 6)
            medicine = it;
          else
            sid = int(word(it, 28));
        } else {
          const int cost = skillSpCost(sid, plan.actor);
          if (!skillUsableInBattle(sid, plan.actor) || hero.values[3] < cost)
            continue;
          hero.values[3] -= cost;
        }
        // Type 9 delegates to an ordinary skill. It costs the item only.
        const auto sk = medicine.empty() ? boot.get(120000 + sid) : Bytes{};
        if (scope == -1) {
          w.sw(int(word(sk, 36))) = 1;
          recordAction({kind, plan.actor, -1, 0, plan.id, 0, 3, false});
        } else if (scope == 0 || scope == 1) {
          for (size_t fi = 0; fi < fight.foes.size(); ++fi) {
            auto &foe = fight.foes[fi];
            if (!foe.present() || (scope == 0 && int(fi) != plan.target))
              continue;
            int prevHp = foe.hp, prevSp = foe.sp;
            int factor = 10000;
            bool landed = useSkillOnFoe(plan.actor, sid, foe, factor);
            int dealt = std::max(0, prevHp - foe.hp);
            if (fi < 32 && dealt > 0)
              fight.foeHitFlashMask |= (1u << fi);
            int mp = prevSp - foe.sp;
            recordAction({kind, plan.actor, int(fi), foe.enemy, plan.id, dealt ? dealt : mp,
                                      dealt ? 0 : mp ? 4 : (word(sk, 32) & 1) ? 0 : 5, foe.defeated, !landed});
            auto &result = fight.turnLogs.back();
            result.weakness = factor > 10000 && result.value > 0;
            result.guarded = foeGuarding(foe) && result.value > 0;
            if (word(sk, 20) || !word(sk, 16)) result.stroke = BattleLogEvent::Stroke::Spell;
            result.changes.swap(changes);
          }
        } else {
          int totalHp = 0, totalMp = 0;
          for (size_t pi = 0; pi < w.party.size(); ++pi) {
            int pid = w.party[pi];
            if ((scope == 2 && pid != plan.actor) || (scope == 3 && int(pi) != plan.target) ||
                !battleAllyAllowed(plan.action, plan.id, int(pi)))
              continue;
            auto &ally = w.actors.at(pid);
            int hp = ally.values[2], mp = ally.values[3];
            int dh = 0, ds = 0;
            if (!medicine.empty()) {
              dh = ally.values[4] * int(word(medicine, 8)) / 100 + int(word(medicine, 12));
              ds = ally.values[5] * int(word(medicine, 16)) / 100 + int(word(medicine, 20));
              for (U i = 0; i < word(medicine, 40); ++i)
                applyStateHero(pid, int(word(medicine, 44 + 4 * i)), true);
            } else {
              int flags = int(word(sk, 32));
              int amount = int(word(sk, 12)) + battleActorStat(plan.actor, 8) * int(word(sk, 20)) / 40 +
                           battleActorStat(plan.actor, 6) * int(word(sk, 16)) / 20;
              const int hit = int(word(sk, 28));
              if (hit < 100 && w.random(1, 100) > hit)
                continue;
              amount = supportAmount(amount, int(word(sk, 24)));
              modify(fight.modifiers[pid], sid, sk, amount, 1,
                     [&](int i) { return actorAttr(boot, ally, i + 6); });
              if (flags & 1)
                dh = amount;
              if (flags & 2)
                ds = amount;
              for (U i = 0; i < word(sk, 44); ++i)
                applyStateHero(pid, int(word(sk, 48 + 4 * (word(sk, 40) + i))), !(flags & 256));
            }
            // A revival is computed from the original zero, not 1 + the healing amount.
            if (ally.states.count(1))
              continue;
            ally.values[2] = std::clamp(hp + dh, 1, std::max(1, ally.values[4]));
            ally.values[3] = std::clamp(mp + ds, 0, ally.values[5]);
            totalHp += ally.values[2] - hp;
            totalMp += ally.values[3] - mp;
          }
          const int recipient = scope == 2 ? plan.actor : (scope == 3 ? w.party[plan.target] : -1);
          auto logRecovery = [&](int amount, int type) {
            recordAction({kind, plan.actor, -1, 0, plan.id, amount, type, false, false, false, recipient});
            fight.turnLogs.back().changes.swap(changes);
          };
          if (totalHp || !totalMp)
            logRecovery(totalHp, totalHp ? 1 : 3);
          if (totalMp)
            logRecovery(totalMp, 2);
        }
      }
    } else {
      auto act = enemyActs[s.idx];
      auto &foe = fight.foes[act.fi];
      const int forced = restriction(boot, foe.states);
      if (!foe.present() || forced == 1) {
        consumeStun(foe.states, foe.stateTurns);
        continue;
      }
      int es = foeStat(boot, foe, 5);
      if (forced == 3) {
        int pick = w.random(1, fight.presentCount());
        for (int t = 0; t < int(fight.foes.size()); ++t) {
          auto &ally = fight.foes[t];
          if (!ally.present() || --pick)
            continue;
          BattleLogEvent report{BattleLogEvent::Kind::EnemyFriendlyFire, 0, t, foe.enemy, 0, 0, int(ally.enemy)};
          int dmg = damage(foeStat(boot, foe, 2), foeStat(boot, ally, 3),
                           accuracy(foe.states, enemyStat(boot, foe.enemy, 11) ? 70 : 90),
                           enemyStat(boot, foe.enemy, 10), es, foeStat(boot, ally, 5),
                           foe.charged ? 20000 : 10000, 0, false, false, &report);
          foe.charged = false;
          int loss = hurtFoe(ally, foeGuarding(ally) ? dmg / 2 : dmg);
          if (t < 32 && loss)
            fight.foeHitFlashMask |= (1u << t);
          report.value = loss;
          report.defeated = ally.defeated;
          recordAction(report);
          break;
        }
        continue;
      }
      if (forced == 2)
        act = {act.fi, 0, 0, 0, 0};
      if (act.kind == 1 && !canCast(foe, boot.get(120000 + act.skillId)))
        continue;
      // Switches belong to the executed action. Selection alone is not enough:
      // a faster actor may have defeated, silenced or stunned this enemy.
      if (act.switchOn)
        w.sw(act.switchOn) = 1;
      if (act.switchOff)
        w.sw(act.switchOff) = 0;
      if (act.kind == 2) {
        auto nextEnemy = boot.get(100000 + act.enemyId);
        foe.enemy = U(act.enemyId);
        foe.maxHp = int(word(nextEnemy, 0));
        foe.maxSp = int(word(nextEnemy, 4));
        foe.hp = std::min(foe.hp, foe.maxHp);
        foe.sp = std::min(foe.sp, foe.maxSp);
        continue;
      }
      if (act.kind == 1) {
        auto sk = boot.get(120000 + act.skillId);
        int spCost = int(word(sk, 4)), scope = int(word(sk, 8)),
            power = int(word(sk, 12)), phys = int(word(sk, 16)),
            mag = int(word(sk, 20)), var = int(word(sk, 24)),
            hit = int(word(sk, 28)), flags = int(word(sk, 32)),
            nattr = int(word(sk, 40)), nstate = int(word(sk, 44));
        foe.sp -= spCost;
        if (word(sk) == 3) {
          w.sw(int(word(sk, 36))) = 1;
          recordAction({BattleLogEvent::Kind::EnemySkill, 0, int(act.fi),
                                    foe.enemy, act.skillId, 0, 3, false});
          continue;
        }
        if (scope == 0 || scope == 1) {
          auto alive = aliveHeroes();
          if (alive.empty())
            continue;
          std::vector<int> targets =
              scope == 1 ? alive
                         : std::vector<int>{
                               alive.size() == 1
                                   ? alive[0]
                                   : alive[w.random(0, int(alive.size()) - 1)]};
          for (int pid : targets) {
            auto &hero = w.actors.at(pid);
            if (w.random(1, 100) > (phys ? accuracy(foe.states, hit) : hit)) {
              recordAction({BattleLogEvent::Kind::EnemySkill, pid, int(act.fi),
                                        foe.enemy, act.skillId, 0, 0, false, true});
              continue;
            }
            int dmg = 0;
            if (flags & 63) {
              int hdef = (flags & 128) ? 0 : battleActorStat(pid, 7);
              int hspi = (flags & 128) ? 0 : battleActorStat(pid, 8);
              int base = power + foeStat(boot, foe, 2) * phys / 20 -
                         hdef * phys / 40 + foeStat(boot, foe, 4) * mag / 40 -
                         hspi * mag / 80;
              base = std::max(0, base);
              int spread = var * base / 20;
              dmg = std::max(0, base + (spread ? w.random(-spread, spread) : 0));
              int factor = heroFactor(pid, sk.substr(48, nattr * 4));
              dmg = std::clamp(int(int64_t(dmg) * factor / 10000), 0, 999);
              if (heroGuarding(pid))
                dmg /= word(boot.get(70000 + pid), 4) ? 4 : 2;
            }
            int hp = (flags & 1) ? hurtActor(pid, dmg) : 0;
            int mp = (flags & 2) ? std::min(hero.values[3], dmg) : 0;
            hero.values[3] -= mp;
            if (flags & 64) {
              foe.hp = std::min(foe.maxHp, foe.hp + hp);
              foe.sp = std::min(foe.maxSp, foe.sp + mp);
            }
            if (hero.values[2] > 0) {
              modify(fight.modifiers[pid], act.skillId, sk, dmg, -1,
                     [&](int i) { return actorAttr(boot, hero, i + 6); });
              for (int i = 0; hero.values[2] && i < nstate; i++)
                applyStateHero(pid, int(word(sk, 48 + 4 * (nattr + i))), (flags & 256) != 0);
            }
            recordAction({BattleLogEvent::Kind::EnemySkill, pid, int(act.fi),
                                      foe.enemy, act.skillId, hp ? hp : mp,
                                      hp ? 0 : mp ? 2 : (flags & 1) ? 0 : 3, hero.values[2] == 0});
            auto &result = fight.turnLogs.back();
            if (mag || !phys) result.stroke = BattleLogEvent::Stroke::Spell;
            result.guarded = (hp || mp) && heroGuarding(pid);
            result.changes.swap(changes);
          }
        } else if (scope == 2 || scope == 3 || scope == 4) {
          Foe *recipient = &foe;
          if (scope == 3)
            for (auto &f : fight.foes)
              if (f.present() && f.hp * recipient->maxHp < recipient->hp * f.maxHp)
                recipient = &f;
          const int baseAmount = power + foeStat(boot, foe, 2) * phys / 20 + foeStat(boot, foe, 4) * mag / 40;
          for (auto &f : fight.foes) {
            if (!f.present() || (scope != 4 && &f != recipient))
              continue;
            if (hit < 100 && w.random(1, 100) > hit)
              continue;
            const int amount = supportAmount(baseAmount, var);
            const int oldHp = f.hp, oldSp = f.sp;
            if (flags & 1)
              f.hp = std::min(f.maxHp, f.hp + amount);
            if (flags & 2)
              f.sp = std::min(f.maxSp, f.sp + amount);
            modify(f.modifiers, act.skillId, sk, amount, 1,
                   [&](int i) { return enemyStat(boot, f.enemy, i + 2); });
            for (int i = 0; i < nstate; ++i)
              applyStateFoe(f, int(word(sk, 48 + 4 * (nattr + i))), !(flags & 256));
            const int dh = f.hp - oldHp, ds = f.sp - oldSp;
            auto logRecovery = [&](int gain, int type) {
              recordAction({BattleLogEvent::Kind::EnemySkill, 0, int(act.fi),
                                        foe.enemy, act.skillId, gain, type, false, false, false,
                                        0, int(&f - fight.foes.data())});
              fight.turnLogs.back().changes.swap(changes);
            };
            if (dh || !ds) logRecovery(dh, dh ? 1 : 3);
            if (ds) logRecovery(ds, 2);
          }
        }
        continue;
      }
      if (act.basic == 0 || act.basic == 1) {
        for (int hits = act.basic == 1 ? 2 : 1; hits--;) {
          auto alive = aliveHeroes();
          if (alive.empty())
            break;
          int pid = alive.size() == 1
                        ? alive[0]
                        : alive[w.random(0, int(alive.size()) - 1)];
          auto &hero = w.actors.at(pid);
          int hspd = battleActorStat(pid, 9);
          int factor = foe.charged ? 20000 : 10000;
          foe.charged = false;
          BattleLogEvent report{BattleLogEvent::Kind::EnemyAttack, pid, int(act.fi), foe.enemy};
          int dmg = damage(foeStat(boot, foe, 2), battleActorStat(pid, 7),
                           accuracy(foe.states, enemyStat(boot, foe.enemy, 11) ? 70 : 90),
                           armorHas(hero, preventsCritical) ? 0 : enemyStat(boot, foe.enemy, 10),
                           es, hspd, factor, 0, false, armorHas(hero, raisesEvasion), &report);
          if (heroGuarding(pid))
            dmg /= word(boot.get(70000 + pid), 4) ? 4 : 2;
          int loss = hurtActor(pid, dmg);
          if (factor > 10000) report.stroke = BattleLogEvent::Stroke::Heavy;
          report.guarded = loss > 0 && heroGuarding(pid);
          report.value = loss;
          report.defeated = hero.values[2] == 0;
          recordAction(report);
        }
      } else if (act.basic == 4)
        foe.charged = true;
      else if (act.basic == 5) {
        // Enemy 127 uses self-destruct below 20% HP. Resolve all targets
        // before settling the encounter even when this was the last foe.
        for (int pid : aliveHeroes()) {
          int base = std::max(0, foeStat(boot, foe, 2) - battleActorStat(pid, 7) / 2);
          int dmg = std::min(999, base * w.random(80, 120) / 100);
          if (heroGuarding(pid))
            dmg /= word(boot.get(70000 + pid), 4) ? 4 : 2;
          int loss = hurtActor(pid, dmg);
          recordAction({BattleLogEvent::Kind::EnemyAttack, pid, int(act.fi), foe.enemy,
                                    0, loss, 0, !w.actors.at(pid).values[2]});
        }
        foe.escaped = true;
      } else if (act.basic == 6)
        foe.escaped = true;
    }
  }

  // Passive losses and timed release also apply to enemies.
  auto ageStates = [&](std::set<int> &states, std::map<int, int> &turns,
                       int &hp, int maxHp, int &mp, int maxMp, int actor, int index) {
    for (auto it = states.begin(); it != states.end();) {
      int st = *it;
      auto sd = boot.get(130000 + st);
      if (st == 9 || st == 10 || st == 34) {
        ++it;
        continue;
      }
      const int oldHp = hp, oldMp = mp;
      if (word(sd, 48) == 0)
        hp = std::max(1, hp - maxHp * int(word(sd, 52)) / 100 - int(word(sd, 56)));
      if (word(sd, 60) == 0)
        mp = std::max(0, mp - maxMp * int(word(sd, 64)) / 100 - int(word(sd, 68)));
      auto logLoss = [&](int amount, int type) {
        if (amount > 0)
          recordAction({BattleLogEvent::Kind::StateDamage, actor, index,
                        actor ? 0u : U(fight.foes[index].enemy), st, amount, type,
                        false, false, false, actor});
      };
      logLoss(oldHp - hp, 0);
      logLoss(oldMp - mp, 2);
      int hold = int(word(sd, 28)), prob = int(word(sd, 32));
      if (++turns[st] > hold && prob > 0 && w.random(1, 100) <= prob) {
        turns.erase(st);
        it = states.erase(it);
      } else {
        ++it;
      }
    }
  };
  for (int pid : w.party) {
    auto &hero = w.actors.at(pid);
    auto &v = hero.values;
    if (v[2] > 0)
      ageStates(hero.states, fight.actorStateTurns[pid], v[2], v[4], v[3], v[5], pid, -1);
  }
  for (auto &foe : fight.foes)
    if (foe.present())
      ageStates(foe.states, foe.stateTurns, foe.hp, foe.maxHp, foe.sp, foe.maxSp,
                0, int(&foe - fight.foes.data()));

  // A troop page can yield text before returning to command input.
  // Retire the completed orders first, including their item reservations.
  fight.plans.clear();
  fight.actorIdx = 0;
  while (fight.actorIdx < w.party.size() && !canAct(w.party[fight.actorIdx]))
    ++fight.actorIdx;
  if (checkTroopPages())
    return true;
  if (aliveHeroes().empty() || fight.presentCount() == 0 || fight.abort) {
    finishBattle();
    return true;
  }
  pause(Wait::Battle);
  return true;
}

void VM::battleBranch(U target, U depth) {
  auto &f = stack.back();
  auto &seq = page(f.id);
  while (f.pc < seq.size()) {
    auto &t = seq[f.pc++];
    if (t.depth == depth && (t.op == target || t.op == 20713))
      return;
  }
  throw std::runtime_error("battle branch absent");
}
} // namespace ruina
