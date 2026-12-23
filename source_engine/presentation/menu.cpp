#include "menu.hpp"
#include "field_skills.hpp"
#include <algorithm>
#include <cstdio>
#include <ctime>

namespace ruina::pres {

namespace {

int maxTabsFor(TabCategory cat) {
  switch (cat) {
  case TabCategory::MainMenu:
    return 1;
  case TabCategory::Inventory:
    return 2; // All / Field items
  case TabCategory::Skills:
    return 1;
  case TabCategory::Equip:
    return 1;
  case TabCategory::Party:
    return 1;
  case TabCategory::SaveLoad:
    return 2; // Save / Load
  case TabCategory::Gallery:
    return 1;
  case TabCategory::Settings:
    return 1;
  }
  return 1;
}

std::string bi(Language lang, const char *zh, const char *ja) {
  switch (lang) {
  case Language::Zh:
    return zh;
  case Language::Ja:
    return ja;
  case Language::Bilingual:
    return std::string(ja) + " / " + zh;
  }
  return zh;
}

std::string formatPlayTime(U secs) {
  U mins = secs / 60;
  U hrs = mins / 60;
  mins %= 60;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%02u:%02u", unsigned(hrs), unsigned(mins));
  return buf;
}

std::string resolveItemLabel(const VM &vm, const BilingualStore &store,
                             int itemId, Language lang) {
  if (itemId <= 0)
    return bi(lang, "(无)", "(なし)");
  std::string raw = vm.itemName(itemId);
  if (raw.empty())
    return "#" + std::to_string(itemId);
  return store.resolveLabel(raw, lang);
}

std::string resolveSkillLabel(const VM &vm, const BilingualStore &store,
                              int skillId, Language lang) {
  if (skillId <= 0)
    return {};
  std::string raw = vm.skillName(skillId);
  if (raw.empty())
    return "Skill #" + std::to_string(skillId);
  return store.resolveLabel(raw, lang);
}

} // namespace

namespace {
bool sceneryName(const std::string &name) {
  return name.size() <= 128 && name.rfind("風景・", 0) == 0 &&
         name.find_first_of("/\\:", 0) == std::string::npos && name.find(char(0)) == std::string::npos;
}
}

bool MenuController::rememberScenery(const SceneView &view) {
  if (view.screenFaded)
    return false;
  const auto before = scenery_.size();
  for (const auto &p : view.activePictures) {
    if (!sceneryName(p.name) || p.topTrans >= 100 || p.magnify <= 0 ||
        p.x < 0 || p.x >= 320 || p.y < 0 || p.y >= 240)
      continue;
    if (scenery_.size() < 512 && std::none_of(scenery_.begin(), scenery_.end(),
                     [&](const auto &s) { return s.first == p.name; }))
      scenery_.emplace_back(p.name, view.mapId);
  }
  return before != scenery_.size();
}

std::string MenuController::galleryData() const {
  std::string data = "RUINGAL1";
  auto append = [&](U value) {
    for (int shift = 0; shift < 32; shift += 8)
      data.push_back(char(value >> shift));
  };
  for (const auto &entry : scenery_) {
    append(entry.second);
    data.push_back(char(entry.first.size()));
    data += entry.first;
  }
  append(crc(data));
  return data;
}

bool MenuController::mergeGallery(Bytes data) {
  if (data.size() < 12 || data.size() > 12 + 512 * 133 || data.substr(0, 8) != "RUINGAL1")
    return false;
  const auto end = data.size() - 4;
  if (word(data, end) != crc(data.substr(0, end)))
    return false;
  auto merged = scenery_;
  for (size_t at = 8; at < end;) {
    if (end - at < 5)
      return false;
    const U map = word(data, at), size = uint8_t(data[at + 4]);
    at += 5;
    if (map > 9999 || size > end - at)
      return false;
    std::string name(data.substr(at, size));
    if (!sceneryName(name))
      return false;
    if (std::none_of(merged.begin(), merged.end(), [&](const auto &e) { return e.first == name; }))
      merged.emplace_back(name, map);
    if (merged.size() > 512)
      return false;
    at += size;
  }
  scenery_.swap(merged);
  return true;
}

void MenuController::refreshSlotSummaries(SlotFiles *slots, const VM &vm, int onlySlot) {
  for (U s = 0; s < slotSummaries_.size(); ++s) {
    if (onlySlot >= 0 && onlySlot != int(s))
      continue;
    SaveSlotSummary sum;
    sum.slot = s;
    sum.isQuick = (s == 5);
    if (slots) {
      for (U side = 0; side < 2; ++side) {
        auto bytes = slots->read(s, side);
        if (bytes.empty())
          continue;
        try {
          auto info = Save::inspect(vm, bytes, s, side);
          if (info.generation > sum.generation) {
            sum.exists = true;
            sum.generation = info.generation;
            sum.playSeconds = info.playSeconds;
            sum.mapId = info.mapId;
            sum.leader = info.leader;
            sum.gold = int(info.gold);
            sum.modified = slots->modifiedTime(s, info.generation);
          }
        } catch (const std::runtime_error &) {
          sum.damaged = true;
        }
      }
    }
    slotSummaries_[s] = sum;
  }
}

int MenuController::newestSaveSlot() const {
  // Generation numbers are local to a slot. Keep a stable order on FAT ties.
  int best = -1;
  for (int s = 0; s < 6; ++s) {
    const auto &slot = slotSummaries_[s];
    if (slot.exists && (best < 0 || slot.modified > slotSummaries_[best].modified))
      best = s;
  }
  return best;
}

bool MenuController::hasArchive() const {
  return std::any_of(slotSummaries_.begin(), slotSummaries_.end(),
                     [](const auto &s) { return s.exists || s.damaged; });
}

int MenuController::continueSlot() const {
  // Stable focus is useful in the picker, but cannot settle an ambiguous load.
  const int best = newestSaveSlot();
  if (best < 0)
    return -1;
  for (const auto &s : slotSummaries_) {
    // An unreadable generation could be newer than every known timestamp.
    if (s.damaged)
      return -1;
    if (s.exists && int(s.slot) != best &&
        (s.modified <= 0 || s.modified == slotSummaries_[best].modified))
      return -1;
  }
  return best;
}

std::vector<int> MenuController::validIdsFor(const VM &vm,
                                             TabCategory cat) const {
  std::vector<int> ids;
  if (targetAction_ >= 0) {
    if (category_ == TabCategory::Skills && vm.skillScope(targetAction_) == 2)
      return {member_};
    if (category_ == TabCategory::Skills ? vm.skillScope(targetAction_) == 4 :
        vm.targetsWholeParty(targetAction_))
      return {member_};
    return vm.w.party;
  }
  if (equipSlot_ >= 0) {
    const int cur = vm.w.actors.at(member_).values[10 + equipSlot_];
    if (cur)
      ids.push_back(cur);
    for (int id = 1; id < int(vm.w.items.size()); ++id)
      if (id != cur && vm.w.items[id] > 0 && vm.canEquip(member_, equipSlot_, id))
        ids.push_back(id);
    if (cur)
      ids.push_back(0);
    return ids;
  }
  switch (cat) {
  case TabCategory::MainMenu:
    // 0:Items, 1:Skills, 2:Equip, 3:Party, 4:SaveLoad, 5:Settings, 6:Gallery
    ids = {0, 1, 2, 3, 4, 5, 6};
    break;
  case TabCategory::Inventory:
    for (int id = 1; id < int(vm.w.items.size()); ++id) {
      if (vm.w.items[id] <= 0)
        continue;
      int t = vm.itemType(id);
      if (tabIndex_ == 0 || (t >= 6 && t <= 8) || vm.canUseFieldSwitch(id))
        ids.push_back(id);
    }
    break;
  case TabCategory::Skills:
    if (!vm.w.party.empty()) {
      auto it = vm.w.actors.find(member_);
      if (it != vm.w.actors.end()) {
        for (int sk : it->second.skills)
          ids.push_back(sk);
      }
    }
    break;
  case TabCategory::Equip:
    for (int s = 0; s < 5; ++s)
      ids.push_back(s);
    break;
  case TabCategory::Party:
    for (int a : vm.w.party)
      ids.push_back(a);
    break;
  case TabCategory::SaveLoad:
    for (int s = 0; s < 6; ++s)
      ids.push_back(s);
    break;
  case TabCategory::Settings:
    // 0:Language, 1:FontFamily, 2:FontSize, 3:StereoTier, 4:PureMode, 5:TopScreen
    ids = {0, 1, 2};
    if (stereoAvailable_)
      ids.push_back(3);
    ids.insert(ids.end(), {4, 5});
    break;
  case TabCategory::Gallery:
    for (size_t i = 0; i < scenery_.size(); ++i)
      ids.push_back(int(i));
    break;
  }
  return ids;
}

void MenuController::restoreFocus(const VM &vm, U generation, TabCategory cat) {
  category_ = cat;
  equipSlot_ = targetAction_ = -1;
  member_ = vm.w.party.empty() ? 0 : vm.w.hero();
  tabIndex_ = tabMemory_.restore(generation, cat, {}, maxTabsFor(cat)).tabIndex;
  awaitingConfirm_ = false;
  pendingConfirmAction_ = -1;
  pendingConfirmTarget_ = -1;
  auto valid = validIdsFor(vm, cat);
  TabState st = tabMemory_.restore(generation, cat, valid, maxTabsFor(cat));
  tabIndex_ = st.tabIndex;
  scrollAnchor_ = st.scrollAnchor;
  if (cat == TabCategory::SaveLoad && (returnToTitle_ || !vm.w.canSave))
    tabIndex_ = 1;
  if (valid.empty()) {
    focusIndex_ = 0;
  } else {
    auto it = std::find(valid.begin(), valid.end(), st.focusId);
    focusIndex_ = it == valid.end() ? 0 : int(std::distance(valid.begin(), it));
  }
}

void MenuController::saveFocus(const VM &vm, U generation) {
  if (returnToTitle_)
    return;
  if (equipSlot_ >= 0 || targetAction_ >= 0)
    return;
  auto valid = validIdsFor(vm, category_);
  int fid = (focusIndex_ >= 0 && focusIndex_ < int(valid.size()))
                ? valid[focusIndex_]
                : 0;
  tabMemory_.save(generation, category_, tabIndex_,
                  ViewportTransform::listStart(focusIndex_, int(valid.size()), ViewportTransform::kMenuRows, scrollAnchor_), fid);
}

void MenuController::open(const VM &vm, U generation, TabCategory cat,
                          bool isSubMenu, bool returnToTitle,
                          int forcedTabIndex) {
  open_ = true;
  subMenuMode_ = isSubMenu;
  returnToTitle_ = returnToTitle;
  restoreFocus(vm, generation, cat);
  if (forcedTabIndex >= 0 && forcedTabIndex < maxTabsFor(cat))
    tabIndex_ = forcedTabIndex;
  if (cat == TabCategory::SaveLoad && returnToTitle_) {
    int best = newestSaveSlot();
    if (best >= 0)
      focusIndex_ = best;
    else
      for (const auto &s : slotSummaries_)
        if (s.damaged) {
          focusIndex_ = int(s.slot);
          break;
        }
  }
}

void MenuController::close(const VM &vm, U generation, bool remember) {
  if (!open_)
    return;
  if (remember)
    saveFocus(vm, generation);
  open_ = false;
  subMenuMode_ = false;
  returnToTitle_ = false;
  awaitingConfirm_ = false;
  pendingConfirmAction_ = -1;
  pendingConfirmTarget_ = -1;
}

MenuActionResult MenuController::handleIntent(const Intent &intent, VM &vm,
                                              UserPreferences &prefs,
                                              const HardwareCaps &caps,
                                              U generation) {
  MenuActionResult res;
  if (!open_)
    return res;

  auto valid = validIdsFor(vm, category_);
  if (intent.kind == IntentKind::MenuCancel) {
    if (equipSlot_ >= 0 || targetAction_ >= 0) {
      equipSlot_ = targetAction_ = -1;
      focusIndex_ = parentFocus_;
      return res;
    }
    if (awaitingConfirm_) {
      awaitingConfirm_ = false;
      pendingConfirmAction_ = -1;
      pendingConfirmTarget_ = -1;
      return res;
    }
    if (category_ != TabCategory::MainMenu && !subMenuMode_ && !returnToTitle_) {
      saveFocus(vm, generation);
      restoreFocus(vm, generation, TabCategory::MainMenu);
      return res;
    }
    close(vm, generation);
    res.closed = true;
    return res;
  }

  if (intent.kind == IntentKind::SaveTab && category_ == TabCategory::SaveLoad) {
    awaitingConfirm_ = false;
    if (!returnToTitle_ && vm.w.canSave && vm.wait != Wait::SaveMenu)
      tabIndex_ = intent.value < 0 ? 1 - tabIndex_ : std::clamp(intent.value, 0, 1);
    saveFocus(vm, generation);
    return res;
  }

  const bool adjustSetting = category_ == TabCategory::Settings &&
      intent.kind == IntentKind::MenuNavigate && intent.value < 0 &&
      (intent.dir == 1 || intent.dir == 2);
  if (intent.kind == IntentKind::MenuNavigate && !adjustSetting) {
    scrollAnchor_ = -1;
    awaitingConfirm_ = false;
    if (intent.value >= 0 && intent.value < int(valid.size())) {
      focusIndex_ = intent.value;
    } else if (category_ == TabCategory::SaveLoad) {
      if (intent.dir == 0 || intent.dir == 3)
        focusIndex_ = (focusIndex_ + (intent.dir == 0 ? 2 : 4)) % 6;
      else if (intent.dir == 1 || intent.dir == 2)
        focusIndex_ ^= 1;
    } else if (intent.dir == 0 || intent.dir == 3) {
      if (!valid.empty()) {
        int delta = (intent.dir == 0) ? 1 : -1;
        focusIndex_ =
            (focusIndex_ + delta + int(valid.size())) % int(valid.size());
      }
    } else if (intent.dir == 1 || intent.dir == 2) {
      if (equipSlot_ >= 0 || targetAction_ >= 0)
        return res;
      if ((category_ == TabCategory::Equip || category_ == TabCategory::Skills) &&
          vm.w.party.size() > 1) {
        int n = int(vm.w.party.size());
        int i = int(std::find(vm.w.party.begin(), vm.w.party.end(), member_) - vm.w.party.begin());
        member_ = vm.w.party[(i + (intent.dir == 2 ? 1 : n - 1)) % n];
        focusIndex_ = 0;
      }
      int mt = maxTabsFor(category_);
      if (mt > 1 && !(returnToTitle_ && category_ == TabCategory::SaveLoad)) {
        int delta = (intent.dir == 2) ? 1 : -1;
        tabIndex_ = (tabIndex_ + delta + mt) % mt;
        focusIndex_ = 0;
      }
    }
    saveFocus(vm, generation);
    return res;
  }

  if (intent.kind == IntentKind::CycleFontSize) {
    if (prefs.fontSize == 12)
      prefs.fontSize = 14;
    else if (prefs.fontSize == 14)
      prefs.fontSize = 16;
    else
      prefs.fontSize = 12;
    res.stateChanged = true;
    return res;
  }

  if ((!adjustSetting && intent.kind != IntentKind::MenuConfirm) || intent.value >= int(valid.size()))
    return res;

  if (intent.value >= 0 && intent.value < int(valid.size())) {
    focusIndex_ = intent.value;
  }
  int focusedId = (focusIndex_ >= 0 && focusIndex_ < int(valid.size()))
                      ? valid[focusIndex_]
                      : -1;
  if (focusedId < 0)
    return res;

  if (targetAction_ >= 0 || equipSlot_ >= 0) {
    bool gear = equipSlot_ >= 0;
    bool unchanged = gear && vm.w.actors.at(member_).values[10 + equipSlot_] == focusedId;
    int kind = gear ? 1 : category_ == TabCategory::Skills ? 2 : 0;
    if (!unchanged && !vm.runMainMenuAction(kind, member_, gear ? equipSlot_ : focusedId,
                                             gear ? focusedId : targetAction_)) {
      res.notice = bi(prefs.language, "此时无法使用", "今は使えません");
      return res;
    }
    res.applied = res.stateChanged = !unchanged;
    targetAction_ = equipSlot_ = -1;
    focusIndex_ = std::clamp(parentFocus_, 0, std::max(0, int(validIdsFor(vm, category_).size()) - 1));
    saveFocus(vm, generation);
    return res;
  }

  switch (category_) {
  case TabCategory::MainMenu: {
    static constexpr TabCategory kCats[] = {
        TabCategory::Inventory, TabCategory::Skills,  TabCategory::Equip,
        TabCategory::Party,     TabCategory::SaveLoad, TabCategory::Settings,
        TabCategory::Gallery,
    };
    if (focusedId >= 0 && focusedId < 7) {
      saveFocus(vm, generation);
      restoreFocus(vm, generation, kCats[focusedId]);
    }
    break;
  }
  case TabCategory::Inventory:
  case TabCategory::Skills: {
    if (!member_)
      break;
    bool skill = category_ == TabCategory::Skills;
    if (!skill && vm.canUseFieldSwitch(focusedId)) {
      if (vm.runMainMenuAction(0, member_, member_, focusedId)) {
        close(vm, generation);
        res.closed = res.stateChanged = true;
      }
      break;
    }
    const auto &actor = vm.w.actors.at(member_);
    if ((!skill && (vm.itemType(focusedId) < 6 || vm.itemType(focusedId) > 8)) ||
        (skill && (actor.values[2] <= 0 || actor.states.count(1)))) {
      res.notice = bi(prefs.language, "此处无法使用", "ここでは使えません");
    } else if (skill && actor.values[3] < vm.skillSpCost(focusedId, member_)) {
      res.notice = bi(prefs.language, "MP 不足", "MP が足りない");
    } else if (skill && !vm.canUseFieldSkill(member_, focusedId)) {
      res.notice = bi(prefs.language, "此处无法使用", "ここでは使えません");
    } else if (skill && fieldSkillSwitch(focusedId)) {
      if (vm.runMainMenuAction(2, member_, 0, focusedId)) {
        close(vm, generation);
        res.closed = res.stateChanged = true;
      }
    } else {
      saveFocus(vm, generation);
      parentFocus_ = focusIndex_;
      targetAction_ = focusedId;
      focusIndex_ = 0;
    }
    break;
  }
  case TabCategory::Equip:
    if (vm.fixedEquipment(member_)) {
      res.notice = bi(prefs.language, "装备固定", "装備固定");
      break;
    }
    if (member_) {
      saveFocus(vm, generation);
      parentFocus_ = focusIndex_;
      equipSlot_ = focusedId;
      focusIndex_ = 0;
    }
    break;
  case TabCategory::SaveLoad: {
    bool isSaveMode = (tabIndex_ == 0) && !returnToTitle_;
    if (isSaveMode && !vm.w.canSave && vm.wait != Wait::SaveMenu) {
      res.notice = bi(prefs.language, "当前地点禁止存档", "ここではセーブできません");
      break;
    }
    const auto &slot = slotSummaries_[focusedId];
    if (!isSaveMode && !slot.exists) {
      awaitingConfirm_ = false;
      return res;
    }
    // A tap selects the archive. Only A or the separate footer can submit.
    if (!awaitingConfirm_ || intent.value >= 0 || pendingConfirmTarget_ != focusedId) {
      // High-risk overwrite / load requires explicit second confirm and is NEVER saved in TabMemory.
      awaitingConfirm_ = true;
      pendingConfirmAction_ = isSaveMode ? 1 : 2;
      pendingConfirmTarget_ = focusedId;
    } else if (pendingConfirmTarget_ == focusedId) {
      awaitingConfirm_ = false;
      if (pendingConfirmAction_ == 1) {
        res.requestSaveSlot = true;
      } else if (pendingConfirmAction_ == 2) {
        res.requestLoadSlot = true;
      }
      res.targetSlot = static_cast<U>(focusedId);
      pendingConfirmAction_ = -1;
      pendingConfirmTarget_ = -1;
    }
    break;
  }
  case TabCategory::Settings: {
    const bool reverse = adjustSetting && intent.dir == 1;
    res.stateChanged = true;
    switch (focusedId) {
    case 0:
      prefs.language = cycleLanguage(reverse ? cycleLanguage(prefs.language) : prefs.language);
      break;
    case 1:
      prefs.fontFamily = (prefs.fontFamily == FontFamily::Sans)
                             ? FontFamily::Mincho
                             : FontFamily::Sans;
      break;
    case 2:
      prefs.fontSize = 12 + (prefs.fontSize - 12 + (reverse ? 4 : 2)) % 6;
      break;
    case 3:
      if (!caps.supportsStereo3D) {
        prefs.stereoTier = StereoTier::Off;
      } else {
        prefs.stereoTier = static_cast<StereoTier>(
            (static_cast<uint8_t>(prefs.stereoTier) + (reverse ? 3 : 1)) % 4);
      }
      break;
    case 4:
      prefs.pureMode = !prefs.pureMode;
      break;
    case 5:
      prefs.cycleScreen(caps, reverse ? -1 : 1);
      break;
    }
    saveFocus(vm, generation);
    break;
  }
  case TabCategory::Gallery:
    // Tapping a row selects the original picture. B returns to the parent.
    break;
  default:
    break;
  }
  return res;
}

MenuView MenuController::buildView(const VM &vm, const BilingualStore &store,
                                   const UserPreferences &prefs,
                                   const HardwareCaps &caps) const {
  MenuView mv;
  mv.open = open_;
  mv.category = category_;
  mv.tabIndex = tabIndex_;
  mv.focusIndex = focusIndex_;
  mv.scrollAnchor = scrollAnchor_;
  mv.awaitingConfirm = awaitingConfirm_;
  if (!open_)
    return mv;

  auto valid = validIdsFor(vm, category_);
  auto zhOr = [&](const std::string &zh, const std::string &ja) -> std::string {
    return bi(prefs.language, zh.c_str(), ja.c_str());
  };

  auto actorName = [&](int id) {
    const auto &name = vm.w.names.at(id);
    return vm.playerRenamedActors.count(id) ? name : store.resolveLabel(name, prefs.language);
  };
  if (targetAction_ >= 0) {
    const bool skill = category_ == TabCategory::Skills;
    bool all = skill ? vm.skillScope(targetAction_) == 4 :
                       vm.targetsWholeParty(targetAction_);
    mv.header = skill ? resolveSkillLabel(vm, store, targetAction_, prefs.language)
                      : resolveItemLabel(vm, store, targetAction_, prefs.language);
    for (size_t i = 0; i < valid.size(); ++i) {
      const auto &a = vm.w.actors.at(valid[i]).values;
      std::string line = all ? zhOr("全体同伴", "味方全員") :
          actorName(valid[i]) + "   HP " + std::to_string(a[2]) + "/" + std::to_string(a[4]) +
          "   MP " + std::to_string(a[3]) + "/" + std::to_string(a[5]);
      const bool enabled = skill || vm.itemType(targetAction_) == 6 ||
                           vm.canLearnOrGrow(valid[i], targetAction_);
      mv.items.push_back({valid[i], line, "", enabled, int(i) == focusIndex_});
    }
    mv.detail = zhOr("对谁使用？", "誰に使いますか？");
    return mv;
  }
  if (category_ == TabCategory::Inventory)
    mv.switchHint = prefs.language == Language::Ja
        ? (tabIndex_ ? "←→  薬と道具" : "←→  全アイテム")
        : (tabIndex_ ? "←→  药品与工具" : "←→  全部道具");
  if ((category_ == TabCategory::Skills || category_ == TabCategory::Equip) &&
      member_ && equipSlot_ < 0 && vm.w.party.size() > 1)
    mv.switchHint = "←→  " + actorName(member_);

  switch (category_) {
  case TabCategory::MainMenu: {
    mv.header = zhOr("主菜单", "メインメニュー");
    const std::pair<const char *, const char *> kNames[7] = {
        {"道具", "アイテム"}, {"技能", "スキル"}, {"装备", "装備"},
        {"同伴", "パーティ"}, {"存档／读档", "セーブ／ロード"}, {"设置", "設定"},
        {"画廊", "ギャラリー"}};
    for (int i = 0; i < 7; ++i) {
      mv.items.push_back({i, zhOr(kNames[i].first, kNames[i].second), "",
                          true, i == focusIndex_});
    }
    break;
  }
  case TabCategory::Inventory: {
    mv.header = zhOr("道具栏", "アイテム");
    for (size_t i = 0; i < valid.size(); ++i) {
      int id = valid[i];
      std::string nm = resolveItemLabel(vm, store, id, prefs.language);
      mv.items.push_back({id, nm, "", true, int(i) == focusIndex_,
                          "× " + std::to_string(vm.w.items[id])});
    }
    if (focusIndex_ >= 0 && focusIndex_ < int(valid.size())) {
      std::string rawDesc = vm.itemDesc(valid[focusIndex_]);
      if (!rawDesc.empty())
        mv.detail = store.resolveText(rawDesc, prefs.language);
    } else if (valid.empty()) {
      mv.detail = tabIndex_ ? zhOr("没有药品或工具", "薬と道具がありません") :
                              zhOr("行囊空空如也", "所持アイテムはありません");
    }
    break;
  }
  case TabCategory::Skills: {
    mv.header = zhOr("技能", "スキル");
    for (size_t i = 0; i < valid.size(); ++i) {
      int sid = valid[i];
      std::string nm = resolveSkillLabel(vm, store, sid, prefs.language);
      int cost = vm.skillSpCost(sid, member_);
      mv.items.push_back({sid, nm, "", vm.canUseFieldSkill(member_, sid), int(i) == focusIndex_,
                          "MP " + std::to_string(cost)});
    }
    if (focusIndex_ >= 0 && focusIndex_ < int(valid.size())) {
      std::string rawDesc = vm.skillDesc(valid[focusIndex_]);
      if (!rawDesc.empty())
        mv.detail = store.resolveText(rawDesc, prefs.language);
    } else if (valid.empty()) {
      mv.detail = zhOr("尚未习得技能", "習得スキルはありません");
    }
    break;
  }
  case TabCategory::Equip: {
    mv.header = zhOr("装备", "装備");
    static const std::pair<const char *, const char *> kSlots[5] = {
        {"武器", "武器"}, {"盾牌", "盾"}, {"防具", "鎧"},
        {"头盔", "兜"}, {"饰品", "装飾"},
    };
    if (!member_)
      break;
    const auto &a = vm.w.actors.at(member_).values;
    if (vm.fixedEquipment(member_))
      mv.header += zhOr("  固定", "  固定");
    auto slotName = [&](int slot) {
      if (slot == 1 && vm.usesTwoWeapons(member_))
        return zhOr("副武器", "副武器");
      return zhOr(kSlots[slot].first, kSlots[slot].second);
    };
    if (equipSlot_ >= 0) {
      mv.header = slotName(equipSlot_);
      const int current = a[10 + equipSlot_];
      for (size_t i = 0; i < valid.size(); ++i) {
        const int id = valid[i];
        std::string label = id ? resolveItemLabel(vm, store, id, prefs.language)
                               : zhOr("卸下", "外す");
        if (id == current)
          label = zhOr("已装备  ", "装備中  ") + label;
        mv.items.push_back({id, label, "", true, int(i) == focusIndex_});
      }
      if (valid.empty()) {
        mv.detail = zhOr("没有可替换的装备", "装備できる物がありません");
        break;
      }
      mv.header += "   " + actorName(member_);
    } else {
      for (int slot : valid) {
        auto label = slotName(slot) + "   " +
                     resolveItemLabel(vm, store, a[10 + slot], prefs.language);
        mv.items.push_back({slot, label, "", true, slot == focusIndex_});
      }
    }
    if (equipSlot_ >= 0 && focusIndex_ >= 0 && focusIndex_ < int(valid.size())) {
      int other = vm.displacedHand(member_, equipSlot_, valid[focusIndex_]);
      if (other >= 0)
        mv.header += zhOr("  将卸下", "  外す") + slotName(other);
    }
    mv.hasGearStats = true;
    const char *stats[]{"攻 ", "防 ", "魔 ", "速 "};
    for (int i = 0; i < 4; ++i) {
      if (i) mv.detail += i == 2 ? "\n" : "     ";
      int before = vm.actorEffectiveStat(member_, i + 6);
      mv.gearStats[i] = before;
      mv.detail += stats[i] + std::to_string(before);
      if (equipSlot_ >= 0 && focusIndex_ < int(valid.size())) {
        int next = a[i + 6];
        const int other = vm.displacedHand(member_, equipSlot_, valid[focusIndex_]);
        for (int j = 0; j < 5; ++j)
          if (j != other)
            next += vm.itemStatBonus(j == equipSlot_ ? valid[focusIndex_] : a[10 + j])[i];
        int delta = std::clamp(next, 1, 999) - before;
        mv.gearDelta[i] = delta;
        if (delta)
          mv.detail += (delta > 0 ? "  +" : "  ") + std::to_string(delta);
      }
    }
    break;
  }
  case TabCategory::Party: {
    mv.header = zhOr("同伴状态", "仲間");
    for (size_t i = 0; i < valid.size(); ++i) {
      int id = valid[i];
      const auto &a = vm.w.actors.at(id);
      auto nit = vm.w.names.find(id);
      std::string nm = nit == vm.w.names.end()
                           ? ("Actor " + std::to_string(id))
                           : (vm.playerRenamedActors.count(id)
                                  ? nit->second
                                  : store.resolveLabel(nit->second, prefs.language));
      mv.items.push_back({id,
                          nm + " Lv" + std::to_string(a.values[0]) + " HP " +
                              std::to_string(a.values[2]) + "/" +
                              std::to_string(a.values[4]) + " MP " +
                              std::to_string(a.values[3]) + "/" +
                              std::to_string(a.values[5]),
                          "", true, int(i) == focusIndex_});
    }
    if (focusIndex_ >= 0 && focusIndex_ < int(valid.size())) {
      int id = valid[focusIndex_];
      std::string t = vm.actorTitle(id);
      if (!t.empty())
        t = store.resolveLabel(t, prefs.language) + "  ";
      mv.detail = t + "攻:" + std::to_string(vm.actorEffectiveStat(id, 6)) +
                  " 防:" + std::to_string(vm.actorEffectiveStat(id, 7)) +
                  " 魔:" + std::to_string(vm.actorEffectiveStat(id, 8)) +
                  " 速:" + std::to_string(vm.actorEffectiveStat(id, 9));
    }
    break;
  }
  case TabCategory::SaveLoad: {
    bool isSaveMode = (tabIndex_ == 0) && !returnToTitle_;
    mv.saveOnly = vm.wait == Wait::SaveMenu;
    mv.loadOnly = !mv.saveOnly && (returnToTitle_ || !vm.w.canSave);
    mv.header = isSaveMode ? zhOr("保存", "セーブ") : zhOr("读取", "ロード");
    for (int s = 0; s < 6; ++s) {
      const auto &sum = slotSummaries_[s];
      auto &entry = mv.archive[s];
      std::string label = sum.isQuick ? zhOr("快速", "クイック") : "0" + std::to_string(s + 1);
      entry.damaged = sum.damaged;
      bool enabled = isSaveMode ? (mv.saveOnly || vm.w.canSave) : sum.exists;
      if (sum.exists) {
        entry.duration = formatPlayTime(sum.playSeconds);
        entry.place = resolveMapDisplayName(vm, store, sum.mapId, prefs.language);
        if (entry.place.empty())
          entry.place = "—";
      } else {
        entry.place = sum.damaged ? zhOr("无法读取", "読込不可") : zhOr("空白", "空き");
      }
      mv.items.push_back({s, label, enabled ? "" : entry.place, enabled, s == focusIndex_});
      if (s != focusIndex_)
        continue;
      if (sum.damaged) {
        mv.detail = isSaveMode ? zhOr("该槽存在损坏记录，保存将修复并覆盖", "破損した記録を修復して上書きします")
                   : sum.exists ? zhOr("仅可读取完好存档", "正常な記録のみ読込可")
                               : zhOr("存档校验失败", "データ異常");
      } else if (sum.exists) {
        std::time_t time = std::time_t(sum.modified);
        char date[24]{};
        if (time > 0)
          if (auto *local = std::localtime(&time))
            std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M", local);
        char elapsed[24];
        std::snprintf(elapsed, sizeof(elapsed), "%02u:%02u:%02u",
                      unsigned(sum.playSeconds / 3600), unsigned(sum.playSeconds / 60 % 60),
                      unsigned(sum.playSeconds % 60));
        mv.detail = std::string(date[0] ? date : elapsed) + "    " + std::to_string(sum.gold) + " G";
      } else {
        mv.detail = isSaveMode ? zhOr("新的记录", "新しい記録") : zhOr("暂无存档", "データなし");
      }
      if (awaitingConfirm_)
        mv.confirmPrompt = !isSaveMode ? zhOr("读取", "ロード")
                           : sum.damaged ? zhOr("修复", "修復")
                           : sum.exists ? zhOr("覆盖", "上書き") : zhOr("保存", "セーブ");
    }
    break;
  }
  case TabCategory::Settings: {
    mv.header = zhOr("显示", "表示設定");
    mv.switchHint = "←→  " + zhOr("切换", "切替");
    std::string langStr = prefs.language == Language::Zh   ? "中文"
                          : prefs.language == Language::Ja ? "日本語"
                                                           : "中日对照";
    std::string famStr = prefs.fontFamily == FontFamily::Sans ? zhOr("黑体", "ゴシック") : "明朝体";
    std::string tierStr = !caps.supportsStereo3D ? "2DS"
                          : prefs.stereoTier == StereoTier::Off      ? zhOr("关闭", "OFF")
                          : prefs.stereoTier == StereoTier::Soft     ? zhOr("柔和", "弱")
                          : prefs.stereoTier == StereoTier::Standard ? zhOr("标准", "標準")
                                                                     : zhOr("深邃", "強");
    const auto screen = prefs.displayMode(caps);
    const auto modeName = screen == TopScreen::Wide ? zhOr("宽屏", "ワイド")
                        : screen == TopScreen::Auto ? zhOr("自动", "自動")
                        : zhOr("标准", "標準");
    std::string pureStr = prefs.pureMode ? zhOr("开启", "ON") : zhOr("关闭", "OFF");
    mv.items = {
        {0, zhOr("语言", "言語") + "  " + langStr, "", true, focusIndex_ == 0},
        {1, zhOr("字体", "フォント") + "  " + famStr, "", true, focusIndex_ == 1},
        {2, zhOr("字号", "サイズ") + "  " + std::to_string(prefs.fontSize) + "px",
         "", true, focusIndex_ == 2},
        {3, zhOr("立体景深", "3D深度") + "  " + tierStr,
         caps.supportsStereo3D ? "" : zhOr("2DS机型无裸眼3D", "2DSは立体視非対応"),
         caps.supportsStereo3D, focusIndex_ == 3},
        {4, zhOr("纯净模式", "純正表示") + "  " + pureStr, "", true, focusIndex_ == 4},
        {5, zhOr("上屏", "上画面") + "  " + modeName, "",
         caps.supportsWide || caps.supportsStereo3D, focusIndex_ == 5,
         screen == TopScreen::Wide ? "800x240" : "400x240"},
    };
    if (!caps.supportsStereo3D) {
      mv.items.erase(mv.items.begin() + 3);
      for (int i = 0; i < int(mv.items.size()); ++i)
        mv.items[i].selected = focusIndex_ == i;
    }
    mv.detail = prefs.language == Language::Bilingual ? "「廃都」/「废都」 1234 G"
        : zhOr("「废都物语」  1234 G", "「廃都物語」  1234 G");
    if (focusIndex_ == (caps.supportsStereo3D ? 5 : 4))
      mv.detail = !caps.supportsWide && !caps.supportsStereo3D
          ? zhOr("此机型仅支持标准显示", "標準表示のみ対応")
          : screen == TopScreen::Wide
          ? (prefs.language == Language::Bilingual ? "2D   SELECT  標準に戻す / 标题页恢复标准" :
              zhOr("宽屏 2D。显示异常时在标题按 SELECT 恢复标准", "ワイド 2D。タイトルで SELECT を押すと標準に戻る"))
          : screen == TopScreen::Auto
          ? zhOr("按 3D 滑块自动切换。左右切换上屏模式", "3Dスライダーに連動。左右で表示切替")
          : zhOr("固定 2D。画面过宽或过窄时使用", "固定 2D。画面の幅が合わない時に使用");
    if (focusIndex_ == 3 && caps.supportsStereo3D && (screen != TopScreen::Auto || prefs.pureMode))
      mv.detail = zhOr("上屏自动并关闭纯净模式后生效", "上画面を自動、純正表示を OFF にすると有効");
    break;
  }
  case TabCategory::Gallery:
    mv.header = zhOr("旅途画廊", "旅の画廊");
    for (size_t i = 0; i < scenery_.size(); ++i) {
      const auto &[name, map] = scenery_[i];
      auto place = resolveMapDisplayName(vm, store, map, prefs.language);
      if (place.empty() || map == 2)
        place = zhOr("序章", "序章");
      mv.items.push_back({int(i), std::to_string(i + 1) + "   " + place, "", true, int(i) == focusIndex_});
      if (int(i) == focusIndex_)
        mv.previewPicture = name;
    }
    mv.detail = zhOr("收录旅途中见过的风景。", "旅で見た風景を振り返ります。");
    break;
  }
  return mv;
}

MenuView MenuController::buildTitleView(int focusIdx, const UserPreferences &prefs) const {
  const bool hasSave = newestSaveSlot() >= 0;
  const bool archive = hasArchive();
  MenuView mv;
  mv.open = true;
  mv.category = TabCategory::MainMenu;
  mv.focusIndex = std::clamp(focusIdx, 0, 5);
  mv.header = bi(prefs.language, "废都物语 · Ruina", "Ruina 廃都の物語");
  std::string noSaveReason =
      bi(prefs.language, "暂无存档记录", "セーブデータがありません");
  const std::pair<const char *, const char *> kTitleItems[6] = {
      {"新游戏", "はじめから"},
      {"继续冒险", "つづきから"},
      {"读取存档", "ロード"},
      {"画廊", "ギャラリー"},
      {"设置", "設定"},
      {"制作人员", "クレジット"},
  };
  for (int i = 0; i < 6; ++i) {
    bool enabled = true;
    std::string reason;
    if (i == 3 && scenery_.empty()) {
      enabled = false;
      reason = bi(prefs.language, "冒险中可回看已见的风景", "旅の途中で見た風景を振り返れます");
    }
    if ((i == 1 && !hasSave) || (i == 2 && !archive)) {
      enabled = false;
      reason = archive ? bi(prefs.language, "存档校验失败", "データ異常") : noSaveReason;
    }
    mv.items.push_back({i, bi(prefs.language, kTitleItems[i].first, kTitleItems[i].second),
                        reason, enabled, i == mv.focusIndex});
  }
  if (!mv.items[mv.focusIndex].enabled) {
    mv.detail = mv.items[mv.focusIndex].disabledReason;
  } else {
    static constexpr const char *hints[][2] = {
        {"从头开始冒险", "最初から始める"},
        {"读取最近的存档", "最新のセーブを読む"},
        {"选择存档", "セーブを選ぶ"},
        {"回顾旅途见闻", "旅の記録を見る"},
        {"语言与显示设置", "言語と表示の設定"},
        {"原作与移植", "原作と移植"},
    };
    const int latest = mv.focusIndex == 1 ? continueSlot() : -1;
    if (latest >= 0) {
      const auto &slot = slotSummaries_[latest];
      const auto tag = slot.isQuick ? bi(prefs.language, "快速", "クイック")
                                    : "0" + std::to_string(latest + 1);
      mv.detail = tag + "    " + formatPlayTime(slot.playSeconds) + "    " +
                  std::to_string(slot.gold) + " G";
    } else {
      const auto &hint = hints[mv.focusIndex == 1 ? 2 : mv.focusIndex];
      mv.detail = bi(prefs.language, hint[0], hint[1]);
    }
  }
  return mv;
}

MenuView MenuController::buildCreditsView(const UserPreferences &prefs) {
  MenuView mv;
  mv.open = true;
  mv.category = TabCategory::Gallery;
  mv.focusIndex = 0;
  mv.header = bi(prefs.language, "制作人员", "クレジット");
  mv.items = {
      {0, "原作：枯草章吉《Ruina 廃都の物語》ver1.21", "", true, true},
      {1, bi(prefs.language, "3DS 原生引擎移植：Ruina Core (C++17)",
             "3DS ネイティブ移植：Ruina Core (C++17)"),
       "", true, false},
      {2, bi(prefs.language, "独立简体中文译稿与双语对照支持",
             "独立中国語訳・日中対照システム"),
       "", true, false},
      {3, bi(prefs.language, "按 B 返回标题", "Bでタイトルへ戻る"), "", true, false},
  };
  mv.detail = "Original game by Karekusa Shokichi (Ruina 1.21).";
  return mv;
}

// Never offer to remove stock for proceeds the wallet would silently discard.
// The original permits base-price-one sales for zero, so keep those available.
int MenuController::saleLimit(const VM &vm, int id) {
  if (!vm.canSell(id)) return 0;
  const int unit = vm.itemPrice(id) / 2;
  const int count = vm.w.items[id];
  return unit ? std::min(count, std::max(0, 999999 - int(vm.w.gold)) / unit) : count;
}

MenuView MenuController::buildShopView(const VM &vm, const BilingualStore &store,
                                       const UserPreferences &prefs, int shopTab,
                                       int focusIdx, bool awaitingConfirm) {
  MenuView mv;
  mv.open = true;
  mv.category = TabCategory::Inventory;
  mv.tabIndex = shopTab; // 0 = Buy, 1 = Sell
  mv.awaitingConfirm = awaitingConfirm;
  bool canBuy = (vm.shop.type != 2);
  bool canSell = (vm.shop.type != 1);
  if (shopTab == 0 && !canBuy)
    shopTab = 1;
  if (shopTab == 1 && !canSell)
    shopTab = 0;
  mv.tabIndex = shopTab;

  mv.header = shopTab == 0 ? bi(prefs.language, "买入", "購入")
                           : bi(prefs.language, "卖出", "売却");
  if (canBuy && canSell && !awaitingConfirm)
    mv.switchHint = "←→  " + (shopTab == 0 ? bi(prefs.language, "卖出", "売却")
                                           : bi(prefs.language, "买入", "購入"));
  if (shopTab == 0) {
    for (size_t i = 0; i < vm.shop.items.size(); ++i) {
      int id = vm.shop.items[i];
      int price = vm.itemPrice(id);
      std::string nm = resolveItemLabel(vm, store, id, prefs.language);
      bool afford = (price <= vm.w.gold && vm.w.items[id] < 99);
      std::string reason = afford ? "" : vm.w.items[id] >= 99
          ? bi(prefs.language, "持有上限", "所持数上限")
          : bi(prefs.language, "所持金不足", "所持金が足りない");
      mv.items.push_back({id, nm, reason, afford, int(i) == focusIdx,
                          std::to_string(price) + " G   × " + std::to_string(vm.w.items[id])});
    }
  } else {
    int idx = 0;
    for (int id = 1; id < int(vm.w.items.size()); ++id) {
      if (vm.w.items[id] <= 0)
        continue;
      int sellPrice = vm.itemPrice(id) / 2;
      std::string nm = resolveItemLabel(vm, store, id, prefs.language);
      const bool allowed = saleLimit(vm, id) > 0;
      const auto reason = allowed ? "" : vm.canSell(id)
          ? bi(prefs.language, "金币上限", "所持金上限")
          : bi(prefs.language, "不可出售", "売却不可");
      mv.items.push_back({id, nm, reason, allowed, idx == focusIdx,
                          (vm.canSell(id) ? "+" + std::to_string(sellPrice) + " G" : reason) +
                          "   × " + std::to_string(vm.w.items[id])});
      ++idx;
    }
  }
  mv.focusIndex = mv.items.empty()
                      ? 0
                      : std::clamp(focusIdx, 0, int(mv.items.size()) - 1);
  if (!mv.items.empty()) {
    std::string rawDesc = vm.itemDesc(mv.items[mv.focusIndex].id);
    if (!rawDesc.empty())
      mv.detail = store.resolveText(rawDesc, prefs.language);
  } else {
    mv.detail = bi(prefs.language, "没有可交易的道具", "対象アイテムがありません");
  }
  if (awaitingConfirm) {
    mv.confirmPrompt = shopTab == 0 ? bi(prefs.language, "A 买入", "A 購入")
                                    : bi(prefs.language, "A 卖出", "A 売却");
  }
  return mv;
}

} // namespace ruina::pres
