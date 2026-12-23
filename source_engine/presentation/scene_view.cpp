#include "scene_view.hpp"
#include "../core/event_media.hpp"
#include "action_media.inc"
#include <algorithm>
#include <cctype>
#include <map>

namespace ruina::pres {

const media::Clip *actionClip(const VM &vm, const BattleLogEvent &event) {
  namespace atlas = media::actions;
  using Kind = BattleLogEvent::Kind;
  auto lookup = [](const auto &table, int index) -> int {
    return index > 0 && index < int(std::size(table)) ? table[index] : 0;
  };
  int id = 0;
  if (event.kind == Kind::ActorAttack || event.kind == Kind::ActorFriendlyFire) {
    auto it = vm.w.actors.find(event.actorId);
    if (it == vm.w.actors.end()) return nullptr;
    auto &a = it->second.values;
    id = lookup(atlas::weapons, a[10]);
    if (!id) id = lookup(atlas::weapons, a[11]);
    if (!id) id = lookup(atlas::unarmed, event.actorId);
  } else if (event.kind == Kind::ActorSkill || event.kind == Kind::EnemySkill) {
    id = lookup(atlas::skills, event.skillOrItemId);
  } else if (event.kind == Kind::ActorItem) {
    id = lookup(atlas::items, event.skillOrItemId);
  }
  if (!id) return nullptr;
  if (auto *clip = media::find(id)) return clip;
  for (const auto &clip : atlas::clips)
    if (id == clip.id) return &clip;
  return nullptr;
}

namespace {

bool isHiddenInternalMap(U mapId) {
  if (mapId == 0 || mapId == 1 || mapId == 2 || mapId == 50)
    return true;
  if (mapId >= 13 && mapId <= 22)
    return true;
  if (mapId >= 39 && mapId <= 43)
    return true;
  return false;
}

std::string stripLeadingDigits(const std::string &s) {
  size_t i = 0;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])))
    ++i;
  return s.substr(i);
}

std::string lookupBuiltinMapZh(const std::string &jaClean) {
  static const std::pair<const char *, const char *> kMapNames[] = {
      {"ホルムの町", "霍尔姆镇"},
      {"酒場・ひばり亭", "酒馆·云雀亭"},
      {"領主の館", "领主宅邸"},
      {"港の下宿", "港口旅舍"},
      {"賢者の庵", "贤者之庵"},
      {"神殿", "神殿"},
      {"広場", "广场"},
      {"夜の広場", "夜晚的广场"},
      {"墓地", "墓地"},
      {"港", "港口"},
      {"滝の洞窟", "瀑布洞窟"},
      {"竜の塔・上", "龙之塔·上层"},
      {"竜の塔・下", "龙之塔·下层"},
      {"大樹の迷宮", "大树迷宫"},
      {"遺跡", "遗迹"},
      {"王都", "王都"},
      {"廃都", "废都"},
      {"アークの遺跡", "方舟遗迹"},
      {"古代の遺跡", "古代遗迹"},
      {"地下迷宮", "地下迷宫"},
      {"魔女の館", "魔女宅邸"},
      {"森の奥", "森林深处"},
      {"海岸洞窟", "海岸洞窟"},
      {"城塞都市", "城塞都市"},
      {"神殿地下", "神殿地下"},
  };
  for (const auto &[ja, zh] : kMapNames) {
    if (jaClean == ja)
      return zh;
  }
  return {};
}

} // namespace

std::string resolveMapDisplayName(const VM &vm, const BilingualStore &store,
                                  U mapId, Language lang) {
  if (isHiddenInternalMap(mapId))
    return {};
  std::string raw = vm.mapName(mapId);
  if (raw.empty())
    return {};
  std::string ja = stripLeadingDigits(raw);
  if (ja.empty())
    return {};
  std::string zh;
  if (!store.lookup(ja, zh) || zh.empty()) {
    zh = lookupBuiltinMapZh(ja);
  }
  switch (lang) {
  case Language::Ja:
    return ja;
  case Language::Zh:
    return zh.empty() ? ja : zh;
  case Language::Bilingual:
    if (zh.empty() || zh == ja)
      return ja;
    return ja + " / " + zh;
  }
  return ja;
}

