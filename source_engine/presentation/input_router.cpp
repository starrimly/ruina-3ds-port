#include "input_router.hpp"
#include <algorithm>
#include <queue>

namespace ruina::pres {

namespace {

int pressedDir(uint32_t pressed) {
  if (pressed & btn::kDown)
    return 0;
  if (pressed & btn::kLeft)
    return 1;
  if (pressed & btn::kRight)
    return 2;
  if (pressed & btn::kUp)
    return 3;
  return -1;
}

bool isAdjacentFacing(U px, U py, int dir, int tx, int ty) {
  if (int(px) == tx && int(py) == ty)
    return true;
  static constexpr int fx[] = {0, 1, 0, -1}, fy[] = {-1, 0, 1, 0};
  return int(px) + fx[dir] == tx && int(py) + fy[dir] == ty;
}

int firstPresentFoe(const VM &vm) {
  for (size_t i = 0; i < vm.fight.foes.size(); ++i) {
    if (vm.fight.foes[i].present())
      return int(i);
  }
  return -1;
}

using Layout = ViewportTransform;

// Hit test the last displayed page. The captured index is absolute, including scroll.
Press hitTest(const VM &vm, SceneMode mode, const MenuView *menu, const InputRouter &router,
              int x, int y, const SceneView *displayed) {
  Press hit;
  auto take = [&](Control kind, Rect r, int index = 0) {
    if (r.contains(x, y))
      hit = {kind, index, r};
  };
  if (mode == SceneMode::Title || mode == SceneMode::SaveLoad ||
      mode == SceneMode::Menu || mode == SceneMode::Shop || mode == SceneMode::Gallery ||
      mode == SceneMode::Explore || mode == SceneMode::Message || mode == SceneMode::Choice ||
      mode == SceneMode::Backlog || mode == SceneMode::NameInput || mode == SceneMode::Number ||
      mode == SceneMode::Credits)
    take(Control::Language, Layout::kLanguageRect);
  if (mode == SceneMode::SaveLoad) {
    for (int i = menu && menu->loadOnly ? 1 : 0; i < (menu && menu->saveOnly ? 1 : 2); ++i)
      take(Control::Tab, Layout::saveTabRect(i), i);
    for (int i = 0; i < 6; ++i)
      take(Control::Row, Layout::saveSlotRect(i), i);
    take(Control::Back, Layout::kSaveCancel);
    if (menu && menu->awaitingConfirm)
      take(Control::Accept, Layout::kSaveAccept);
  } else if (mode == SceneMode::Title) {
    for (int i = 0; i < 6; ++i)
      take(Control::Row, Layout::titleRect(i), i);
  } else if (mode == SceneMode::Menu || mode == SceneMode::Gallery ||
             mode == SceneMode::Shop) {
    int total = menu ? int(menu->items.size()) : 0;
    int start = Layout::listStart(menu ? menu->focusIndex : 0, total, Layout::kMenuRows, menu ? menu->scrollAnchor : -1);
    if (!(mode == SceneMode::Shop && menu && menu->awaitingConfirm)) {
      for (int i = 0; i < Layout::kMenuRows && start + i < total; ++i)
        take(Control::Row, Layout::menuItemRect(i), start + i);
    }
    take(Control::Back, Layout::kMenuBack);
    if (mode == SceneMode::Shop && menu && menu->awaitingConfirm) {
      take(Control::Tab, Layout::kShopMinus, 1);
      take(Control::Tab, Layout::kShopPlus, 2);
      take(Control::Accept, Layout::kShopAccept);
      take(Control::Back, Layout::kShopCancel);
    }
    if (menu && !menu->switchHint.empty())
      take(Control::Tab, Layout::kMenuSwitch);
  } else if (mode == SceneMode::Battle) {
    if (router.isSelectingBattleSkill() || router.isSelectingBattleItem()) {
      for (int i = 0; i < Layout::kBattleRows; ++i)
        take(Control::BattleRow, Layout::battleListRect(i), i);
    } else if (router.isSelectingBattleTarget()) {
      if (router.targetingParty()) {
        for (int i = 0; i < int(vm.w.party.size()); ++i)
          take(Control::Ally, Layout::battleAllyRect(i), i);
      } else {
        const int count = int(vm.fight.foes.size());
        for (int i = 0; i < count; ++i)
          if (vm.fight.foes[i].present()) take(Control::Enemy, Layout::battleEnemyRect(i, count), i);
      }
    } else {
      for (int i = 0; i < 5; ++i)
        take(Control::Command, Layout::battleCommandRect(i), i);
    }
    if (router.isSelectingBattleSkill() || router.isSelectingBattleItem() ||
        router.isSelectingBattleTarget())
      take(Control::Back, Layout::kBattleBack);
    else
      take(Control::History, Layout::kBattleBack);
  } else if (mode == SceneMode::Choice) {
    take(Control::History, Layout::kChoiceHistory);
    int row = 0;
    const auto &options = vm.choices();
    int count = std::count_if(options.begin(), options.end(), [](auto &o) { return o.id != 4; });
    bool portraits = count == 4 && !Layout::portraitSheet(vm).empty();
    for (const auto &opt : options) {
      if (opt.id != 4) {
        take(Control::Choice, Layout::choiceRect(row, count, portraits), opt.id);
        ++row;
      }
    }
  } else if (mode == SceneMode::Number) {
    for (int i = 0; i < vm.numberDigits(); ++i)
      for (int j = 0; j < 2; ++j)
        take(Control::Letter, Layout::numberCell(i, vm.numberDigits(), j), 2 * i + j);
    take(Control::Accept, Layout::kNumberAccept);
  } else if (mode == SceneMode::NameInput) {
    for (int i = 0; i < 50; ++i)
      take(Control::Letter, Layout::nameCell(i), i);
    take(Control::Charset, Layout::kCharset);
  } else if (mode == SceneMode::Credits) {
    take(Control::Back, Layout::kFullFooter);
  } else if (mode == SceneMode::Backlog) {
    if (displayed && displayed->lastBattleAvailable) {
      take(Control::History, Layout::kLastBattle);
      take(Control::Back, Layout::kFooterRect);
    } else {
      take(Control::Back, Layout::kFullFooter);
    }
  } else if (mode == SceneMode::Message) {
    take(Control::Advance, Layout::kAdvance);
    take(Control::Advance, Layout::kNext);
    take(Control::History, Layout::kHistory);
  } else if (mode == SceneMode::MapExpanded) {
    take(Control::Pen, Layout::penRect(vm));
  } else if (mode == SceneMode::Explore && vm.wait == Wait::End) {
    if (vm.w.canMenu) {
      take(Control::Party, Layout::kPartyQueueRect);
    }
    if (!displayed || displayed->statusBanner.empty()) {
      if (vm.w.canMenu)
        take(Control::Party, Layout::kViewParty, 1);
      take(Control::History, Layout::kGuide);
    }
    for (int i = 0; i < 9; ++i)
      if (vm.w.canMenu || i == 3 || i == 5)
        take(Control::Entry, Layout::handbookEntryRect(i), i);
  }
  return hit;
}

} // namespace

std::vector<int> InputRouter::activeActorBattleSkills(const VM &vm) const {
  std::vector<int> out;
  if (vm.fight.actorIdx >= vm.w.party.size())
    return out;
  int aid = vm.w.party[vm.fight.actorIdx];
  auto it = vm.w.actors.find(aid);
  if (it == vm.w.actors.end())
    return out;
  for (int sid : it->second.skills) {
    if (vm.skillUsableInBattle(sid))
      out.push_back(sid);
  }
  return out;
}

std::vector<int> InputRouter::battleItems(const VM &vm) const {
  std::vector<int> out;
  for (int id = 1; id < int(vm.w.items.size()); ++id) {
    if (vm.w.items[id] > 0 && vm.remainingBattleItems(id) > 0 && vm.itemUsableInBattle(id))
      out.push_back(id);
  }
  return out;
}

bool InputRouter::computePath(const VM &vm, int targetX, int targetY) {
  queuedDirs_.clear();
  finalBlockedStep_ = false;
  auto [w, h] = vm.mapDimensions();
  if (targetX < 0 || targetY < 0 || U(targetX) >= w || U(targetY) >= h)
    return false;
  int sx = int(vm.w.x), sy = int(vm.w.y);
  if (sx == targetX && sy == targetY)
    return true;
  const size_t total = size_t(w) * size_t(h);
  if (total == 0 || total > 65536)
    return false;
  std::vector<int> parent(total, -1);
  std::vector<int> pdir(total, -1);
  auto idx = [&](int x, int y) { return size_t(y) * size_t(w) + size_t(x); };
  std::queue<std::pair<int, int>> q;
  q.push({sx, sy});
  parent[idx(sx, sy)] = int(idx(sx, sy));
  static constexpr int dx[] = {0, -1, 1, 0}, dy[] = {1, 0, 0, -1};
  bool reached = false;
  int bestX = sx, bestY = sy;
  int bestDist = std::abs(targetX - sx) + std::abs(targetY - sy);

  while (!q.empty()) {
    auto [cx, cy] = q.front();
    q.pop();
    if (cx == targetX && cy == targetY) {
      reached = true;
      break;
    }
    for (int d = 0; d < 4; ++d) {
      int nx = cx + dx[d], ny = cy + dy[d];
      if (nx < 0 || ny < 0 || U(nx) >= w || U(ny) >= h)
        continue;
      size_t ni = idx(nx, ny);
      if (parent[ni] != -1)
        continue;
      if (vm.isTilePassable(U(cx), U(cy), d)) {
        parent[ni] = int(idx(cx, cy));
        pdir[ni] = d;
        int dist = std::abs(targetX - nx) + std::abs(targetY - ny);
        if (dist < bestDist) {
          bestDist = dist;
          bestX = nx;
          bestY = ny;
        }
        q.push({nx, ny});
      } else if (nx == targetX && ny == targetY) {
        bestX = cx;
        bestY = cy;
        bestDist = 0;
      }
    }
  }
  int gx = reached ? targetX : bestX;
  int gy = reached ? targetY : bestY;
  std::vector<int> rev;
  int cur = int(idx(gx, gy));
  int start = int(idx(sx, sy));
  while (cur != start && parent[cur] != -1 && rev.size() < 64) {
    rev.push_back(pdir[cur]);
    cur = parent[cur];
  }
  for (auto it = rev.rbegin(); it != rev.rend(); ++it)
    queuedDirs_.push_back(*it);
  if (!reached && std::abs(gx - targetX) + std::abs(gy - targetY) == 1) {
    for (int d = 0; d < 4; ++d) {
      if (gx + dx[d] == targetX && gy + dy[d] == targetY) {
        finalBlockedStep_ = true;
        queuedDirs_.push_back(d);
        break;
      }
    }
  }
  return !queuedDirs_.empty() || (sx == targetX && sy == targetY);
}

Intent InputRouter::route(const InputFrame &raw, const VM &vm, SceneMode mode,
                          U sessionGen, bool mapExpanded,
                          bool annotationWriting, PenTool annotationTool,
                          bool messageRevealed,
                          std::vector<WorldPoint> *outFinishedStroke,
                          const MenuView *menu, const SceneView *displayed) {
  Intent out;
  out.sessionGen = sessionGen;
  out.waitToken = vm.token;

  InputFrame frame = raw;
  // Generate only directional repeats. A new edge is required after changing
  // maps, entering dialogue, opening a menu, touching the screen or resuming.
  int down = pressedDir(frame.pressed), held = pressedDir(frame.held);
  bool ui = mode == SceneMode::Menu || mode == SceneMode::Shop || mode == SceneMode::Battle ||
            mode == SceneMode::NameInput || mode == SceneMode::Backlog || mode == SceneMode::Title ||
            mode == SceneMode::SaveLoad || mode == SceneMode::Gallery || mode == SceneMode::Number ||
            mode == SceneMode::Choice;
  if (repeatMode_ != mode) repeatDir_ = -1;
  repeatMode_ = mode;
  // A held direction must not carry across an action into its next control.
  if ((ui && (frame.pressed & (btn::kA | btn::kSelect))) ||
      (!ui && (vm.wait != Wait::End || (mode != SceneMode::Explore && mode != SceneMode::MapExpanded))) ||
      frame.touchPhase != TouchPhase::None || (frame.pressed & (btn::kB | btn::kR | btn::kL |
      btn::kY | btn::kX | btn::kStart))) {
    repeatDir_ = -1;
  } else if (down >= 0) {
    repeatDir_ = down;
    repeatDelay_ = ui ? 18 : VM::Footstep::frames(frame.held & btn::kA);
    repeatMapInstance_ = vm.mapInstanceId;
  } else if (held < 0 || repeatDir_ != held || repeatMapInstance_ != vm.mapInstanceId) {
    repeatDir_ = -1;
  } else if (--repeatDelay_ == 0) {
    static constexpr uint32_t keys[] = {btn::kDown, btn::kLeft, btn::kRight, btn::kUp};
    frame.pressed |= keys[held];
    repeatDelay_ = ui ? 5 : VM::Footstep::frames(frame.held & btn::kA);
  }
  if (requireTouchRelease_) {
    if (frame.touchPhase == TouchPhase::None) {
      requireTouchRelease_ = false;
    } else {
      frame.touchPhase = TouchPhase::None;
      frame.tx = -1;
      frame.ty = -1;
    }
  }

  if (mode != originMode_ || sessionGen != originSession_ || vm.token != originToken_ ||
      frame.layoutId != originLayout_ || frame.pressed != 0)
    touchOriginValid_ = false;
  bool touchJustUp = false;
  int upX = -1, upY = -1;
  if (frame.touchPhase == TouchPhase::Down) {
    scrolling_ = false;
    touchOriginValid_ = frame.pressed == 0;
    originMode_ = mode;
    originSession_ = sessionGen;
    originToken_ = vm.token;
    originLayout_ = frame.layoutId;
    press_ = hitTest(vm, mode, menu, *this, frame.tx, frame.ty, displayed);
    touchDownX_ = frame.tx;
    touchDownY_ = frame.ty;
    if (mode == SceneMode::MapExpanded)
      touchDownBounds_ = Layout::mapBounds(vm);
    lastHeldX_ = frame.tx;
    lastHeldY_ = frame.ty;
  } else if (frame.touchPhase == TouchPhase::Hold) {
    lastHeldX_ = frame.tx;
    lastHeldY_ = frame.ty;
    if (touchOriginValid_ && press_.control != Control::None) {
      // Allow four pixels of resistive jitter, but never re-arm after dragging away.
      Rect r = press_.bounds;
      Rect guard{r.x - 4, r.y - 4, r.w + 8, r.h + 8};
      if (!guard.contains(frame.tx, frame.ty)) {
        if (((mode == SceneMode::Menu || mode == SceneMode::Shop) &&
             press_.control == Control::Row && menu && int(menu->items.size()) > Layout::kMenuRows) ||
            press_.control == Control::BattleRow)
          scrolling_ = true;
        else
          touchOriginValid_ = false;
      }
    }
  } else if (frame.touchPhase == TouchPhase::Up) {
    if (touchOriginValid_) {
      touchJustUp = true;
      upX = frame.tx >= 0 ? frame.tx : lastHeldX_;
      upY = frame.ty >= 0 ? frame.ty : lastHeldY_;
      if (scrolling_ && std::abs(upY - touchDownY_) >= 28 &&
          std::abs(upX - touchDownX_) < std::abs(upY - touchDownY_)) {
        touchOriginValid_ = false;
        int step = (touchDownY_ - upY) / 28;
        if (mode == SceneMode::Battle) {
          int n = int((selectingSkill_ ? activeActorBattleSkills(vm) : battleItems(vm)).size());
          skillItemFocus_ = std::clamp(skillItemFocus_ + step, 0, std::max(0, n - 1));
          out.kind = IntentKind::BattleNavigate;
        } else if (menu && !menu->items.empty()) {
          out.kind = IntentKind::MenuNavigate;
          out.value = std::clamp(menu->focusIndex + step, 0, int(menu->items.size()) - 1);
        }
        return out;
      }
      if (scrolling_ || (press_.control != Control::None && !press_.bounds.contains(upX, upY)))
        touchJustUp = false;
    }
    touchOriginValid_ = false;
  }

  if (frame.pressed)
    armedCommand_ = armedRow_ = -1;
  // GLOBAL L HIGHEST PRIORITY: if L is pressed on the same frame as A or touchUp,
  // switch language ONLY and discard confirmation / touch release selection.
  if ((frame.pressed & btn::kL) || (touchJustUp && press_.is(Control::Language))) {
    touchOriginValid_ = false;
    activeStrokePts_.clear();
    queuedDirs_.clear();
    hasPendingTile_ = false;
    armedEnemy_ = -1;
    out.kind = IntentKind::CycleLanguage;
    return out;
  }

  // Annotation writing mode intercepts touch strokes and explicit toolbar.
  if (annotationWriting) {
    const auto seen = Layout::mapBounds(vm, false);
    auto toWorldPt = [&](int bx, int by) -> WorldPoint {
      int wx = seen.minWx + std::clamp(bx, 0, 319);
      int wy = seen.minWy + std::clamp(by, 0, 239);
      return {static_cast<int16_t>(wx), static_cast<int16_t>(wy)};
    };
    auto inToolbar = [](int x, int y) {
      return Layout::stampAt(x, y) >= 0 || ViewportTransform::kDoneButtonRect.contains(x, y) ||
             ViewportTransform::kAnnToolLineRect.contains(x, y) ||
             ViewportTransform::kAnnToolCircleRect.contains(x, y) ||
             ViewportTransform::kAnnToolEraserRect.contains(x, y) ||
             ViewportTransform::kAnnHideRect.contains(x, y) ||
             ViewportTransform::kAnnUndoRect.contains(x, y);
    };
    if (frame.pressed) {
      activeStrokePts_.clear();
      frame.touchPhase = TouchPhase::None;
    }
    if (frame.touchPhase == TouchPhase::Down) {
      activeStrokePts_.clear();
      if (!inToolbar(frame.tx, frame.ty)) {
        if (annotationTool == PenTool::Eraser) {
          WorldPoint pt = toWorldPt(frame.tx, frame.ty);
          out.kind = IntentKind::AnnotationEraseAt;
          out.choice = pt.wx;
          out.target = pt.wy;
          return out;
        }
        activeStrokePts_.push_back(toWorldPt(frame.tx, frame.ty));
      }
      return out;
    }
    if (frame.touchPhase == TouchPhase::Hold && touchOriginValid_) {
      if (inToolbar(touchDownX_, touchDownY_)) {
        auto same = [&](Rect r) { return r.contains(touchDownX_, touchDownY_) && r.contains(frame.tx, frame.ty); };
        int stamp = Layout::stampAt(touchDownX_, touchDownY_);
        if (stamp >= 0 && same(Layout::stampRect(stamp)))
          return out;
        if (!same(Layout::kAnnHideRect) && !same(Layout::kAnnUndoRect) && !same(Layout::kDoneButtonRect) &&
            !same(Layout::kAnnToolLineRect) && !same(Layout::kAnnToolCircleRect) && !same(Layout::kAnnToolEraserRect))
          touchOriginValid_ = false;
        return out;
      }
      if (annotationTool == PenTool::Eraser && !inToolbar(frame.tx, frame.ty)) {
        WorldPoint pt = toWorldPt(frame.tx, frame.ty);
        out.kind = IntentKind::AnnotationEraseAt;
        out.choice = pt.wx;
        out.target = pt.wy;
        return out;
      }
      if (!activeStrokePts_.empty() && annotationTool == PenTool::Circle) {
        activeStrokePts_.resize(2);
        activeStrokePts_.back() = toWorldPt(frame.tx, frame.ty);
      }
      if (!activeStrokePts_.empty() && activeStrokePts_.size() < 1023 &&
          annotationTool == PenTool::Line) {
        auto pt = toWorldPt(frame.tx, frame.ty);
        if (pt.wx != activeStrokePts_.back().wx || pt.wy != activeStrokePts_.back().wy)
          activeStrokePts_.push_back(pt);
      }
      return out;
    }
    if (touchJustUp) {
      int stamp = Layout::stampAt(upX, upY);
      if (stamp >= 0 && stamp == Layout::stampAt(touchDownX_, touchDownY_)) {
        out.kind = IntentKind::AnnotationSetTool;
        out.value = stamp + 3;
        return out;
      }
      if (ViewportTransform::kDoneButtonRect.contains(upX, upY) &&
          ViewportTransform::kDoneButtonRect.contains(touchDownX_, touchDownY_)) {
        activeStrokePts_.clear();
        out.kind = IntentKind::ExitAnnotation;
        return out;
      }
      if (ViewportTransform::kAnnToolLineRect.contains(upX, upY) &&
          ViewportTransform::kAnnToolLineRect.contains(touchDownX_, touchDownY_)) {
        activeStrokePts_.clear();
        out.kind = IntentKind::AnnotationSetTool;
        out.value = 0;
        return out;
      }
      if (ViewportTransform::kAnnToolCircleRect.contains(upX, upY) &&
          ViewportTransform::kAnnToolCircleRect.contains(touchDownX_, touchDownY_)) {
        activeStrokePts_.clear();
        out.kind = IntentKind::AnnotationSetTool;
        out.value = 1;
        return out;
      }
      if (ViewportTransform::kAnnToolEraserRect.contains(upX, upY) &&
          ViewportTransform::kAnnToolEraserRect.contains(touchDownX_, touchDownY_)) {
        activeStrokePts_.clear();
        out.kind = IntentKind::AnnotationSetTool;
        out.value = 2;
        return out;
      }
      if (Layout::kAnnHideRect.contains(upX, upY) && Layout::kAnnHideRect.contains(touchDownX_, touchDownY_)) {
        out.kind = IntentKind::ToggleInk;
        return out;
      }
      if (ViewportTransform::kAnnUndoRect.contains(upX, upY) &&
          ViewportTransform::kAnnUndoRect.contains(touchDownX_, touchDownY_)) {
        activeStrokePts_.clear();
        out.kind = IntentKind::AnnotationUndo;
        return out;
      }
      if (!activeStrokePts_.empty()) {
        activeStrokePts_.push_back(toWorldPt(upX, upY));
        if (outFinishedStroke)
          *outFinishedStroke = std::move(activeStrokePts_);
        activeStrokePts_.clear();
      }
      return out;
    }
    if (frame.pressed & btn::kX) {
      out.kind = IntentKind::AnnotationSetTool;
      out.value = (int(annotationTool) + 1) % 8;
      return out;
    }
    if (frame.pressed & btn::kR) {
      out.kind = IntentKind::ToggleInk;
      return out;
    }
    if (frame.pressed & btn::kSelect) {
      out.kind = IntentKind::AnnotationUndo;
      return out;
    }
    if (frame.pressed & (btn::kB | btn::kY)) {
      activeStrokePts_.clear();
      out.kind = IntentKind::ExitAnnotation;
      return out;
    }
    return out;
  }

  // In-app NameInput mode (Wait::Name / 10740)
  if (mode == SceneMode::NameInput) {
    if (touchJustUp && (press_.control == Control::Letter || press_.is(Control::Charset))) {
      out.kind = IntentKind::NameInputAction;
      out.confirm = press_.control == Control::Letter;
      out.value = out.confirm ? press_.index : 1;
      return out;
    }
    if (frame.pressed & btn::kStart) {
      out.kind = IntentKind::NameInputAction;
      out.value = 2; // Direct commit
      return out;
    }
    if (frame.pressed & btn::kY) {
      out.kind = IntentKind::NameInputAction;
      out.value = 1; // Cycle charset page
      return out;
    }
    if (frame.pressed & btn::kA) {
      out.kind = IntentKind::NameInputAction;
      out.confirm = true;
      return out;
    }
    if (frame.pressed & btn::kB) {
      out.kind = IntentKind::NameInputAction;
      out.cancel = true;
      return out;
    }
    int d = pressedDir(frame.pressed);
    if (d >= 0) {
      out.kind = IntentKind::NameInputAction;
      out.dir = d;
      return out;
    }
    return out;
  }

  // Backlog mode
  if (mode == SceneMode::Backlog) {
    if ((frame.pressed & btn::kX) ||
        (touchJustUp && press_.is(Control::History))) {
      out.kind = IntentKind::ToggleReport;
      out.confirm = touchJustUp;
      return out;
    }
    if (frame.pressed & (btn::kB | btn::kY | btn::kSelect)) {
      out.kind = IntentKind::BacklogClose;
      return out;
    }
    int d = pressedDir(frame.pressed);
    if (d >= 0) {
      out.kind = IntentKind::BacklogScroll;
      out.dir = d;
      return out;
    }
    if (touchJustUp && std::abs(upX - touchDownX_) > 32 &&
        std::abs(upX - touchDownX_) > std::abs(upY - touchDownY_)) {
      out.kind = IntentKind::BacklogScroll;
      out.dir = upX < touchDownX_ ? 2 : 1;
      return out;
    }
    if (touchJustUp && std::abs(upY - touchDownY_) > 26) {
      out.kind = IntentKind::BacklogScroll;
      out.dir = upY > touchDownY_ ? 3 : 0;
      return out;
    }
    if (touchJustUp && press_.is(Control::Back)) {
      out.kind = IntentKind::BacklogClose;
      return out;
    }
    return out;
  }

  // Menu / SaveLoad / Gallery / Title / Credits / Shop mode
  if (mode == SceneMode::Menu || mode == SceneMode::SaveLoad ||
      mode == SceneMode::Gallery || mode == SceneMode::Title ||
      mode == SceneMode::Credits || mode == SceneMode::Shop) {
    if (frame.pressed & btn::kB) {
      out.kind = IntentKind::MenuCancel;
      return out;
    }
    if (frame.pressed & btn::kA) {
      out.kind = IntentKind::MenuConfirm;
      return out;
    }
    int d = pressedDir(frame.pressed);
    if (d >= 0) {
      out.kind = IntentKind::MenuNavigate;
      out.dir = d;
      return out;
    }
    if (mode == SceneMode::SaveLoad && (frame.pressed & btn::kX)) {
      out.kind = IntentKind::SaveTab;
      return out;
    }
    if (frame.pressed & btn::kSelect) {
      out.kind = IntentKind::CycleFontSize;
      return out;
    }
    if (touchJustUp) {
      if (press_.control == Control::Row) {
        out.kind = IntentKind::MenuConfirm;
        out.value = press_.index;
      } else if (press_.control == Control::Tab) {
        if (mode == SceneMode::SaveLoad) {
          out.kind = IntentKind::SaveTab;
          out.value = press_.index;
        } else {
          out.kind = IntentKind::MenuNavigate;
          out.dir = mode == SceneMode::Shop && press_.index == 1 ? 1 : 2;
        }
      } else if (press_.control == Control::Accept) {
        out.kind = IntentKind::MenuConfirm;
      } else if (press_.control == Control::Back) {
        out.kind = IntentKind::MenuCancel;
      }
    }
    return out;
  }

  // Message wait
  if (vm.wait == Wait::Text) {
    bool rHeld = (frame.held & btn::kR) != 0 || (frame.pressed & btn::kR) != 0;
    if (frame.pressed & btn::kY) {
      out.kind = IntentKind::OpenBacklog;
      return out;
    }
    if ((frame.pressed & btn::kA) || (rHeld && messageRevealed) ||
        (touchJustUp && press_.is(Control::Advance))) {
      out.kind = IntentKind::VmStep;
      out.confirm = true;
      out.fastSkip = rHeld;
      return out;
    }
    if (touchJustUp && press_.is(Control::History)) {
      out.kind = IntentKind::OpenBacklog;
      return out;
    }
    return out;
  }

  // Choice wait (R never penetrates choices!)
  if (vm.wait == Wait::Choice) {
    if ((frame.pressed & btn::kY) || (touchJustUp && press_.is(Control::History))) {
      out.kind = IntentKind::OpenBacklog;
      return out;
    }
    if (frame.pressed & btn::kB) {
      out.kind = IntentKind::VmStep;
      out.cancel = true;
      return out;
    }
    int d = pressedDir(frame.pressed);
    if (d == 0 || d == 3 || (d >= 0 && !Layout::portraitSheet(vm).empty())) {
      out.kind = IntentKind::MenuNavigate;
      out.dir = d == 2 ? 0 : d == 1 ? 3 : d;
      return out;
    }
    if (frame.pressed & btn::kA) {
      out.kind = IntentKind::VmStep;
      out.confirm = true;
      out.choice = 0; // App maps via choiceFocus_
      return out;
    }
    if (touchJustUp && press_.control == Control::Choice) {
      out.kind = IntentKind::VmStep;
      out.choice = press_.index;
    }
    return out;
  }

  if (vm.wait == Wait::Number || vm.wait == Wait::SaveMenu) {
    if (touchJustUp && press_.control == Control::Letter) {
      out.kind = IntentKind::MenuNavigate;
      out.value = press_.index / 2;
      out.dir = press_.index % 2 ? 0 : 3;
      return out;
    }
    if ((frame.pressed & btn::kA) || (touchJustUp && press_.control == Control::Accept)) {
      out.kind = IntentKind::VmStep;
      out.confirm = true;
      return out;
    }
    if ((frame.pressed & btn::kB) && vm.wait == Wait::SaveMenu) {
      out.kind = IntentKind::VmStep;
      out.cancel = true;
      return out;
    }
    int d = pressedDir(frame.pressed);
    if (vm.wait == Wait::Number && d >= 0) {
      out.kind = IntentKind::MenuNavigate;
      out.dir = d;
      return out;
    }
    return out;
  }

  if (vm.wait == Wait::Key) {
    int d = pressedDir(frame.pressed);
    if (d >= 0 || (frame.pressed & (btn::kA | btn::kB | btn::kR))) {
      out.kind = IntentKind::VmStep;
      out.dir = d;
      out.confirm = (frame.pressed & btn::kA) != 0;
      out.cancel = (frame.pressed & btn::kB) != 0;
      if (frame.pressed & btn::kR)
        out.key = 7; // RM2k Shift
      return out;
    }
    return out;
  }

  // Battle wait
  if (vm.wait == Wait::Battle) {
    if ((frame.pressed & btn::kY) || (touchJustUp && press_.is(Control::History))) {
      armedEnemy_ = -1;
      out.kind = IntentKind::OpenBacklog;
      return out;
    }
    if (vm.fight.actorIdx >= vm.w.party.size()) {
      const bool allowed = vm.fight.escape && vm.fight.plans.empty();
      const bool focused = allowed && commandFocus_ == 3;
      if (selectingSkill_ || selectingItem_ || selectingTarget_)
        resetBattleSelection();
      commandFocus_ = focused ? 3 : 4;
      if (allowed && pressedDir(frame.pressed) >= 0) {
        commandFocus_ = focused ? 4 : 3;
        out.kind = IntentKind::BattleNavigate;
        return out;
      }
      if (allowed && touchJustUp && press_.is(Control::Command, 3) && armedCommand_ != 3) {
        armedCommand_ = commandFocus_ = 3;
        out.kind = IntentKind::BattleNavigate;
        return out;
      }
      const bool escape = allowed && ((touchJustUp && press_.is(Control::Command, 3)) ||
                                      (focused && (frame.pressed & btn::kA)));
      if (escape || (frame.pressed & btn::kA) || (touchJustUp && press_.is(Control::Command, 4))) {
        out.kind = IntentKind::BattleCommit;
        out.choice = escape ? 2 : 0;
        out.confirm = !escape;
        resetBattleSelection();
      }
      return out;
    }
    if (touchJustUp && press_.is(Control::Back))
      frame.pressed |= btn::kB;
    if ((frame.pressed & btn::kB) && !selectingSkill_ && !selectingItem_ &&
        !selectingTarget_ && !vm.fight.plans.empty()) {
      out.kind = IntentKind::BattleCommit;
      out.cancel = true;
      resetBattleSelection();
      return out;
    }
    if (frame.pressed)
      armedEnemy_ = -1;
    auto targetCount = [&] {
      return int(targetingParty_ ? vm.w.party.size() : vm.fight.foes.size());
    };
    auto targetId = [&](int i) {
      return targetingParty_ ? vm.w.party[i] : int(vm.fight.foes[i].enemy);
    };
    auto validTarget = [&](int i) {
      return i >= 0 && i < targetCount() &&
             (targetingParty_ ? vm.battleAllyAllowed(pendingAction_, selectedSkillOrItemId_, i)
                              : vm.fight.foes[i].present());
    };
    auto beginTarget = [&](int i) {
      armedEnemy_ = -1;
      selectingTarget_ = true;
      previewTarget_ = i;
      previewId_ = targetId(i);
      out.kind = IntentKind::BattlePreviewCommand;
      out.choice = pendingAction_;
      out.skill = selectedSkillOrItemId_;
      out.target = i;
    };
    auto cancelTarget = [&] {
      selectingSkill_ = pendingAction_ == 3;
      selectingItem_ = pendingAction_ == 4;
      selectingTarget_ = targetingParty_ = false;
      previewTarget_ = previewId_ = armedEnemy_ = -1;
      touchOriginValid_ = false;
      out.kind = IntentKind::BattleCancelTarget;
    };
    if (selectingTarget_ &&
        (!validTarget(previewTarget_) || previewId_ != targetId(previewTarget_))) {
      cancelTarget();
      return out;
    }

    // Sub-state 1: Selecting battle skill or battle item
    if (selectingSkill_ || selectingItem_) {
      auto list = selectingSkill_ ? activeActorBattleSkills(vm) : battleItems(vm);
      if (frame.pressed & btn::kB) {
        selectingSkill_ = false;
        selectingItem_ = false;
        out.kind = IntentKind::BattleCancelTarget;
        return out;
      }
      int d = pressedDir(frame.pressed);
      if ((d == 0 || d == 3) && !list.empty()) {
        int n = int(list.size());
        skillItemFocus_ = (skillItemFocus_ + (d == 0 ? 1 : -1) + n) % n;
        out.kind = IntentKind::BattleNavigate;
        return out;
      }
      int chosenIdx = -1;
      if (frame.pressed & btn::kA)
        chosenIdx = skillItemFocus_;
      if (touchJustUp && press_.control == Control::BattleRow) {
        int start = Layout::listStart(skillItemFocus_, int(list.size()), Layout::kBattleRows);
        chosenIdx = start + press_.index;
      }
      if (chosenIdx >= 0 && chosenIdx < int(list.size())) {
        // Focus even an unaffordable spell so the footer explains why it cannot be used.
        if (skillItemFocus_ != chosenIdx)
          armedRow_ = -1;
        skillItemFocus_ = chosenIdx;
        if (selectingSkill_ && vm.w.actors.at(vm.w.party[vm.fight.actorIdx]).values[3] <
                                   vm.skillSpCost(list[chosenIdx])) {
          out.kind = IntentKind::BattleNavigate;
          return out;
        }
        selectedSkillOrItemId_ = list[chosenIdx];
        pendingAction_ = selectingSkill_ ? 3 : 4;
        int scope = vm.battleScope(pendingAction_, selectedSkillOrItemId_);
        if (scope == 0 || scope == 3) {
          targetingParty_ = scope == 3;
          int first = -1;
          for (int i = 0; i < targetCount(); ++i) {
            if (validTarget(i)) {
              first = i;
              break;
            }
          }
          if (first < 0) {
            targetingParty_ = false;
            return out;
          }
          selectingSkill_ = selectingItem_ = false;
          beginTarget(first);
          return out;
        }
        if (touchJustUp && armedRow_ != selectedSkillOrItemId_) {
          armedRow_ = selectedSkillOrItemId_;
          out.kind = IntentKind::BattleNavigate;
          return out;
        }
        selectingSkill_ = selectingItem_ = false;
        out.kind = IntentKind::BattleCommit;
        out.choice = pendingAction_;
        out.skill = selectedSkillOrItemId_;
        out.target = -1;
        resetBattleSelection();
      }
      return out;
    }

    if (selectingTarget_) {
      if (frame.pressed & btn::kB) {
        cancelTarget();
        return out;
      }
      int d = pressedDir(frame.pressed);
      if (d >= 0) {
        int n = targetCount();
        const int step = (d == 0 || d == 2) ? 1 : -1;
        int next = previewTarget_;
        if (!targetingParty_ && (d == 0 || d == 3)) {
          // Stay in the displayed column, skipping hidden slots and an incomplete last row.
          const int cols = Layout::battleColumns(n), rows = (n + cols - 1) / cols;
          for (int k = 1; k < rows; ++k) {
            int row = (previewTarget_ / cols + step * k + rows) % rows;
            int cand = row * cols + previewTarget_ % cols;
            if (validTarget(cand)) {
              next = cand;
              break;
            }
          }
        }
        // Horizontal travel also connects sparse rows. One-column lists use either axis.
        if (next == previewTarget_) {
          for (int k = 1; k < n; ++k) {
            int cand = (previewTarget_ + step * k + n) % n;
            if (validTarget(cand)) {
              next = cand;
              break;
            }
          }
        }
        previewTarget_ = next;
        previewId_ = targetId(next);
        out.kind = IntentKind::BattlePreviewTarget;
        out.target = previewTarget_;
        return out;
      }
      bool accept = frame.pressed & btn::kA;
      if (touchJustUp) {
        if (press_.control != (targetingParty_ ? Control::Ally : Control::Enemy) ||
            !validTarget(press_.index)) {
          armedEnemy_ = -1;
          return out;
        }
        const int slot = press_.index;
        accept = armedEnemy_ == slot && previewTarget_ == slot;
        if (!accept) {
          armedEnemy_ = previewTarget_ = slot;
          previewId_ = targetId(slot);
          out.kind = IntentKind::BattlePreviewTarget;
          out.target = slot;
          return out;
        }
      }
      if (accept && validTarget(previewTarget_)) {
        out.kind = IntentKind::BattleCommit;
        out.choice = pendingAction_;
        out.target = previewTarget_;
        out.skill = selectedSkillOrItemId_;
        resetBattleSelection();
      }
    } else {
      // Sub-state 0: Top-level battle command selection (0=Attack, 1=Skill, 2=Guard, 3=Escape, 4=Item)
      int d = pressedDir(frame.pressed);
      if (d >= 0) {
        // Follow the two columns, with the shared item command below them.
        static constexpr int next[4][5] = {
            {2, 3, 4, 4, 0}, {1, 0, 3, 2, 2},
            {1, 0, 3, 2, 3}, {4, 4, 0, 1, 2}};
        commandFocus_ = next[d][commandFocus_];
        out.kind = IntentKind::BattleNavigate;
        return out;
      }
      auto activateCmd = [&](int cmd) -> bool {
        if (cmd == 0) {
          const int actor = vm.w.party[vm.fight.actorIdx];
          if (vm.w.actors.at(actor).values[3] < vm.attackSpCost(actor))
            return false;
          pendingAction_ = 0; // Attack
          selectedSkillOrItemId_ = 0;
          int slot = firstPresentFoe(vm);
          if (slot < 0)
            return false;
          if (vm.battleScope(0, 0) == 1) {
            out.kind = IntentKind::BattleCommit;
            out.choice = 0;
            out.target = slot;
            resetBattleSelection();
            return true;
          }
          targetingParty_ = false;
          beginTarget(slot);
          return true;
        }
        if (cmd == 1) {
          auto sks = activeActorBattleSkills(vm);
          if (!sks.empty()) {
            selectingSkill_ = true;
            skillItemFocus_ = 0;
            out.kind = IntentKind::BattleNavigate;
            return true;
          }
          return false;
        }
        if (cmd == 2) {
          // Guard -> core action 1
          out.kind = IntentKind::BattleCommit;
          out.choice = 1;
          resetBattleSelection();
          return true;
        }
        if (cmd == 3) {
          // Escape -> core action 2 (only when escape allowed on first actor)
          if (vm.fight.escape != 0 && vm.fight.plans.empty()) {
            out.kind = IntentKind::BattleCommit;
            out.choice = 2;
            resetBattleSelection();
            return true;
          }
          return false;
        }
        if (cmd == 4) {
          auto its = battleItems(vm);
          if (!its.empty()) {
            selectingItem_ = true;
            skillItemFocus_ = 0;
            out.kind = IntentKind::BattleNavigate;
            return true;
          }
          return false;
        }
        return false;
      };
      if (frame.pressed & btn::kA) {
        if (activateCmd(commandFocus_))
          return out;
      }
      if (touchJustUp && press_.control == Control::Command) {
        commandFocus_ = press_.index;
        if (armedCommand_ != commandFocus_ &&
            (commandFocus_ == 2 || commandFocus_ == 3 ||
             (commandFocus_ == 0 && vm.battleScope(0, 0) == 1))) {
          armedCommand_ = commandFocus_;
          out.kind = IntentKind::BattleNavigate;
          return out;
        }
        armedCommand_ = -1;
        activateCmd(commandFocus_);
      }
      return out;
    }

    return out;
  }

  // Explore / Expanded Map (vm.wait == Wait::End)
  if (vm.wait == Wait::End) {
    if (!mapExpanded && ((frame.pressed & btn::kSelect) || (touchJustUp && press_.is(Control::History)))) {
      clearMapQueue();
      out.kind = IntentKind::OpenBacklog;
      out.value = 1;
      return out;
    }
    if (hasPendingTile_ &&
        (pendingMapId_ != vm.w.map || pendingMapInstance_ != vm.mapInstanceId)) {
      clearMapQueue();
    }

    if (frame.pressed & btn::kY) {
      clearMapQueue();
      out.kind = IntentKind::ToggleExpandMap;
      return out;
    }
    if (frame.pressed & btn::kR) {
      clearMapQueue();
      // If Ruina's native Shift submenu listener (CE 108, sw 79) is active, send RM2k Shift=7!
      if (vm.w.switches[79]) {
        if (!vm.w.switches[5])
          return out;
        out.kind = IntentKind::VmStep;
        out.key = 7;
      } else {
        out.kind = IntentKind::OpenSubMenu;
      }
      return out;
    }
    if (mapExpanded && (frame.pressed & btn::kX)) {
      clearMapQueue();
      out.kind = IntentKind::EnterAnnotation;
      return out;
    }
    if (!vm.w.canMenu && !mapExpanded && ((frame.pressed | frame.held) & btn::kB)) {
      clearMapQueue();
      out.kind = IntentKind::VmStep;
      out.key = 6;
      return out;
    }
    if (frame.pressed & (btn::kB | btn::kX | btn::kStart)) {
      clearMapQueue();
      if (mapExpanded && (frame.pressed & btn::kB)) {
        out.kind = IntentKind::ToggleExpandMap;
      } else if (vm.w.canMenu) {
        out.kind = IntentKind::OpenMainMenu;
      }
      return out;
    }

    // Physical movement/confirm always supersede queued touch walk
    int d = pressedDir(frame.pressed);
    if (d >= 0) {
      clearMapQueue();
      out.kind = IntentKind::VmStep;
      out.dir = d;
      if (frame.held & btn::kA)
        out.key = 5; // Hold A + Dir accelerates cursor via CE 108
      return out;
    }
    if (frame.pressed & btn::kA) {
      clearMapQueue();
      out.kind = IntentKind::VmStep;
      out.confirm = true;
      return out;
    }

    // Touch handling in Explore / Expanded Map
    if (touchJustUp) {
      if (!mapExpanded) {
        if (press_.control == Control::Party && vm.w.canMenu) {
          out.kind = IntentKind::OpenHandbookTab;
          out.value = 3;
        } else if (press_.is(Control::Entry, 3)) {
          clearMapQueue();
          out.kind = IntentKind::ToggleExpandMap;
        } else if (press_.is(Control::Entry, 5)) {
          out.kind = IntentKind::OpenBacklog;
        } else if (press_.control == Control::Entry && vm.w.canMenu) {
          out.kind = press_.index == 6 ? IntentKind::OpenMainMenu : IntentKind::OpenHandbookTab;
          out.value = press_.index;
        }
        return out;
      } else {
        if ((touchDownX_ < 16 && upX - touchDownX_ >= 32) ||
            (touchDownX_ > 304 && touchDownX_ - upX >= 32)) {
          clearMapQueue();
          out.kind = IntentKind::ToggleExpandMap;
          return out;
        }
        if (press_.is(Control::Pen)) {
          if (!Layout::penRect(vm).contains(upX, upY))
            return out;
          clearMapQueue();
          out.kind = IntentKind::EnterAnnotation;
          return out;
        }
        int tx = -1, ty = -1, startX = -1, startY = -1;
        if (Layout::bottomTouchToWorldTile(upX, upY, Layout::mapBounds(vm), tx, ty) &&
            Layout::bottomTouchToWorldTile(touchDownX_, touchDownY_, touchDownBounds_, startX, startY) &&
            startX == tx && startY == ty) {
          if (hasPendingTile_ && pendingTileX_ == tx && pendingTileY_ == ty &&
              queuedDirs_.empty() &&
              isAdjacentFacing(vm.w.x, vm.w.y, vm.w.dir, tx, ty)) {
            clearMapQueue();
            out.kind = IntentKind::VmStep;
            out.confirm = true;
            return out;
          }
          pendingMapId_ = vm.w.map;
          pendingMapInstance_ = vm.mapInstanceId;
          pendingTileX_ = tx;
          pendingTileY_ = ty;
          hasPendingTile_ = true;
          if (!computePath(vm, tx, ty))
            clearMapQueue();
        }
      }
    }

    if (!queuedDirs_.empty() && vm.show.walk.left <= 1) {
      int nextDir = queuedDirs_.front();
      if (!(finalBlockedStep_ && queuedDirs_.size() == 1) &&
          !vm.isTilePassable(vm.w.x, vm.w.y, nextDir)) {
        clearMapQueue();
        return out;
      }
      queuedDirs_.pop_front();
      out.kind = IntentKind::VmStep;
      out.dir = nextDir;
      return out;
    }
  }

  return out;
}

} // namespace ruina::pres
