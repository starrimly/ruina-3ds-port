#include "vm.hpp"
#include "event_media.hpp"
#include "battle_items.hpp"
namespace ruina {
bool VM::partyHasItem(int item) const {
  if (item <= 0)
    return false;
  if (w.items.at(item))
    return true;
  for (int id : w.party) {
    const auto &v = w.actors.at(id).values;
    if (std::find(v.begin() + 10, v.begin() + 15, item) != v.begin() + 15)
      return true;
  }
  return false;
}

namespace {
int inputKey(const Input &in) {
  if (in.key)
    return in.key;
  if (in.dir >= 0 && in.dir < 4)
    return in.dir + 1;
  return in.confirm ? 5 : in.cancel ? 6 : 0;
}

unsigned enabledKeys(const Command &c) {
  const auto enabled = [&](U i) {
    return i < c.args.size() / 4 && c.arg(i) != 0;
  };
  unsigned mask = 0;
  for (unsigned key = 1; key <= 7; ++key) {
    // RM2k has both the old aggregate direction flag and four individual
    // directions. In the Japanese 1.21 pages the aggregate is always zero.
    if (key <= 4 ? (enabled(2) || enabled(key + 5)) : enabled(key - 2))
      mask |= 1u << key;
  }
  return mask;
}

bool acceptsKey(unsigned mask, int key) {
  return key >= 1 && key <= 7 && (mask & (1u << key));
}

bool partyDefeated(const World &world) {
  return std::none_of(world.party.begin(), world.party.end(), [&](int id) {
    return world.actors.at(id).values[2] > 0;
  });
}

struct MidiTempo {
  U tick, usPerQuarter;
};
struct MidiPosition {
  int tick;
  bool finished, credits;
};

// The score position read by the credits is in MIDI ticks. The two songs
// have different PPQ, so wall milliseconds cannot be compared to the cues.
// Set Tempo (FF 51) and the last End Of Track (FF 2F) from the 1.21 files.
template <size_t N>
MidiPosition scoreTime(uint64_t ms60, U ppq, U end, const MidiTempo (&tempo)[N]) {
  uint64_t units = std::min<uint64_t>(ms60, 60000000) * ppq * 1000;
  for (size_t i = 0; i < N; ++i) {
    const U next = i + 1 == N ? end : tempo[i + 1].tick;
    const uint64_t perTick = uint64_t(tempo[i].usPerQuarter) * 60;
    const uint64_t span = uint64_t(next - tempo[i].tick) * perTick;
    if (units < span)
      return {int(tempo[i].tick + units / perTick), false, true};
    units -= span;
  }
  return {int(end), true, true};
}

MidiPosition musicPosition(Bytes track, uint64_t ms60) {
  if (track == "main1") {
    static constexpr MidiTempo main1[] = {
        {0, 428571},      {6240, 431654},   {6720, 437956},   {7200, 431654},
        {8640, 441176},   {9600, 437956},   {9960, 422535},   {10080, 428571},
        {57600, 434782},  {58080, 441176},  {58560, 428571},  {66720, 434782},
        {72000, 437956},  {72960, 428571},  {74880, 444444},  {75120, 428571},
        {75840, 465116},  {76080, 441176},  {76800, 428571},  {105120, 431654},
        {105360, 437956}, {105600, 454545}, {105840, 461538}, {106080, 441176},
        {106560, 750000}, {107040, 697674}, {109440, 705882}, {109680, 750000},
        {109920, 722891}, {110400, 750000}, {110880, 789473}, {111360, 923076},
        {111840, 428571}, {127680, 434782}, {127920, 425531}, {128400, 441176}};
    return scoreTime(ms60, 480, 131040, main1);
  }
  if (track == "overture") {
    static constexpr MidiTempo overture[] = {
        {0, 750000}, {7678, 625000}, {7680, 750000},
        {8076, 923077}, {8158, 750000}, {8160, 428571}};
    return scoreTime(ms60, 120, 51478, overture);
  }
  // The other first-play checks in this data set use two fixed-tempo
  // fanfares or silence. A missing/unknown cue must never stall an event.
  bool finished = true;
  if (track == "Jファンファーレ1")
    finished = ms60 * 1600 >= uint64_t(1235) * 666666;
  if (track == "Jファンファーレ2")
    finished = ms60 * 1600 >= uint64_t(2327) * 428571;
  return {int(std::min<uint64_t>(999999, ms60 / 60)), finished, false};
}

// A pure "forget skill v; if v <= min break; else --v" loop can remove
// the entire interval at once. Ruina runs this 410 times for each of 120
// actors on replay. Keep the ordinary branch and break, including the final
// value of v, without weakening the runaway-script guard for other loops.
int forgetLowerBound(const std::vector<Command> &code, U pc, int hi) {
  if (pc < 2 || pc + 9 > code.size() || hi > 999999)
    return hi;
  const auto *loop = code.data() + pc - 2;
  constexpr U ops[] = {12210, 10440, 12010, 12220, 10, 22010,
                       10220, 10, 22011, 10, 22210};
  constexpr U depth[] = {0, 1, 1, 2, 2, 1, 2, 2, 1, 1, 0};
  for (U i = 0; i < std::size(ops); ++i)
    if (loop[i].op != ops[i] || loop[i].depth != loop[0].depth + depth[i])
      return hi;
  const auto &skill = loop[1], &test = loop[2], &dec = loop[6];
  const int v = skill.arg(4);
  if (skill.arg(0) == 2 && skill.arg(1) == v)
    return hi; // Varying the skill must not change the target.
  if (test.arg(0) != 1 || test.arg(1) != v || test.arg(2) != 0 ||
      test.arg(4) != 2 || dec.arg(0) != 0 || dec.arg(1) != v ||
      dec.arg(3) != 2 || dec.arg(4) != 0 || dec.arg(5) != 1)
    return hi;
  const int lo = test.arg(3);
  return lo > 0 && lo < hi ? lo : hi;
}
} // namespace

void VM::tick(Input in) {
  if (in.language) {
    language = (language + 1) % 3;
    in = {};
  }
  if (overlayPaused) {
    effects.clear();
    return;
  }
  ++ticks;
  effects.clear();
  // Exploration consumes interaction and movement itself. Only explicit
  // polling keys (such as Shift) should also reach the parallel pages.
  liveKeyState = in.key;
  updateVisualTimers();
  if (show.hero.left) --show.hero.left;
  if (!show.hero.left && !w.route.empty()) {
    int step = w.route.front();
    w.route.pop_front();
    int op = step & 255;
    const int x = w.x, y = w.y;
    routeStep(op, step >> 8);
    if (op == 23) show.hero.left = 20;
    else if (op <= 11) {
      show.hero.left = 128 >> std::clamp(w.speed,1,6);
      if (x != int(w.x) || y != int(w.y)) {
        show.walk.begin(int(w.x)-x,int(w.y)-y,false);
        show.walk.left = show.walk.duration = show.hero.left;
      }
    }
  }
  for (auto &t : w.timers)
    if (t.running && t.frames > 0 && wait != Wait::Title &&
        (wait != Wait::Battle || t.inBattle) && --t.frames == 0)
      t.running = false;
  if (waitMove && wait == Wait::Run) {
    if (moving())
      return;
    waitMove = false;
  }
  if (wait == Wait::Title)
    return;
  if (wait == Wait::Shop) {
    if (in.token != token)
      return;
    if (in.cancel || in.choice == 2) {
      wait = Wait::Run;
    } else if (in.choice == 0 || in.choice == 1) {
      int id = in.target, qty = std::clamp(in.number ? in.number : 1, 1, 99);
      bool listed =
          std::find(shop.items.begin(), shop.items.end(), id) != shop.items.end();
      if (id > 0 && id < int(w.items.size())) {
        int price = int(word(boot.get(50000 + id), 20));
        if (in.choice == 0 && listed && shop.type != 2 &&
            int64_t(price) * qty <= w.gold && w.items[id] + qty <= 99) {
          w.gold -= price * qty;
          w.items[id] += qty;
        } else if (in.choice == 1 && canSell(id) && w.items[id] >= qty) {
          w.items[id] -= qty;
          w.gold = std::min(999999, w.gold + price / 2 * qty);
        }
      }
      return;
    } else
      return;
  }
  if (wait == Wait::Number) {
    if (in.token != token || !in.confirm)
      return;
    int top = 1;
    for (int i = 0; i < numDigits; i++)
      top *= 10;
    w.var(numVar) = std::clamp(in.number, 0, top - 1);
    wait = Wait::Run;
  }
  if (wait == Wait::Key) {
    if (in.token != token)
      return;
    const int key = inputKey(in);
    if (!acceptsKey(keyMask, key))
      return;
    w.var(keyVar) = key;
    keyMask = 0;
    wait = Wait::Run;
  }
  if (wait == Wait::SaveMenu) {
    if (in.token != token || !(in.confirm || in.cancel))
      return;
    if (in.confirm)
      ++w.saveCount;
    wait = Wait::Run;
  }
  if (wait == Wait::End) {
    // An idle frame (token zero) and an uneventful step still advance
    // parallel pages. Never turn stale confirmation into a new key edge.
    if (in.token != token || !explore(in)) {
      if (in.token != token)
        liveKeyState = 0;
      tickParallelSlots();
      liveKeyState = 0;
      return;
    }
  }
  if (wait == Wait::Battle) {
    if (in.token != token || !turn(in))
      return;
    if (wait != Wait::Run)
      return;
  }
  if (wait == Wait::Time) {
    const bool credits = !fight.active && musicPosition(w.bgm.text, bgmClock60).credits;
    // The passive input for a hold-to-skip prompt must not turn into a
    // fresh exploration/submenu press when a different event finishes.
    if (!credits || in.token != token)
      liveKeyState = 0;
    if (--remaining) {
      // An explicit wait suspends its own interpreter, not the parallel
      // animation and hold-to-skip events advancing on the same map.
      if (credits) {
        tickParallelSlots();
        liveKeyState = 0;
      }
      return;
    }
    wait = Wait::Run;
  }
  if (wait != Wait::Run) {
    if (in.token != token)
      return;
    if (wait == Wait::Text && !in.confirm)
      return;
    if (wait == Wait::Name) {
      if (!in.confirm || in.name.size() > 48)
        return;
      if (!in.name.empty()) {
        w.names.at(actor) = in.name;
        playerRenamedActors.insert(actor);
      }
    }
    if (wait == Wait::Choice) {
      if (in.cancel && !cancel)
        return;
      int select = in.cancel ? cancel - 1 : in.choice;
      auto it = std::find_if(options.begin(), options.end(),
                             [&](auto &o) { return o.id == select; });
      if (it == options.end() || (!in.cancel && select == 4))
        return;
      stack.back().pc = it->pc;
      options.clear();
    }
    text.clear();
    wait = Wait::Run;
  }
  for (int budget = 0; budget < 128 && wait == Wait::Run; budget++) {
    if (stack.empty()) {
      if (explore({}))
        continue;
      pause(Wait::End);
      break;
    }
    auto &f = stack.back();
    auto &code = page(f.id);
    if (f.pc == code.size()) {
      stack.pop_back();
      if (fight.active && stack.size() == fight.baseStack) {
        if (fight.abort || fight.presentCount() == 0) {
          finishBattle();
          continue;
        }
        if (checkTroopPages())
          continue;
        // A turn page may have been queued before the defeat check, and
        // late pages can still revive the party. Settle after the last one.
        if (partyDefeated(w)) {
          finishBattle();
          continue;
        }
        pause(Wait::Battle);
        break;
      }
      continue;
    }
    check(f.pc < code.size(), "invalid pc");
    lastPage = f.id;
    lastPC = f.pc;
    auto &c = code[f.pc++];
    lastOp = c.op;
    hits[c.op]++;
    check(++busy < 100000, "no progress");
    execStack = &stack;
    execWaitFrames = nullptr;
    execIsParallel = false;
    execYielded = false;
    execute(c);
    if (waitMove)
      break;
  }
  if (wait == Wait::End || wait == Wait::Time || wait == Wait::Run) {
    tickParallelSlots();
  }
  liveKeyState = 0;
}

int VM::pictureValue(int id, const Effect &picture, size_t index, int fallback) const {
  if (index >= picture.args.size())
    return fallback;
  int target = picture.args[index];
  auto it = pictureMotions.find(id);
  if (it == pictureMotions.end() || index >= it->second.start.size())
    return target;
  const auto &m = it->second;
  return int((int64_t(m.start[index]) * (m.duration - m.elapsed) +
              int64_t(target) * m.elapsed) / m.duration);
}

int VM::transition(int slot) const {
  auto it = w.settings.find(1069000 + slot);
  return it != w.settings.end() && it->second.args.size() >= 2
             ? it->second.args[1] : media::transitions[slot];
}

void VM::reveal(int slot) {
  if (screenFaded)
    return;
  const int out = transition(slot - 1), in = transition(slot);
  show.fadeType = in;
  show.fadeLeft = show.fadeDuration = in < 19 ? 24 : out < 19 ? 12 : 0;
}

void VM::animationFrame() {
  auto *clip = media::find(show.animation);
  if (!clip || show.frame >= clip->frames * 3) {
    show.animation = 0;
    return;
  }
  if (show.frame % 3) return;
  for (int i = 0; i < clip->timings; ++i) {
    auto &cue = clip->cues[i];
    if (cue.frame != show.frame / 3) continue;
    if (cue.sound[0] && std::string_view(cue.sound) != "(OFF)")
      effects.push_back({11550, cue.sound, {cue.volume, cue.tempo, cue.balance}});
    if (cue.scope == 2) {
      flashR = cue.r * 255 / 31;
      flashG = cue.g * 255 / 31;
      flashB = cue.b * 255 / 31;
      flashAlpha = cue.power * 255 / 31;
      flashTotal = flashRem = 6;
    }
    if (cue.shake) {
      shakePower = 3;
      shakeSpeed = 5;
      shakeRem = 12;
    }
  }
}

bool VM::moving() const {
  if (!w.route.empty() || show.hero.left) return true;
  for (const auto &entry : show.actors)
    if (entry.second.left || !entry.second.steps.empty()) return true;
  return false;
}

void VM::moveEvents() {
  for (auto &[id, m] : show.actors) {
    if (m.left && --m.left) continue;
    while (!m.steps.empty() && !m.left) {
      int step = m.steps.front(), op = step & 255;
      m.steps.pop_front();
      if (op <= 7 || op == 9) {
        auto [x, y] = where(id);
        if (op == 9) {
          int dx = int(w.x) - x, dy = int(w.y) - y;
          if (!dx && !dy) continue;
          op = std::abs(dx) > std::abs(dy) ? (dx > 0 ? 1 : 3) : (dy > 0 ? 2 : 0);
        }
        static constexpr int dx[] = {0,1,0,-1,1,1,-1,-1}, dy[] = {-1,0,1,0,-1,1,1,-1};
        if (!m.locked) {
          if (op < 4) m.dir = op;
          else if (m.dir == (dx[op] > 0 ? 3 : 1)) m.dir = 4 - m.dir;
          else if (m.dir == (dy[op] > 0 ? 0 : 2)) m.dir = 2 - m.dir;
        }
        auto bounds = boot.get(30000 + w.map);
        if (U(x + dx[op]) >= word(bounds) || U(y + dy[op]) >= word(bounds,4)) continue;
        m.dx = dx[op]; m.dy = dy[op];
        w.eventPos[{w.map,id}] = {x+m.dx, y+m.dy};
        m.left = m.duration = 128 >> m.speed;
      } else if (op >= 12 && op <= 15) m.dir = op - 12;
      else if (op == 23) { m.dx = m.dy = 0; m.left = m.duration = 20; }
      else if (op == 26 || op == 27) m.locked = op == 26;
      else if (op == 28 || op == 29) m.speed = std::clamp(m.speed + (op == 28 ? 1 : -1), 1, 6);
      else if (op == 32 || op == 33) w.sw(step >> 8) = op == 32;
      else if (op == 34) m.graphic = step >> 8;
      else if (op == 36 || op == 37) m.through = op == 36;
      else if (op == 38 || op == 39) m.animate = op == 38;
      else if (op == 40 || op == 41) m.opacity = std::clamp(m.opacity + (op == 40 ? -32 : 32), 0, 255);
    }
  }
}

void VM::updateVisualTimers() {
  moveEvents();
  if (show.walk.left) --show.walk.left;
  if (show.victory) --show.victory;
  if (show.fadeLeft) --show.fadeLeft;
  if (show.animation) {
    ++show.frame;
    animationFrame();
  }
  auto &cam = show.camera;
  if (cam.left) {
    --cam.left;
    cam.x = cam.tx + (cam.sx - cam.tx) * cam.left / cam.duration;
    cam.y = cam.ty + (cam.sy - cam.ty) * cam.left / cam.duration;
  }
  // Credits read the millisecond position even on machines with no DSP.
  // Keep the cue clock deterministic at the interpreter's 60 Hz.
  const int tempo = w.bgm.args.size() > 2 ? std::clamp(w.bgm.args[2], 50, 200) : 100;
  bgmClock60 += 10 * tempo;
  for (auto it = pictureMotions.begin(); it != pictureMotions.end();) {
    if (++it->second.elapsed >= it->second.duration)
      it = pictureMotions.erase(it);
    else
      ++it;
  }
  if (screenToneRem > 0) {
    --screenToneRem;
    if (screenToneRem == 0 || screenToneTotal <= 0) {
      screenToneR = screenToneTargetR;
      screenToneG = screenToneTargetG;
      screenToneB = screenToneTargetB;
      screenToneS = screenToneTargetS;
    } else {
      int done = screenToneTotal - screenToneRem;
      screenToneR = screenToneStartR +
                    (screenToneTargetR - screenToneStartR) * done / screenToneTotal;
      screenToneG = screenToneStartG +
                    (screenToneTargetG - screenToneStartG) * done / screenToneTotal;
      screenToneB = screenToneStartB +
                    (screenToneTargetB - screenToneStartB) * done / screenToneTotal;
      screenToneS = screenToneStartS +
                    (screenToneTargetS - screenToneStartS) * done / screenToneTotal;
    }
  }
  if (flashRem > 0) {
    --flashRem;
    if (flashRem == 0 || flashTotal <= 0) {
      flashAlpha = 0;
    } else {
      flashAlpha = uint8_t(int(flashAlpha) * flashRem / (flashRem + 1));
    }
  } else {
    flashAlpha = 0;
  }
  if (shakeRem > 0) {
    --shakeRem;
    int amp = std::clamp(shakePower, 1, 9) * 2;
    int period = std::max(1, 10 - std::clamp(shakeSpeed, 1, 9));
    shakeOffsetX = ((shakeRem / period) & 1) ? amp : -amp;
    if (shakeRem == 0)
      shakeOffsetX = 0;
  } else {
    shakeOffsetX = 0;
  }
}

void VM::syncParallelSlots() {
  if (!autoScanned) {
    boot.each([&](U k, Bytes v) {
      if (k > 15000 && k < 16000 && word(v, 4) && word(v, 12)) {
        if (word(v) == 3)
          autoCommon.push_back(k - 15000);
        else if (word(v) == 4)
          parallelCommon.push_back(k - 15000);
      }
    });
    autoScanned = true;
  }
  std::vector<std::tuple<bool, U, U>> desired;
  for (U cid : parallelCommon) {
    auto meta = boot.get(15000 + cid);
    if (w.sw(int(word(meta, 8)))) {
      U pg = word(meta, 12);
      if (pg)
        desired.emplace_back(true, cid, pg);
    }
  }
  auto info = boot.get(30000 + w.map);
  auto data = boot.get(60000 + w.map);
  U width = word(info), height = word(info, 4), cells = width * height;
  U offset = 306 + 4 * cells;
  if (data.size() >= offset && (data.size() - offset) % 52 == 0) {
    U last = 0;
    for (size_t i = offset; i < data.size(); i += 52) {
      auto row = data.substr(i, 52);
      auto a = [&](int n) { return int32_t(word(row, 4 * n)); };
      U evId = word(row);
      if (evId == last || erased.count(evId))
        continue;
      if ((a(6) && !w.sw(a(6))) || (a(7) && !w.sw(a(7))) ||
          (a(8) && w.var(a(8)) < a(11)))
        continue;
      if (a(9) &&
          std::find(w.party.begin(), w.party.end(), a(9)) == w.party.end())
        continue;
      if (a(10) && !partyHasItem(a(10)))
        continue;
      if (a(12) >= 0 && w.timers[0].frames > a(12) * 60)
        continue;
      last = evId;
      if (word(row, 12) == 4 && word(row, 20) != 0)
        desired.emplace_back(false, evId, word(row, 20));
    }
  }
  std::vector<ParallelSlot> nextSlots;
  for (auto &[isC, key, pgId] : desired) {
    // The foreground owns the entire call chain until an interaction returns.
    if (!stack.empty() && stack.front().id == pgId)
      continue;
    auto it = std::find_if(parallelSlots.begin(), parallelSlots.end(),
                           [&](const ParallelSlot &s) {
                             return s.isCommon == isC && s.key == key &&
                                    s.pageId == pgId;
                           });
    if (it != parallelSlots.end() && !it->frames.empty()) {
      nextSlots.push_back(std::move(*it));
    } else {
      ParallelSlot s;
      s.key = key;
      s.pageId = pgId;
      s.isCommon = isC;
      s.active = true;
      page(pgId);
      s.frames.push_back({pgId, 0});
      nextSlots.push_back(std::move(s));
    }
  }
  parallelSlots = std::move(nextSlots);
}

void VM::tickParallelSlots() {
  syncParallelSlots();
  if (parallelSlots.empty())
    return;
  const bool credits = wait == Wait::Time && musicPosition(w.bgm.text, bgmClock60).credits;
  const int heldKey = credits ? liveKeyState : 0;
  for (auto &s : parallelSlots) {
    if (wait != Wait::End || s.keyToken != token || ticks - s.keyTick >= 8)
      s.bufferedKey = 0;
    if (wait == Wait::End && liveKeyState) {
      s.bufferedKey = liveKeyState;
      s.keyToken = token;
      s.keyTick = ticks;
    }
    if (s.waitFrames > 0)
      --s.waitFrames;
  }
  U quota = std::max<U>(1, parallelQuota);
  std::vector<bool> done(parallelSlots.size(), false);
  for (size_t i = 0; i < parallelSlots.size(); ++i) {
    if (parallelSlots[i].waitFrames > 0 || parallelSlots[i].frames.empty())
      done[i] = true;
  }
  // Execute deterministic round-robin slices up to per-slot tick budget (max 64 steps per slot per tick)
  std::vector<U> tickSteps(parallelSlots.size(), 0);
  bool anyPending = true;
  U prevEv = currentEvent;
  while (anyPending) {
    anyPending = false;
    U sliceBudget = quota;
    ++parallelSlices;
    for (size_t i = 0; i < parallelSlots.size() && sliceBudget > 0; ++i) {
      if (done[i])
        continue;
      auto &s = parallelSlots[i];
      if (s.waitFrames > 0 || tickSteps[i] >= 64) {
        done[i] = true;
        continue;
      }
      anyPending = true;
      while (!done[i] && sliceBudget > 0 && tickSteps[i] < 64) {
        if (s.frames.empty()) {
          s.frames.push_back({s.pageId, 0});
          done[i] = true;
          break;
        }
        auto &fr = s.frames.back();
        const auto &code = page(fr.id);
        if (fr.pc >= code.size()) {
          if (s.frames.size() > 1) {
            s.frames.pop_back();
          } else {
            fr.pc = 0;
            done[i] = true;
            break;
          }
          continue;
        }
        const auto &cmd = code[fr.pc];
        // An interactive command needs a live foreground stack for the
        // response (including choice branches). A transfer can invalidate
        // parallelSlots too, so defer it to the same safe execution point.
        const bool interactive =
            cmd.op == 10110 || cmd.op == 10140 || cmd.op == 10150 ||
            cmd.op == 10710 || cmd.op == 10720 || cmd.op == 10740 ||
            cmd.op == 10810 || cmd.op == 10830 || cmd.op == 11910 ||
            cmd.op == 12510 || cmd.op == 12420;
        auto foreground = [&]() {
          stack.swap(s.frames);
          currentEvent = s.isCommon ? 0 : s.key;
          execStack = &stack;
          execWaitFrames = nullptr;
          execIsParallel = false;
          execYielded = false;
          pause(Wait::Run);
        };
        if (interactive || (cmd.op == 11610 && (!credits || cmd.arg(1)))) {
          if (!stack.empty() || wait != Wait::End) {
            ++s.noProgressTicks;
            done[i] = true;
            break;
          }
          if (interactive || cmd.arg(1)) {
            foreground();
            return;
          }
        }
        ++fr.pc;
        ++tickSteps[i];
        ++s.stepsTotal;
        --sliceBudget;
        hits[cmd.op]++;
        execStack = &s.frames;
        execWaitFrames = &s.waitFrames;
        execIsParallel = true;
        execYielded = false;
        currentEvent = s.isCommon ? 0 : s.key;
        liveKeyState = credits ? heldKey : s.bufferedKey;
        execute(cmd);
        if (wait == Wait::Title) {
          execStack = &stack;
          execWaitFrames = nullptr;
          execIsParallel = execYielded = false;
          currentEvent = prevEv;
          parallelSlots.clear();
          return;
        }
        if (!credits && cmd.op == 11610 && liveKeyState &&
            w.var(cmd.arg(0)) == liveKeyState) {
          s.bufferedKey = 0;
          // Hand off a Shift activation before the menu setup executes, so
          // normal exploration cannot interleave with its nested calls.
          if (liveKeyState == 7) {
            foreground();
            return;
          }
        }
        if (s.waitFrames > 0 || execYielded) {
          done[i] = true;
          break;
        }
      }
      if (tickSteps[i] >= 64) {
        ++s.noProgressTicks;
        ++parallelLoops;
        done[i] = true;
      }
    }
  }
  currentEvent = prevEv;
  execStack = &stack;
  execWaitFrames = nullptr;
  execIsParallel = false;
  execYielded = false;
}

void VM::branch(const Command &c, bool yes) {
  if (yes)
    return;
  auto &st = execStack ? *execStack : stack;
  auto &f = st.back();
  auto &code = page(f.id);
  for (; f.pc < code.size();) {
    auto &t = code[f.pc++];
    if (t.depth != c.depth)
      continue;
    if ((c.op == 12010 && t.op == 22010) ||
        ((c.op == 12010 || c.op == 22010) && t.op == 22011) ||
        (c.op == 13310 && t.op == 23310) ||
        ((c.op == 13310 || c.op == 23310) && t.op == 23311) ||
        (c.op == 20140 && t.op == 20141))
      return;
  }
  throw std::runtime_error("unclosed branch");
}

bool VM::test(const Command &c) {
  auto a = [&](U i) { return c.arg(i); };
  switch (a(0)) {
  case 0:
    return w.sw(a(1)) == (a(2) == 0);
  case 1: {
    int l = w.var(a(1)), r = a(2) ? w.var(a(3)) : a(3);
    switch (a(4)) {
    case 0:
      return l == r;
    case 1:
      return l >= r;
    case 2:
      return l <= r;
    case 3:
      return l > r;
    case 4:
      return l < r;
    case 5:
      return l != r;
    }
    break;
  }
  case 2: {
    int secs = (w.timers[0].frames + 59) / 60;
    return a(2) == 0 ? secs >= a(1) : secs <= a(1);
  }
  case 3:
    return a(2) == 0 ? w.gold >= a(1) : w.gold <= a(1);
  case 4: {
    // An equipped relic still belongs to the active party. The spring equips
    // the shard immediately, before the crystal and final battle check it.
    const int item = a(1);
    return partyHasItem(item) == (a(2) == 0);
  }
  case 6:
    check(a(1) == 10001, "facing target");
    return w.dir == a(2);
  case 9:
    return musicPosition(w.bgm.text, bgmClock60).finished;
  case 5: {
    int id = a(1);
    if (a(2) == 0)
      return std::find(w.party.begin(), w.party.end(), id) != w.party.end();
    if (!w.actors.count(id))
      return false;
    auto &actor = w.actors.at(id);
    if (a(2) == 1)
      return w.names.at(id) == c.text;
    if (a(2) == 2)
      return actor.values[0] >= a(3);
    if (a(2) == 3)
      return actor.values[2] >= a(3);
    if (a(2) == 4)
      return actor.skills.count(a(3));
    if (a(2) == 5)
      return std::find(actor.values.begin() + 10, actor.values.end(), a(3)) !=
             actor.values.end();
    if (a(2) == 6)
      return actor.states.count(a(3));
    break;
  }
  }
  throw std::runtime_error("unsupported condition " + std::to_string(a(0)));
}

void VM::variables(const Command &c) {
  auto a = [&](U i) { return c.arg(i); };
  check(a(0) >= 0 && a(0) <= 2, "target mode");
  int lo = a(0) == 2 ? w.var(a(1)) : a(1), hi = a(0) == 1 ? a(2) : lo;
  check(lo > 0 && hi >= lo && hi < int(w.vars.size()), "variable range");
  int64_t rhs = 0;
  switch (a(4)) {
  case 0:
    rhs = a(5);
    break;
  case 1:
    rhs = w.var(a(5));
    break;
  case 2:
    rhs = w.var(w.var(a(5)));
    break;
  case 3:
    rhs = w.random(a(5), a(6));
    break;
  case 4: {
    check(a(6) == 0 || a(6) == 1, "item count mode");
    rhs = a(6) ? 0 : w.items.at(a(5));
    if (a(6))
      for (int id : w.party)
        for (int j = 10; j < 15; j++)
          rhs += w.actors.at(id).values[j] == a(5);
    break;
  }
  case 5: {
    int id = a(5) ? a(5) : w.hero(), stat = a(6);
    auto &v = w.actors.at(id).values;
    rhs = v.at(stat);
    if (stat >= 6 && stat <= 9) {
      for (int j = 10; j < 15; j++)
        if (v[j])
          rhs += int32_t(word(boot.get(50000 + v[j]), 4 * (stat - 5)));
      rhs = std::clamp<int64_t>(rhs, 1, 999);
    }
    break;
  }
  case 6: {
    auto [px, py] = where(a(5));
    switch (a(6)) {
    case 0:
      rhs = w.map;
      break;
    case 1:
      rhs = px;
      break;
    case 2:
      rhs = py;
      break;
    case 3: {
      check(a(5) == 10001, "event facing");
      static constexpr int rm[] = {8, 6, 2, 4};
      rhs = rm[w.dir];
      break;
    }
    case 4:
      rhs = int(px) * 16 + 8 - cameraOrigin(true).first;
      break;
    case 5:
      rhs = int(py) * 16 + 16 - cameraOrigin(true).second;
      break;
    default:
      throw std::runtime_error("character property");
    }
    break;
  }
  case 7:
    switch (a(5)) {
    case 0:
      rhs = w.gold;
      break;
    case 1:
      rhs = (w.timers[0].frames + 59) / 60;
      break;
    case 2:
      rhs = int(w.party.size());
      break;
    case 3:
      rhs = w.saveCount;
      break;
    case 4:
      rhs = w.battleCount;
      break;
    case 5:
      rhs = w.winCount;
      break;
    case 6:
      rhs = w.defeatCount;
      break;
    case 7:
      rhs = w.escapeCount;
      break;
    case 8:
      rhs = musicPosition(w.bgm.text, bgmClock60).tick;
      break;
    default:
      throw std::runtime_error("other source");
    }
    break;
  case 8: {
    check(fight.active && a(5) >= 0 && a(5) < int(fight.foes.size()),
          "enemy source");
    auto &f = fight.foes[a(5)];
    auto enemy = boot.get(100000 + f.enemy);
    switch (a(6)) {
    case 0:
      rhs = f.hp;
      break;
    case 1:
      rhs = f.sp;
      break;
    case 2:
      rhs = f.maxHp;
      break;
    case 3:
      rhs = f.maxSp;
      break;
    case 4:
    case 5:
    case 6:
    case 7:
      rhs = int(word(enemy, 4 * (a(6) - 2)));
      break;
    default:
      throw std::runtime_error("enemy stat");
    }
    break;
  }
  default:
    throw std::runtime_error("unsupported variable source " +
                             std::to_string(a(4)));
  }
  for (int id = lo; id <= hi; id++) {
    int64_t value = w.var(id);
    switch (a(3)) {
    case 0:
      value = rhs;
      break;
    case 1:
      value += rhs;
      break;
    case 2:
      value -= rhs;
      break;
    case 3:
      value *= rhs;
      break;
    case 4:
      if (rhs)
        value /= rhs;
      break;
    case 5:
      if (rhs)
        value %= rhs;
      break;
    default:
      throw std::runtime_error("bad arithmetic");
    }
    w.var(id) = int(std::clamp<int64_t>(value, -999999, 999999));
  }
}

bool VM::partyAllDead() const {
  return !w.party.empty() && std::all_of(w.party.begin(), w.party.end(), [&](int id) {
    const auto &actor = w.actors.at(id);
    return actor.values[2] <= 0 || actor.states.count(1);
  });
}

void VM::checkMapDefeat() {
  if (!fight.active && partyAllDead()) {
    stack.clear();
    show.gameOver = true;
    pause(Wait::Title);
  }
}

void VM::execute(const Command &c) {
  auto &st = execStack ? *execStack : stack;
  auto &f = st.back();
  auto &code = page(f.id);
  auto pushToActive = [&](U id) {
    check(st.size() < 64, "call depth");
    page(id);
    st.push_back({id, 0});
  };
  auto a = [&](U n) { return c.arg(n); };
  auto delay = [&](int frames) {
    if (frames <= 0) return;
    if (execIsParallel && execWaitFrames) {
      *execWaitFrames = U(frames);
      execYielded = true;
    } else {
      remaining = U(frames);
      pause(Wait::Time);
    }
  };
  switch (c.op) {
  case 10:
  case 12410:
  case 22410:
  case 12110:
  case 22011:
  case 20141:
  case 12210:
    return;
  case 12010:
    branch(c, test(c));
    return;
  case 22010:
  case 20140:
    branch(c, false);
    return;
  case 12120:
    for (U i = 0; i < code.size(); i++)
      if (code[i].op == 12110 && code[i].arg(0) == a(0)) {
        f.pc = i + 1;
        return;
      }
    // Map 49, event 10 jumps to absent label 20 after a scripted loss.
    // Keep the next command on this page, including any branch terminator.
    return;
  case 22210:
    for (U i = f.pc - 1; i > 0; i--)
      if (code[i - 1].op == 12210 && code[i - 1].depth == c.depth) {
        f.pc = i;
        return;
      }
    throw std::runtime_error("loop start");
  case 12220:
    while (f.pc < code.size()) {
      auto &t = code[f.pc++];
      if (t.op == 22210 && t.depth < c.depth)
        return;
    }
    throw std::runtime_error("loop end");
  case 11930:
    w.canSave = a(0) != 0;
    return;
  case 12320:
    if (U owner = callingEvent())
      erased.insert(owner);
    return;
  case 12310:
    st.pop_back();
    if (!execIsParallel && fight.active && st.size() == fight.baseStack) {
      if (fight.abort || fight.presentCount() == 0)
        finishBattle();
      else if (!checkTroopPages()) {
        if (partyDefeated(w))
          finishBattle();
        else
          pause(Wait::Battle);
      }
    }
    return;
  case 12330: {
    if (a(0) == 0) {
      check(a(1) > 0 && a(1) < 10000, "common id");
      auto id = word(boot.get(10000 + a(1)));
      if (id)
        pushToActive(id);
      return;
    }
    check(a(0) == 1 || a(0) == 2, "map event call mode");
    int ev = a(0) == 1 ? a(1) : w.var(a(1));
    int pg = a(0) == 1 ? a(2) : w.var(a(2));
    if (ev == 10005)
      ev = int(callingEvent());
    auto tbl = boot.get(65000 + w.map);
    for (size_t off = 0; off + 12 <= tbl.size(); off += 12) {
      if (int(word(tbl, off)) == ev && int(word(tbl, off + 4)) == pg) {
        U id = word(tbl, off + 8);
        if (id)
          pushToActive(id);
        return;
      }
    }
    throw std::runtime_error("missing map event call target");
  }
  case 12510:
  case 12420:
    show.gameOver = c.op == 12420;
    pause(Wait::Title);
    return;
  case 10110:
    text = c.text;
    while (f.pc < code.size() && code[f.pc].op == 20110 &&
           code[f.pc].depth == c.depth) {
      text += '\n';
      text += code[f.pc++].text;
      hits[20110]++;
    }
    pause(Wait::Text);
    return;
  case 10140: {
    cancel = a(0);
    options.clear();
    for (U i = f.pc; i < code.size(); i++) {
      auto &t = code[i];
      if (t.depth != c.depth)
        continue;
      if (t.op == 20141) {
        check(!options.empty(), "empty choice");
        pause(Wait::Choice);
        return;
      }
      check(t.op == 20140 && t.arg(0) >= 0 && t.arg(0) <= 4, "choice layout");
      options.push_back({t.arg(0), i + 1, std::string(t.text)});
    }
    throw std::runtime_error("missing choice end");
  }
  case 10210: {
    int lo = a(0) == 2 ? w.var(a(1)) : a(1), hi = a(0) == 1 ? a(2) : lo;
    check(lo > 0 && hi >= lo && hi < int(w.switches.size()) && a(3) >= 0 &&
              a(3) <= 2,
          "switch range");
    for (int i = lo; i <= hi; i++)
      w.switches[i] = a(3) == 2 ? !w.switches[i] : a(3) == 0;
    return;
  }
  case 10220:
    variables(c);
    return;
  case 10330: {
    int id = a(1) ? w.var(a(2)) : a(2);
    check(w.names.count(id), "party actor");
    auto it = std::find(w.party.begin(), w.party.end(), id);
    if (!a(0) && it == w.party.end() && w.party.size() < 4)
      w.party.push_back(id);
    else if (a(0) && it != w.party.end())
      w.party.erase(it);
    return;
  }
  case 10320: {
    int id = a(1) ? w.var(a(2)) : a(2);
    auto &n = w.items.at(id);
    int64_t amount = a(3) ? w.var(a(4)) : a(4);
    n = int(std::clamp<int64_t>(n + (a(0) ? -amount : amount), 0, 99));
    return;
  }
  case 10440:
  case 10450:
  case 10480:
  case 10490: {
    std::vector<int> targets = w.party;
    if (a(0) == 1)
      targets = {a(1)};
    else if (a(0) == 2)
      targets = {w.var(a(1))};
    else
      check(a(0) == 0, "actor mode");
    if (c.op == 10440 && a(2) && a(3) && !execIsParallel) {
      auto &skill = w.var(a(4));
      const int lo = forgetLowerBound(code, f.pc, skill);
      if (lo < skill) {
        for (int id : targets) {
          if (a(0) == 2 && !w.actors.count(id))
            continue;
          auto &skills = w.actors.at(id).skills;
          skills.erase(skills.lower_bound(lo), skills.upper_bound(skill));
        }
        const U repeats = U(skill - lo);
        for (U op : {10440, 12010, 10220, 10, 22011, 10, 22210})
          hits[op] += repeats;
        skill = lo;
        return;
      }
    }
    for (int id : targets) {
      if (a(0) == 2 && !w.actors.count(id))
        continue;
      auto &hero = w.actors.at(id);
      if (c.op == 10490) {
        hero.values[2] = hero.values[4];
        hero.values[3] = hero.values[5];
        hero.states.clear();
        continue;
      }
      if (c.op == 10480) {
        int state = a(3);
        if (a(2)) {
          hero.states.erase(state);
          if (state == 1 && hero.values[2] <= 0)
            hero.values[2] = 1;
        } else {
          if (state == 1) {
            hero.states.clear();
            hero.values[2] = 0;
          }
          hero.states.insert(state);
        }
        continue;
      }
      int value = (c.op == 10450 && a(2)) ? 0 : a(3) ? w.var(a(4)) : a(4);
      if (c.op == 10440) {
        if (a(2))
          hero.skills.erase(value);
        else
          hero.skills.insert(value);
        continue;
      }
      int item = a(2) ? 0 : value;
      if (a(2) && a(3) == 5) {
        // Unequip all 5 slots (RM2k ChangeEquipment unequip-all mode).
        for (int s = 0; s < 5; ++s) {
          auto &old = hero.values[10 + s];
          if (old) {
            w.items.at(old) = std::min(99, w.items.at(old) + 1);
            old = 0;
          }
        }
        continue;
      }
      if (!a(2) && (item <= 0 || item >= int(w.items.size())))
        continue;
      int slot = a(2) ? a(3) : int(word(boot.get(50000 + item))) - 1;
      check(slot >= 0 && slot < 5, "equipment slot");
      if (item && slot == 0 && dualWield(id) && hero.values[10] &&
          !hero.values[11] && !twoHanded(hero.values[10]) && !twoHanded(item))
        slot = 1;
      const int displaced = displacedHand(id, slot, item);
      if (displaced >= 0) {
        auto &other = hero.values[10 + displaced];
        auto &count = w.items.at(other);
        count = std::min(99, count + 1);
        other = 0;
      }
      auto &old = hero.values[10 + slot];
      if (old)
        w.items.at(old) = std::min(99, w.items.at(old) + 1);
      if (item && w.items.at(item))
        --w.items.at(item);
      old = item;
    }
    if (c.op == 10480 && !a(2) && a(3) == 1) {
      // Map 38 and CE 102 reset an actor with adjacent death/revival commands.
      if (f.pc < code.size()) {
        const auto &next = code[f.pc];
        if (next.op == 10480 && next.depth == c.depth && next.arg(0) == a(0) &&
            next.arg(1) == a(1) && next.arg(2) && next.arg(3) == 1)
          return;
      }
      checkMapDefeat();
    }
    return;
  }

  case 10610:
    w.names.at(a(0)) = c.text;
    playerRenamedActors.erase(a(0));
    return;
  case 10620:
    w.titles[a(0)] = c.text;
    return;
  case 10640:
    w.faces[a(0)] = effect(c);
    return;
  case 10710:encounter(c);return;
  case 20710:case 20711:case 20712:battleBranch(20713,c.depth);return;
  case 20713:return;
  case 13110: {
    check(fight.active && a(0) >= 0 && a(0) < int(fight.foes.size()),
          "enemy hp target");
    auto &foe = fight.foes[a(0)];
    if (foe.hp > 0) {
      int amt = a(2) == 0 ? a(3)
                : a(2) == 1 ? w.var(a(3))
                            : foe.maxHp * a(3) / 100;
      if (a(1))
        amt = -amt;
      int64_t next = int64_t(foe.hp) + amt;
      if (next <= 0) {
        if (a(4)) {
          foe.hp = 0;
          foe.defeated = true;
          foe.states.clear();
          foe.states.insert(1);
        } else
          foe.hp = 1;
      } else
        foe.hp = int(std::min<int64_t>(next, foe.maxHp));
    }
    break;
  }
  case 13120: {
    check(fight.active && a(0) >= 0 && a(0) < int(fight.foes.size()),
          "enemy sp target");
    auto &foe = fight.foes[a(0)];
    int amt = a(2) ? w.var(a(3)) : a(3);
    foe.sp = int(std::clamp<int64_t>(int64_t(foe.sp) + (a(1) ? -amt : amt), 0,
                                     foe.maxSp));
    break;
  }
  case 13130: {
    check(fight.active && a(0) >= 0 && a(0) < int(fight.foes.size()),
          "enemy state target");
    auto &foe = fight.foes[a(0)];
    int st = a(2);
    if (a(1)) {
      foe.states.erase(st);
      if (st == 1 && foe.hp <= 0) {
        foe.hp = 1;
        foe.defeated = false;
      }
    } else {
      if (st == 1) {
        foe.states.clear();
        foe.hp = 0;
        foe.defeated = true;
      }
      foe.states.insert(st);
    }
    break;
  }
  case 13150:
    check(fight.active && a(0) >= 0 && a(0) < int(fight.foes.size()),
          "enemy appear target");
    fight.foes[a(0)].hidden = false;
    break;
  case 13210:
    if (fight.active && !c.text.empty())
      fight.backdrop = c.text;
    break;
  case 13260:
  case 11210:
    if (auto *clip = media::find(a(0))) {
      show.animation = a(0);
      show.target = a(1);
      show.battle = c.op == 13260;
      show.global = clip->scope == 1 || (!show.battle && a(3));
      show.frame = 0;
      animationFrame();
      if (a(2)) delay(clip->frames * 3);
    }
    if (fight.active) {
      fight.lastAnimId = a(0);
      fight.lastAnimTarget = a(1);
    }
    break;
  case 13310: {
    bool ok = false;
    switch (a(0)) {
    case 0:
      ok = w.sw(a(1)) == (a(2) == 0);
      break;
    case 1: {
      int l = w.var(a(1)), r = a(2) ? w.var(a(3)) : a(3);
      switch (a(4)) {
      case 0: ok = l == r; break;
      case 1: ok = l >= r; break;
      case 2: ok = l <= r; break;
      case 3: ok = l > r; break;
      case 4: ok = l < r; break;
      case 5: ok = l != r; break;
      default: check(false, "battle var op");
      }
      break;
    }
    case 2: {
      auto &h = w.actors.at(a(1));
      ok = h.values[2] > 0 && !h.states.count(1);
      break;
    }
    case 3:
      ok = a(1) >= 0 && a(1) < int(fight.foes.size()) &&
           fight.foes[a(1)].present();
      break;
    default:
      check(false, "battle condition");
    }
    branch(c, ok);
    return;
  }
  case 23310:
    branch(c, false);
    return;
  case 23311:
    return;
  case 13410:
    check(fight.active, "terminate battle");
    fight.abort = true;
    while (stack.size() > fight.baseStack)
      stack.pop_back();
    finishBattle();
    return;
  case 10740:
    actor = a(0);
    text = w.names.at(actor);
    pause(Wait::Name);
    return;
  case 11310:
    w.visible = a(0) != 0;
    return;
  case 10120:
  case 10130:
  case 10680:
    w.settings[c.op] = effect(c);
    break;
  case 10660:
  case 10670:
  case 10690:
    w.settings[int(c.op) * 100 + a(0)] = effect(c);
    break;
  case 11110: {
    auto e = effect(c);
    if (e.args.size() >= 4 && e.args[1] != 0) {
      int rx = e.args[2], ry = e.args[3];
      if (rx > 0 && rx < int(w.vars.size()))
        rx = w.vars[rx];
      if (ry > 0 && ry < int(w.vars.size()))
        ry = w.vars[ry];
      e.args[1] = 0;
      e.args[2] = rx;
      e.args[3] = ry;
    }
    pictureMotions.erase(a(0));
    w.pictures[a(0)] = std::move(e);
    break;
  }
  case 11120: {
    auto it = w.pictures.find(a(0));
    if (it != w.pictures.end()) {
      auto e = effect(c);
      e.text = it->second.text;
      if (e.args.size() >= 4 && e.args[1] != 0) {
        int rx = e.args[2], ry = e.args[3];
        if (rx > 0 && rx < int(w.vars.size()))
          rx = w.vars[rx];
        if (ry > 0 && ry < int(w.vars.size()))
          ry = w.vars[ry];
        e.args[1] = 0;
        e.args[2] = rx;
        e.args[3] = ry;
      }
      // MovePicture inherits color keying. Parameters 14/15 are
      // tenths of a second and "wait", never a second opacity.
      auto &old = it->second;
      if (e.args.size() > 7 && old.args.size() > 7)
        e.args[7] = old.args[7];
      if (a(14) > 0) {
        auto from = old.args;
        for (size_t i = 0; i < from.size(); ++i)
          from[i] = pictureValue(a(0), old, i, from[i]);
        pictureMotions[a(0)] = {std::move(from), 0, a(14) * 6};
      } else {
        pictureMotions.erase(a(0));
      }
      old = std::move(e);
    }
    if (a(15) && a(14) > 0) {
      if (execIsParallel && execWaitFrames) {
        *execWaitFrames = U(a(14)) * 6;
        execYielded = true;
      } else {
        remaining = U(a(14)) * 6;
        pause(Wait::Time);
      }
    }
    break;
  }
  case 11130:
    pictureMotions.erase(a(0));
    w.pictures.erase(a(0));
    break;
  case 11410:
    if (a(0) > 0) {
      if (execIsParallel && execWaitFrames) {
        *execWaitFrames = U(a(0)) * 6;
        execYielded = true;
      } else {
        remaining = U(a(0)) * 6;
        pause(Wait::Time);
      }
    }
    return;
  case 11030: {
    int dur = a(4) > 0 ? a(4) * 6 : 0;
    screenToneStartR = screenToneR;
    screenToneStartG = screenToneG;
    screenToneStartB = screenToneB;
    screenToneStartS = screenToneS;
    screenToneTargetR = std::clamp<int>(a(0), 0, 200);
    screenToneTargetG = std::clamp<int>(a(1), 0, 200);
    screenToneTargetB = std::clamp<int>(a(2), 0, 200);
    screenToneTargetS = std::clamp<int>(a(3), 0, 200);
    if (dur == 0) {
      screenToneR = screenToneTargetR;
      screenToneG = screenToneTargetG;
      screenToneB = screenToneTargetB;
      screenToneS = screenToneTargetS;
      screenToneTotal = screenToneRem = 0;
    } else {
      screenToneTotal = screenToneRem = dur;
    }
    if (a(5) && a(4) > 0) {
      if (execIsParallel && execWaitFrames) {
        *execWaitFrames = U(a(4)) * 6;
        execYielded = true;
      } else {
        remaining = U(a(4)) * 6;
        pause(Wait::Time);
      }
    }
    break;
  }
  case 10810:
    transfer(a(0), a(1), a(2));
    break;
  case 10820:
    w.var(a(0)) = int(w.map);
    w.var(a(1)) = int(w.x);
    w.var(a(2)) = int(w.y);
    break;
  case 10830:
    transfer(w.var(a(0)), w.var(a(1)), w.var(a(2)));
    break;
  case 10860: {
    int x = a(1) ? w.var(a(2)) : a(2), y = a(1) ? w.var(a(3)) : a(3);
    auto info = boot.get(30000 + w.map);
    check(x >= 0 && y >= 0 && U(x) < word(info) && U(y) < word(info, 4),
          "event location");
    if (a(0) == 10001) {
      w.x = x;
      w.y = y;
    } else
      w.eventPos[{w.map, a(0) == 10005 ? int(callingEvent()) : a(0)}] = {x, y};
    break;
  }
  case 10910: {
    int x = a(0) ? w.var(a(1)) : a(1), y = a(0) ? w.var(a(2)) : a(2);
    check(x >= 0 && y >= 0, "terrain position");
    w.var(a(3)) = terrainAt(x, y);
    break;
  }
  case 10150:
    check(a(0) >= 1 && a(0) <= 6, "digits");
    numDigits = a(0);
    numVar = a(1);
    w.var(numVar);
    pause(Wait::Number);
    return;
  case 10230: {
    auto &t = w.timers[0];
    check(a(0) >= 0 && a(0) <= 2, "timer operation");
    if (a(0) == 0)
      t.frames = std::clamp<int>((a(1) ? w.var(a(2)) : a(2)), 0, 5999) * 60;
    else if (a(0) == 1) {
      t.running = true;
      t.visible = a(3) != 0;
      t.inBattle = a(4) != 0;
    } else
      t.running = false;
    break;
  }
  case 10310: {
    int64_t v = a(1) ? w.var(a(2)) : a(2);
    w.gold = int(std::clamp<int64_t>(w.gold + (a(0) ? -v : v), 0, 999999));
    break;
  }
  case 10410:
  case 10420: {
    int64_t v = a(3) ? w.var(a(4)) : a(4);
    if (a(2))
      v = -v;
    for (int id : actorsOf(c)) {
      if (c.op == 10410)
        gainExp(id, v);
      else
        setLevel(id, w.actors.at(id).values[0] + int(v));
    }
    break;
  }
  case 10430: {
    int64_t v = a(4) ? w.var(a(5)) : a(5);
    check(a(3) >= 0 && a(3) <= 5, "parameter");
    for (int id : actorsOf(c)) {
      auto &hero = w.actors.at(id);
      int &bonus = hero.bonus[a(3)];
      bonus = int(std::clamp<int64_t>(bonus + (a(2) ? -v : v), -999, 999));
      refreshStats(id);
    }
    break;
  }
  case 10460:
  case 10470: {
    int64_t v = a(3) ? w.var(a(4)) : a(4);
    if (a(2))
      v = -v;
    for (int id : actorsOf(c)) {
      auto &hero = w.actors.at(id);
      auto &hp = hero.values[2], &sp = hero.values[3];
      if (c.op == 10470) {
        if (hp > 0)
          sp = int(std::clamp<int64_t>(sp + v, 0, hero.values[5]));
        continue;
      }
      if (hp <= 0)
        continue;
      int64_t now = hp + v;
      if (now <= 0) {
        if (a(5)) {
          hp = 0;
          hero.states.clear();
          hero.states.insert(1);
        } else
          hp = 1;
      } else
        hp = int(std::min<int64_t>(now, hero.values[4]));
    }
    if (c.op == 10460 && a(2) && a(5))
      checkMapDefeat();
    break;
  }
  case 10500: {
    for (int id : actorsOf(c)) {
      auto &hero = w.actors.at(id);
      auto &v = hero.values;
      if (v[2] <= 0)
        continue;
      auto attr = [&](int i) {
        int val = v[i];
        for (int j = 10; j < 15; j++)
          if (v[j])
            val += int32_t(word(boot.get(50000 + v[j]), 4 * (i - 5)));
        return std::clamp(val, 1, 999);
      };
      int result = a(2) - attr(7) * a(3) / 400 - attr(8) * a(4) / 800;
      result = std::max(0, result);
      if (a(5) > 0) {
        int spread = a(5) * result / 20;
        result = std::max(0, result + w.random(-spread, spread));
      }
      if (a(6))
        w.var(a(7)) = result;
      v[2] = std::max(0, v[2] - result);
      if (!v[2]) {
        hero.states.clear();
        hero.states.insert(1);
      }
    }
    checkMapDefeat();
    break;
  }
  case 10630:
    w.settings[1063000 + a(0)] = effect(c);
    break;
  case 10720:
    check(a(0) >= 0 && a(0) <= 2, "shop type");
    shop.type = a(0);
    shop.items.clear();
    for (U i = 4; i < c.args.size() / 4; i++) {
      check(a(i) > 0 && a(i) < int(w.items.size()), "shop item");
      shop.items.push_back(a(i));
    }
    pause(Wait::Shop);
    return;
  case 11010:
  case 11020:
    screenFaded = c.op == 11010;
    show.fadeType = a(0);
    show.fadeDuration = show.fadeLeft = a(0) < 19 ? 24 : 0;
    delay(show.fadeLeft);
    break;
  case 11060: {
    auto &cam = show.camera;
    if (a(0) == 0) {
      cam.lockX = w.x; cam.lockY = w.y;
    } else if (a(0) == 1) {
      cam.lockX = cam.lockY = -1;
    } else {
      static constexpr int dx[] = {0,1,0,-1}, dy[] = {-1,0,1,0};
      cam.sx = cam.x; cam.sy = cam.y;
      cam.tx = a(0) == 3 ? 0 : cam.x + dx[a(1)&3] * a(2) * 16;
      cam.ty = a(0) == 3 ? 0 : cam.y + dy[a(1)&3] * a(2) * 16;
      int pixels = std::max(std::abs(cam.tx-cam.x), std::abs(cam.ty-cam.y));
      cam.left = cam.duration = (pixels * 8) >> std::clamp<int>(a(3),1,6);
      if (a(4)) delay(cam.left);
    }
    break;
  }
  case 11040: {
    flashR = uint8_t(std::clamp<int>(a(0), 0, 31) * 255 / 31);
    flashG = uint8_t(std::clamp<int>(a(1), 0, 31) * 255 / 31);
    flashB = uint8_t(std::clamp<int>(a(2), 0, 31) * 255 / 31);
    flashAlpha = uint8_t(std::clamp<int>(a(3), 0, 31) * 255 / 31);
    flashTotal = flashRem = std::max<int>(1, int(a(4)) * 6);
    if (a(5) && a(4) > 0) {
      if (execIsParallel && execWaitFrames) {
        *execWaitFrames = U(a(4)) * 6;
        execYielded = true;
      } else {
        remaining = U(a(4)) * 6;
        pause(Wait::Time);
      }
    }
    break;
  }
  case 11050: {
    shakePower = a(0);
    shakeSpeed = a(1);
    shakeRem = std::max<int>(0, int(a(2)) * 6);
    if (a(3) && a(2) > 0) {
      if (execIsParallel && execWaitFrames) {
        *execWaitFrames = U(a(2)) * 6;
        execYielded = true;
      } else {
        remaining = U(a(2)) * 6;
        pause(Wait::Time);
      }
    }
    break;
  }
  case 11330: {
    check(!a(2), "repeating route");
    int target = a(0);
    if (target == 10001)
      w.route.clear();
    int ev = target == 10005 ? int(callingEvent()) : target;
    if (ev < 10000) {
      auto &m = show.actors[ev];
      for (auto &v : visibleEvents())
        if (int(v.id) == ev && v.visualRow != m.visualRow) {
          m = {};
          m.visualRow = v.visualRow;
        }
      m.steps.clear();
    }
    for (U i = 4; i < c.args.size() / 4;) {
      int op = a(i), param = 0, stride = 1;
      if (op == 32 || op == 33) {
        param = a(i + 1);
        stride = 2;
      } else if (op == 34 || op == 35) {
        check(a(i + 1) >= 0 && a(i + 1) < 4096, "route string");
        stride = 2 + a(i + 1) + (op == 34 ? 1 : 3);
      } else
        check(op >= 0 && op <= 44, "route op");
      check(i + stride <= c.args.size() / 4, "route length");
      if (op == 34 || op == 35) {
        std::string raw;
        for (int j = 0; j < a(i+1); ++j) raw += char(a(i+2+j));
        U p = i + 2 + a(i+1);
        for (const auto &r : media::routes) {
          if (r.op == op && raw == r.bytes && r.a == a(p) &&
              (op == 34 || (r.b == a(p+1) && r.c == a(p+2)))) {
            param = int(&r - media::routes) + 1;
            break;
          }
        }
        check(param > 0, "unknown route resource");
      }
      if (target == 10001)
        w.route.push_back(op | (param << 8));
      else if (ev < 10000)
        show.actors[ev].steps.push_back(op | (param << 8));
      i += stride;
    }
    break;
  }
  case 11340:
    if (moving()) {
      if (execIsParallel && execWaitFrames) {
        --f.pc;
        *execWaitFrames = 1;
        execYielded = true;
      } else {
        // Stop this instruction slice too. A second route or transfer in
        // the same slice would replace the unfinished movement.
        waitMove = true;
      }
    }
    break;
  case 11510:
  case 11530:
  case 11540: {
    if (!fight.active) show.victory = 0;
    auto &current = fight.active ? fight.music : w.bgm;
    auto &memory = fight.active ? fight.memorizedMusic : w.memorizedBgm;
    if (c.op == 11530) {
      memory = current;
    } else {
      auto next = c.op == 11540 ? memory : effect(c);
      if (current.text != next.text)
        bgmClock60 = 0;
      current = std::move(next);
    }
    break;
  }
  case 11610: {
    const unsigned mask = enabledKeys(c);
    w.var(a(0)) = 0;
    if (a(1)) {
      keyVar = a(0);
      keyMask = mask;
      pause(Wait::Key);
      return;
    }
    if (acceptsKey(mask, liveKeyState))
      w.var(a(0)) = liveKeyState;
    break;
  }
  case 11910:
    pause(Wait::SaveMenu);
    return;
  case 11960:
    w.canMenu = a(0) != 0;
    break;
  case 11750: {
    // Substitute the tiles currently on screen. The table is keyed by the
    // original chip, so the inverse command must update its aliases too.
    const int layer = a(0), from = a(1), to = a(2);
    if (from == to)
      break;
    w.tiles.emplace(std::make_pair(layer, from), to);
    for (auto it = w.tiles.begin(); it != w.tiles.end();) {
      if (it->first.first == layer && it->second == from) {
        if (it->first.second == to) {
          it = w.tiles.erase(it);
          continue;
        }
        it->second = to;
      }
      ++it;
    }
    break;
  }
  case 11720:
  case 11070:
    w.settings[c.op] = effect(c);
    break;
  case 11520:
  case 11550:
    break;
  default:
    throw std::runtime_error("unsupported command " + std::to_string(c.op));
  }
  effects.push_back(effect(c));
}

void VM::transfer(U map, U x, U y) {
  auto s = boot.get(30000 + map);
  check(x < word(s) && y < word(s, 4), "transfer");
  show.walk = {};
  if (map == w.map) {
    // Same-map teleport in RM2k keeps currentEvent, erased set, tile overrides and parallel slots.
    w.x = x;
    w.y = y;
    return;
  }
  show.camera = {};
  show.actors.clear();
  show.hero = {};
  show.walk = {};
  w.route.clear();
  if (!screenFaded) reveal(1);
  erased.clear();
  currentEvent = 0;
  w.tiles.clear();
  w.settings.erase(11720);
  w.eventPos.clear();
  w.map = map;
  w.x = x;
  w.y = y;
  bindMapInstance();
  parallelSlots.erase(
      std::remove_if(parallelSlots.begin(), parallelSlots.end(),
                     [](const ParallelSlot &slot) { return !slot.isCommon; }),
      parallelSlots.end());
}

void VM::enterMapClean(U map, U x, U y) {
  auto s = boot.get(30000 + map);
  check(x < word(s) && y < word(s, 4), "enterMapClean");
  stack.clear();
  show = {};
  w.route.clear();
  erased.clear();
  currentEvent = 0;
  w.tiles.clear();
  w.settings.erase(11720);
  w.eventPos.clear();
  w.map = map;
  w.x = x;
  w.y = y;
  bindMapInstance();
  parallelSlots.erase(
      std::remove_if(parallelSlots.begin(), parallelSlots.end(),
                     [](const ParallelSlot &slot) { return !slot.isCommon; }),
      parallelSlots.end());
  wait = Wait::End;
}

std::vector<int> VM::actorsOf(const Command &c) {
  std::vector<int> ids;
  if (c.arg(0) == 0)
    ids = w.party;
  else if (c.arg(0) == 1)
    ids = {c.arg(1)};
  else if (c.arg(0) == 2)
    ids = {w.var(c.arg(1))};
  else
    throw std::runtime_error("actor mode");
  for (int id : ids)
    check(w.actors.count(id), "unknown actor");
  return ids;
}

static int64_t cumulative(Bytes table, int level) {
  double standard = int32_t(word(table, 0));
  double extra = 1.5 + int32_t(word(table, 4)) * 0.01;
  int correction = int32_t(word(table, 8));
  int64_t total = 0;
  for (int i = 1; i < level; i++) {
    total += int(correction + standard);
    standard *= extra;
    extra = 1.0 + (extra - 1.0) * 0.9;
  }
  return total;
}

void VM::setLevel(int id, int level) {
  auto &hero = w.actors.at(id);
  auto table = boot.get(75000 + id);
  int top = int(word(table, 12)), learned = int(word(table, 16));
  level = std::clamp(level, 1, top);
  const int previous = hero.values[0];
  hero.values[0] = level;
  hero.values[1] = int(std::min<int64_t>(cumulative(table, level), 9999999));
  refreshStats(id);
  size_t base = 20 + 4 * 6 * top;
  for (int i = 0; i < learned; i++)
    if (int learnedAt = int(word(table, base + 8 * i)); previous < learnedAt && learnedAt <= level)
      hero.skills.insert(int(word(table, base + 8 * i + 4)));
}

// Change Parameters is not Change Level. Keep progress towards the next
// level and never re-teach forgotten skills when a title changes stats.
void VM::refreshStats(int id) {
  auto &hero = w.actors.at(id);
  const auto table = boot.get(75000 + id);
  const int top = int(word(table, 12)), level = hero.values[0];
  check(level >= 1 && level <= top, "actor level outside parameter table");
  for (int p = 0; p < 6; p++)
    hero.values[4 + p] = std::clamp(
        int(int32_t(word(table, 20 + 4 * (p * top + level - 1)))) +
            hero.bonus[p],
        1, 999);
  hero.values[2] = std::min(hero.values[2], hero.values[4]);
  hero.values[3] = std::min(hero.values[3], hero.values[5]);
}

void VM::gainExp(int id, int64_t delta) {
  auto &hero = w.actors.at(id);
  auto table = boot.get(75000 + id);
  int top = int(word(table, 12));
  int64_t exp = std::clamp<int64_t>(hero.values[1] + delta, 0, 9999999);
  int level = 1;
  while (level < top && cumulative(table, level + 1) <= exp)
    ++level;
  int old = hero.values[0];
  if (delta > 0 && level > old)
    setLevel(id, level);
  hero.values[1] = int(exp);
}

bool VM::routeStep(int op, int param) {
  static constexpr int toInput[] = {3, 2, 0, 1};
  static constexpr int dx[] = {0, -1, 1, 0}, dy[] = {1, 0, 0, -1};
  static constexpr int face[] = {2, 3, 1, 0};
  auto tryMove = [&](int d) -> bool {
    w.dir = face[d];
    U x = w.x + dx[d], y = w.y + dy[d];
    auto info = boot.get(30000 + w.map);
    if (x < word(info) && y < word(info, 4) && (show.hero.through ||
        (passable(w.x, w.y, 1 << d) && passable(x, y, 8 >> d)))) {
      w.x = x;
      w.y = y;
      return true;
    }
    return false;
  };
  if (op >= 0 && op <= 3) {
    return tryMove(toInput[op]);
  }
  if (op >= 4 && op <= 7) {
    // Diagonal RM2k move routes: 4=UR, 5=DR, 6=DL, 7=UL
    static constexpr int diagA[] = {3, 0, 0, 3};
    static constexpr int diagB[] = {2, 2, 1, 1};
    int a = diagA[op - 4], b = diagB[op - 4];
    const auto x = w.x, y = w.y;
    if (tryMove(a) && tryMove(b)) return true;
    w.x = x; w.y = y;
    if (tryMove(b) && tryMove(a)) return true;
    w.x = x; w.y = y;
    return false;
  }
  if (op == 8 || op == 9 || op == 10) {
    return tryMove(w.random(0, 3));
  }
  if (op == 11) {
    // Step forward along current RM2k facing (0:U, 1:R, 2:D, 3:L)
    return tryMove(toInput[w.dir]);
  }
  if (op >= 12 && op <= 15)
    w.dir = op - 12;
  else if (op == 16)
    w.dir = (w.dir + 1) % 4;
  else if (op == 17)
    w.dir = (w.dir + 3) % 4;
  else if (op == 18)
    w.dir = (w.dir + 2) % 4;
  else if (op == 19)
    w.dir = (w.dir + (w.random(0, 1) ? 1 : 3)) % 4;
  else if (op == 20)
    w.dir = w.random(0, 3);
  else if (op == 21 || op == 22 || op == 24 || op == 25) {
    // Face toward/away or begin/end jump markers
  } else if (op == 28 || op == 29)
    w.speed = std::clamp(w.speed + (op == 28 ? 1 : -1), 1, 6);
  else if (op == 34 && param > 0)
    show.hero.graphic = param;
  else if (op == 35 && param > 0) {
    auto &r = media::routes[param-1];
    effects.push_back({11550,r.name,{r.a,r.b,r.c}});
  } else if (op == 36 || op == 37)
    show.hero.through = op == 36;
  else if (op == 32 || op == 33)
    w.sw(param) = op == 32;
  else
    check(op == 23 || (op >= 26 && op <= 31) || (op >= 34 && op <= 44),
          "unsupported hero movement");
  return true;
}
} // namespace ruina