VisibleWorldRect ViewportTransform::computeSeenBounds(U mapW, U mapH, U playerX,
                                                      U playerY) {
  if (mapW == 0 || mapH == 0)
    return {0, 0, 0, 0};
  // RM2k top viewport shows 20x15 tiles (320x240 at 16px/tile), clamped to map bounds.
  int halfW = 10;
  int halfH = 7;
  int minTx = std::clamp<int>(int(playerX) - halfW, 0, std::max(0, int(mapW) - 20));
  int minTy = std::clamp<int>(int(playerY) - halfH, 0, std::max(0, int(mapH) - 15));
  int maxTx = std::min<int>(int(mapW) - 1, minTx + 19);
  int maxTy = std::min<int>(int(mapH) - 1, minTy + 14);
  return {minTx * 16, minTy * 16, maxTx * 16 + 15, maxTy * 16 + 15};
}

VisibleWorldRect ViewportTransform::mapBounds(const VM &vm, bool walking) {
  auto [mw, mh] = vm.mapDimensions();
  auto [x, y] = vm.cameraOrigin(walking);
  return {x, y, x + std::min(int(mw), 20) * 16 - 1, y + std::min(int(mh), 15) * 16 - 1};
}

bool ViewportTransform::bottomTouchToWorldTile(int tx, int ty, const VisibleWorldRect &seen,
                                               int &outTileX, int &outTileY) {
  if (tx < 0 || tx >= kBottomWidth || ty < 0 || ty >= kBottomHeight ||
      seen.minWx + tx > seen.maxWx || seen.minWy + ty > seen.maxWy)
    return false;
  outTileX = (seen.minWx + tx) / 16;
  outTileY = (seen.minWy + ty) / 16;
  return true;
}

std::string ViewportTransform::portraitSheet(const VM &vm) {
  if (vm.w.map == 2 && vm.wait == Wait::Choice) {
    for (const auto &[id, p] : vm.w.pictures)
      if (p.text == "顔絵主役選択男" || p.text == "顔絵主役選択女")
        return p.text;
  }
  return {};
}

Rect ViewportTransform::penRect(const VM &vm) {
  auto bounds = mapBounds(vm);
  auto events = vm.visibleEvents();
  for (Rect r : {Rect{8, 6, 66, 26}, Rect{246, 6, 66, 26},
                 Rect{8, 208, 66, 26}, Rect{246, 208, 66, 26}}) {
    auto covers = [&](int x, int y) {
      int dx = x * 16 - bounds.minWx, dy = y * 16 - bounds.minWy;
      return dx < r.x + r.w && dx + 16 > r.x && dy < r.y + r.h && dy + 16 > r.y;
    };
    if (!covers(vm.w.x, vm.w.y) &&
        std::none_of(events.begin(), events.end(), [&](const auto &e) {
          return e.actionable && covers(e.x, e.y);
        }))
      return r;
  }
  // All corners occupied. Leave the full map usable and keep the X shortcut.
  return {};
}

Effect resultMusic(const VM &vm, bool gameOver) {
    Effect systemMusic;
    auto def = gameOver ? media::gameover : media::battle_end;
    systemMusic = {11510,def.name,{0,def.volume,def.tempo,def.balance}};
    auto it = vm.w.settings.find(gameOver ? 1066006 : 1066001);
    if (it != vm.w.settings.end() && it->second.args.size() >= 5) {
      systemMusic = it->second;
      systemMusic.args.erase(systemMusic.args.begin());
    }
    return systemMusic;
}

void sceneMusic(SceneView &sv,const VM &vm,SceneMode mode,bool gameOver) {
  sv.bgmName.clear();
  sv.bgmFadeMs = 0;
  sv.bgmVolume = sv.bgmTempo = 100;
  sv.bgmBalance = 50;
  Effect systemMusic{};
  bool victory = vm.show.victory && !vm.fight.active && mode != SceneMode::Title;
  if (gameOver || victory) {
    systemMusic = resultMusic(vm,gameOver);
  }
  const auto &music = gameOver || victory ? systemMusic : vm.fight.active ? vm.fight.music : vm.w.bgm;
  if (mode == SceneMode::Title && !gameOver) {
    sv.bgmName = vm.systemVisualInfo().titleMusic;
  } else if (!music.text.empty()) {
    sv.bgmName = (music.text == "(OFF)") ? "" : music.text;
    if (music.args.size() >= 4) {
      sv.bgmFadeMs = music.args[0];
      sv.bgmVolume = music.args[1];
      sv.bgmTempo = music.args[2];
      sv.bgmBalance = music.args[3];
    }
  } else if (vm.fight.active) {
    sv.bgmName = vm.systemVisualInfo().battleMusic;
  } else if (vm.w.map) {
    sv.bgmName = vm.mapVisualInfo(vm.w.map).bgmName;
  }
}

