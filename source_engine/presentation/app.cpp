#include "app.hpp"
#include "name_entry.hpp"
#include "../core/event_media.hpp"
#include <algorithm>
#include <ctime>

namespace ruina::pres {

namespace {

std::string biText(Language lang, const char *zh, const char *ja) {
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

void relabelNotice(std::string &s, Language before, Language after) {
  if (s.empty()) return;
  static constexpr const char *messages[][2] = {
      {"不可出售","売却不可"},
      {"金币上限","所持金上限"},
      {"已读档，批注校验异常: ","読込完了、メモ異常: "},
      {"持有上限","所持数上限"},
      {"所持金不足","所持金が足りない"},
      {"交易失败","取引失敗"},
      {"购买完成","購入しました"},
      {"出售完成","売却しました"},
      {"暂无存档记录","セーブデータがありません"},
      {"上屏 400x240 2D","上画面 400x240 2D"},
      {"已保存至槽位 ","保存完了 "},
      {"保存失败，请检查 SD 卡","保存失敗 SD を確認"},
      {"已读档，批注读取失败","読込完了、メモ読込失敗"},
      {"已读取槽位 ","読込完了 "},
      {"读取失败，请检查存档","読込失敗 データを確認"},
      {"此时无法使用","今は使えません"},
      {"此处无法使用","ここでは使えません"},
      {"MP 不足","MP が足りない"},
      {"装备固定","装備固定"},
      {"当前地点禁止存档","ここではセーブできません"},
      {"主档已保存，批注写入失败","本編保存済、メモ書込失敗"},
      {"已快速保存","クイックセーブ完了"},
      {"已读取快速存档","クイックロード完了"},
      {"设置保存失败","設定保存失敗"},
      {"声音不可用 SELECT+X 重试","音声なし SELECT+X 再試行"},
      {"存档校验失败","データ異常"},
  };
  for (auto &msg : messages) {
    auto prefix = biText(before,msg[0],msg[1]);
    if (s.compare(0,prefix.size(),prefix)==0) {
      s.replace(0,prefix.size(),biText(after,msg[0],msg[1]));
      return;
    }
  }
}

// 5 rows x 10 cols = 50 cells per page (last 2 cells are DEL and OK).
bool lampSpell(const VM &vm) {
  return vm.nameInputActor() == 28 && vm.w.map == 35;
}

} // namespace

const std::vector<std::string> &nameGridForPage(int page, bool lamp) {
  // Keep both katakana pages adjacent when transcribing the lamp inscription.
  if (lamp) {
    constexpr int order[] = {1, 4, 0, 3, 2};
    page = order[std::clamp(page, 0, 4)];
  }
  static const std::vector<std::string> kHiragana = {
      "あ","い","う","え","お","か","き","く","け","こ",
      "さ","し","す","せ","そ","た","ち","つ","て","と",
      "な","に","ぬ","ね","の","は","ひ","ふ","へ","ほ",
      "ま","み","む","め","も","や","ゆ","よ","ら","り",
      "る","れ","ろ","わ","を","ん","ー","っ","DEL","OK",
  };
  static const std::vector<std::string> kKatakana = {
      "ア","イ","ウ","エ","オ","カ","キ","ク","ケ","コ",
      "サ","シ","ス","セ","ソ","タ","チ","ツ","テ","ト",
      "ナ","ニ","ヌ","ネ","ノ","ハ","ヒ","フ","ヘ","ホ",
      "マ","ミ","ム","メ","モ","ヤ","ユ","ヨ","ラ","リ",
      "ル","レ","ロ","ワ","ヲ","ン","ー","ッ","DEL","OK",
  };
  static const std::vector<std::string> kLatin = {
      "A","B","C","D","E","F","G","H","I","J",
      "K","L","M","N","O","P","Q","R","S","T",
      "U","V","W","X","Y","Z","a","b","c","d",
      "e","f","g","h","i","j","k","l","m","n",
      "o","p","q","r","s","t","u","v","DEL","OK",
  };
  static const std::vector<std::string> kExtra = {
      "w","x","y","z","0","1","2","3","4","5",
      "6","7","8","9","-",".","!","?","'"," ",
      "が","ぎ","ぐ","げ","ご","ざ","じ","ず","ぜ","ぞ",
      "だ","ぢ","づ","で","ど","ば","び","ぶ","べ","ぼ",
      "ぱ","ぴ","ぷ","ぺ","ぽ","ゃ","ゅ","ょ","DEL","OK",
  };
  static const std::vector<std::string> kExtraKana = {
      "ぁ","ぃ","ぅ","ぇ","ぉ","ァ","ィ","ゥ","ェ","ォ",
      "ガ","ギ","グ","ゲ","ゴ","ザ","ジ","ズ","ゼ","ゾ",
      "ダ","ヂ","ヅ","デ","ド","バ","ビ","ブ","ベ","ボ",
      "パ","ピ","プ","ペ","ポ","ャ","ュ","ョ","ヴ","・",
      "ー","！","？","。","、","「","」"," ","DEL","OK",
  };
  if (page == 4)
    return kExtraKana;
  if (page == 3)
    return kExtra;
  if (page == 1)
    return kKatakana;
  if (page == 2)
    return kLatin;
  return kHiragana;
}

namespace {
void popLastUtf8Codepoint(std::string &s) {
  if (s.empty())
    return;
  size_t i = s.size() - 1;
  while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80)
    --i;
  s.resize(i);
}

} // namespace

PresentationApp::PresentationApp(Bytes bootBin, Bytes pagesBin, Bytes identityBin,
                                 std::string stringsBin, U seed, HardwareCaps caps)
    : bootBin_(bootBin), pagesBin_(pagesBin), identBin_(identityBin),
      initialSeed_(seed), vm_(bootBin, pagesBin, identityBin, seed),
      caps_(std::move(caps)) {
  if (!stringsBin.empty())
    strings_.loadOwned(std::move(stringsBin), identityBin);
  menu_.setStereoAvailable(caps_.supportsStereo3D);
  if (!caps_.supportsStereo3D)
    prefs_.stereoTier = StereoTier::Off;
  vm_.language = static_cast<U>(prefs_.language);
  titleActive_ = true;
  titleFocus_ = 0;
  rebuildView(0.0f);
}

void PresentationApp::setStorage(SlotFiles *slots, AnnotationFiles *annFiles) {
  slots_ = slots;
  annFiles_ = annFiles;
  if (annFiles_) {
    try {
      const auto gallery = annFiles_->readGallery();
      if (!gallery.empty() && !menu_.mergeGallery(gallery))
        displayNotice("GALLERY_CRC");
    } catch (...) {
      displayNotice("GALLERY_READ");
    }
  }
  menu_.refreshSlotSummaries(slots_, vm_);
  rebuildView(0.0f);
}

void PresentationApp::startNewGame() {
  U quota = vm_.parallelQuota;
  // World alone exceeds the homebrew main stack. Construct off-stack before replacing.
  auto next = std::make_unique<VM>(bootBin_, pagesBin_, identBin_, initialSeed_);
  vm_ = std::move(*next);
  next.reset();
  vm_.parallelQuota = quota;
  vm_.language = static_cast<U>(prefs_.language);
  titleActive_ = false;
  creditsOpen_ = false;
  mapExpanded_ = false;
  backlogOpen_ = false;
  guideOpen_ = inkHidden_ = suppressEraser_ = previousBattle_ = false;
  backlogPage_ = backlogScroll_ = 0;
  choiceFocus_ = 0;
  playTicks_ = 0;
  displayedMap_ = 0;
  appliedTicks_ = arrivalTicks_ = 0;
  sessionGen_ = 1;
  activeMessage_.reset();
  lastMsgToken_ = 0;
  lastRawText_.clear();
  readLog_.clear();
  annotations_.clear();
  menu_.close(vm_, sessionGen_);
  menu_.tabMemory().clear();
  router_.clearMapQueue();
  router_.resetBattleSelection();
  battleLogHistory_.clear();
  resetBattlePlayback();
  nameInputInitialized_ = false;
  errorCode_.clear();
  statusBanner_.clear();
  syncMessageWithVm();
}

void PresentationApp::notifyLifecycleResume() {
  router_.notifyResume();
  reportTouch_ = reportCancelled_ = false;
  annotations_.liftPen();
  stereo_.reset();
}

void PresentationApp::setSuspended(bool on) {
  if (suspended_ == on)
    return;
  suspended_ = on;
  if (on) {
    vm_.setOverlayPaused(true);
  } else if (!sleeping_) {
    router_.notifyResume();
    vm_.setOverlayPaused(titleActive_ || creditsOpen_ || menu_.isOpen() ||
                         backlogOpen_ || annotations_.isWritingMode());
  }
}

void PresentationApp::setSleeping(bool on) {
  if (sleeping_ == on)
    return;
  sleeping_ = on;
  reportTouch_ = false;
  if (on) {
    vm_.setOverlayPaused(true);
  } else if (!suspended_) {
    router_.notifyResume();
    vm_.setOverlayPaused(titleActive_ || creditsOpen_ || menu_.isOpen() ||
                         backlogOpen_ || annotations_.isWritingMode());
  }
}

std::string PresentationApp::formatBattleLogEvent(const BattleLogEvent &ev) const {
  auto actorName = [&](int aid) -> std::string {
    auto it = vm_.w.names.find(aid);
    if (it == vm_.w.names.end())
      return "Actor " + std::to_string(aid);
    if (vm_.playerRenamedActors.count(aid))
      return it->second;
    return strings_.resolveLabel(it->second, prefs_.language);
  };
  auto foeName = [&](U eid, int fidx) -> std::string {
    auto evis = vm_.enemyVisualInfo(eid);
    std::string nm = evis.name.empty()
                         ? ("Enemy " + std::to_string(eid))
                         : strings_.resolveLabel(evis.name, prefs_.language);
    return fidx >= 0 && vm_.fight.foes.size() > 1 ? (std::to_string(fidx + 1) + " " + nm) : nm;
  };
  auto skName = [&](int sid) -> std::string {
    std::string r = vm_.skillName(sid);
    return r.empty() ? ("#" + std::to_string(sid))
                     : strings_.resolveLabel(r, prefs_.language);
  };
  auto itName = [&](int iid) -> std::string {
    std::string r = vm_.itemName(iid);
    return r.empty() ? ("#" + std::to_string(iid))
                     : strings_.resolveLabel(r, prefs_.language);
  };

  auto loss = [&](bool mp = false) -> std::string {
    if (ev.missed)
      return biText(prefs_.language, " 未命中", " ミス");
    if (!ev.value)
      return biText(prefs_.language, " 无伤害", " ダメージなし");
    std::string mark = ev.critical ? biText(prefs_.language, " 暴击", " 会心") : "";
    if (ev.guarded) mark += biText(prefs_.language, " 格挡", " 防御");
    if (ev.weakness) mark += biText(prefs_.language, " 弱点", " 弱点");
    return mark + (mp ? " MP -" : " HP -") + std::to_string(ev.value);
  };
  std::string conditions;
  for (int change : ev.changes) {
    const auto state = vm_.stateName(std::abs(change));
    if (!state.empty())
      conditions += (change > 0 ? " +" : " -") + strings_.resolveLabel(state, prefs_.language);
  }
  switch (ev.kind) {
  case BattleLogEvent::Kind::StateDamage:
    return (ev.actorId ? actorName(ev.actorId) : foeName(ev.enemyId, ev.foeIndex)) +
           " [" + strings_.resolveLabel(vm_.stateName(ev.skillOrItemId), prefs_.language) + "]" +
           loss(ev.extra == 2);
  case BattleLogEvent::Kind::ActorFriendlyFire:
    return actorName(ev.actorId) + " → " + actorName(ev.extra) + loss() +
           (ev.defeated ? biText(prefs_.language, " 倒下!", " 戦闘不能!") : "");
  case BattleLogEvent::Kind::EnemyFriendlyFire:
    return foeName(ev.enemyId, -1) + " → " + foeName(ev.extra, ev.foeIndex) +
           loss() + conditions +
           (ev.defeated ? biText(prefs_.language, " 击倒!", " 撃破!") : "");
  case BattleLogEvent::Kind::ActorAttack:
    return actorName(ev.actorId) + " → " + foeName(ev.enemyId, ev.foeIndex) +
           loss() + conditions +
           (ev.defeated ? biText(prefs_.language, " 击倒!", " 撃破!") : "");
  case BattleLogEvent::Kind::ActorSkill:
  case BattleLogEvent::Kind::ActorItem: {
    auto action = ev.kind == BattleLogEvent::Kind::ActorSkill ? skName(ev.skillOrItemId)
                                                               : itName(ev.skillOrItemId);
    auto s = actorName(ev.actorId) + " [" + action + "]";
    if (ev.allyTarget)
      s += " → " + (ev.allyTarget < 0 ? biText(prefs_.language, "全体", "全員")
                                          : actorName(ev.allyTarget));
    if (ev.extra == 1 || ev.extra == 2)
      return s + " +" + std::to_string(ev.value) + (ev.extra == 2 ? " MP" : " HP") + conditions;
    if (ev.extra == 3)
      return s + conditions;
    return s + " → " + foeName(ev.enemyId, ev.foeIndex) +
           (ev.extra == 5 && !ev.missed ? "" : loss(ev.extra == 4)) + conditions +
           (ev.defeated ? biText(prefs_.language, " 击倒!", " 撃破!") : "");
  }
  case BattleLogEvent::Kind::ActorGuard:
    return actorName(ev.actorId) + biText(prefs_.language, " 摆出防御姿态", " は防御した");
  case BattleLogEvent::Kind::EnemyAttack:
    return foeName(ev.enemyId, ev.foeIndex) + " → " + actorName(ev.actorId) +
           loss() +
           (ev.defeated ? biText(prefs_.language, " 倒下!", " 戦闘不能!") : "");
  case BattleLogEvent::Kind::EnemySkill:
    if (!ev.actorId) {
      auto s = foeName(ev.enemyId, ev.foeIndex) + " [" + skName(ev.skillOrItemId) + "]";
      if (ev.healedFoe >= 0) {
        s += " → #" + std::to_string(ev.healedFoe + 1);
        if (ev.value)
          s += " +" + std::to_string(ev.value) + (ev.extra == 2 ? " MP" : " HP");
      }
      return s + conditions;
    }
    return foeName(ev.enemyId, ev.foeIndex) + " [" + skName(ev.skillOrItemId) +
           "] → " + actorName(ev.actorId) +
           (ev.extra == 3 && !ev.missed ? "" : loss(ev.extra == 2)) + conditions +
           (ev.defeated ? biText(prefs_.language, " 倒下!", " 戦闘不能!") : "");
  case BattleLogEvent::Kind::EscapeSuccess:
    return biText(prefs_.language, "成功撤退！", "逃げ切った！");
  case BattleLogEvent::Kind::EscapeFail:
    return biText(prefs_.language, "撤退失败！", "逃げられなかった！");
  case BattleLogEvent::Kind::Victory:
    return biText(prefs_.language, "战斗胜利！", "勝利！") +
           (prefs_.language == Language::Zh ? " 经验+" : prefs_.language == Language::Ja ? " EXP+" : " EXP/经验+") +
           std::to_string(ev.value) + " +" + std::to_string(ev.extra) + "G";
  case BattleLogEvent::Kind::Defeat:
    return biText(prefs_.language, "全军覆没……", "全滅した……");
  }
  return {};
}

bool PresentationApp::chineseNameEntry() const {
  // Actor 28 is a script answer, not a player name. Preserve its original
  // kana keyboard and the exact text tested by both Japanese puzzle events.
  return prefs_.language != Language::Ja && vm_.nameInputActor() != 28;
}

NameInputView PresentationApp::buildNameInputView() const {
  NameInputView nv;
  if (vm_.wait != Wait::Name || titleActive_)
    return nv;
  nv.active = true;
  nv.actorId = vm_.nameInputActor();
  nv.currentName = nameInputBuffer_;
  nv.cursorRow = nameCursorRow_;
  nv.cursorCol = nameCursorCol_;
  nv.charsetPage = nameCharsetPage_;
  nv.bytesRemaining = std::max(0, int(name_entry::byteLimit) - int(nameInputBuffer_.size()));
  const bool chinese = chineseNameEntry();
  nv.charsetCount = chinese ? 6 : 5;
  nv.pinyin = chinese && !nameCharsetPage_;
  if (nv.pinyin) {
    auto match = name_entry::lookup(namePinyin_);
    nv.spelling = namePinyin_;
    nv.completion = match.spelling;
    nv.candidatePage = nameCandidatePage_;
    nv.candidateCount = name_entry::pages(match);
    nv.gridChars = name_entry::grid(match, nameCandidatePage_);
  } else {
    nv.gridChars = nameGridForPage(nameCharsetPage_ - int(chinese), lampSpell(vm_));
  }
  if (lampSpell(vm_))
    nv.prompt = biText(prefs_.language, "咒语  片假名 1-2", "呪文 カナ 1-2");
  else if (nv.actorId == 28)
    nv.prompt = biText(prefs_.language, "请输入", "文字入力");
  else
    nv.prompt = biText(prefs_.language, "角色名", "名前入力");
  return nv;
}

void PresentationApp::syncDefaultName() {
  // A localized suggestion is a view of the script's name, not a rename.
  // L may change that suggestion but must never rewrite the player's edit.
  if (nameInputInitialized_ && nameEdited_)
    return;
  nameInputBuffer_ = vm_.playerRenamedActors.count(vm_.nameInputActor()) ? vm_.text :
      strings_.resolveText(vm_.text, chineseNameEntry() ? Language::Zh : Language::Ja);
}

void PresentationApp::handleNameInput(const Intent &intent) {
  if (intent.kind != IntentKind::NameInputAction)
    return;
  if (!intent.confirm && intent.value == 1) {
    nameCharsetPage_ = (nameCharsetPage_ + 1) % (chineseNameEntry() ? 6 : 5);
    nameCandidatePage_ = 0;
    namePinyin_.clear();
    return;
  }
  const bool pinyin = chineseNameEntry() && !nameCharsetPage_;
  auto erase = [&] {
    if (pinyin && !namePinyin_.empty()) {
      namePinyin_.pop_back();
      nameCandidatePage_ = 0;
    } else if (!nameInputBuffer_.empty()) {
      popLastUtf8Codepoint(nameInputBuffer_);
      nameEdited_ = true;
    }
  };
  auto append = [&](const std::string &cell) {
    if (cell.empty() || nameInputBuffer_.size() + cell.size() > name_entry::byteLimit)
      return;
    nameInputBuffer_ += cell;
    nameEdited_ = true;
    namePinyin_.clear();
    nameCandidatePage_ = 0;
  };
  auto commit = [&] {
    if (pinyin && !namePinyin_.empty()) {
      // Finish composition first. Never silently discard a pending syllable.
      append(name_entry::grid(name_entry::lookup(namePinyin_), nameCandidatePage_)[0]);
      return;
    }
    Input vmIn;
    vmIn.token = vm_.token;
    vmIn.confirm = true;
    if (nameEdited_)
      vmIn.name = nameInputBuffer_;
    tickVm(vmIn);
    nameInputInitialized_ = false;
  };
  if (!intent.confirm && intent.value == 2) {
    commit();
    return;
  }
  if (intent.cancel) {
    erase();
    return;
  }
  if (intent.dir >= 0) {
    if (intent.dir == 0)
      nameCursorRow_ = (nameCursorRow_ + 1) % 5;
    else if (intent.dir == 3)
      nameCursorRow_ = (nameCursorRow_ + 4) % 5;
    else if (intent.dir == 2)
      nameCursorCol_ = (nameCursorCol_ + 1) % 10;
    else if (intent.dir == 1)
      nameCursorCol_ = (nameCursorCol_ + 9) % 10;
    return;
  }
  if (intent.confirm) {
    if (intent.value >= 0 && intent.value < 50) {
      nameCursorRow_ = intent.value / 10;
      nameCursorCol_ = intent.value % 10;
    }
    int idx = nameCursorRow_ * 10 + nameCursorCol_;
    if (idx == 49) {
      commit();
    } else if (idx == 48) {
      erase();
    } else if (!pinyin) {
      append(nameGridForPage(nameCharsetPage_ - int(chineseNameEntry()), lampSpell(vm_))[idx]);
    } else if (idx == 39) {
      namePinyin_.clear();
      nameCandidatePage_ = 0;
      nameInputBuffer_.clear();
      nameEdited_ = true;
    } else if (idx == 18 || idx == 19) {
      int count = name_entry::pages(name_entry::lookup(namePinyin_));
      nameCandidatePage_ = (nameCandidatePage_ + (idx == 19 ? 1 : count - 1)) % count;
    } else {
      auto cell = name_entry::grid(name_entry::lookup(namePinyin_), nameCandidatePage_)[idx];
      if (idx >= 20 && idx < 47) {
        if (nameInputBuffer_.size() + 3 <= name_entry::byteLimit &&
            !name_entry::lookup(namePinyin_ + cell).characters.empty()) {
          namePinyin_ += cell;
          nameCandidatePage_ = 0;
        }
      } else {
        append(cell);
      }
    }
  }
}

void PresentationApp::handleShopIntent(const Intent &intent) {
  bool canBuy = (vm_.shop.type != 2);
  bool canSell = (vm_.shop.type != 1);
  if (shopTab_ == 0 && !canBuy)
    shopTab_ = 1;
  if (shopTab_ == 1 && !canSell)
    shopTab_ = 0;

  std::vector<int> list;
  if (shopTab_ == 0) {
    list = vm_.shop.items;
  } else {
    for (int id = 1; id < int(vm_.w.items.size()); ++id) {
      if (vm_.w.items[id] > 0)
        list.push_back(id);
    }
  }

  if (intent.kind == IntentKind::MenuCancel) {
    if (shopAwaitConfirm_) {
      shopAwaitConfirm_ = false;
      return;
    }
    Input vmIn;
    vmIn.token = vm_.token;
    vmIn.cancel = true;
    tickVm(vmIn);
    shopTab_ = 0;
    shopFocus_ = 0;
    shopAwaitConfirm_ = false;
    return;
  }
  if (intent.kind == IntentKind::MenuNavigate) {
    if (shopAwaitConfirm_ && shopFocus_ >= 0 && shopFocus_ < int(list.size()) && intent.dir >= 0) {
      const int id = list[shopFocus_], price = vm_.itemPrice(id);
      int limit = shopTab_ ? MenuController::saleLimit(vm_, id) : 99 - vm_.w.items[id];
      if (!shopTab_ && price > 0) limit = std::min(limit, int(vm_.w.gold / price));
      const int delta[] = {-10,-1,1,10};
      shopQuantity_ = std::clamp(shopQuantity_ + delta[intent.dir%4],1,std::max(1,limit));
      return;
    }
    shopAwaitConfirm_ = false;
    if (intent.value >= 0 && intent.value < int(list.size())) {
      shopFocus_ = intent.value;
    } else if (intent.dir == 1 || intent.dir == 2) {
      if (canBuy && canSell) {
        shopTab_ = 1 - shopTab_;
        shopFocus_ = 0;
      }
    } else if ((intent.dir == 0 || intent.dir == 3) && !list.empty()) {
      int n = int(list.size());
      shopFocus_ = (shopFocus_ + (intent.dir == 0 ? 1 : -1) + n) % n;
    }
    return;
  }
  if (intent.kind == IntentKind::MenuConfirm) {
    if (intent.value >= int(list.size()))
      return;
    if (intent.value >= 0 && intent.value != shopFocus_) {
      shopAwaitConfirm_ = false;
      shopFocus_ = intent.value;
    }
    if (list.empty() || shopFocus_ < 0 || shopFocus_ >= int(list.size()))
      return;
    int itemId = list[shopFocus_];
    if (shopTab_ == 1 && !vm_.canSell(itemId)) {
      shopAwaitConfirm_ = false;
      statusBanner_ = biText(prefs_.language, "不可出售", "売却不可");
      return;
    }
    if (shopTab_ && MenuController::saleLimit(vm_, itemId) < (shopAwaitConfirm_ ? shopQuantity_ : 1)) {
      shopAwaitConfirm_ = false;
      statusBanner_ = biText(prefs_.language, "金币上限", "所持金上限");
      return;
    }
    if (shopTab_ == 0 && vm_.w.items[itemId] >= 99) {
      statusBanner_ = biText(prefs_.language, "持有上限", "所持数上限");
      shopAwaitConfirm_ = false;
      return;
    }
    if (shopTab_ == 0 && vm_.itemPrice(itemId) > vm_.w.gold) {
      statusBanner_ = biText(prefs_.language, "所持金不足", "所持金が足りない");
      return;
    }
    if (!shopAwaitConfirm_ || intent.value >= 0) {
      shopQuantity_ = 1;
      shopAwaitConfirm_ = true;
      return;
    }
    shopAwaitConfirm_ = false;
    Input vmIn;
    vmIn.token = vm_.token;
    vmIn.choice = shopTab_; // 0=Buy, 1=Sell
    vmIn.target = itemId;
    vmIn.number = shopQuantity_;
    const int before = vm_.w.items[itemId];
    tickVm(vmIn);
    if (before == vm_.w.items[itemId]) {
      statusBanner_ = biText(prefs_.language, "交易失败", "取引失敗");
      return;
    }
    if (shopTab_ == 1 && vm_.w.items[itemId] == 0 && shopFocus_ == int(list.size()) - 1)
      shopFocus_ = std::max(0, shopFocus_ - 1);
    statusBanner_ = (shopTab_ == 0)
                        ? biText(prefs_.language, "购买完成", "購入しました")
                        : biText(prefs_.language, "出售完成", "売却しました");
  }
}

void PresentationApp::handleTitleIntent(const Intent &intent) {
  if (creditsOpen_) {
    if (intent.kind == IntentKind::MenuCancel || intent.kind == IntentKind::MenuConfirm)
      creditsOpen_ = false;
    return;
  }
  if (intent.kind == IntentKind::MenuNavigate) {
    if (intent.dir == 0 || intent.dir == 3) {
      titleFocus_ = (titleFocus_ + (intent.dir == 0 ? 1 : 5)) % 6;
    }
    return;
  }
  if (intent.kind == IntentKind::MenuConfirm) {
    if (intent.value >= 6)
      return;
    if (intent.value >= 0)
      titleFocus_ = intent.value;
    const int newest = menu_.continueSlot();
    switch (titleFocus_) {
    case 0: // New Game
      startNewGame();
      break;
    case 1: // Continue
      if (newest >= 0 && slots_ && annFiles_) {
        auto lr = loadSlot(*slots_, *annFiles_, static_cast<U>(newest), true, true);
        if (lr.ok)
          titleActive_ = false;
        break;
      }
      if (menu_.newestSaveSlot() < 0) {
        statusBanner_ = menu_.buildTitleView(1, prefs_).detail;
        break;
      }
      [[fallthrough]];
    case 2: // Load
      if (menu_.hasArchive()) {
        menu_.open(vm_, sessionGen_, TabCategory::SaveLoad, false, true, 1);
      } else {
        statusBanner_ = biText(prefs_.language, "暂无存档记录", "セーブデータがありません");
      }
      break;
    case 3: // Gallery
      if (menu_.buildTitleView(3, prefs_).items[3].enabled)
        menu_.open(vm_, sessionGen_, TabCategory::Gallery, false, true);
      break;
    case 4: // Settings
      menu_.open(vm_, sessionGen_, TabCategory::Settings, false, true);
      break;
    case 5: // Credits
      creditsOpen_ = true;
      break;
    }
  }
}

SceneMode PresentationApp::currentMode() const {
  if (!errorCode_.empty() && vm_.wait == Wait::Title && !titleActive_)
    return SceneMode::Error;
  if (creditsOpen_)
    return SceneMode::Credits;
  if (backlogOpen_)
    return SceneMode::Backlog;
  if (menu_.isOpen()) {
    if (menu_.category() == TabCategory::SaveLoad)
      return SceneMode::SaveLoad;
    if (menu_.category() == TabCategory::Gallery)
      return SceneMode::Gallery;
    return SceneMode::Menu;
  }
  if (titleActive_ || vm_.wait == Wait::Title)
    return SceneMode::Title;
  if (annotations_.isWritingMode())
    return SceneMode::MapAnnotate;
  if (vm_.wait == Wait::Name)
    return SceneMode::NameInput;
  if (vm_.wait == Wait::Number)
    return SceneMode::Number;
  if (vm_.wait == Wait::Battle)
    return SceneMode::Battle;
  if (vm_.wait == Wait::Shop)
    return SceneMode::Shop;
  if (vm_.wait == Wait::Choice)
    return SceneMode::Choice;
  if (vm_.wait == Wait::Text)
    return SceneMode::Message;
  if (mapExpanded_)
    return SceneMode::MapExpanded;
  return SceneMode::Explore;
}

void PresentationApp::syncMessageWithVm() {
  if (vm_.wait == Wait::SaveMenu && !menu_.isOpen() && !titleActive_)
    menu_.open(vm_, sessionGen_, TabCategory::SaveLoad, true, false, 0);
  if (vm_.wait != Wait::Number)
    numberCursor_ = numberInputVal_ = 0;
  if ((vm_.wait != Wait::Choice && vm_.wait != Wait::Number) || vm_.token != promptToken_)
    choicePrompt_.reset();
  if (vm_.wait == Wait::Title && !titleActive_) {
    titleActive_ = true;
    titleFocus_ = 0;
    menu_.refreshSlotSummaries(slots_, vm_);
  }
  if (vm_.wait == Wait::Name && !titleActive_) {
    if (!nameInputInitialized_) {
      nameEdited_ = false;
      nameCandidatePage_ = 0;
      namePinyin_.clear();
      syncDefaultName();
      nameCursorRow_ = 4;
      nameCursorCol_ = 9; // Default cursor on OK so pressing A keeps default name cleanly
      nameCharsetPage_ = 0;
      nameInputInitialized_ = true;
    }
  } else {
    nameInputInitialized_ = false;
  }
  if (vm_.wait == Wait::Text && !titleActive_) {
    if (!activeMessage_ || lastMsgToken_ != vm_.token ||
        lastRawText_ != vm_.text) {
      // Speaker comes strictly from text/context, NEVER from vm_.w.faces asset filenames!
      dialoguePage_ = 0;
      activeMessage_ = std::make_unique<MessageInstance>(
          nextMsgId_++, vm_.token, sessionGen_, vm_, vm_.text, strings_,
          prefs_.language, "");
      activeMessage_->revealStep(2);
      lastMsgToken_ = vm_.token;
      lastRawText_ = vm_.text;
      if (activeMessage_->isFullyRevealed())
        readLog_.record(*activeMessage_);
    }
  } else {
    if (activeMessage_) {
      if (activeMessage_->revealedRatioPermille > 0)
        readLog_.record(*activeMessage_);
      // Keep the preceding, already read question visible while choosing.
      // It is a display snapshot only, never stepped like an active message.
      if ((vm_.wait == Wait::Choice || vm_.wait == Wait::Number) && activeMessage_->isFullyRevealed()) {
        choicePrompt_ = std::move(activeMessage_);
        promptToken_ = vm_.token;
      } else {
        activeMessage_.reset();
      }
    }
    lastMsgToken_ = 0;
    lastRawText_.clear();
  }
  if (vm_.wait != Wait::Choice)
    choiceFocus_ = 0;
  if (vm_.wait != Wait::Shop) {
    shopTab_ = 0;
    shopFocus_ = 0;
    shopAwaitConfirm_ = false;
  }
  if (vm_.wait != Wait::Battle) {
    router_.resetBattleSelection();
  }
}

void PresentationApp::addBattleReport(const BattleLogEvent &e) {
  battleLogHistory_.push_back(e);
  if (battleLogHistory_.size() > 48)
    battleLogHistory_.erase(battleLogHistory_.begin());
}

void PresentationApp::collectBattleReports(BattleView &bv) const {
  bv.recentReports.clear();
  bv.reportTones = {};
  // Format up to 3 most recent battle log events in the current language!
  size_t nlog = battleLogHistory_.size();
  size_t startLog = nlog > 3 ? nlog - 3 : 0;
  for (size_t i = startLog; i < nlog; ++i) {
    const auto &ev = battleLogHistory_[i];
    using Kind = BattleLogEvent::Kind;
    const bool incoming = ev.kind == Kind::EnemyAttack ||
                          (ev.kind == Kind::EnemySkill && ev.actorId) ||
                          ev.kind == Kind::ActorFriendlyFire;
    const bool recovery = (ev.kind == Kind::ActorSkill || ev.kind == Kind::ActorItem) &&
                          (ev.extra == 1 || ev.extra == 2);
    if (ev.value > 0 && incoming)
      bv.reportTones[i - startLog] = ReportTone::Harm;
    else if (ev.value > 0 && (recovery || ev.healedFoe >= 0))
      bv.reportTones[i - startLog] = ReportTone::Recovery;
    bv.recentReports.push_back(formatBattleLogEvent(ev));
  }
}

void PresentationApp::rebuildView(float slider3d) {
  StereoOffsets stereo = stereo_.compute(prefs_, caps_, slider3d,
      backlogOpen_ || activeMessage_ || choicePrompt_ || (menu_.isOpen() && !titleActive_));
  BattleView bv;
  if (vm_.fight.active && !titleActive_) {
    bv.active = true;
    bv.round = vm_.fight.round;
    bv.activeActorIdx = vm_.fight.actorIdx;
    if (bv.activeActorIdx < vm_.w.party.size()) {
      const int actor = vm_.w.party[bv.activeActorIdx];
      bv.attackCost = vm_.attackSpCost(actor);
      bv.canAttack = vm_.w.actors.at(actor).values[3] >= bv.attackCost;
      bv.attackAll = vm_.battleScope(0, 0) == 1;
      for (int i = 0; i < 4; ++i)
        bv.activeStats[i] = vm_.battleActorStat(actor, i + 6);
    }
    bv.commandFocus = router_.battleCommandFocus();
    bv.selectingSkill = router_.isSelectingBattleSkill();
    bv.selectingItem = router_.isSelectingBattleItem();
    bv.skillItemFocus = router_.battleSkillItemFocus();
    bv.selectingTarget = router_.isSelectingBattleTarget();
    bv.targetingParty = router_.targetingParty();
    bv.pendingAction = router_.pendingBattleAction();
    bv.previewTarget = router_.previewBattleTarget();
    bv.canEscape = (vm_.fight.escape != 0 && vm_.fight.plans.empty());
    bv.activeAnimId = vm_.fight.lastAnimId;
    bv.activeAnimTarget = vm_.fight.lastAnimTarget;

    collectBattleReports(bv);

    if (vm_.fight.actorIdx < vm_.w.party.size()) {
      const auto &actor = vm_.w.actors.at(vm_.w.party[vm_.fight.actorIdx]);
      for (int sid : actor.skills) {
        if (!vm_.skillUsableInBattle(sid))
          continue;
        bv.hasSkills = true;
        if (!bv.selectingSkill)
          break;
        int cost = vm_.skillSpCost(sid);
        bool ok = actor.values[3] >= cost;
        bool selected = int(bv.skillItems.size()) == bv.skillItemFocus;
        bv.skillItems.push_back({sid, strings_.resolveLabel(vm_.skillName(sid), prefs_.language),
                                 ok ? "" : biText(prefs_.language, "MP 不足", "MP が足りない"),
                                 ok, selected, "MP " + std::to_string(cost)});
        if (selected)
          bv.actionDetail = strings_.resolveText(vm_.skillDesc(sid), prefs_.language);
      }
    }
    for (int id = 1; id < int(vm_.w.items.size()); ++id) {
      if (!vm_.w.items[id] || !vm_.itemUsableInBattle(id))
        continue;
      int remaining = vm_.remainingBattleItems(id);
      if (remaining <= 0)
        continue;
      bv.hasItems = true;
      if (!bv.selectingItem)
        break;
      bool selected = int(bv.skillItems.size()) == bv.skillItemFocus;
      bv.skillItems.push_back({id, strings_.resolveLabel(vm_.itemName(id), prefs_.language),
                               "", true, selected, "× " + std::to_string(remaining)});
      if (selected)
        bv.actionDetail = strings_.resolveText(vm_.itemDesc(id), prefs_.language);
    }
    if (bv.selectingTarget && (bv.pendingAction == 3 || bv.pendingAction == 4)) {
      int id = router_.selectedBattleId();
      bv.actionName = strings_.resolveLabel(bv.pendingAction == 3 ? vm_.skillName(id)
                                                                : vm_.itemName(id), prefs_.language);
      if (bv.targetingParty)
        for (int i = 0; i < int(vm_.w.party.size()); ++i)
          bv.partyTargets.push_back(vm_.battleAllyAllowed(bv.pendingAction, id, i));
    }

    const auto &mvis = vm_.mapVisualInfo(vm_.w.map);
    // Every terrain in Japanese 1.21 uses the same default 320x160 painting.
    // battletest_background is a separate black database preview.
    bv.backdropName = !vm_.fight.backdrop.empty() ? vm_.fight.backdrop :
                      !mvis.backdropName.empty() ? mvis.backdropName : "戦闘背景";
    auto troopLayout = vm_.troopVisuals(vm_.fight.troop);
    for (size_t i = 0; i < vm_.fight.foes.size(); ++i) {
      const auto &f = vm_.fight.foes[i];
      auto evis = vm_.enemyVisualInfo(f.enemy);
      BattleEnemyView ev;
      ev.index = int(i);
      ev.enemyId = f.enemy;
      ev.battlerName = evis.battlerName;
      ev.hue = evis.hue;
      if (i < troopLayout.size()) {
        ev.screenX = troopLayout[i].x;
        ev.screenY = troopLayout[i].y;
      }
      ev.label =
                 (evis.name.empty() ? ("Enemy " + std::to_string(f.enemy))
                                    : strings_.resolveLabel(evis.name, prefs_.language));
      // Retain stable formation numbers across deaths, but omit a redundant 1 in duels.
      if (vm_.fight.foes.size() > 1)
        ev.label = std::to_string(i + 1) + " " + ev.label;
      ev.hp = f.hp;
      ev.maxHp = f.maxHp;
      ev.present = f.present();
      ev.previewed = !bv.targetingParty && bv.previewTarget == int(i);

      bv.enemies.push_back(std::move(ev));
    }
  }

  SceneMode mode = currentMode();
  MenuView mv;
  if (mode == SceneMode::Credits) {
    mv = MenuController::buildCreditsView(prefs_);
  } else if (menu_.isOpen()) {
    mv = menu_.buildView(vm_, strings_, prefs_, caps_);
  } else if (mode == SceneMode::Title) {
    mv = menu_.buildTitleView(titleFocus_, prefs_);
  } else if (mode == SceneMode::Shop) {
    mv = MenuController::buildShopView(vm_, strings_, prefs_, shopTab_,
                                       shopFocus_, shopAwaitConfirm_);
    if (shopAwaitConfirm_ && shopFocus_ < int(mv.items.size())) {
      int unit = vm_.itemPrice(mv.items[shopFocus_].id) / (shopTab_ ? 2 : 1);
      const int total = unit * shopQuantity_;
      mv.confirmPrompt = "A  ×" + std::to_string(shopQuantity_) + (shopTab_ ? "  +" : "  -") +
                         std::to_string(total) + " G";
      mv.detail = std::to_string(vm_.w.gold) + " → " +
                  std::to_string(vm_.w.gold + (shopTab_ ? total : -total)) + " G";
    }
  }

  if ((mode == SceneMode::SaveLoad || mode == SceneMode::Title ||
       mode == SceneMode::Menu || mode == SceneMode::Shop) && !statusBanner_.empty())
    mv.detail = statusBanner_;
  NameInputView nv = buildNameInputView();
  const bool steady = cachedView_.mode == mode && cachedView_.menu.category == mv.category &&
      cachedView_.menu.focusIndex == mv.focusIndex && cachedView_.menu.tabIndex == mv.tabIndex &&
      cachedView_.menu.awaitingConfirm == mv.awaitingConfirm &&
      cachedView_.statusBanner == statusBanner_;
  const int focusAge = steady ? std::min(cachedView_.focusAge + 1, 12) : 0;
  cachedView_ = buildSceneView(vm_, strings_, prefs_, stereo, mode,
                               sessionGen_, (mode == SceneMode::Choice || mode == SceneMode::Number) ? choicePrompt_.get()
                                                                      : activeMessage_.get(),
                               choiceFocus_,
                               bv, mv, nv, readLog_, backlogScroll_,
                               annotations_, mapExpanded_, statusBanner_,
                               errorCode_);
  if (!titleActive_ && !menu_.isOpen() && menu_.rememberScenery(cachedView_) && annFiles_) {
    try {
      if (!annFiles_->writeGallery(menu_.galleryData()))
        displayNotice("GALLERY_WRITE");
    } catch (...) {
      displayNotice("GALLERY_WRITE");
    }
  }
  cachedView_.focusAge = focusAge;
  // Keep animation time separate from recorded play time and the VM.
  cachedView_.bindingTick = bindingTick_++;
  if (cachedView_.mode == SceneMode::Explore && cachedView_.exploring &&
      !cachedView_.mapExpanded && !cachedView_.screenFaded && !cachedView_.hasMessage) {
    if (displayedMap_ != cachedView_.mapId) {
      displayedMap_ = cachedView_.mapId;
      arrivalTicks_ = 24;
    }
    if (arrivalTicks_ > 0) cachedView_.arrivalTicks = arrivalTicks_--;
  }
  if (menu_.isOpen() && appliedTicks_ > 0) cachedView_.appliedTicks = appliedTicks_--;
  cachedView_.dialoguePage = dialoguePage_;
  cachedView_.backlogPage = backlogPage_;
  cachedView_.pressed = router_.pressed();
  cachedView_.animationTick = U(playTicks_);
  cachedView_.numberValue = numberInputVal_;
  cachedView_.numberCursor = numberCursor_;
  cachedView_.numberDigits = vm_.numberDigits();
  if (mapExpanded_)
    cachedView_.mapTarget = router_.mapTarget();
  if (!suppressEraser_ && annotations_.isWritingMode() && router_.drawingStroke()) {
    AnnotationStroke preview;
    preview.tool = annotations_.tool();
    const auto &path = router_.strokePreview();
    preview.points = preview.tool == PenTool::Circle
        ? AnnotationStore::circlePath(path.front(), path.back(), cachedView_.seenBounds)
        : path;
    cachedView_.annotations.push_back(std::move(preview));
  }
  cachedView_.inkHidden = inkHidden_;
  if (inkHidden_)
    cachedView_.annotations.clear();
  cachedView_.lastBattleAvailable = !bv.active && !battleLogHistory_.empty();
  cachedView_.previousBattle = previousBattle_;
  if (backlogOpen_ && (guideOpen_ || bv.active || previousBattle_)) {
    auto &page = cachedView_;
    page.guideOpen = guideOpen_ && !previousBattle_;
    populateBattleHistory();
  }
  cachedView_.titleBackdrop = titleActive_;
  if (titleActive_ && mode != SceneMode::Title) {
    cachedView_.mapName.clear();
    cachedView_.bgmName = vm_.systemVisualInfo().titleMusic;
  }
  deliverAudio();
}

void PresentationApp::deliverAudio() {
  cachedView_.bgmBattleLayer = vm_.fight.active || vm_.show.victory;
  cachedView_.bgmRemember = rememberMusic_;
  cachedView_.bgmRecall = recallMusic_;
  rememberMusic_ = recallMusic_ = false;
  cachedView_.bgmFadeOutMs = pendingFadeOutMs_;
  cachedView_.bgmPlayEvent = pendingBgmPlay_;
  pendingFadeOutMs_ = -1;
  pendingBgmPlay_ = false;
  if (!pendingSeCues_.empty()) {
    cachedView_.seCues = std::move(pendingSeCues_);
    pendingSeCues_.clear();
  }
}

// The VM retains its last effects until the next tick. A message or choice
// can rebuild the scene for hundreds of frames without ticking the VM.
void PresentationApp::systemSound(int id, const BattleLogEvent *impact) {
  const auto &def = media::sounds[id];
  SeCue sound{def.name, def.volume, def.tempo, def.balance};
  auto it = vm_.w.settings.find(1067000 + id);
  if (it != vm_.w.settings.end() && it->second.args.size() >= 4) {
    auto &e = it->second;
    sound = {e.text,e.args[1],e.args[2],e.args[3]};
  }
  // Small pitch shifts on stock contact sounds. Preserve event overrides,
  // custom spell cues, balance, and the original unmodified presentation.
  if (impact && !prefs_.pureMode && it == vm_.w.settings.end()) {
    using Stroke = BattleLogEvent::Stroke;
    const int pitch = impact->guarded ? -10 : impact->critical ? -7 :
        impact->stroke == Stroke::Heavy ? -6 : impact->stroke == Stroke::Swift ? 5 :
        impact->weakness ? 4 : 0;
    sound.tempo = std::clamp(sound.tempo + pitch, 50, 200);
    if (impact->guarded) sound.volume = sound.volume * 4 / 5;
  }
  if (!sound.name.empty() && sound.name != "(OFF)" && battleSounds_.size() < 24)
    battleSounds_.push_back(std::move(sound));
}

void PresentationApp::tickVm(Input input) {
  const int encounters = vm_.w.battleCount;
  const bool wasFighting = vm_.fight.active;
  // Enemy event pages may settle on a later tick without another command.
  vm_.fight.turnLogs.clear();
  vm_.tick(input);
  if (wasFighting != vm_.fight.active)
    pendingBgmPlay_ = true;
  if (vm_.w.battleCount != encounters) {
    battleSounds_.clear();
    soundDelay_ = 0;
    systemSound(4);
    battleLogHistory_.clear();

    router_.resetBattleSelection();
  }
  for (const auto &eff : vm_.effects) {
    if (eff.op == 11530) rememberMusic_ = true;
    if (eff.op == 11510 || eff.op == 11540) {
      recallMusic_ = eff.op == 11540;
      pendingBgmPlay_ = true;
      pendingFadeOutMs_ = -1;
    } else if (eff.op == 11520 && !eff.args.empty()) {
      pendingFadeOutMs_ = std::max(0, eff.args[0]);
    } else if (eff.op == 11550 && !eff.text.empty()) {
      SeCue cue;
      cue.name = eff.text;
      if (eff.args.size() >= 1)
        cue.volume = eff.args[0];
      if (eff.args.size() >= 2)
        cue.tempo = eff.args[1];
      if (eff.args.size() >= 3)
        cue.balance = eff.args[2];
      pendingSeCues_.push_back(std::move(cue));
    }
  }
  for (const auto &e : vm_.fight.turnLogs) {
    // Keep the pre-action painting even if this tick returned to the map.
    // A battle launched by an event may have no preceding battle frame.
    if (wasFighting && cachedView_.battle.active)
      battleQueue_.push_back(e);
    else {
      addBattleReport(e);
      actionSound(e);
    }
  }
}

void PresentationApp::populateBattleHistory() {
  auto &page = cachedView_;
  page.backlogLines.clear();
  page.historyCount = page.guideOpen ? 1 : int(battleLogHistory_.size());
  page.backlogScroll = backlogScroll_;
  page.backlogPage = backlogPage_;
  if (page.guideOpen || !page.historyCount) return;
  const int end = page.historyCount - backlogScroll_;
  std::string lines;
  for (int i = std::max(0, end - 3); i < end; ++i) {
    if (!lines.empty()) lines += "\n";
    lines += formatBattleLogEvent(battleLogHistory_[i]);
  }
  page.backlogLines.push_back(std::move(lines));
}

void PresentationApp::resetBattlePlayback() {
  skipX_ = -1;
  playbackHistory_ = reportTouch_ = false;
  battleQueue_.clear();
  battleSounds_.clear();
  soundDelay_ = 0;
}

void PresentationApp::actionSound(const BattleLogEvent &e) {
  using Kind = BattleLogEvent::Kind;
  if (e.kind == Kind::EnemyAttack) systemSound(6);
  if (e.kind == Kind::EscapeSuccess) systemSound(5);
  else if (e.kind == Kind::ActorItem) systemSound(11);
  if (e.missed) systemSound(9);
  else if (e.kind == Kind::ActorAttack || e.kind == Kind::EnemyFriendlyFire ||
           ((e.kind == Kind::ActorSkill || e.kind == Kind::ActorItem) && e.foeIndex >= 0)) {
    if (e.value) systemSound(7, &e);
    if (e.defeated) systemSound(10);
  } else if ((e.kind == Kind::EnemyAttack || e.kind == Kind::ActorFriendlyFire ||
              (e.kind == Kind::EnemySkill && e.actorId)) && e.value) {
    systemSound(8, &e);
  }
}

void PresentationApp::mixBattleSound(std::vector<SeCue> &cues) {
  if (soundDelay_) --soundDelay_;
  if (!soundDelay_ && !battleSounds_.empty()) {
    cues.push_back(std::move(battleSounds_.front()));
    battleSounds_.pop_front();
    soundDelay_ = 4;
  }
}

void PresentationApp::describeBattleAction() {
  const auto &e = battleQueue_.front();
  using Kind = BattleLogEvent::Kind;
  auto &b = cachedView_.battle;
  auto &p = b.playback;
  collectBattleReports(b);
  p.line = b.recentReports.back();
  if (e.kind == Kind::Victory) {
    const auto music = resultMusic(vm_,false);
    cachedView_.bgmName = music.text == "(OFF)" ? "" : music.text;
    cachedView_.bgmFadeMs = music.args[0];
    cachedView_.bgmVolume = music.args[1];
    cachedView_.bgmTempo = music.args[2];
    cachedView_.bgmBalance = music.args[3];
    cachedView_.bgmBattleLayer = cachedView_.bgmPlayEvent = true;
  }
  p.terminal = e.kind == Kind::Victory || e.kind == Kind::Defeat || e.kind == Kind::EscapeSuccess;
  p.duration = p.terminal ? 58 : e.defeated || !e.changes.empty() ? 34 : 25;
  // Let a critical strike settle before the following action. Leave the
  // interpreter clock, input order and original spell timing data untouched.
  if (e.critical && !p.terminal) p.duration += 5;
  p.stroke = e.stroke;
  p.missed = e.missed;
  p.guarded = e.guarded;
  p.weakness = e.weakness;
  p.critical = e.critical;
  if (!p.terminal && !prefs_.pureMode) {
    if (p.stroke == BattlePlayback::Stroke::Heavy) {
      p.lead = 3;
      p.duration += 4;
    } else if (p.stroke == BattlePlayback::Stroke::Spell) {
      p.lead = 2;
      p.duration += 2;
    } else if (p.stroke == BattlePlayback::Stroke::Swift && !e.defeated)
      p.duration -= 3;
    if (e.defeated && battleQueue_.size() > 1 && battleQueue_[1].kind == Kind::Victory)
      p.duration += 8;
  }
  p.defeated = e.defeated;
  bool enemy = e.kind == Kind::EnemyAttack || e.kind == Kind::EnemySkill;
  p.attacker = enemy ? e.foeIndex : -1;
  p.target = enemy ? e.healedFoe : e.foeIndex;
  p.partyTarget = enemy ? e.actorId : e.kind == Kind::ActorFriendlyFire ? e.extra : e.allyTarget;
  bool heal = e.kind != Kind::StateDamage && (e.healedFoe >= 0 || e.allyTarget != 0);
  p.tone = heal || e.kind == Kind::Victory ? ReportTone::Recovery :
           (p.partyTarget && !e.missed) || e.kind == Kind::Defeat ? ReportTone::Harm :
           ReportTone::Neutral;
  if (e.missed)
    p.number = biText(prefs_.language, "未命中", "ミス");
  else if (!p.terminal && e.value) {
    bool mp = e.kind == Kind::EnemySkill ? e.extra == 2 :
              (e.kind == Kind::ActorItem || e.kind == Kind::ActorSkill) &&
                  (e.extra == 2 || e.extra == 4);
    p.number = (heal ? "+" : "-") + std::to_string(e.value) + (mp ? " MP" : "");
  }
  if (battleQueue_.size() > 1) {
    const auto &next = battleQueue_[1];
    if (!p.terminal && next.kind == e.kind && next.actorId == e.actorId &&
        next.skillOrItemId == e.skillOrItemId && e.changes.empty() && !e.defeated && !e.critical)
      p.duration = 17;
  }
}

// An early skip crosses the same impact boundary as normal playback.
// Consume it once, including when one tap ends the current action.
void PresentationApp::applyBattleImpact() {
  auto &p = cachedView_.battle.playback;
  if (p.impacted) return;
  p.impacted = true;
  if (!prefs_.pureMode) p.hold = p.pauseTicks();
  for (size_t i = 0; i < cachedView_.party.size() && i < p.previousHp.size(); ++i) {
    p.previousHp[i] = cachedView_.party[i].hp;
    p.previousSp[i] = cachedView_.party[i].sp;
  }
  const auto &e = battleQueue_.front();
  actionSound(e);
  for (const auto &result : e.partyAfter) {
    if (!result.actor) continue;
    for (auto &member : cachedView_.party) {
      if (member.actorId != result.actor) continue;
      member.hp = result.hp;
      member.sp = result.mp;
      break;
    }
  }
}

// Display a committed round in initiative order without ticking any script,
// consuming more random numbers, or accepting commands for unseen targets.
void PresentationApp::advanceBattlePlayback(const InputFrame &frame) {
  auto &view = cachedView_;
  // The slider is a live display control, even while a report pauses the turn.
  view.stereo = stereo_.compute(prefs_, caps_, frame.slider3d, playbackHistory_);
  auto &b = view.battle;
  auto &p = b.playback;
  view.seCues.clear();
  view.bgmFadeOutMs = -1;
  view.bgmRemember = view.bgmRecall = view.bgmPlayEvent = false;
  view.pressed = {};
  view.mode = SceneMode::Battle;
  view.hasMessage = false;
  view.statusBanner.clear();
  b.selectingSkill = b.selectingItem = b.selectingTarget = b.targetingParty = false;
  // Freeze on the current drawing, including its hit flash. Never rebuild
  // from the resolved VM until the last queued event has been displayed.
  bool relabel = (frame.pressed & btn::kL) != 0;
  // Do not let the touch that requests the history skip an action if
  // the pen strays, or carry the release into the next screen.
  const auto history = ViewportTransform::kBattleBack;
  bool openReport = false;
  if (frame.pressed || !p.active || playbackHistory_ || frame.touchPhase == TouchPhase::None)
    skipX_ = -1;
  else if (frame.touchPhase == TouchPhase::Down) {
    skipX_ = history.contains(frame.tx, frame.ty) ? -1 : frame.tx;
    skipY_ = frame.ty;
  } else if (frame.tx >= 0 && (std::abs(frame.tx - skipX_) > 8 || std::abs(frame.ty - skipY_) > 8))
    skipX_ = -1;
  const bool tapSkip = skipX_ >= 0 && frame.touchPhase == TouchPhase::Up;
  if (frame.touchPhase == TouchPhase::Up)
    skipX_ = -1;
  if (frame.pressed || !p.active || playbackHistory_) reportTouch_ = false;
  else if (frame.touchPhase == TouchPhase::Down) {
    reportTouch_ = history.contains(frame.tx, frame.ty);
    reportCancelled_ = false;
  }
  if (reportTouch_) {
    if (frame.tx >= 0 && !history.contains(frame.tx, frame.ty)) reportCancelled_ = true;
    if (frame.touchPhase == TouchPhase::Up) {
      reportTouch_ = false;
      if (reportCancelled_) return;
      openReport = true;
    } else if (frame.touchPhase == TouchPhase::None)
      reportTouch_ = false;
    else {
      if (!reportCancelled_) view.pressed = {Control::History, 0, history};
      return;
    }
  }
  if (p.active && playbackHistory_) {
    const auto intent = router_.route(frame, vm_, SceneMode::Backlog, sessionGen_,
                                      false, false, annotations_.tool(), true, nullptr, nullptr, &view);
    view.pressed = router_.pressed();
    if (intent.kind == IntentKind::BacklogClose ||
        (intent.kind == IntentKind::ToggleReport && intent.confirm)) {
      playbackHistory_ = false;
      backlogPage_ = backlogScroll_ = 0;
      view.backlogLines.clear();
      return;
    }
    if (intent.kind == IntentKind::BacklogScroll) {
      if (intent.dir == 1 || intent.dir == 2)
        backlogPage_ = std::clamp(backlogPage_ + (intent.dir == 2 ? 1 : -1), -1000000, 1000000);
      else {
        backlogPage_ = 0;
        backlogScroll_ = std::clamp(backlogScroll_ + (intent.dir == 3 ? 1 : -1),
                                    0, std::max(0, int(battleLogHistory_.size()) - 1));
      }
    }
    relabel = relabel || intent.kind == IntentKind::CycleLanguage;
  } else if (p.active && !relabel &&
             ((frame.pressed & btn::kY) || openReport)) {
    playbackHistory_ = true;
    backlogPage_ = backlogScroll_ = 0;
  }
  if (playbackHistory_) {
    view.mode = SceneMode::Backlog;
    view.lastBattleAvailable = view.previousBattle = view.guideOpen = false;
    populateBattleHistory();
    if (!relabel) return;
  }
  if (p.active && relabel) {
    backlogPage_ = returnPage_ = 0;
    prefs_.language = cycleLanguage(prefs_.language);
    vm_.language = static_cast<U>(prefs_.language);
    view.language = prefs_.language;
    if (activeMessage_) activeMessage_->relayout(prefs_.language);
    if (choicePrompt_) choicePrompt_->relayout(prefs_.language);
    for (auto &member : view.party) {
      auto it = vm_.w.names.find(member.actorId);
      if (it != vm_.w.names.end() && !vm_.playerRenamedActors.count(member.actorId))
        member.name = strings_.resolveLabel(it->second, prefs_.language);
    }
    for (auto &enemy : b.enemies) {
      const auto visual = vm_.enemyVisualInfo(enemy.enemyId);
      if (!visual.name.empty()) {
        enemy.label = strings_.resolveLabel(visual.name, prefs_.language);
        if (b.enemies.size() > 1)
          enemy.label = std::to_string(enemy.index + 1) + " " + enemy.label;
      }
    }
    // Language changes only relabel the current action. Keep its timing,
    // artwork and hit feedback intact even during a group spell.
    collectBattleReports(b);
    p.line = b.recentReports.back();
    if (playbackHistory_) populateBattleHistory();
    if (battleQueue_.front().missed)
      p.number = biText(prefs_.language, "未命中", "ミス");
    return;
  }
  const bool skip = (frame.pressed & btn::kA) || tapSkip;
  const bool fast = (frame.held & (btn::kA | btn::kR)) != 0;
  if (p.active && p.hold > 0 && !fast && !skip) {
    --p.hold;
    mixBattleSound(view.seCues);
    return;
  }
  p.hold = 0;
  view.effectId = 0;
  view.fade = 0;
  view.flashAlpha = 0;
  ++view.animationTick;
  const bool continued = p.active;
  if (p.active) {
    if (skip)
      p.age = p.duration;
    else
      p.age += fast ? 4 : 1;
    if (p.age >= p.duration) {
      applyBattleImpact();
      if (p.defeated && p.target >= 0 && p.target < int(b.enemies.size()))
        b.enemies[p.target].present = false;
      battleQueue_.pop_front();
      p = {};
      if (battleQueue_.empty()) {
        syncMessageWithVm();
        rebuildView(frame.slider3d);
        return;
      }
    }
  }
  if (!p.active) {
    p.active = true;
    const auto &e = battleQueue_.front();
    // A group skill generates one result per target. Only the first
    // starts the full-screen painting and the shared sound.
    bool repeated = false;
    if (continued && !battleLogHistory_.empty() && e.skillOrItemId) {
      auto &prev = battleLogHistory_.back();
      repeated = prev.kind == e.kind && prev.skillOrItemId == e.skillOrItemId &&
                 (e.kind == BattleLogEvent::Kind::EnemySkill ? prev.foeIndex == e.foeIndex :
                                                             prev.actorId == e.actorId);
    }
    addBattleReport(e);
    p.clip = actionClip(vm_, e);
    if (p.clip && (!p.clip->frames || (repeated && p.clip->scope)))
      p.clip = nullptr;
    describeBattleAction();
    if (repeated) p.lead = 0;
    // Frame zero is the unique start of an action, even for instant clips.
    if (!prefs_.pureMode && !p.lead && p.pauseTicks()) p.lead = 1;
    if (p.clip) {
      const int length = std::min(p.clip->frames * 3, p.duration - p.lead - 5);
      p.impact = length / 2;
      for (int i = 0; i < p.clip->timings; ++i) {
        auto &cue = p.clip->cues[i];
        if (cue.scope == 1) {
          p.impact = std::min(p.impact, cue.frame * length / p.clip->frames);
          break;
        }
      }
    }
    p.impact += p.lead;
  }
  if (p.clip && p.age >= p.lead) {
    const auto &clip = *p.clip;
    int length = std::min(clip.frames * 3, p.duration - p.lead - 5);
    int current = std::min(clip.frames, (p.age - p.lead) * clip.frames / std::max(1, length));
    // First-person battle has no party sprites. Keep ally sound and
    // palette flashes without painting a healing spell on the enemies.
    view.effectId = p.target >= 0 ? clip.id : 0;
    view.effectTarget = p.target;
    view.effectGlobal = clip.scope != 0;
    view.effectFrame = current;
    for (int i = 0; i < clip.timings; ++i) {
      auto &cue = clip.cues[i];
      if (cue.frame > current) continue;
      if (cue.frame > p.clipFrame && cue.sound[0] && std::string_view(cue.sound) != "(OFF)" &&
          battleSounds_.size() < 4) {
        battleSounds_.push_back({cue.sound,cue.volume,cue.tempo,cue.balance});
      }
      if ((cue.scope == 2 || (cue.scope == 1 && p.partyTarget)) && current - cue.frame < 2) {
        view.flashR = cue.r * 255 / 31;
        view.flashG = cue.g * 255 / 31;
        view.flashB = cue.b * 255 / 31;
        view.flashAlpha = cue.power * (2 - current + cue.frame) * 3;
      }
    }
    p.clipFrame = current;
  }
  if (p.age >= p.impact)
    applyBattleImpact();
  for (auto &enemy : b.enemies) {
    enemy.previewed = false;
    enemy.hitFlash = enemy.index == p.target && p.impacted && p.age - p.impact < 6 && !p.number.empty() &&
                     !battleQueue_.front().missed && p.tone == ReportTone::Neutral;
  }
  // Script sounds from the newly reached page are held until it is visible.
  mixBattleSound(view.seCues);
}

const SceneView &PresentationApp::step(const InputFrame &frame, bool present) {
  if (isPausedByLifecycle()) {
    vm_.setOverlayPaused(true);
    if (battleQueue_.empty())
      rebuildView(frame.slider3d);
    else
      cachedView_.seCues.clear();
    return cachedView_;
  }

  if (!battleQueue_.empty()) {
    advanceBattlePlayback(frame);
    return cachedView_;
  }

  if (vm_.show.gameOver && vm_.wait == Wait::Title) {
    const auto action = router_.route(frame, vm_, SceneMode::Title, sessionGen_,
                                      false, false, annotations_.tool(), true);
    if (action.kind == IntentKind::CycleLanguage) {
      prefs_.language = cycleLanguage(prefs_.language);
      vm_.language = static_cast<U>(prefs_.language);
    } else if (frame.pressed & (btn::kA | btn::kB | btn::kStart)) {
      vm_.show.gameOver = false;
      pendingBgmPlay_ = true;
    }
    rebuildView(0);
    return cachedView_;
  }
  if (currentMode() == SceneMode::Title && ((frame.held | frame.pressed) & btn::kSelect) &&
      !(frame.pressed & btn::kL)) {
    prefs_.screen = TopScreen::Standard;
    displayNotice(biText(prefs_.language, "上屏 400x240 2D", "上画面 400x240 2D"));
    router_.notifyResume();
    rebuildView(frame.slider3d);
    return cachedView_;
  }
  if (!statusBanner_.empty()) {
    if (noticeFrames_ == 0)
      noticeFrames_ = 150;
    if (--noticeFrames_ == 0)
      statusBanner_.clear();
  }


  if (!titleActive_ && !creditsOpen_ && !menu_.isOpen() && !backlogOpen_ &&
      !annotations_.isWritingMode()) {
    ++playTicks_;
  }

  // Dialogue can leave the interpreter parked for minutes. Scripted picture
  // motion still runs once per logic frame without resubmitting events.
  const auto ticksAtStart = vm_.ticks;
  bool advancedPage = false;
  // Advance typewriter reveal for active message respecting \S[n], \., \|, \!, \>.
  if (!(frame.pressed & btn::kL) && !router_.languageRelease(frame) && activeMessage_ && vm_.wait == Wait::Text && !titleActive_ &&
      !backlogOpen_ && !menu_.isOpen()) {
    bool rHeld = (frame.held & btn::kR) != 0;
    size_t stepChars = 2;
    if (rHeld) {
      stepChars = 16;
      activeMessage_->pendingPauseFrames = 0;
      activeMessage_->clearWaitKeyAnchor();
    } else if (activeMessage_->textSpeed == 0) {
      stepChars = 4;
    } else if (activeMessage_->textSpeed == 1) {
      stepChars = 2;
    } else {
      stepChars = (playTicks_ % U(std::min(8, activeMessage_->textSpeed)) == 0) ? 1 : 0;
    }
    if (stepChars > 0 || activeMessage_->pendingPauseFrames > 0)
      activeMessage_->revealStep(stepChars);
    if (activeMessage_->isFullyRevealed())
      readLog_.record(*activeMessage_);
    // Honor \^ auto-close once fully revealed
    if (activeMessage_->autoClose && activeMessage_->isFullyRevealed()) {
      Input autoIn;
      autoIn.token = vm_.token;
      autoIn.confirm = true;
      tickVm(autoIn);
      advancedPage = true;
      syncMessageWithVm();
    }
  }

  std::vector<WorldPoint> finishedStroke;
  bool revealed = !activeMessage_ || activeMessage_->isFullyRevealed();
  SceneMode modeNow = currentMode();
  if (modeNow == SceneMode::Message && prefs_.language == Language::Bilingual &&
      !(frame.pressed & btn::kL) && (frame.pressed & (btn::kLeft | btn::kRight)))
    dialoguePage_ = std::clamp(dialoguePage_ + ((frame.pressed & btn::kRight) ? 1 : -1),
                               -1000000, 1000000);
  // A pressed on the closing frame belongs to the old page.
  Intent intent = router_.route(advancedPage ? InputFrame{} : frame, vm_, modeNow, sessionGen_, mapExpanded_,
                                annotations_.isWritingMode(),
                                annotations_.tool(), revealed, &finishedStroke, &cachedView_.menu, &cachedView_);

  // Swallow the entire gesture that first reveals hidden ink.
  if (frame.touchPhase == TouchPhase::None && !(frame.held & btn::kA))
    suppressEraser_ = false;
  if (inkHidden_ && (intent.kind == IntentKind::AnnotationEraseAt ||
                     (frame.touchPhase == TouchPhase::Down && router_.drawingStroke()) ||
                     (frame.held & btn::kA))) {
    inkHidden_ = false;
    suppressEraser_ = true;
  }
  if (inkHidden_ && intent.kind == IntentKind::AnnotationUndo) {
    inkHidden_ = false;
    intent.kind = IntentKind::None;
  }
  // Never edit invisible ink. Reveal it on the first drawing gesture.
  if (inkHidden_ && ((frame.touchPhase == TouchPhase::Down && frame.ty < 206) ||
                     (frame.held & btn::kA) || intent.kind == IntentKind::AnnotationSetTool))
    inkHidden_ = false;
  if (!suppressEraser_ && !finishedStroke.empty()) {
    inkHidden_ = false;
    const auto seen = ViewportTransform::mapBounds(vm_, false);
    annotations_.addStroke(vm_.w.map, vm_.mapInstanceId, sessionGen_,
                           annotations_.tool(), finishedStroke, seen);
  }

  if (frame.touchPhase == TouchPhase::Up)
    suppressEraser_ = false;

  // Key-driven annotation cursor movement & drawing
  if (intent.kind != IntentKind::CycleLanguage && annotations_.isWritingMode()) {
    int dx = (frame.pressed & btn::kRight) ? 8 : (frame.pressed & btn::kLeft) ? -8 : 0;
    int dy = (frame.pressed & btn::kDown) ? 8 : (frame.pressed & btn::kUp) ? -8 : 0;
    if (frame.touchPhase != TouchPhase::Hold &&
        (!(frame.held & btn::kA) || frame.touchPhase != TouchPhase::None ||
         intent.kind != IntentKind::None))
      annotations_.liftPen();
    if (!suppressEraser_ && intent.kind == IntentKind::None && frame.touchPhase == TouchPhase::None &&
        (dx != 0 || dy != 0 || ((frame.pressed & btn::kA) && annotations_.tool() != PenTool::Line))) {
      const auto seen = ViewportTransform::mapBounds(vm_, false);
      annotations_.moveKeyCursor(dx, dy, (frame.held & btn::kA) != 0,
                                 vm_.w.map, vm_.mapInstanceId, sessionGen_,
                                 seen);
    }
  }

  // Handle global language switch first: zero world progression, zero confirm leak!
  if (intent.kind == IntentKind::CycleLanguage) {
    annotations_.liftPen();
    relabelNotice(statusBanner_,prefs_.language,cycleLanguage(prefs_.language));
    backlogPage_ = returnPage_ = 0;
    prefs_.language = cycleLanguage(prefs_.language);
    vm_.language = static_cast<U>(prefs_.language);
    if (vm_.wait == Wait::Name && nameInputInitialized_) {
      namePinyin_.clear();
      nameCandidatePage_ = 0;
      if (vm_.nameInputActor() != 28)
        nameCharsetPage_ = 0;
      syncDefaultName();
    }
    if (activeMessage_)
      activeMessage_->relayout(prefs_.language);
    if (choicePrompt_)
      choicePrompt_->relayout(prefs_.language);
    rebuildView(frame.slider3d);
    return cachedView_;
  }

  if (intent.kind != IntentKind::None) appliedTicks_ = 0;
  if (intent.kind != IntentKind::None && !statusBanner_.empty()) {
    statusBanner_.clear();
    noticeFrames_ = 0;
  }
  bool tickedVm = advancedPage;
  switch (intent.kind) {
  case IntentKind::OpenMainMenu:
    if (vm_.w.canMenu && vm_.wait == Wait::End) {
      mapExpanded_ = false;
      menu_.open(vm_, sessionGen_, TabCategory::MainMenu, false);
    }
    break;
  case IntentKind::OpenSubMenu:
    if (vm_.w.canMenu && vm_.wait == Wait::End) {
      mapExpanded_ = false;
      menu_.open(vm_, sessionGen_, TabCategory::Party, true);
    }
    break;
  case IntentKind::OpenHandbookTab:
    if (vm_.w.canMenu && vm_.wait == Wait::End) {
      static constexpr TabCategory kMap[] = {
          TabCategory::Inventory, TabCategory::Skills, TabCategory::Equip,
          TabCategory::Party,     TabCategory::SaveLoad,
      };
      if (intent.value == 7 || intent.value == 8) {
        menu_.open(vm_, sessionGen_, intent.value == 7 ? TabCategory::Settings : TabCategory::Gallery, true);
        break;
      }
      int idx = std::clamp(intent.value, 0, 4);
      menu_.open(vm_, sessionGen_, kMap[idx], true);
    }
    break;
  case IntentKind::OpenBacklog:
    if (activeMessage_ && activeMessage_->revealedRatioPermille > 0)
      readLog_.record(*activeMessage_);
    backlogOpen_ = true;
    guideOpen_ = intent.value == 1 && modeNow == SceneMode::Explore;
    backlogPage_ = backlogScroll_ = 0;
    break;
  case IntentKind::ToggleReport:
    if (cachedView_.lastBattleAvailable) {
      if (!previousBattle_) {
        returnScroll_ = backlogScroll_;
        returnPage_ = backlogPage_;
      }
      previousBattle_ = !previousBattle_;
      backlogScroll_ = previousBattle_ ? 0 : returnScroll_;
      backlogPage_ = previousBattle_ ? 0 : returnPage_;
      break;
    }
    if (!intent.confirm)
      break;
    [[fallthrough]];
  case IntentKind::BacklogClose:
    previousBattle_ = false;
    guideOpen_ = false;
    backlogOpen_ = false;
    break;
  case IntentKind::BacklogScroll:
    if (guideOpen_ && !previousBattle_)
      break;
    if (intent.dir == 1 || intent.dir == 2) {
      backlogPage_ = std::clamp(backlogPage_ + (intent.dir == 2 ? 1 : -1), -1000000, 1000000);
      break;
    }
    backlogPage_ = 0;
    if (intent.dir == 3)
      backlogScroll_ = std::min(backlogScroll_ + 1,
                                std::max(0, int((vm_.fight.active || previousBattle_) ? battleLogHistory_.size() : readLog_.size()) - 1));
    else if (intent.dir == 0 && backlogScroll_ > 0)
      --backlogScroll_;
    break;
  case IntentKind::ToggleExpandMap:
    if (vm_.wait == Wait::End && !menu_.isOpen())
      mapExpanded_ = !mapExpanded_;
    break;
  case IntentKind::EnterAnnotation:
    router_.clearMapQueue();
    if (vm_.wait == Wait::End && mapExpanded_) {
      const auto seen = ViewportTransform::mapBounds(vm_, false);
      annotations_.setKeyCursor(int16_t(vm_.w.x * 16 + 8),
                                int16_t(vm_.w.y * 16 + 8), seen);
      annotations_.setWritingMode(true);
    }
    break;
  case IntentKind::ToggleInk:
    inkHidden_ = !inkHidden_;
    annotations_.liftPen();
    break;
  case IntentKind::ExitAnnotation:
    inkHidden_ = false;
    annotations_.setWritingMode(false);
    break;
  case IntentKind::AnnotationSetTool:
    if (intent.value >= 0 && intent.value <= int(PenTool::Key))
      annotations_.setTool(static_cast<PenTool>(intent.value));
    break;
  case IntentKind::AnnotationUndo:
    inkHidden_ = false;
    annotations_.undo(vm_.w.map, vm_.mapInstanceId, sessionGen_);
    break;
  case IntentKind::AnnotationEraseAt:
    if (suppressEraser_)
      break;
    inkHidden_ = false;
    annotations_.eraseNear(vm_.w.map, vm_.mapInstanceId, sessionGen_,
                           {static_cast<int16_t>(intent.choice),
                            static_cast<int16_t>(intent.target)},
                           14);
    break;
  case IntentKind::TogglePureMode:
    prefs_.pureMode = !prefs_.pureMode;
    break;
  case IntentKind::CycleFontSize:
    if (menu_.isOpen()) {
      menu_.handleIntent(intent, vm_, prefs_, caps_, sessionGen_);
    }
    break;
  case IntentKind::NameInputAction:
    handleNameInput(intent);
    tickedVm = true;
    break;
  case IntentKind::SaveTab:
  case IntentKind::MenuNavigate:
  case IntentKind::MenuConfirm:
  case IntentKind::MenuCancel:
    if (creditsOpen_ || (titleActive_ && !menu_.isOpen())) {
      handleTitleIntent(intent);
    } else if (menu_.isOpen()) {
      auto act = menu_.handleIntent(intent, vm_, prefs_, caps_, sessionGen_);
      if (act.applied) appliedTicks_ = 18;
      if (!act.notice.empty())
        statusBanner_ = act.notice;
      auto finishScriptSave = [&](bool accepted) {
        if (vm_.wait != Wait::SaveMenu)
          return;
        vm_.setOverlayPaused(false);
        Input response{};
        response.token = vm_.token;
        response.confirm = accepted;
        response.cancel = !accepted;
        tickVm(response);
        tickedVm = true;
      };
      if (act.closed)
        finishScriptSave(false);
      if (act.requestSaveSlot && slots_ && annFiles_) {
        const U elapsed = U(std::min<uint64_t>(UINT32_MAX, playTicks_ / 60));
        auto sr = saveSlot(*slots_, *annFiles_, act.targetSlot, elapsed,
                           menu_.slotSummaries()[act.targetSlot].damaged);
        if (sr.ok) {
          menu_.close(vm_, sessionGen_);
          finishScriptSave(true);
        }
      } else if (act.requestLoadSlot && slots_ && annFiles_) {
        auto lr = loadSlot(*slots_, *annFiles_, act.targetSlot, true, true);
        if (lr.ok) {
          titleActive_ = false;
          menu_.close(vm_, sessionGen_, false);
        }
      }
    } else if (vm_.wait == Wait::Shop) {
      handleShopIntent(intent);
      tickedVm = true;
    } else if (vm_.wait == Wait::Choice && intent.kind == IntentKind::MenuNavigate) {
      int n = 0;
      for (const auto &opt : vm_.choices())
        if (opt.id != 4)
          ++n;
      if (n > 1) {
        choiceFocus_ = (choiceFocus_ + (intent.dir == 0 ? 1 : -1) + n) % n;
        if (!prefs_.pureMode && pendingSeCues_.empty())
          pendingSeCues_.push_back({"カーソル1", 55, 100, 50});
      }
    } else if (vm_.wait == Wait::Number && intent.kind == IntentKind::MenuNavigate) {
      int n = vm_.numberDigits();
      if (intent.value >= 0 && intent.value < n)
        numberCursor_ = intent.value;
      if (intent.dir == 1 || intent.dir == 2) {
        numberCursor_ = (numberCursor_ + (intent.dir == 1 ? 1 : n - 1)) % n;
      } else {
        int step = 1;
        for (int i = 0; i < numberCursor_; ++i) step *= 10;
        int prev = numberInputVal_ / step % 10;
        int next = (prev + (intent.dir == 3 ? 1 : 9)) % 10;
        numberInputVal_ += (next - prev) * step;
      }
    }
    break;
  case IntentKind::BattleNavigate:
  case IntentKind::BattlePreviewCommand:
  case IntentKind::BattlePreviewTarget:
  case IntentKind::BattleCancelTarget:
    break;
  case IntentKind::BattleCommit: {
    Input vmIn;
    vmIn.token = vm_.token;
    vmIn.choice = intent.choice;
    vmIn.confirm = intent.confirm;
    vmIn.target = intent.target;
    vmIn.cancel = intent.cancel;
    vmIn.skill = intent.skill;
    U prevMap = vm_.w.map;
    tickVm(vmIn);
    tickedVm = true;
    if (vm_.w.map != prevMap)
      router_.clearMapQueue();

    break;
  }
  case IntentKind::VmStep: {
    if (vm_.wait == Wait::Text && activeMessage_) {
      if (activeMessage_->waitingForKeyAnchor) {
        activeMessage_->clearWaitKeyAnchor();
        break;
      }
      if (!activeMessage_->isFullyRevealed() && !intent.fastSkip) {
        activeMessage_->revealAll();
        readLog_.record(*activeMessage_);
        break;
      }
    }
    Input vmIn;
    vmIn.token = vm_.token;
    vmIn.confirm = intent.confirm;
    vmIn.cancel = intent.cancel;
    vmIn.dir = intent.dir;
    vmIn.key = intent.key;
    if (vm_.wait == Wait::Number) {
      vmIn.number = numberInputVal_;
      numberInputVal_ = numberCursor_ = 0;
    }
    if (vm_.wait == Wait::Choice && intent.confirm) {
      std::vector<int> visibleIds;
      for (const auto &opt : vm_.choices())
        if (opt.id != 4)
          visibleIds.push_back(opt.id);
      if (!visibleIds.empty()) {
        int idx = std::clamp(choiceFocus_, 0, int(visibleIds.size()) - 1);
        vmIn.choice = visibleIds[idx];
      }
    } else {
      vmIn.choice = intent.choice;
    }
    U prevMap = vm_.w.map;
    U prevInst = vm_.mapInstanceId;
    U prevTok = vm_.token;
    tickVm(vmIn);
    tickedVm = true;
    if (vm_.w.map != prevMap || vm_.mapInstanceId != prevInst ||
        vm_.token != prevTok || vm_.wait != Wait::End) {
      router_.clearMapQueue();
      if (vm_.wait != Wait::End)
        mapExpanded_ = false;
    }
    break;
  }
  case IntentKind::None:
  case IntentKind::CycleLanguage:
  case IntentKind::CycleFontFamily:
  case IntentKind::CycleStereoTier:
    break;
  }

  // Update overlay pause lock & advance passive VM frames when not paused
  bool overlay = titleActive_ || creditsOpen_ || menu_.isOpen() ||
                 backlogOpen_ || annotations_.isWritingMode();
  vm_.setOverlayPaused(overlay);
  const bool wasOverlay = modeNow == SceneMode::Menu || modeNow == SceneMode::SaveLoad ||
      modeNow == SceneMode::Gallery || modeNow == SceneMode::Backlog ||
      modeNow == SceneMode::MapAnnotate || modeNow == SceneMode::Title;
  if (!overlay && !wasOverlay && !tickedVm &&
      (vm_.wait == Wait::Run || vm_.wait == Wait::Time ||
       vm_.wait == Wait::End)) {
    U prevMap = vm_.w.map;
    U prevInst = vm_.mapInstanceId;
    Input passive;
    if (vm_.wait == Wait::Time) {
      passive.token = vm_.token;
      passive.key = (frame.held & btn::kA) ? 5 : (frame.held & btn::kB) ? 6 :
                    (frame.held & btn::kR) ? 7 : 0;
    }
    tickVm(passive);
    if (vm_.w.map != prevMap || vm_.mapInstanceId != prevInst || vm_.wait != Wait::End) {
      router_.clearMapQueue();
      mapExpanded_ = false;
    }
  }

  if (!overlay && !wasOverlay && ticksAtStart == vm_.ticks &&
      (modeNow == SceneMode::Message || modeNow == SceneMode::Choice ||
       modeNow == SceneMode::Battle)) {
    size_t before = vm_.effects.size();
    vm_.updateVisualTimers();
    for (size_t i = before; i < vm_.effects.size(); ++i) {
      const auto &e = vm_.effects[i];
      if (e.op == 11550 && e.args.size() >= 3)
        pendingSeCues_.push_back({e.text,e.args[0],e.args[1],e.args[2]});
    }
    vm_.effects.resize(before);
  }
  if (!battleQueue_.empty()) {
    advanceBattlePlayback(frame);
    return cachedView_;
  }
  if (vm_.wait == Wait::Title) battleSounds_.clear();
  mixBattleSound(pendingSeCues_);
  syncMessageWithVm();
  if (present) {
    rebuildView(frame.slider3d);
  } else {
    // Keep hit testing on the last displayed frame. Consume each sound edge once.
    cachedView_.seCues.clear();
    const auto mode = currentMode();
    sceneMusic(cachedView_,vm_,mode,vm_.show.gameOver && mode==SceneMode::Title);
    if (titleActive_ && mode != SceneMode::Title)
      cachedView_.bgmName = vm_.systemVisualInfo().titleMusic;
    deliverAudio();
  }
  return cachedView_;
}

SaveTransactionResult PresentationApp::saveSlot(SlotFiles &slots,
                                                AnnotationFiles &annFiles,
                                                U slot, U seconds, bool confirmRebuild) {
  SaveTransactionResult res;
  if (slot >= 6) {
    res.errorCode = "INVALID_SLOT";
    return res;
  }
  try {
    U previous = sessionGen_;
    sessionGen_ = Save::write(slots, vm_, slot, seconds, confirmRebuild);
    annotations_.advanceGeneration(previous, sessionGen_);
    menu_.tabMemory().advanceGeneration(previous, sessionGen_);
    bool stored = false;
    try {
      const auto now = std::time(nullptr);
      std::string sidecar = annotations_.serializeSidecar(
          slot, sessionGen_, vm_.mapInstanceId, now > 0 ? U(now) : 0, &menu_.tabMemory());
      stored = annFiles.writeSidecar(slot, sessionGen_, sidecar);
    } catch (const std::exception &) {
      // Save::write has already committed and verified the main slot.
      stored = false;
    }
    if (&slots == slots_)
      menu_.refreshSlotSummaries(slots_, vm_, int(slot));
    if (!stored) {
      res.sidecarStatus = SidecarStatus::IoError;
      res.errorCode = "ANN_WRITE_FAIL";
      res.ok = true;
      res.generation = sessionGen_;
      statusBanner_ = biText(prefs_.language, "主档已保存，批注写入失败",
                             "本編保存済、メモ書込失敗");
      return res;
    }
    res.ok = true;
    res.generation = sessionGen_;
    res.sidecarStatus = SidecarStatus::Ok;
    statusBanner_ = slot == 5 ? biText(prefs_.language, "已快速保存", "クイックセーブ完了")
        : biText(prefs_.language, "已保存至槽位 ", "保存完了 ") + "0" + std::to_string(slot + 1);
  } catch (const std::exception &e) {
    res.ok = false;
    res.errorCode = e.what();
    statusBanner_ = biText(prefs_.language, "保存失败，请检查 SD 卡", "保存失敗 SD を確認");
  }
  return res;
}

SaveTransactionResult PresentationApp::loadSlot(SlotFiles &slots,
                                                AnnotationFiles &annFiles,
                                                U slot, bool allowRecovery,
                                                bool hideCorruptSidecar) {
  SaveTransactionResult res;
  if (slot >= 6) {
    res.errorCode = "INVALID_SLOT";
    return res;
  }
  try {
    U seconds = 0;
    U gen = Save::load(slots, vm_, slot, allowRecovery, &seconds);
    playTicks_ = uint64_t(seconds) * 60;
    displayedMap_ = 0;
    appliedTicks_ = arrivalTicks_ = 0;
    sessionGen_ = gen;
    titleActive_ = false;
    creditsOpen_ = false;
    // v1 has no read history or tab snapshot. A generation can recur across slots.
    readLog_.clear();
    menu_.tabMemory().clear();
    battleLogHistory_.clear();
    resetBattlePlayback();
    annotations_.clear();
    annotations_.setWritingMode(false);
    activeMessage_.reset();
    router_.clearMapQueue();
    router_.resetBattleSelection();
    mapExpanded_ = false;
    backlogOpen_ = false;
    guideOpen_ = inkHidden_ = suppressEraser_ = previousBattle_ = false;
    backlogPage_ = backlogScroll_ = 0;

    SidecarStatus st;
    try {
      std::string sidecarBytes = annFiles.readSidecar(slot, gen);
      st = annotations_.loadSidecar(sidecarBytes, slot, gen, vm_.w.map, vm_.mapInstanceId, &menu_.tabMemory());
    } catch (const std::exception &) {
      annotations_.clear();
      st = SidecarStatus::IoError;
    }
    res.ok = true;
    res.generation = gen;
    res.sidecarStatus = st;
    if (st == SidecarStatus::IoError) {
      res.errorCode = "ANN_READ_FAIL";
      errorCode_.clear();
      statusBanner_ = biText(prefs_.language, "已读档，批注读取失败", "読込完了、メモ読込失敗");
    } else if (st == SidecarStatus::Corrupt || st == SidecarStatus::GenerationMismatch) {
      res.errorCode =
          (st == SidecarStatus::Corrupt) ? "ANN_CORRUPT" : "ANN_GEN_MISMATCH";
      errorCode_.clear();
      if (hideCorruptSidecar) {
        annotations_.rollbackAboveGeneration(gen > 0 ? gen - 1 : 0);
      }
      statusBanner_ = biText(prefs_.language, "已读档，批注校验异常: ",
                             "読込完了、メモ異常: ") +
                      res.errorCode;
    } else {
      errorCode_.clear();
      statusBanner_ = slot == 5 ? biText(prefs_.language, "已读取快速存档", "クイックロード完了")
          : biText(prefs_.language, "已读取槽位 ", "読込完了 ") + "0" + std::to_string(slot + 1);
    }
    syncMessageWithVm();
    pendingFadeOutMs_ = -1;
    pendingBgmPlay_ = true;
    rebuildView(0.0f);
    pendingBgmPlay_ = true; // The outer input frame also rebuilds before audio consumption.
  } catch (const std::exception &e) {
    res.ok = false;
    res.errorCode = e.what();
    statusBanner_ = biText(prefs_.language, "读取失败，请检查存档", "読込失敗 データを確認");
  }
  return res;
}

} // namespace ruina::pres