SceneView buildSceneView(const VM &vm, const BilingualStore &store,
                         const UserPreferences &prefs,
                         const StereoOffsets &stereo, SceneMode mode,
                         U sessionGen, const MessageInstance *activeMsg,
                         int choiceFocus, const BattleView &battleView,
                         const MenuView &menuView, const NameInputView &nameInput,
                         const ReadLog &readLog, int backlogScroll,
                         const AnnotationStore &annotations, bool mapExpanded,
                         const std::string &statusBanner,
                         const std::string &errorCode) {
  SceneView sv;
  sv.tick = vm.ticks;
  sv.sessionGen = sessionGen;
  sv.waitToken = vm.token;
  sv.mode = mode;
  sv.language = prefs.language;
  sv.fontFamily = prefs.fontFamily;
  sv.fontSize = prefs.fontSize;
  sv.stereoTier = prefs.stereoTier;
  sv.pureMode = prefs.pureMode;
  sv.overlayPaused = vm.isOverlayPaused();
  sv.mapExpanded = mapExpanded;
  sv.exploring = vm.wait == Wait::End;
  sv.canCancelChoice = vm.canCancelChoice();
  if (mapExpanded)
    sv.penRect = ViewportTransform::penRect(vm);
  sv.annotationWriting = annotations.isWritingMode();
  sv.annotationTool = annotations.tool();

  sv.mapId = vm.w.map;
  sv.mapInstanceId = vm.mapInstanceId;
  auto dims = vm.mapDimensions();
  sv.mapWidth = dims.first;
  sv.mapHeight = dims.second;
  sv.mapName = (mode == SceneMode::Title)
                   ? std::string()
                   : resolveMapDisplayName(vm, store, sv.mapId, prefs.language);
  sv.playerX = vm.w.x;
  sv.playerY = vm.w.y;
  sv.playerDir = vm.w.dir;
  sv.playerVisible = vm.w.visible;
  sv.gold = vm.w.gold;
  sv.ttexp = vm.w.vars[27];
  sv.ttexpPct = vm.w.vars[66];
  if (vm.w.switches[79] && vm.w.switches[5])
    sv.ttexpGoal = vm.w.vars[24];
  sv.spRemaining = vm.w.vars[26];
  sv.dayCount = vm.w.vars[31];
  if (!sv.mapName.empty() && sv.dayCount > 0) {
    if (prefs.language == Language::Ja)
      sv.chapterName = std::to_string(sv.dayCount) + "日目";
    else if (prefs.language == Language::Zh)
      sv.chapterName = "第" + std::to_string(sv.dayCount) + "日";
    else
      sv.chapterName = std::to_string(sv.dayCount) + "日目 / 第" + std::to_string(sv.dayCount) + "日";
  }
  sv.canMenu = vm.w.canMenu;
  sv.shiftMenu = vm.w.switches[79];
  sv.shiftEnabled = sv.shiftMenu ? vm.w.switches[5] != 0 : sv.canMenu;
  if (mode == SceneMode::Explore && sv.exploring && sv.canMenu) {
    sv.supplies = std::count_if(vm.w.items.begin() + 1, vm.w.items.end(), [](int n) { return n > 0; });
    if (!vm.w.party.empty())
      sv.skills = int(vm.w.actors.at(vm.w.hero()).skills.size());
  }
  sv.canSave = vm.w.canSave;
  const bool walking = mode == SceneMode::Explore || mode == SceneMode::MapExpanded;
  sv.seenBounds = ViewportTransform::mapBounds(vm, walking);
  const auto &step = vm.show.walk;
  if (walking && step.left > 1) {
    sv.playerOffsetX = step.x();
    sv.playerOffsetY = step.y();
    sv.playerPattern = step.foot * 2;
  }
  // Only expose active, non-hidden events inside the current seen viewport.
  for (const auto &ev : vm.visibleEvents()) {
    int wx = ev.x * 16;
    int wy = ev.y * 16;
    if (wx + 15 >= sv.seenBounds.minWx && wx <= sv.seenBounds.maxWx &&
        wy + 15 >= sv.seenBounds.minWy && wy <= sv.seenBounds.maxWy) {
      sv.visibleEvents.push_back(ev);
    }
  }

  // Visual & audio snapshot from boot.bin metadata & current VM world state
  auto sysVis = vm.systemVisualInfo();
  sv.titleGraphicName = sysVis.titleName;
  sv.gameoverGraphicName = sysVis.gameoverName;
  sv.systemSkinName = sysVis.systemName;
  if (auto it = vm.w.settings.find(10680);
      it != vm.w.settings.end() && !it->second.text.empty()) {
    sv.systemSkinName = it->second.text;
  }

  // Message options (10120: arg0=bgType 0=normal/1=transparent, arg1=position 0=top/1=mid/2=bot)
  if (auto it = vm.w.settings.find(10120); it != vm.w.settings.end()) {
    if (!it->second.args.empty())
      sv.messageBgType = static_cast<uint8_t>(std::clamp(it->second.args[0], 0, 1));
    if (it->second.args.size() >= 2)
      sv.messagePosition = static_cast<uint8_t>(std::clamp(it->second.args[1], 0, 2));
  }

  // Screen tone / fade / flash / shake / weather
  sv.screenToneR = vm.screenToneR;
  sv.screenToneG = vm.screenToneG;
  sv.screenToneB = vm.screenToneB;
  sv.screenToneS = vm.screenToneS;
  sv.gameOver = vm.show.gameOver && mode == SceneMode::Title;
  if (mode != SceneMode::Title) {
    sv.screenFaded = vm.screenFaded;
    int fade = vm.show.fadeLeft * 255 / std::max(1, vm.show.fadeDuration);
    sv.fade = vm.screenFaded ? 255 - fade : fade;
    sv.fadeType = vm.show.fadeType;
    if (vm.show.battle == vm.fight.active) {
      sv.effectId = vm.show.animation;
      sv.effectFrame = vm.show.frame / 3;
      sv.effectTarget = vm.show.target;
      sv.effectGlobal = vm.show.global;
    }
  }
  sv.flashR = vm.flashR;
  sv.flashG = vm.flashG;
  sv.flashB = vm.flashB;
  sv.flashAlpha = vm.flashAlpha;
  sv.shakeOffsetX = vm.shakeOffsetX;
  if (auto it = vm.w.settings.find(11070); it != vm.w.settings.end()) {
    if (!it->second.args.empty())
      sv.weatherType = it->second.args[0];
    if (it->second.args.size() >= 2)
      sv.weatherStrength = it->second.args[1];
  }

  const auto &mapVis = vm.mapVisualInfo(sv.mapId);
  sv.chipsetName = mapVis.chipsetName;
  sv.parallaxName = mapVis.parallaxName;
  sv.parallaxLoopX = mapVis.loopX;
  sv.parallaxLoopY = mapVis.loopY;
  sv.parallaxAutoX = mapVis.autoX;
  sv.parallaxAutoY = mapVis.autoY;
  sv.parallaxSx = mapVis.sx;
  sv.parallaxSy = mapVis.sy;
  if (auto it = vm.w.settings.find(11720); it != vm.w.settings.end()) {
    sv.parallaxName = (it->second.text == "(OFF)") ? "" : it->second.text;
    if (it->second.args.size() >= 6) {
      sv.parallaxLoopX = it->second.args[0] != 0;
      sv.parallaxLoopY = it->second.args[1] != 0;
      sv.parallaxAutoX = it->second.args[2] != 0;
      sv.parallaxSx = int8_t(it->second.args[3]);
      sv.parallaxAutoY = it->second.args[4] != 0;
      sv.parallaxSy = int8_t(it->second.args[5]);
    }
  }

  if (sv.mapWidth > 0 && sv.mapHeight > 0) {
    int tx0 = std::max(0, sv.seenBounds.minWx / 16);
    int ty0 = std::max(0, sv.seenBounds.minWy / 16);
    int cols = std::min<int>(20 + (sv.seenBounds.minWx % 16 != 0), int(sv.mapWidth) - tx0);
    int rows = std::min<int>(15 + (sv.seenBounds.minWy % 16 != 0), int(sv.mapHeight) - ty0);
    if (cols > 0 && rows > 0 && vm.mapTileLayers(sv.mapId, sv.visibleLowerTiles,
        sv.visibleUpperTiles, tx0, ty0, cols, rows)) {
      sv.visibleTileX0 = tx0;
      sv.visibleTileY0 = ty0;
      sv.visibleCols = cols;
      sv.visibleRows = rows;

    }
  }

  if (!vm.w.party.empty()) {
    int lead = vm.w.party.front();
    auto av = vm.actorVisualInfo(lead);
    sv.playerCharset = av.charName;
    sv.playerCharIndex = int(av.charIndex);
    // Respect dynamic ChangeActorGraphic (10630)
    if (auto it = vm.w.settings.find(1063000 + lead);
        it != vm.w.settings.end() && !it->second.text.empty()) {
      sv.playerCharset = it->second.text;
      if (it->second.args.size() >= 2)
        sv.playerCharIndex = it->second.args[1];
    }
  }

  if (vm.show.hero.graphic > 0) {
    const auto &graphic = media::routes[vm.show.hero.graphic - 1];
    sv.playerCharset = graphic.name;
    sv.playerCharIndex = graphic.a;
  }
  for (const auto &ev : sv.visibleEvents) {
    EventSpriteView es;
    es.id = ev.id;
    es.x = ev.x;
    es.y = ev.y;
    es.layer = uint8_t(ev.layer);
    if (ev.visualRow && ev.visualRow <= mapVis.pageVisuals.size()) {
      const auto &pv = mapVis.pageVisuals[ev.visualRow - 1];
      if (pv.eventId == ev.id && pv.pageId == ev.pageId) {
        es.dir = pv.dir;
        es.pattern = pv.pattern;
        es.cycle = pv.animation == 3;
        es.translucent = pv.translucent;
        es.charIndex = pv.charIndex;
        es.charName = pv.charName;
      }
    }
    if (auto it = vm.show.actors.find(ev.id); it != vm.show.actors.end() &&
        (!it->second.visualRow || it->second.visualRow == ev.visualRow)) {
      const auto &m = it->second;
      if (m.graphic > 0) {
        const auto &graphic = media::routes[m.graphic - 1];
        es.charName = graphic.name;
        es.charIndex = graphic.a;
      }
      if (m.dir >= 0) es.dir = uint8_t(m.dir);
      es.opacity = m.opacity;
      if (m.left) {
        es.offsetX = -16 * m.dx * m.left / m.duration;
        es.offsetY = -16 * m.dy * m.left / m.duration;
        if (m.animate) es.pattern = m.left > m.duration / 2 ? 0 : 2;
      }
    }
    if (es.opacity > 0 && (!es.charName.empty() || (es.tileId() && !sv.chipsetName.empty()))) {
      // Only the two original marker sheets use these six-pixel symbols.
      // Some are offset four pixels from the cell centre by their direction.
      const bool first = es.charName == "廃都キャラクター";
      const bool second = es.charName == "廃都キャラクター2";
      const bool dot = (first && (es.charIndex == 1 || es.charIndex == 2)) ||
                       (second && es.charIndex >= 0 && es.charIndex <= 5);
      es.cycle = es.cycle && dot;
      if (dot && es.dir < 4) {
        es.marker = second && es.charIndex <= 1 ? EventSpriteView::Marker::Alert
                                                : EventSpriteView::Marker::Dot;
        const bool offset = es.charIndex % 2 == 0;
        static constexpr int dx[] = {0, 4, 0, -4}, dy[] = {-4, 0, 4, 0};
        es.markerX = 8 + (offset ? dx[es.dir] : 0);
        es.markerY = 6 + (offset ? dy[es.dir] : 0);
      }
      // Match the action key in VM::explore. Do not hint at invisible events.
      static constexpr int dx[] = {0, 1, 0, -1}, dy[] = {-1, 0, 1, 0};
      int dir = std::clamp(sv.playerDir, 0, 3);
      if (ev.actionable && ev.x == int(sv.playerX) + (ev.layer == 1 ? dx[dir] : 0) &&
          ev.y == int(sv.playerY) + (ev.layer == 1 ? dy[dir] : 0))
        sv.canInvestigate = true;
      if (ev.actionable && ev.layer == 1 && ev.x == int(sv.playerX)+2*dx[dir] &&
          ev.y == int(sv.playerY)+2*dy[dir] && vm.counterAt(ev.x-dx[dir],ev.y-dy[dir]))
        sv.canInvestigate = true;
      sv.eventSprites.push_back(std::move(es));
    }
  }

  for (const auto &[pid, eff] : vm.w.pictures) {
    if (eff.text.empty() || eff.text == "(OFF)")
      continue;
    PictureView pv;
    pv.id = pid;
    pv.name = eff.text;
    auto arg = [&](size_t idx, int def) {
      return vm.pictureValue(pid, eff, idx, def);
    };
    bool useVars = arg(1, 0) != 0;
    int rx = arg(2, 160);
    int ry = arg(3, 120);
    if (useVars) {
      if (rx > 0 && rx < int(vm.w.vars.size()))
        rx = vm.w.vars[rx];
      if (ry > 0 && ry < int(vm.w.vars.size()))
        ry = vm.w.vars[ry];
    }
    pv.x = rx;
    pv.y = ry;
    pv.scrollWithMap = arg(4, 0) != 0;
    pv.magnify = arg(5, 100);
    pv.topTrans = arg(6, 0);
    pv.useAlpha = arg(7, 1) != 0;
    pv.toneR = arg(8, 100);
    pv.toneG = arg(9, 100);
    pv.toneB = arg(10, 100);
    pv.toneS = arg(11, 100);
    sv.activePictures.push_back(std::move(pv));
  }

  if (auto it = vm.w.settings.find(10130); it != vm.w.settings.end()) {
    if (!it->second.text.empty() && it->second.text != "(OFF)") {
      sv.activeFace.name = it->second.text;
      if (!it->second.args.empty())
        sv.activeFace.index = it->second.args[0];
      if (it->second.args.size() >= 2)
        sv.activeFace.rightSide = it->second.args[1] != 0;
      if (it->second.args.size() >= 3)
        sv.activeFace.flip = it->second.args[2] != 0;
    }
  }

  sceneMusic(sv,vm,mode,sv.gameOver);
  // Pure mode zeroes extra stereo parallax on the rendered view without mutating prefs.
  sv.stereo = stereo;
  if (prefs.pureMode) {
    sv.stereo.stereoActive = false;
    sv.stereo.backgroundTotal = 0.0f;
    sv.stereo.mapPaperTotal = 0.0f;
    sv.stereo.characterEnemyTotal = 0.0f;
    sv.stereo.foregroundWeatherTotal = 0.0f;
    sv.stereo.uiTextTotal = 0.0f;
  }

  if (activeMsg && mode != SceneMode::Title) {
    sv.hasMessage = true;
    sv.speaker = activeMsg->speakerSource;
    sv.messageVisibleText = activeMsg->visibleText();
    sv.messageJaText = activeMsg->visibleJaText();
    sv.messageZhText = activeMsg->visibleZhText();
    sv.messageSpans = activeMsg->visibleSpans();
    sv.messageJaSpans = activeMsg->visibleJaSpans();
    sv.messageZhSpans = activeMsg->visibleZhSpans();
    sv.messageFullyRevealed = activeMsg->isFullyRevealed();
    sv.messageWaitingKey = activeMsg->isFullyRevealed() || activeMsg->waitingForKeyAnchor;
    sv.showGoldWindow = activeMsg->showGoldWindow;
    sv.messageStatus = activeMsg->segment().status;
  }

  // Choices: filter out RM2k cancel branch (opt.id == 4) and expand ALL RM2k control codes!
  int visIdx = 0;
  for (const auto &opt : vm.choices()) {
    if (opt.id == 4)
      continue;
    std::string rawZh;
    store.lookup(opt.text, rawZh);
    auto expJa = expandControlText(opt.text, vm, store, Language::Ja);
    ExpandedText expZh;
    if (!rawZh.empty()) {
      expZh = expandControlText(rawZh, vm, store, Language::Zh);
    }
    ChoiceView cv;
    cv.id = opt.id;
    cv.labelJa = expJa.text;
    cv.labelZh = expZh.text;
    uint8_t leadColor = 0;
    if (!expJa.spans.empty())
      leadColor = expJa.spans.front().colorIndex;
    if (prefs.language == Language::Zh && !expZh.spans.empty())
      leadColor = expZh.spans.front().colorIndex;
    cv.colorIndex = leadColor;
    switch (prefs.language) {
    case Language::Ja:
      cv.label = cv.labelJa;
      break;
    case Language::Zh:
      cv.label = cv.labelZh.empty() ? cv.labelJa : cv.labelZh;
      break;
    case Language::Bilingual:
      if (cv.labelZh.empty() || cv.labelZh == cv.labelJa)
        cv.label = cv.labelJa;
      else
        cv.label = cv.labelJa + " / " + cv.labelZh;
      break;
    }
    cv.enabled = true;
    cv.selected = (visIdx == choiceFocus);
    sv.choices.push_back(std::move(cv));
    ++visIdx;
  }
  if (sv.choices.size() == 4)
    sv.portraitSheet = ViewportTransform::portraitSheet(vm);
  sv.choiceFocus = sv.choices.empty()
                       ? 0
                       : std::clamp(choiceFocus, 0, int(sv.choices.size()) - 1);

  for (int id : vm.w.party) {
    auto it = vm.w.actors.find(id);
    if (it == vm.w.actors.end())
      continue;
    PartyMemberView pm;
    pm.actorId = id;
    auto nit = vm.w.names.find(id);
    if (nit == vm.w.names.end()) {
      pm.name = "Actor " + std::to_string(id);
    } else if (vm.playerRenamedActors.count(id)) {
      pm.name = nit->second;
    } else {
      pm.name = store.resolveLabel(nit->second, prefs.language);
      if (prefs.language == Language::Bilingual) {
        const auto sep = pm.name.rfind(" / ");
        if (sep != std::string::npos) pm.shortName = pm.name.substr(sep + 3);
      }
    }
    std::string rawTitle = vm.actorTitle(id);
    if (!rawTitle.empty()) {
      pm.title = store.resolveLabel(rawTitle, prefs.language);
    }
    auto av = vm.actorVisualInfo(id);
    pm.faceName = av.faceName;
    pm.faceIndex = int(av.faceIndex);
    if (auto fit = vm.w.faces.find(id);
        fit != vm.w.faces.end() && !fit->second.text.empty()) {
      pm.faceName = fit->second.text;
      if (fit->second.args.size() >= 2)
        pm.faceIndex = fit->second.args[1];
    }
    pm.level = it->second.values[0];
    pm.exp = it->second.values[1];
    pm.hp = it->second.values[2];
    pm.maxHp = it->second.values[4];
    pm.sp = it->second.values[3];
    pm.maxSp = it->second.values[5];
    for (int stId : it->second.states) {
      std::string stRaw = vm.stateName(stId);
      if (!stRaw.empty())
        pm.stateNames.push_back(store.resolveLabel(stRaw, prefs.language));
    }
    sv.party.push_back(std::move(pm));
  }

  sv.battle = battleView;
  sv.menu = menuView;
  sv.nameInput = nameInput;
  sv.backlogScroll = backlogScroll;

  size_t logCount = readLog.size();
  if (mode == SceneMode::Backlog) {
    sv.historyCount = int(logCount);
    if (logCount) {
      int i = std::clamp(int(logCount) - 1 - backlogScroll, 0, int(logCount) - 1);
      const bool paired = prefs.language == Language::Bilingual && activeMsg &&
          activeMsg->instanceId == readLog.entries()[i].instanceId;
      sv.backlogLines.push_back(readLog.formatEntry(i, paired ? Language::Zh : prefs.language));
    }
  } else if (mode == SceneMode::Message || mode == SceneMode::Explore) {
    if (logCount && activeMsg && readLog.entries().back().instanceId == activeMsg->instanceId)
      --logCount;
    if (logCount && !sv.pureMode && !sv.screenFaded && !sv.messageBgType) {
      const auto &prev = readLog.entries()[logCount - 1];
      if (prev.narrative && prev.mapInstance == vm.mapInstanceId && prev.revealedPermille == 1000)
        sv.previousText = readLog.formatEntry(logCount - 1, prefs.language);
    }
  }

  // Only the open touch canvas consumes ink. Avoid copying every stroke
  // on every frame of exploration, dialogue and battle on Old 3DS.
  if (sv.mapExpanded || sv.annotationWriting) {
    sv.annotations = annotations.strokesFor(sv.mapId, sv.mapInstanceId, sessionGen);
  }
  sv.keyPenCursor = annotations.keyCursor();
  sv.statusBanner = statusBanner;
  sv.errorCode = errorCode;
  return sv;
}

} // namespace ruina::pres
