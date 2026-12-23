#include "app.hpp"
#include "name_entry.hpp"
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace ruina;
using namespace ruina::pres;

namespace {

std::string readFile(const char *file) {
  std::ifstream f(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

struct MemSlots : SlotFiles {
  std::string data[6][2];
  int64_t stamps[6]{};
  int reads = 0;
  int64_t modifiedTime(U slot, U) const override { return stamps[slot]; }
  std::string read(U slot, U side) override { ++reads; return data[slot][side]; }
  bool replace(U slot, U side, Bytes b) override {
    data[slot][side] = std::string(b);
    return true;
  }
};

struct MemAnns : AnnotationFiles {
  std::string gallery;
  std::string readGallery() override { return gallery; }
  bool writeGallery(Bytes data) override { gallery = std::string(data); return true; }
  bool throwOnAccess = false;
  std::map<std::pair<U, U>, std::string> files;
  std::string readSidecar(U slot, U generation) override {
    if (throwOnAccess) throw std::runtime_error("annotation read failure");
    auto it = files.find({slot, generation});
    return it == files.end() ? std::string() : it->second;
  }
  bool writeSidecar(U slot, U generation, Bytes data) override {
    if (throwOnAccess) throw std::runtime_error("annotation write failure");
    files[{slot, generation}] = std::string(data);
    return true;
  }
};

void putU32(std::string &out, U v) {
  for (int i = 0; i < 4; ++i)
    out.push_back(char((v >> (i * 8)) & 0xFF));
}

std::string packArchive(Bytes magic, Bytes identity,
                        const std::map<U, std::string> &records) {
  std::string dir;
  std::string pool;
  for (const auto &[id, payload] : records) {
    putU32(dir, id);
    putU32(dir, U(pool.size()));
    putU32(dir, U(payload.size()));
    pool += payload;
    while (pool.size() % 4)
      pool.push_back('\0');
  }
  U count = U(records.size());
  U dirOff = 124;
  U poolOff = dirOff + 12 * count;
  U totalSize = poolOff + U(pool.size());
  std::string body;
  // Section table: 3 entries (identity, directory, pool)
  putU32(body, 1);
  putU32(body, 92);
  putU32(body, 32);
  putU32(body, 1);
  putU32(body, 32);
  putU32(body, 2);
  putU32(body, dirOff);
  putU32(body, 12 * count);
  putU32(body, count);
  putU32(body, 12);
  putU32(body, 3);
  putU32(body, poolOff);
  putU32(body, U(pool.size()));
  putU32(body, U(pool.size()));
  putU32(body, 1);
  body += std::string(identity);
  body += dir;
  body += pool;

  std::string hdr(magic);
  hdr.resize(8, '\0');
  putU32(hdr, 0x200001);
  putU32(hdr, 0);
  putU32(hdr, count);
  putU32(hdr, 3);
  putU32(hdr, totalSize);
  putU32(hdr, crc(body));
  return hdr + body;
}

std::string encodeCmd(U op, U depth, std::string text,
                      std::initializer_list<int> args) {
  std::string out;
  putU32(out, op);
  putU32(out, depth);
  putU32(out, U(text.size()));
  putU32(out, U(args.size()));
  out += text;
  for (int v : args)
    putU32(out, U(v));
  return out;
}

// Isolate one event fragment with the unmodified Japanese database and maps.
template<class Setup, class Verify>
void exercisePage(Bytes boot, Bytes ident, const std::string &commands, Setup setup, Verify verify) {
  std::map<U, std::string> records;
  Archive(boot, "RUBOOT", ident).each([&](U key, Bytes raw) { records[key] = raw; });
  auto pages = packArchive("RUEVENT", ident, {{1, commands + encodeCmd(11410, 0, "", {1})}});
  records[1].resize(12);
  putU32(records[1], 1);
  putU32(records[1], crc(pages));
  auto database = packArchive("RUBOOT", ident, records);
  VM vm(database, pages, ident, 42);
  setup(vm);
  vm.tick();
  check(vm.wait == Wait::Time, "isolated event must reach stop");
  verify(vm);
}

void settleVm(VM &vm) {
  for (int i = 0; i < 4000 && (vm.wait == Wait::Run || vm.wait == Wait::Time ||
                               (vm.wait == Wait::End && !vm.w.route.empty()));
       ++i) {
    vm.tick();
  }
}

void driveBaselineSequence(VM &vm, const std::vector<Input> &inputs) {
  for (Input in : inputs) {
    settleVm(vm);
    in.token = vm.token;
    vm.tick(in);
    settleVm(vm);
  }
}

} // namespace

int main() try {
  {
    std::set<std::string> candidates;
    for (const auto &group : name_entry::syllables) {
      for (size_t len = 1; len <= group.spelling.size(); ++len)
        check(!name_entry::lookup(group.spelling.substr(0, len)).characters.empty(),
              "all pinyin prefixes reachable");
      auto match = name_entry::lookup(group.spelling);
      std::string shown;
      for (int page = 0; page < name_entry::pages(match); ++page) {
        auto cells = name_entry::grid(match, page);
        for (size_t j = 0; j < name_entry::pageSize; ++j) {
          if (cells[j].empty()) continue;
          check(cells[j].size() == 3, "whole Chinese character");
          shown += cells[j];
          candidates.insert(cells[j]);
        }
      }
      check(shown == group.characters, "all Chinese candidates visible");
    }
    check(candidates.size() == 6763, "GB2312 name entry");
    const auto &base = nameGridForPage(0, true);
    const auto &extra = nameGridForPage(1, true);
    check(base.at(12) == "ス" && base.at(1) == "イ" && base.at(9) == "コ" &&
              base.at(18) == "テ" && extra.at(18) == "ゼ" && extra.at(23) == "デ",
          "lamp inscription reachable on adjacent keyboard pages");
    for (int p = 0; p < 5; ++p) {
      const auto &grid = nameGridForPage(p, true);
      check(grid.size() == 50 && grid.at(48) == "DEL" && grid.at(49) == "OK",
            "lamp keyboard retains erase and commit");
    }
  }
  auto boot = readFile("work/bake/boot.bin");
  auto pages = readFile("work/bake/pages.bin");
  auto ident = readFile("work/bake/identity.bin");
  auto strings = readFile("work/bake/ruina.strings");

  exercisePage(boot, ident, encodeCmd(10450, 0, "", {1,2,0,0,481}) +
                            encodeCmd(10450, 0, "", {1,2,0,0,481}) +
                            encodeCmd(10450, 0, "", {1,1,0,0,534}),
    [](VM &vm) {
      auto &hands = vm.w.actors.at(2).values;
      hands[10] = hands[11] = 0;
      vm.w.items[481] = 2;
      vm.w.actors.at(1).values[11] = 740;
      vm.w.items[740] = 0;
    }, [](VM &vm) {
      const auto &hands = vm.w.actors.at(2).values;
      check(hands[10] == 481 && hands[11] == 481 && !vm.w.items[481],
            "event lost second weapon");
      const auto &knight = vm.w.actors.at(1).values;
      check(knight[10] == 534 && !knight[11] && vm.w.items[740] == 1,
            "event left shield under two-handed weapon");
    });
  {
    VM vm(boot, pages, ident, 42);
    vm.w.map = 18;
    vm.w.party = {1};
    auto rows = [&]() {
      std::map<U,U> selected;
      for (auto &ev : vm.visibleEvents())
        if (ev.id == 59 || ev.id == 290 || ev.id == 291)
          selected[ev.id] = ev.visualRow;
      return selected;
    };
    vm.w.items[159] = 0;
    vm.w.actors.at(2).values[10] = 159;
    auto absent = rows();
    vm.w.items[159] = 1;
    auto held = rows();
    vm.w.items[159] = 0;
    vm.w.actors.at(1).values[10] = 159;
    check(held.size() == 3 && held != absent && rows() == held,
          "map 18 active party equipped item pages diverge from inventory");
  }
  exercisePage(boot, ident, encodeCmd(10420, 0, "", {1,1,0,0,1}) +
                            encodeCmd(10410, 0, "", {1,1,1,0,99999}),
    [](VM &vm) {
      vm.w.actors.at(1).values[0] = 1;
      vm.w.actors.at(1).skills.clear();
    }, [](VM &vm) {
      auto &a = vm.w.actors.at(1);
      check(a.values[0] == 2 && !a.values[1], "negative EXP demoted actor");
      check(!a.skills.count(403) && a.skills.count(188), "level restored forgotten skill");
    });
  {
    std::string traps;
    for (int i = 1; i <= 20; ++i)
      traps += encodeCmd(10500, 0, "", {1,1,20,0,0,4,1,i});
    exercisePage(boot, ident, traps,
      [](VM &vm) { vm.w.actors.at(1).values[2] = 999; },
      [](VM &vm) {
        for (int i = 1; i <= 20; ++i)
          check(vm.w.var(i) >= 16 && vm.w.var(i) <= 24, "trap exceeds 5% per variance unit");
      });
  }
  for (int equipped : {0, 1}) {
    exercisePage(boot, ident, encodeCmd(10220, 0, "", {0,312,312,0,4,784,1}),
      [&](VM &vm) {
        vm.w.map = 36;
        vm.w.party = {1};
        vm.w.items[784] = 3;
        vm.w.actors.at(1).values[14] = equipped ? 784 : 0;
      }, [&](VM &vm) { check(vm.w.var(312) == equipped, "map 36 counted gems in pack"); });
  }
  for (int pan : {0, -40}) {
    exercisePage(boot, ident, encodeCmd(10220, 0, "", {0,13,13,0,6,10001,4}) +
                              encodeCmd(10220, 0, "", {0,14,14,0,6,10001,5}),
      [&](VM &vm) { vm.w.map = 12; vm.w.x = 16; vm.w.y = 26; vm.show.camera.y = pan; },
      [](VM &vm) {
        auto bounds = ViewportTransform::mapBounds(vm, true);
        check(vm.w.var(13) == 264 - bounds.minWx && vm.w.var(14) == 432 - bounds.minWy,
              "map 12 screen coordinates ignore camera");
        if (!vm.show.camera.y) check(vm.w.var(14) + 8 < 240, "map 12 tooltip off screen");
      });
  }
  // Map 5 uses two independent upper tiles per NPC. Only the face runs a script.
  {
    VM vm(boot, pages, ident, 42);
    BilingualStore store(strings, ident);
    vm.w.map = 5;
    vm.w.party = {1};
    vm.w.var(41) = 4;
    vm.w.x = 15;
    vm.w.y = 7;
    auto view = [&](bool expanded = false) {
      return buildSceneView(vm, store, {}, {}, expanded ? SceneMode::MapExpanded : SceneMode::Explore,
                            1, nullptr, 0, {}, {}, {}, {}, 0, {}, expanded, "", "");
    };
    auto tile = [](const SceneView &s, U id) {
      for (const auto &e : s.eventSprites)
        if (e.id == id) return e.charName.empty() ? int(e.tileId()) - 10000 : -1;
      return 0;
    };
    auto hall = view();
    check(tile(hall, 4) == 2 && hall.canInvestigate, "lord face and investigate prompt");
    vm.show.actors[4].opacity = 0;
    check(!view().canInvestigate && !tile(view(), 4), "faded face has no prompt");
    vm.show.actors.clear();
    check(tile(hall, 5) == 8 && tile(hall, 11) == 9, "unscripted lower halves");
    check(tile(hall, 7) == -1 && tile(hall, 38) == -1, "exit and story marker");
    vm.w.y = 8;
    auto expanded = view(true);
    check(tile(expanded, 4) == 2 && tile(expanded, 5) == 8 && !expanded.canInvestigate,
          "body is visible on touch map without a false prompt");
    vm.w.var(41) = 5;
    check(!tile(view(), 38), "story marker disappears after talking");
    vm.w.var(41) = 20;
    check(!tile(view(), 13), "blank page hides unscripted tile");
    vm.w.var(41) = 30;
    check(tile(view(), 13) == 114, "same event selects another unscripted tile");
    vm.w.sw(127) = 1;
    auto hidden = view();
    check(!tile(hidden, 4) && !tile(hidden, 5) && tile(hidden, 13) == 117,
          "switch selects exact visual page, including a blank one");
    vm.w.sw(127) = 0;
    vm.w.var(41) = 4;
    vm.w.x = 13;
    vm.w.y = 12;
    vm.wait = Wait::End;
    InputRouter touchWalk;
    InputFrame tap{};
    tap.tx = 15 * 16 + 8;
    tap.ty = 12 * 16 + 8;
    auto route = [&](TouchPhase phase) {
      tap.touchPhase = phase;
      return touchWalk.route(tap, vm, SceneMode::MapExpanded, 1, true, false, PenTool::Line, true);
    };
    check(route(TouchPhase::Down).dir == -1 && route(TouchPhase::Up).dir == 2,
          "tap begins two-tile walk");
    vm.w.x = 14;
    vm.show.walk.begin(1, 0, false);
    for (int i = 0; i < 5; ++i) {
      check(route(TouchPhase::None).dir == -1, "touch path waits for the displayed step");
      vm.updateVisualTimers();
    }
    check(route(TouchPhase::None).dir == 2 && !touchWalk.hasQueuedMapSteps(),
          "touch path resumes on the next movement beat");
    vm.show.walk = {}; // Match transfer() before setting up the next map.
    vm.w.map = 3;
    auto town = view();
    check(std::any_of(town.eventSprites.begin(), town.eventSprites.end(), [](const auto &e) {
      return e.marker == EventSpriteView::Marker::Alert && e.frame(0) == 1 && e.frame(12) == 2 &&
             e.frame(24) == 1 && e.frame(36) == 0;
    }), "town exclamation uses original animated frames");

    for (bool fast : {false, true}) {
      VM::Footstep step;
      const int frames = fast ? 3 : 6;
      int prev = 0;
      for (int i = 0; i < 3 * frames; ++i) {
        if (step.left) --step.left;
        if (i % frames == 0) step.begin(1, 0, fast);
        int pixel = (1 + i / frames) * 16 + step.x();
        check(pixel > prev && pixel - prev <= (fast ? 6 : 3), "continuous cursor cadence");
        prev = pixel;
      }
      check(prev == 48, "cursor lands exactly on grid");
    }
    vm.w.map = 23;
    vm.w.x = 16;
    vm.w.y = 12;
    vm.show.walk.begin(1, 0, false);
    auto moving = view(true);
    check(moving.playerOffsetX == -13 && moving.playerOffsetX == view().playerOffsetX,
          "expanded and normal maps track the same cursor");
    int tx, ty;
    check(ViewportTransform::bottomTouchToWorldTile(14, 15, {3, 2, 322, 241}, tx, ty) &&
              tx == 1 && ty == 1, "touch accounts for sub-tile scrolling");
  }

  // 1. BilingualStore: real RUINSTR load, L cycle, fallback to JA, draft fidelity.
  {
    BilingualStore store(strings, ident);
    check(!store.empty() && store.size() > 20000, "ruina.strings non-empty");
    const auto *first = store.findById(1);
    check(first != nullptr && !first->ja.empty(), "record #1 present");
    auto snapshot = store;
    store.load(strings,ident);
    check(snapshot.findById(1)->ja == store.findById(1)->ja &&
          snapshot.findById(1)->ja.data()!=store.findById(1)->ja.data(),"string views survive reload");
    first = store.findById(1);
    check(first->status != TranslationStatus::Approved,
          "draft translations never elevated to Approved");
    check(cycleLanguage(Language::Zh) == Language::Ja &&
              cycleLanguage(Language::Ja) == Language::Bilingual &&
              cycleLanguage(Language::Bilingual) == Language::Zh,
          "L cycles Zh->Ja->Bilingual->Zh");

    // Synthetic check for missing ZH fallback + [[T00]] control-protected lookup
    std::string rec;
    rec.push_back(0); // Missing
    std::string ja = "未翻訳テスト";
    putU32(rec, U(ja.size()));
    putU32(rec, 0);
    rec += ja;
    std::string recProt;
    recProt.push_back(1); // Draft
    std::string jaProt = "[[T00]]賢者の弟子";
    std::string zhProt = "[[T00]]贤者的弟子";
    putU32(recProt, U(jaProt.size()));
    putU32(recProt, U(zhProt.size()));
    recProt += jaProt + zhProt;
    std::string fakeIdent(32, 'A');
    std::string strBin = packArchive("RUINSTR", fakeIdent, {{1, rec}, {2, recProt}});
    BilingualStore fbStore(strBin, fakeIdent);
    TranslationStatus st = TranslationStatus::Approved;
    std::string resolved = fbStore.resolveText(ja, Language::Zh, &st);
    check(resolved == ja && st == TranslationStatus::Missing,
          "missing ZH falls back to JA");
    std::string resolvedProt = fbStore.resolveText(R"(\N[27]賢者の弟子)", Language::Zh, &st);
    check(resolvedProt == R"(\N[27]贤者的弟子)" && st == TranslationStatus::DraftUnapproved,
          "[[T00]]-protected ruina.strings matches raw RM2k text and restores controls");
  }

  // 2. MessageInstance: control expansion, \N[\V[n]], \C[n] spans, \>, \<, \_, \$, ExFont,
  //    \N[27] cycle guard, literal player name, UTF-8 progressive reveal & L relayout.
  {
    VM vm(boot, pages, ident, 42);
    vm.w.gold = 777;
    vm.w.var(2) = 5;
    vm.w.var(5) = 19;
    vm.w.names[1] = R"(\V[5]勇者)";
    vm.playerRenamedActors.insert(1); // Player-renamed: must be literal!
    vm.w.names[5] = "パリス";
    vm.w.names[27] = R"(\N[28]の影)";
    vm.w.names[28] = R"(\N[27]ループ)"; // Direct mutual cycle!
    vm.w.names[29] = R"(\S[2]\C[1]聖杯\C[0])";

    std::string ja = R"(主人公:\N[1] 仲間:\N[\V[2]] \$ 変数:\V[5] 聖:\N[29]\.\_印:$C 循環:\N[27])";
    std::string zh = R"(主角:\N[1] 同伴:\N[\V[2]] \$ 变量:\V[5] 圣:\N[29]\.\_印:$C 循环:\N[27])";
    std::string rec;
    rec.push_back(1);
    putU32(rec, U(ja.size()));
    putU32(rec, U(zh.size()));
    rec += ja + zh;
    std::string recActor;
    recActor.push_back(1);
    std::string aJa = "パリス", aZh = "帕里斯";
    putU32(recActor, U(aJa.size()));
    putU32(recActor, U(aZh.size()));
    recActor += aJa + aZh;
    std::string strBin = packArchive("RUINSTR", ident, {{1, rec}, {2, recActor}});
    BilingualStore localStore(strBin, ident);

    {
      vm.w.party = {5};
      auto make = [&](const std::string &text) {
        return MessageInstance(7, 1, 1, vm, text, localStore, Language::Ja);
      };
      auto fast = make(R"(\>速读\<慢读)");
      fast.revealStep(1);
      check(fast.visibleText() == "速读" && !fast.instantMode, "instant crossed end marker");
      fast.revealStep(1);
      check(fast.visibleText() == "速读慢", "normal speed resumes");
      auto pause = make(R"(甲\.乙\|丙)");
      pause.revealStep(16);
      check(pause.visibleText() == "甲" && pause.pendingPauseFrames == 15, "short pause clamp");
      for (int i = 0; i < 15; ++i) pause.revealStep(2);
      pause.revealStep(16);
      check(pause.visibleText() == "甲乙" && pause.pendingPauseFrames == 60, "long pause clamp");
      auto only = make(R"(\|\^)");
      only.revealStep(2);
      check(!only.isFullyRevealed() && only.pendingPauseFrames == 60, "control-only delay");
      for (int i = 0; i < 61; ++i) only.revealStep(2);
      check(only.isFullyRevealed() && only.autoClose, "control-only close");
      auto stop = make(R"(\>前\!中\!后)");
      stop.revealAll();
      check(stop.visibleText() == "前" && stop.waitingForKeyAnchor, "first stop");
      stop.relayout(Language::Zh);
      stop.revealAll();
      check(stop.visibleText() == "前中" && stop.waitingForKeyAnchor, "second stop");
      stop.revealAll();
      check(stop.isFullyRevealed() && !stop.waitingForKeyAnchor, "last stop");
      auto name = make(R"(\N[0]\汉字)");
      check(name.fullDisplayText() == "パリス汉字" && name.totalVisibleCodepoints() == 5,
            "party leader and escaped UTF-8");
    }
    MessageInstance msg(1, 10, 1, vm, ja, localStore, Language::Zh, "");
    check(msg.cycleDetected, "mutual macro cycle intercepted");
    check(msg.showGoldWindow, "\\$ marks showGoldWindow instead of inline garbage");
    std::string full = msg.fullDisplayText();
    check(full.find("777") == std::string::npos, "\\$ does not inject gold number inline");
    check(full.find("19") != std::string::npos, "var expanded");
    check(full.find("帕里斯") != std::string::npos, "nested \\N[\\V[2]] expanded and localized in Zh");
    check(full.find("V[5]勇者") != std::string::npos,
          "player name treated literally without macro eval");
    check(full.find("聖杯") != std::string::npos, "trusted macro expanded");
    check(full.find("$C") == std::string::npos && full.find("◆") != std::string::npos,
          "ExFont $C expanded to Unicode symbol");
    check(full.find("\\_") == std::string::npos, "half-space \\_ expanded");
    // Verify \C[1] ColoredSpan recorded
    bool foundColor1 = false;
    for (const auto &sp : msg.segment().spansZh)
      if (sp.colorIndex == 1 && sp.text.find("聖杯") != std::string::npos)
        foundColor1 = true;
    check(foundColor1, "\\C[1] colored span preserved for renderer");

    // Progressive UTF-8 codepoint reveal: reveal first 6 codepoints, verify no mid-char cut.
    auto fired1 = msg.revealStep(6);
    std::string vis1 = msg.visibleText();
    check(utf8Length(vis1) <= 6 && !vis1.empty(), "utf8 codepoint reveal");
    // Switch language before full reveal: must not leak unrevealed tail or replay anchors.
    size_t prevAnchors = msg.executedAnchorCount;
    msg.relayout(Language::Ja);
    check(msg.language() == Language::Ja, "relayout language changed");
    check(!msg.isFullyRevealed(), "relayout does not expose unrevealed tail");
    check(msg.executedAnchorCount == prevAnchors,
          "relayout does not replay executed anchors");
    auto fired2 = msg.revealAll();
    (void)fired1;
    (void)fired2;
    check(msg.isFullyRevealed(), "revealAll completes");

    // ReadLog: only revealed messages, rollback on load older gen, clear on new game.
    ReadLog log;
    MessageInstance unrevealed(2, 11, 2, vm, ja, localStore, Language::Zh);
    log.record(unrevealed);
    check(log.size() == 0, "unrevealed message not logged");
    log.record(msg);
    unrevealed.revealAll();
    log.record(unrevealed);
    check(log.size() == 2, "two revealed messages logged");
    log.rollbackToGeneration(1);
    check(log.size() == 1 && log.entries().front().saveGeneration == 1,
          "readlog rolled back to generation 1");
    log.clear();
    check(log.size() == 0, "readlog cleared");
    MessageInstance report(3, 12, 1, vm, "SP 0 TTEXP 0/100 CP", localStore, Language::Ja);
    report.revealAll();
    log.record(report);
    check(log.size() == 1 && !log.entries().back().narrative &&
          log.formatEntry(0, Language::Ja).find("TTEXP") != std::string::npos,
          "status remains in history but cannot become narrative");
    MessageInstance stats(5, 14, 1, vm, "LV\\V[101] HP\\V[102] MP\\V[104]", localStore, Language::Ja);
    stats.revealAll();
    log.record(stats);
    check(!log.entries().back().narrative, "party selection numbers stay out of narrative");
    MessageInstance story(4, 13, 1, vm, "物語", localStore, Language::Ja);
    story.revealAll();
    log.record(story);
    check(log.entries().back().narrative && log.entries().back().mapInstance == vm.mapInstanceId,
          "story records remember the original map instance");
  }

  // 3. Parallel common event & map parallel event deterministic quota (16 vs 32)
  {
    std::string fakeIdent(32, 'P');
    // Page 1: spawn wait=End immediately (12310 exit)
    // Page 2: Common parallel event (increments var 1, waits 1 frame via 11410 arg=1? No, 10220 var1 += 1, 11410 wait 1)
    // Page 3: Map parallel event (increments var 2 by 1, waits 1)
    std::string pg1 = encodeCmd(12310, 0, "", {});
    std::string pg2 =
        encodeCmd(10220, 0, "", {0, 1, 0, 1, 0, 1}) + encodeCmd(11410, 0, "", {1});
    std::string pg3 =
        encodeCmd(10220, 0, "", {0, 2, 0, 1, 0, 1}) + encodeCmd(11410, 0, "", {1});
    std::string pBin = packArchive("RUEVENT", fakeIdent, {{1, pg1}, {2, pg2}, {3, pg3}});

    // Build minimal boot.bin with 1 map (10x10), actor 1, common event 1 (trigger=4, sw=1) and map event 1 (trigger=4)
    std::map<U, std::string> brec;
    {
      std::string s;
      putU32(s, 1);
      putU32(s, 5);
      putU32(s, 5);
      putU32(s, 1);
      putU32(s, crc(pBin));
      brec[1] = s;
    }
    {
      std::string cm;
      putU32(cm, 2);
      brec[10001] = cm;
      std::string meta;
      putU32(meta, 4); // trigger=4 parallel
      putU32(meta, 1); // switch_flag=1
      putU32(meta, 1); // switch_id=1
      putU32(meta, 2); // page 2
      brec[15001] = meta;
    }
    brec[20001] = "Hero";
    {
      std::string act;
      int vals[15] = {1, 0, 100, 20, 100, 20, 10, 10, 10, 10, 0, 0, 0, 0, 0};
      for (int v : vals)
        putU32(act, U(v));
      brec[40001] = act;
      std::string tbl;
      putU32(tbl, 10);
      putU32(tbl, 10);
      putU32(tbl, 0);
      putU32(tbl, 10);
      putU32(tbl, 0);
      for (int p = 0; p < 6; ++p)
        for (int lv = 1; lv <= 10; ++lv)
          putU32(tbl, U(100));
      brec[75001] = tbl;
    }
    {
      std::string dim;
      putU32(dim, 10);
      putU32(dim, 10);
      brec[30001] = dim;
      std::string ter(324, '\0');
      brec[35001] = ter;
      std::string grid(306, char(15));
      for (int i = 0; i < 100; ++i) {
        grid.push_back(char(5000 & 255));
        grid.push_back(char(5000 >> 8));
      }
      for (int i = 0; i < 100; ++i) {
        grid.push_back(char(10000 & 255));
        grid.push_back(char(10000 >> 8));
      }
      // Map event 1 at (1,1) trigger=4 page=3
      int ev[13] = {1, 1, 1, 4, 0, 3, 0, 0, 0, 0, 0, 0, -1};
      for (int v : ev)
        putU32(grid, U(v));
      brec[60001] = grid;
    }
    std::string bBin = packArchive("RUBOOT", fakeIdent, brec);

    auto runParallel = [&](U quota) {
      VM vm(bBin, pBin, fakeIdent, 1);
      vm.parallelQuota = quota;
      vm.w.sw(1) = 1;
      for (int t = 0; t < 20; ++t)
        vm.tick();
      vm.setOverlayPaused(true);
      int32_t frozenV1 = vm.w.var(1);
      for (int t = 0; t < 10; ++t)
        vm.tick();
      check(vm.w.var(1) == frozenV1, "overlay pause freezes parallel slots");
      vm.setOverlayPaused(false);
      return std::pair<int32_t, int32_t>{vm.w.var(1), vm.w.var(2)};
    };
    auto r16 = runParallel(16);
    auto r32 = runParallel(32);
    check(r16.first > 0 && r16.second > 0 && r16 == r32,
          "parallel common + map events run deterministically across quotas 16 and 32");
  }

  // 4. StereoLayout, 2DS & PureMode, TabMemory, AnnotationSidecar isolation
  {
    HardwareCaps n3ds{true, true, true, true, "New 3DS XL"};
    HardwareCaps o2ds{false, false, false, false, "Old 2DS"};
    UserPreferences prefs;
    prefs.stereoTier = StereoTier::Standard;
    StereoController sc;
    auto offZero = sc.compute(prefs, n3ds, 0.02f);
    check(!offZero.stereoActive && offZero.uiTextTotal == 0.0f,
          "slider below threshold keeps 2D");
    auto offActive = sc.compute(prefs, n3ds, 0.5f);
    for (int i = 0; i < 5; ++i) {
      const float before = i ? offActive.sliderFiltered : 0.f;
      if (i) offActive = sc.compute(prefs, n3ds, .5f);
      check(offActive.sliderFiltered > before && offActive.sliderFiltered - before <= .121f,
            "stereo ramps continuously from zero");
    }
    check(offActive.stereoActive && offActive.uiTextTotal == 0.0f,
          "UI text strictly zero parallax");
    check(offActive.backgroundTotal > 1.7f && offActive.foregroundWeatherTotal < 0.0f,
          "stereo layer signs match spec");
    check(offActive.leftEye(offActive.backgroundTotal) ==
              -offActive.rightEye(offActive.backgroundTotal),
          "left/right eyes split total evenly");
    check(offActive.enemyPlane(72) > offActive.enemyPlane(156) &&
          offActive.enemyPlane(72) < offActive.backgroundTotal &&
          offActive.enemyPlane(156) > offActive.foregroundWeatherTotal,
          "battle ranks sit between scenery and foreground");
    check(offActive.panoramaColumn(0, 320, false, -1) == 0 &&
          offActive.panoramaColumn(0, 320, true, 1) == 319 &&
          offActive.panoramaColumn(0, 320, true, -1) == 1 &&
          offActive.panoramaColumn(10, 352, false, 0) == 10,
          "flat backgrounds and central view remain stable, loops join at seam");
    for (auto tier : {StereoTier::Soft, StereoTier::Standard, StereoTier::Deep}) {
      prefs.stereoTier = tier;
      for (int value = 100; value >= 0; --value) {
        auto st = sc.compute(prefs, n3ds, value / 100.f);
        check(!st.uiTextTotal && (value || !st.stereoActive), "slider zero and text plane");
        for (int width : {1, 160, 320, 336, 400}) {
          for (int start = 0; start <= std::max(0, width - 320); ++start) {
            const int l = st.panoramaColumn(start, width, false, -1);
            const int r = st.panoramaColumn(start, width, false, 1);
            check(l + r == 2 * start && r >= 0 && l <= std::max(0, width - 320),
                  "symmetric safe panorama crop");
          }
        }
      }
    }
    prefs.stereoTier = StereoTier::Standard;
    sc.reset();
    for (int i = 0; i < 5; ++i) sc.compute(prefs, n3ds, .5f);
    const auto half = sc.compute(prefs, n3ds, .5f);
    check(sc.compute(prefs, n3ds, .506f).sliderFiltered == half.sliderFiltered,
          "steady slider rejects jitter");
    const auto raised = sc.compute(prefs, n3ds, 1.f);
    check(raised.sliderFiltered > .5f && raised.sliderFiltered < .7f, "large changes ramp");
    for (int i = 0; i < 10; ++i) sc.compute(prefs, n3ds, 1.f);
    const auto deep = sc.compute(prefs, n3ds, 1.f);
    for (int i = 0; i < 8; ++i) sc.compute(prefs, n3ds, 1.f, true);
    const auto calm = sc.compute(prefs, n3ds, 1.f, true);
    check(calm.backgroundTotal > 0 && calm.backgroundTotal < deep.backgroundTotal &&
          calm.uiTextTotal == 0 && !sc.compute(prefs, n3ds, 0.f).stereoActive,
          "reading eases depth, slider zero is immediate");
    check(deep.panoramaColumn(4, 352, false, 1) == 3 &&
          deep.panoramaColumn(8, 352, false, 1) == 6, "graduated panorama margins");
    for (int lines = 1; lines <= 64; ++lines) {
      int read = 0;
      const auto last = HistoryPage::at(lines, 7, -1);
      for (int turn = 0; turn < last.count; ++turn) {
        const auto page = HistoryPage::at(lines, 7, turn);
        check(page.first == read && page.rows > 0 && page.rows <= 7, "all history lines reachable");
        read += page.rows;
      }
      check(read == lines && HistoryPage::at(lines, 7, last.count).index == 0 &&
            last.first + last.rows == lines, "history wraps both ways");
    }
    BattlePlayback visual;
    visual.active = visual.impacted = true;
    visual.impact = visual.age = 7;
    check(visual.pulse() == 8, "both screens share the impact frame");
    visual.number = "-17";
    visual.stroke = BattlePlayback::Stroke::Heavy;
    check(visual.pauseTicks() == 2 && visual.recoil() == 5, "heavy hit has weight");
    visual.guarded = true;
    check(visual.pauseTicks() == 1 && visual.recoil() == 1, "guard absorbs recoil");
    visual.guarded = false;
    visual.critical = true;
    check(visual.pauseTicks() == 3, "critical hold");
    visual.missed = true;
    check(!visual.pauseTicks() && visual.recoil() == 2, "dodge without a hit stop");
    visual.age += 8;
    check(!visual.pulse(), "no persistent hit flash");
    auto off2ds = sc.compute(prefs, o2ds, 1.0f);
    check(!off2ds.stereoActive && off2ds.backgroundTotal == 0.0f,
          "2DS forces planar zero parallax");
    prefs.pureMode = true;
    auto offPure = sc.compute(prefs, n3ds, 1.0f);
    check(!offPure.stereoActive && prefs.stereoTier == StereoTier::Standard,
          "pure mode zeroes parallax without losing user preference");

    // UserPreferences serialization roundtrip
    std::string pbytes = prefs.serialize();
    UserPreferences prefs2;
    check(UserPreferences::deserialize(pbytes, prefs2) && prefs2.pureMode &&
              prefs2.stereoTier == StereoTier::Standard,
          "UserPreferences roundtrip");

    check(prefs2.screen == TopScreen::Auto, "v1 reserved byte uses automatic mode");
    prefs2.pureMode = false;
    prefs2.cycleScreen(n3ds);
    check(prefs2.screen == TopScreen::Wide && !sc.compute(prefs2, n3ds, 1).stereoActive &&
              prefs2.displayMode(o2ds) == TopScreen::Standard, "wide excludes stereo and old 2DS");
    check(UserPreferences::deserialize(prefs2.serialize(), prefs) && prefs.screen == TopScreen::Wide,
          "wide setting persisted");
    HardwareCaps n2ds{true, true, false, true, "New 2DS XL"};
    prefs.cycleScreen(n2ds);
    check(prefs.screen == TopScreen::Standard, "standard mode on 2DS XL");
    prefs.cycleScreen(n2ds);
    check(prefs.screen == TopScreen::Wide && !sc.compute(prefs, n2ds, 1).stereoActive, "2DS XL wide");
    prefs.cycleScreen(o2ds);
    check(prefs.screen == TopScreen::Standard, "unsupported mode skipped");
    AnnotationStore marks;
    const VisibleWorldRect area{0, 0, 319, 239};
    marks.addStroke(23, 1, 1, PenTool::Line, {{10, 50}, {300, 50}}, area);
    check(marks.eraseNear(23, 1, 1, {150, 50}, 3), "erase between sparse touch samples");
    auto separate = marks;
    for (int instance : {2, 3})
      separate.addStroke(23, instance, 1, PenTool::Line, {{1, 1}, {7, 1}}, area);
    check(separate.eraseNear(23, 2, 1, {5, 1}, 2) && separate.undo(23, 1, 1) &&
              separate.undo(23, 3, 1) && separate.undo(23, 2, 1) &&
              separate.strokesFor(23, 1, 1).size() == 1 &&
              separate.strokesFor(23, 2, 1).size() == 1 && separate.totalStrokes() == 2,
          "undo tracks each map instance independently");
    marks.setKeyCursor(100, 50, area);
    marks.setTool(PenTool::Circle);
    marks.moveKeyCursor(0, 0, true, 23, 1, 1, area);
    const auto ring = marks.strokesFor(23, 1, 1).at(0).points;
    check(ring.size() > 20 && ring.front().wx == 109 && ring.front().wy == 50 &&
              ring.front().wx == ring.back().wx && ring.front().wy == ring.back().wy,
          "circle stamp closes on a nine pixel radius");
    marks.setTool(PenTool::Eraser);
    marks.moveKeyCursor(0, 0, true, 23, 1, 1, area);
    check(marks.totalStrokes() == 0, "keyboard eraser removes ink instead of drawing");
    marks.setTool(PenTool::Line);
    marks.moveKeyCursor(8, 0, true, 23, 1, 1, area);
    marks.liftPen();
    marks.moveKeyCursor(0, 8, true, 23, 1, 1, area);
    check(marks.totalStrokes() == 2, "lifted pen separates strokes");
    marks.addStroke(23, 1, 1, PenTool::Circle, {{2, 2}, {50, 2}}, area);
    AnnotationStore copy;
    auto bytes = marks.serializeSidecar(1, 1, 1);
    check(copy.loadSidecar(bytes, 1, 1, 23, 3) == SidecarStatus::Ok, "ring sidecar roundtrip");
    auto curves = copy.strokesFor(23, 3, 1);
    check(curves.size() == 3 && curves.back().points.front().wx == 50, "drag sets radius");
    for (const auto &p : curves.back().points)
      check(p.wx >= 0 && p.wy >= 0, "ring stays in visible bounds");

    // TabMemory: restores focus, falls back on missing item, never restores confirm
    TabMemory tm;
    tm.save(3, TabCategory::Inventory, 1, 2, 105);
    auto r1 = tm.restore(3, TabCategory::Inventory, {101, 104, 105}, 2);
    check(r1.tabIndex == 1 && r1.focusId == 105 && !r1.pendingConfirm,
          "tab memory restored");
    auto r2 = tm.restore(3, TabCategory::Inventory, {101, 104}, 2);
    check(r2.focusId == 104 && !r2.pendingConfirm,
          "tab memory falls back to nearest valid item when sold out");
  }

  // 5. PresentationApp Title Screen -> Opening (\N[27] choice expansion) -> Cave -> 7-Experience + Storage
  {
    HardwareCaps n3ds{true, true, true, true, "New 3DS XL"};
    PresentationApp app(boot, pages, ident, strings, 42, n3ds);
    MemSlots slots;
    MemAnns anns;
    app.setStorage(&slots, &anns);

    {
      MenuController gallery;
      SceneView scene;
      scene.mode = SceneMode::Message;
      scene.mapId = 2;
      scene.activePictures = {{1, "風景・蓮"}, {20, "地名"}};
      gallery.rememberScenery(scene);
      auto damaged = gallery.galleryData();
      damaged.back() ^= 1;
      MenuController clean;
      check(!clean.mergeGallery(damaged) && !clean.buildTitleView(0, app.preferences()).items[3].enabled,
            "gallery checksum rejection is atomic");
      check(gallery.buildTitleView(0, app.preferences()).items[3].enabled,
            "foreground nameplate does not mask gallery unlock");
    }
    // Must boot into authentic Ruina Title Screen first!
    check(app.isOnTitleScreen() && app.lastView().mode == SceneMode::Title,
          "boots into authentic Ruina Title Screen");
    check(!app.lastView().titleGraphicName.empty(), "title graphic populated");
    check(app.lastView().menu.open && app.lastView().menu.items.size() == 6,
          "title screen has 6 menu entries");
    check(!app.lastView().menu.items[1].enabled &&
              !app.lastView().menu.items[1].disabledReason.empty(),
          "Continue disabled with readable reason when no saves exist");

    auto tapTitle = [&](int x, int y) {
      InputFrame touch{};
      touch.tx = x;
      touch.ty = y;
      touch.touchPhase = TouchPhase::Down;
      app.step(touch);
      touch.touchPhase = TouchPhase::Up;
      app.step(touch);
    };
    auto touchAt = [](PresentationApp &a, TouchPhase phase, int x, int y, U keys = 0) {
      InputFrame f{};
      f.touchPhase = phase;
      f.tx = x;
      f.ty = y;
      f.pressed = keys;
      a.step(f);
    };
    auto tap = [&](PresentationApp &a, Rect r) {
      touchAt(a, TouchPhase::Down, r.x + r.w / 2, r.y + r.h / 2);
      touchAt(a, TouchPhase::Up, r.x + r.w / 2, r.y + r.h / 2);
    };
    auto keyPress = [](PresentationApp &a, U button) {
      InputFrame input{};
      input.pressed = button;
      a.step(input);
    };
    using Layout = ViewportTransform;
  auto singleTarget = Layout::battleEnemyRect(0, 1);
  check(singleTarget.contains(160, 127) && !singleTarget.contains(40, 90) &&
        !singleTarget.contains(160, 64) && !singleTarget.contains(160, 185),
        "single enemy uses the centered parchment row");
    {
      for (bool stereo : {true, false}) {
        auto caps = n3ds;
        caps.supportsStereo3D = stereo;
        PresentationApp settings(boot, pages, ident, strings, 42, caps);
        settings.step({});
        tap(settings, Layout::titleRect(4));
        keyPress(settings, btn::kDown);
        keyPress(settings, btn::kDown);
        int px = settings.preferences().fontSize;
        keyPress(settings, btn::kLeft);
        check(settings.preferences().fontSize == (px == 12 ? 16 : px-2), "smaller type with left");
        keyPress(settings, btn::kRight);
        check(settings.preferences().fontSize == px, "larger type with right");
        keyPress(settings, btn::kDown);
        if (stereo) keyPress(settings, btn::kDown);
        bool pure = settings.preferences().pureMode;
        keyPress(settings, btn::kRight);
        check(settings.preferences().pureMode != pure, "pure mode uses setting ID on 2DS");
      }
      PresentationApp resume(boot, pages, ident, strings, 42, n3ds);
      resume.step({});
      touchAt(resume, TouchPhase::Down, 280, 12);
      const auto initial = resume.preferences().language;
      resume.notifyLifecycleResume();
      touchAt(resume, TouchPhase::Up, 280, 12);
      check(resume.preferences().language == initial, "stale touch released across resume");
      resume.notifyLifecycleResume();
      keyPress(resume, btn::kL);
      check(resume.preferences().language == cycleLanguage(initial), "first L after resume");
      PresentationApp history(boot, pages, ident, strings, 42, n3ds);
      keyPress(history, btn::kA);
      history.vm().wait = Wait::Text;
      ++history.vm().token;
      history.vm().text = R"(前\!秘密)";
      history.step({});
      keyPress(history, btn::kY);
      check(history.lastView().mode == SceneMode::Backlog && history.readLog().size() &&
            history.readLog().entries().back().expandedJa == "前", "Y leaked hidden text");
      PresentationApp over(boot, pages, ident, strings, 42, n3ds);
      over.vm().wait = Wait::Title;
      over.vm().show.gameOver = true;
      auto lang = over.preferences().language;
      for (U key : {U(btn::kL), U(btn::kL | btn::kA), U(btn::kL | btn::kB | btn::kStart), 0u}) {
        if (key) keyPress(over, key);
        else tap(over, Layout::kLanguageRect);
        lang = cycleLanguage(lang);
        check(over.lastView().gameOver && over.preferences().language == lang,
              "GameOver language takes precedence over exit");
      }
      PresentationApp dialog(boot, pages, ident, strings, 42, n3ds);
      keyPress(dialog, btn::kA);
      dialog.vm().wait = Wait::Text;
      ++dialog.vm().token;
      dialog.vm().text = R"(abcdef\^)";
      dialog.step({});
      touchAt(dialog, TouchPhase::Down, 280, 12);
      check(dialog.activeMessage() && dialog.activeMessage()->autoClose, "auto close fixture");
      const auto before = dialog.activeMessage()->revealedCodepoints();
      const auto token = dialog.vm().token;
      lang = dialog.preferences().language;
      touchAt(dialog, TouchPhase::Up, 280, 12);
      check(dialog.preferences().language == cycleLanguage(lang) && dialog.vm().token == token &&
            dialog.activeMessage() && dialog.activeMessage()->revealedCodepoints() == before,
            "touch language before auto close");
      dialog.step({});
      check(dialog.vm().token != token, "auto close resumes next frame");
    }
    {
      PresentationApp setup(boot, pages, ident, strings, 42, n3ds);
      setup.step({});
      tap(setup, Layout::titleRect(4));
      keyPress(setup, btn::kUp);
      check(setup.lastView().menu.focusIndex == 5 && setup.lastView().menu.items.size() == 6,
            "screen row reachable from title");
      keyPress(setup, btn::kRight);
      check(setup.preferences().screen == TopScreen::Wide, "right activates wide");
      keyPress(setup, btn::kA);
      check(setup.preferences().screen == TopScreen::Standard, "A activates standard");
      keyPress(setup, btn::kLeft);
      keyPress(setup, btn::kB);
      check(setup.preferences().screen == TopScreen::Wide, "leave menu in wide mode");
      keyPress(setup, btn::kSelect | btn::kA);
      check(setup.isOnTitleScreen() && setup.preferences().screen == TopScreen::Standard,
            "blind recovery keeps title and forces 400");
    }
    touchAt(app, TouchPhase::Down, 150, 40);
    check(app.lastView().pressed.is(Control::Row, 0), "press preview");
    touchAt(app, TouchPhase::Hold, 150, 62);
    check(app.lastView().pressed.is(Control::Row, 0), "touch jitter guard");
    touchAt(app, TouchPhase::Hold, 150, 70);
    check(app.lastView().pressed.control == Control::None, "sliding out releases preview");
    touchAt(app, TouchPhase::Up, 150, 40);
    check(app.isOnTitleScreen(), "sliding back cannot re-arm a canceled tap");
    touchAt(app, TouchPhase::Down, 150, 40);
    touchAt(app, TouchPhase::Up, 150, 40, btn::kL | btn::kA);
    check(app.isOnTitleScreen(), "same-frame L disarms title tap");
    keyPress(app, btn::kL);
    keyPress(app, btn::kL);
    tapTitle(150, 201);
    check(app.isOnTitleScreen(), "caption cannot trigger New Game");
    auto lang = app.preferences().language;
    tapTitle(288, 20);
    check(app.preferences().language != lang && app.isOnTitleScreen(), "title language badge");
    tapTitle(288, 20);
    tapTitle(288, 20);
    check(app.preferences().language == lang, "badge cycles all languages");
    InputFrame nav{};
    nav.pressed = btn::kDown;
    app.step(nav);
    check(app.lastView().menu.focusIndex == 1, "focus disabled Continue for reason");
    nav.held = btn::kDown;
    nav.pressed = 0;
    for(int n=1;n<=23;++n) {
      app.step(nav);
      check(app.lastView().menu.focusIndex == (n<18?1:n<23?2:3), "18/5 menu repeat");
    }
    nav.held = 0;
    nav.pressed = btn::kUp;
    app.step(nav);
    app.step(nav);
    nav.pressed = btn::kUp;
    app.step(nav);
    check(app.lastView().menu.focusIndex == 0, "navigate back from disabled row");

    // Select New Game (item 0) with A
    {
      InputFrame startGame{};
      startGame.pressed = btn::kA;
      app.step(startGame);
      check(!app.isOnTitleScreen(), "New Game exits Title Screen");
    }

    // Advance through opening to Cave explore
    auto settleApp = [&](PresentationApp &a) {
      for (int s = 0;
           s < 4000 && (a.lastView().battle.playback.active || a.vm().wait == Wait::Run || a.vm().wait == Wait::Time ||
                        (a.vm().wait == Wait::End && !a.vm().w.route.empty()));
           ++s) {
        a.step({});
      }
    };
    auto sendAppKey = [&](PresentationApp &a, const std::string &k) {
      settleApp(a);
      if (a.vm().wait == Wait::Text && a.activeMessage() &&
          !a.activeMessage()->isFullyRevealed()) {
        InputFrame rev{};
        rev.pressed = btn::kA;
        a.step(rev);
      }
      if (k == "1") {
        InputFrame nav{};
        nav.pressed = btn::kDown;
        a.step(nav);
      }
      InputFrame f{};
      f.pressed = btn::kA;
      a.step(f);
      settleApp(a);
    };
    {
      {
        PresentationApp credits(boot, pages, ident, strings, 42, n3ds);
        tap(credits, Layout::titleRect(5));
        touchAt(credits, TouchPhase::Down, 100, 70);
        check(credits.lastView().mode == SceneMode::Credits &&
              credits.lastView().pressed.control == Control::None, "credits have no invisible rows");
        touchAt(credits, TouchPhase::Up, 100, 70);
        check(credits.lastView().mode == SceneMode::Credits, "credits body is inert");
        tap(credits, Layout::kFooterRect);
        check(credits.lastView().mode == SceneMode::Title, "credits footer closes");
      }
      PresentationApp planar(boot, pages, ident, strings, 42, {false, false, false, false, "2DS"});
      tap(planar, Layout::titleRect(4));
      const auto &rows = planar.lastView().menu.items;
      check(rows.size() == 5 && rows[3].id == 4 && rows[4].id == 5, "2DS omits stereo row");
      for (int i = 0; i < 3; ++i) keyPress(planar, btn::kDown);
      keyPress(planar, btn::kA);
      check(planar.preferences().pureMode, "2DS remapped pure mode");
    }
    // Step 0: dismiss first opening message -> reaches 4-origin choice screen!
    sendAppKey(app, "A");
    check(app.vm().wait == Wait::Choice, "reached 4-origin choice screen");
    for (int frame = 0; frame < 60; ++frame)
      app.step({}); // Wait for the prologue picture to finish fading in.
    {
      const auto &cv = app.lastView();
      check(cv.choices.size() == 4, "exactly 4 origin choices (no blank 5th cancel box)");
      // In Zh mode, real full Simplified Chinese translations MUST be present (no fallback to JA 賢者の弟子!)
      check(cv.choices[0].label != cv.choices[0].labelJa && !cv.choices[0].labelZh.empty(),
            "origin choice #0 renders real Chinese translation in Zh mode");
      for (const auto &ch : cv.choices) {
        check(ch.label.find("\\N[27]") == std::string::npos,
              "choice label has ZERO raw \\N[27]");
        check(ch.label.find("[[T") == std::string::npos,
              "choice label has ZERO raw [[Txx]]");
      }
      // Verify L cycles language on Choice screen without consuming choice!
      U tokChoice = app.vm().token;
      keyPress(app, btn::kDown);
      const int savedFocus = app.lastView().choiceFocus;
      keyPress(app, btn::kY);
      check(app.lastView().mode == SceneMode::Backlog, "history from choice");
      keyPress(app, btn::kB);
      check(app.lastView().mode == SceneMode::Choice && savedFocus == app.lastView().choiceFocus &&
            tokChoice == app.vm().token, "choice focus survives history");
      keyPress(app, btn::kUp);
      InputFrame lPress{};
      lPress.pressed = btn::kL;
      const auto &svJa = app.step(lPress);
      check(svJa.language == Language::Ja && app.vm().token == tokChoice &&
                svJa.choices[0].label.find("賢者の弟子") != std::string::npos,
            "L switches choice labels to JA cleanly");
      const auto &svBi = app.step(lPress); // Bilingual
      check(svBi.language == Language::Bilingual &&
                svBi.choices[0].label.find("賢者の弟子") != std::string::npos &&
                svBi.choices[0].label.find(" / ") != std::string::npos,
            "Bilingual choice displays JA / ZH pair cleanly");
      app.step(lPress); // Back to Zh
      check(app.lastView().language == Language::Zh, "L cycles back to Zh");
    }
    std::vector<std::string> seq = {"1", "A", "0", "A", "0", "A", "0", "A", "A"};
    for (int i = 0; i < 15; ++i)
      seq.push_back("A");
    seq.push_back("0");
    for (int i = 0; i < 6; ++i)
      seq.push_back("A");
    bool testedFaces = false, testedName = false;
    for (size_t idx = 0; idx < seq.size(); ++idx) {
      if (!app.lastView().portraitSheet.empty()) {
        testedFaces = true;
        auto token = app.vm().token;
        for (int i = 0; i < 4; ++i) {
          auto r = Layout::choiceRect(i, 4, true);
          touchAt(app, TouchPhase::Down, r.x + 20, r.y + 20);
          check(app.lastView().pressed.is(Control::Choice, app.lastView().choices.at(i).id),
                "portrait hit matches original choice");
          touchAt(app, TouchPhase::Hold, 159, 204);
          touchAt(app, TouchPhase::Up, 159, 204);
        }
        keyPress(app, btn::kRight);
        check(app.lastView().choices[1].selected && app.vm().token == token, "portrait right");
        keyPress(app, btn::kLeft);
        check(app.lastView().choices[0].selected && app.vm().token == token, "portrait left");
        tap(app, Layout::choiceRect(0, 4, true));
        settleApp(app);
        continue;
      }
      if (app.vm().wait == Wait::Name) {
        testedName = true;
        auto original = app.lastView().nameInput.currentName;
        check(app.lastView().nameInput.pinyin && app.lastView().nameInput.gridChars.front() == "王",
              "Chinese naming opens on Chinese characters");
        {
          PresentationApp entry(boot, pages, ident, strings, 42, n3ds);
          keyPress(entry, btn::kA);
          entry.vm() = app.vm();
          entry.step({});
          int actor = entry.vm().nameInputActor();
          const auto &nv = entry.lastView().nameInput;
          auto pressCell = [&](const std::string &label) {
            auto it = std::find(nv.gridChars.begin(), nv.gridChars.end(), label);
            check(it != nv.gridChars.end(), "missing keyboard cell");
            tap(entry, Layout::nameCell(int(it - nv.gridChars.begin())));
          };
          pressCell("清空");
          pressCell("z");
          pressCell("h");
          pressCell("a");
          pressCell("o");
          check(nv.spelling == "zhao" && nv.gridChars.front() == "赵", "surname by pinyin");
          pressCell("赵");
          pressCell("y");
          pressCell("i");
          pressCell("→");
          check(nv.candidatePage == 1, "candidate paging by touch");
          pressCell("←");
          keyPress(entry, btn::kB);
          check(nv.currentName == "赵" && nv.spelling == "y", "erase spelling first");
          keyPress(entry, btn::kB);
          keyPress(entry, btn::kL | btn::kA);
          check(!nv.pinyin && nv.currentName == "赵" && nv.gridChars.front() == "あ",
                "Japanese retains only the original input pages and literal name");
          keyPress(entry, btn::kL);
          check(nv.pinyin && nv.currentName == "赵", "bilingual offers pinyin");
          pressCell("y");
          pressCell("u");
          pressCell("n");
          pressCell("云");
          check(nv.currentName == "赵云", "Chinese name preview");
          keyPress(entry, btn::kB);
          keyPress(entry, btn::kA);
          check(nv.currentName == "赵王", "A selects the focused candidate");
          keyPress(entry, btn::kB);
          pressCell("云");
          tap(entry, Layout::kCharset);
          check(nv.charsetPage == 1 && !nv.pinyin, "charset touch matches Y");
          keyPress(entry, btn::kL);
          for (int i = 0; i < 11; ++i)
            pressCell("龙");
          check(nv.bytesRemaining == 0 && nv.currentName.size() == 36, "full UTF-8 buffer");
          for (int i = 0; i < 10; ++i)
            pressCell("删除");
          pressCell("确定");
          check(entry.vm().w.names.at(actor) == "赵云" && entry.vm().playerRenamedActors.count(actor),
                "commit literal Chinese name");
          auto fixture = entry.vm();
          fixture.enterMapClean(3, 9, 1);
          fixture.w.canSave = true;
          auto slot = Save::serialize(fixture, 1, 1, 0);
          VM restored(boot, pages, ident, 42);
          Save::restore(restored, slot, 1);
          check(restored.w.names.at(actor) == "赵云" && restored.playerRenamedActors.count(actor),
                "Chinese name survives cold save read");
        }
        keyPress(app, btn::kL);
        for (int i = 0; i < 5; ++i) {
          auto &nv = app.lastView().nameInput;
          check(nv.charsetPage == i && nv.gridChars.size() == 50 && nv.gridChars[49] == "OK",
                "all keyboard pages include confirm");
          if (i == 3)
            check(nv.gridChars[3] == "z", "complete lowercase alphabet");
          keyPress(app, btn::kY);
        }
        auto token = app.vm().token;
        keyPress(app, btn::kL | btn::kA);
        keyPress(app, btn::kL);
        check(app.vm().token == token && app.lastView().nameInput.currentName == original,
              "language change cannot submit default name");
      }
      sendAppKey(app, seq[idx]);
    }
    check(testedFaces && testedName && app.vm().playerRenamedActors.empty(),
          "opening default kept through portrait and name selection");
    check(app.vm().wait == Wait::End && app.vm().w.map == 23,
          "PresentationApp reached Cave map 23");
    check(!app.lastView().mapName.empty() &&
              app.lastView().mapName.find("瀑布洞窟") != std::string::npos,
          "Cave map 23 exposes real localized Chinese mapName");
    check(!app.lastView().party.empty() && !app.lastView().party[0].faceName.empty(),
          "PartyMemberView exposes actor faceName for handbook");

    // Verify Equip menu uses real item names from boot.bin 250000+ (not raw "#id")
    {
      InputFrame openMenu{};
      openMenu.pressed = btn::kX;
      app.step(openMenu);
      check(app.lastView().mode == SceneMode::Menu && app.lastView().menu.open,
            "X opens MainMenu");
      // Navigate to Equip (index 2) and open
      InputFrame down{};
      down.pressed = btn::kDown;
      app.step(down);
      app.step(down);
      InputFrame confirm{};
      confirm.pressed = btn::kA;
      const auto &eqView = app.step(confirm);
      check(eqView.menu.category == TabCategory::Equip && eqView.menu.items.size() == 5,
            "Equip screen lists 5 slots");
      check(eqView.menu.detail.find("攻") != std::string::npos &&
                eqView.menu.detail.find("防") != std::string::npos,
            "Equip screen displays live stat summary");
      for (const auto &row : eqView.menu.items)
        check(row.label.find('$') == std::string::npos, "equipment renders RM icons");
      auto items = app.vm().w.items;
      auto stats = app.vm().w.actors.at(app.vm().w.hero()).values;
      keyPress(app, btn::kA);
      keyPress(app, btn::kDown);
      keyPress(app, btn::kB);
      check(app.lastView().menu.items.size() == 5 && items == app.vm().w.items &&
                stats == app.vm().w.actors.at(app.vm().w.hero()).values,
            "equipment preview and cancel leave gear and stock intact");
      InputFrame back{};
      back.pressed = btn::kB;
      app.step(back); // Back to MainMenu
      app.step(back); // Close MainMenu
      check(app.lastView().mode == SceneMode::Explore, "B closes back to Explore");
    }

    {
      int reads = slots.reads;
      keyPress(app, btn::kX);
      check(slots.reads == reads, "main menu does not rescan all slots");
      check(app.lastView().menu.focusIndex == 2, "restored equipment focus");
      keyPress(app, btn::kDown);
      keyPress(app, btn::kDown);
      tap(app, Layout::menuItemRect(0));
      check(app.lastView().menu.category == TabCategory::Equip,
            "scrolled first visible row selects the displayed equipment entry");
      keyPress(app, btn::kB);
      keyPress(app, btn::kB);
    }

    {
      tap(app, Layout::handbookEntryRect(0));
      auto total = app.lastView().menu.items.size();
      keyPress(app, btn::kL);
      keyPress(app, btn::kL);
      for (const auto &row : app.lastView().menu.items)
        check(row.label.find('\n') == std::string::npos && !row.suffix.empty(),
              "bilingual item count has dedicated column");
      keyPress(app, btn::kL);
      tap(app, Layout::kMenuSwitch);
      check(app.lastView().menu.tabIndex == 1 && app.lastView().menu.items.size() <= total,
            "field item tab via touch");
      for (auto &item : app.lastView().menu.items)
        check(app.vm().itemType(item.id) == 6 || app.vm().canUseFieldSwitch(item.id),
              "field tab contains only medicine and tools");
      tap(app, Layout::kFooterRect);
      check(app.lastView().mode == SceneMode::Menu, "reading detail does not close the menu");
      tap(app, Layout::kMenuBack);
      check(app.lastView().mode == SceneMode::Explore, "visible return label goes back");
      tap(app, Layout::handbookEntryRect(0));
      check(app.lastView().menu.tabIndex == 1, "field tab restored");
      keyPress(app, btn::kLeft);
      keyPress(app, btn::kB);
      keyPress(app, btn::kB);
      for (int i = 0; i < 4; ++i)
        keyPress(app, btn::kDown);
      keyPress(app, btn::kA);
      check(app.lastView().mode == SceneMode::Gallery &&
                app.lastView().menu.previewPicture == "風景・蓮",
            "gallery offers only observed opening art");
      keyPress(app, btn::kB);
      keyPress(app, btn::kB);
    }
    {
      InputRouter movement;
      InputFrame f{};
      f.held = f.pressed = btn::kUp;
      std::vector<WorldPoint> stroke;
      auto route = [&](SceneMode mode) {
        return movement.route(f, app.vm(), mode, 1, false, false, PenTool::Line, true, &stroke, nullptr);
      };
      check(route(SceneMode::Explore).dir == 3, "first direction step");
      f.pressed = 0;
      for (int i = 0; i < 5; ++i)
        check(route(SceneMode::Explore).dir == -1, "no premature movement");
      check(route(SceneMode::Explore).dir == 3, "first held step");
      for (int i = 0; i < 5; ++i)
        check(route(SceneMode::Explore).dir == -1, "held step interval");
      check(route(SceneMode::Explore).dir == 3, "repeat step");
      f.held |= btn::kA;
      f.pressed = btn::kUp;
      check(route(SceneMode::Explore).key == 5, "accelerated direction");
      f.pressed = 0;
      check(route(SceneMode::Explore).dir == -1 && route(SceneMode::Explore).dir == -1 &&
                route(SceneMode::Explore).dir == 3, "accelerated cadence");
      route(SceneMode::Menu);
      for (int i = 0; i < 15; ++i)
        check(route(SceneMode::Explore).dir == -1, "menu cancels repeat");
    }
    // Verify Save via setStorage enables Title Continue on fresh app with same slots!
    {
      auto sr = app.saveSlot(slots, anns, 0, 125);
      check(sr.ok, "save slot 0 for Title Continue check");
      PresentationApp titleApp(boot, pages, ident, strings, 42, n3ds);
      titleApp.setStorage(&slots, &anns);
      check(titleApp.lastView().mode == SceneMode::Title &&
                titleApp.lastView().menu.items[1].enabled,
            "Title Continue enabled when valid save slot exists");
      InputFrame down{};
      down.pressed = btn::kDown;
      titleApp.step(down); // Focus Continue
      check(titleApp.lastView().menu.detail.find("01    00:02") == 0,
            "continue identifies slot and elapsed time before loading");
      InputFrame ok{};
      ok.pressed = btn::kA;
      titleApp.step(ok);
      check(!titleApp.isOnTitleScreen() && titleApp.vm().w.map == 23,
            "Title Continue loads real save slot into Cave map 23");
      {
        MemSlots saves;
        MemAnns notes;
        PresentationApp writer(boot, pages, ident, strings, 42, n3ds);
        check(writer.loadSlot(slots, anns, 0, true).ok, "load for tab memory");
        writer.vm().w.canSave = true;
        tap(writer, Layout::handbookEntryRect(0));
        if (!writer.lastView().menu.tabIndex)
          tap(writer, Layout::kMenuSwitch);
        keyPress(writer, btn::kB);
        for (int i = 0; i < 3; ++i)
          check(writer.saveSlot(saves, notes, 0, 5 + i).ok, "save tab memory");
        tap(writer, Layout::handbookEntryRect(0));
        check(writer.lastView().menu.tabIndex == 1, "three saves retain field tab");
        PresentationApp reader(boot, pages, ident, strings, 42, n3ds);
        reader.setStorage(&saves, &notes);
        tap(reader, Layout::titleRect(2));
        tap(reader, Layout::saveSlotRect(0));
        if (reader.lastView().menu.awaitingConfirm)
          keyPress(reader, btn::kA);
        check(!reader.isOnTitleScreen(), "load via title archive");
        tap(reader, Layout::handbookEntryRect(4));
        check(reader.lastView().mode == SceneMode::SaveLoad &&
              reader.lastView().menu.tabIndex == 0 && !reader.lastView().menu.awaitingConfirm,
              "title archive does not change save tab");
        keyPress(reader, btn::kB);
        tap(reader, Layout::handbookEntryRect(0));
        check(reader.lastView().menu.tabIndex == 1, "cold load retains field tab");
      }
      {
        PresentationApp cold(boot, pages, ident, strings, 42, n3ds);
        cold.setStorage(&slots, &anns);
        check(cold.lastView().menu.items[3].enabled, "gallery available after restart");
        tap(cold, Layout::titleRect(3));
        check(cold.lastView().menu.previewPicture == "風景・蓮", "cold title previews seen art");
        keyPress(cold, btn::kB);
        check(cold.loadSlot(slots, anns, 0, true).ok, "load with gallery");
        keyPress(cold, btn::kX);
        keyPress(cold, btn::kA);
        check(cold.lastView().menu.previewPicture == "風景・蓮", "loading keeps gallery");
      }
      MemSlots copy = slots;
      MemAnns notes;
      titleApp.setStorage(&copy, &notes);
      keyPress(titleApp, btn::kX);
      check(titleApp.lastView().menu.focusIndex == 6 &&
            titleApp.lastView().menu.scrollAnchor == 2, "gallery focus and first visible row restored");
      for (int i = 0; i < 2; ++i)
        keyPress(titleApp, btn::kUp);
      keyPress(titleApp, btn::kA);
      check(titleApp.lastView().mode == SceneMode::SaveLoad, "archive from main menu");
      keyPress(titleApp, btn::kB);
      check(titleApp.lastView().menu.category == TabCategory::MainMenu &&
                titleApp.lastView().menu.focusIndex == 4, "B restores main menu archive focus");
      keyPress(titleApp, btn::kB);
      tap(titleApp, Layout::handbookEntryRect(4));
      tap(titleApp, Layout::saveSlotRect(0));
      check(titleApp.lastView().menu.awaitingConfirm, "occupied slot requests confirmation");
      keyPress(titleApp, btn::kB);
      check(titleApp.lastView().mode == SceneMode::SaveLoad &&
                !titleApp.lastView().menu.awaitingConfirm && copy.data[0][0] == slots.data[0][0] &&
                copy.data[0][1] == slots.data[0][1],
            "first B cancels overwrite without leaving archive or writing");
      keyPress(titleApp, btn::kB);
      check(titleApp.lastView().mode == SceneMode::Explore, "shortcut returns directly to exploration");
      tap(titleApp, Layout::handbookEntryRect(4));
      tap(titleApp, Layout::kSaveCancel);
      check(titleApp.lastView().mode == SceneMode::Explore, "touch back follows shortcut origin");
      tap(titleApp, Layout::handbookEntryRect(4));
      check(titleApp.lastView().mode == SceneMode::SaveLoad &&
                titleApp.lastView().menu.archive[0].duration == "00:02", "archive duration");
      tap(titleApp, Layout::saveSlotRect(0));
      tap(titleApp, Layout::saveSlotRect(0));
      check(titleApp.lastView().menu.awaitingConfirm && copy.data[0][0].empty(),
            "repeated archive taps cannot overwrite");
      tap(titleApp, Layout::saveTabRect(1));
      tap(titleApp, Layout::saveSlotRect(1));
      check(!titleApp.lastView().menu.awaitingConfirm, "no loading an empty slot");
      tap(titleApp, Layout::saveTabRect(0));
      tap(titleApp, Layout::saveSlotRect(2));
      keyPress(titleApp, btn::kRight);
      check(titleApp.lastView().menu.focusIndex == 3 && !titleApp.lastView().menu.awaitingConfirm,
            "moving focus cancels a pending save");
      tap(titleApp, Layout::saveSlotRect(4));
      tap(titleApp, Layout::kSaveAccept);
      check(copy.data[4][1].size() > 60 && word(copy.data[4][1], 20) >= 125 &&
                copy.data[2][1].empty(), "confirmed save uses the right slot and restored play time");
      {
        auto field = titleApp.vm();
        field.w.canMenu = true;
        field.wait = Wait::End;
        field.stack.clear();
        field.w.party = {1, 4, 17};
        auto &a = field.w.actors.at(1);
        a.skills.erase(27);
        field.w.items[871] = 2;
        check(!field.runMainMenuAction(0, 1, 4, 871) && field.w.items[871] == 2,
              "book rejects excluded reader");
        check(field.runMainMenuAction(0, 1, 1, 871) && a.skills.count(27) &&
              !field.runMainMenuAction(0, 1, 1, 871) && field.w.items[871] == 1,
              "teach once per reader");
        field.w.items[862] = 1;
        const int hp = a.values[4];
        check(field.runMainMenuAction(0, 1, 1, 862) && a.values[4] == hp + 16 &&
              !field.w.items[862], "permanent growth item");
        auto &guest = field.w.actors.at(17);
        guest.values[10] = 456;
        check(!field.runMainMenuAction(1, 17, 0, 0) && guest.values[10] == 456 &&
              !field.canEquip(17, 0, 456), "guest equipment is fixed");
      }
      {
        auto gear = titleApp.vm();
        gear.w.canMenu = true;
        gear.wait = Wait::End;
        gear.stack.clear();
        gear.w.party = {1, 2, 6};
        auto &knight = gear.w.actors.at(1).values;
        knight[10] = 0;
        knight[11] = 740;
        gear.w.items[740] = 99;
        gear.w.items[483] = gear.w.items[787] = 1;
        check(!gear.runMainMenuAction(1, 1, 0, 483) && knight[11] == 740 && gear.w.items[483] == 1,
              "no hand swap when there is no space for the shield");
        gear.w.items[740] = 0;
        {
          auto copyGear = gear;
          BilingualStore gearStrings(strings, ident);
          MenuController equipment;
          equipment.open(copyGear, 1, TabCategory::Equip);
          UserPreferences display;
          auto select = [&](IntentKind kind, int value) {
            Intent input{};
            input.kind = kind;
            input.value = value;
            return equipment.handleIntent(input, copyGear, display, n3ds, 1);
          };
          check(!select(IntentKind::MenuConfirm, 0).applied, "slot selection is not a gear change");
          auto list = equipment.buildView(copyGear, gearStrings, display, n3ds);
          int pos = -1;
          for (int i = 0; i < int(list.items.size()); ++i)
            if (list.items[i].id == 483) pos = i;
          check(pos >= 0, "two-handed weapon listed");
          select(IntentKind::MenuNavigate, pos);
          auto preview = equipment.buildView(copyGear, gearStrings, display, n3ds);
          check(preview.hasGearStats && copyGear.w.actors.at(1).values[11] == 740, "preview preserves shield");
          check(select(IntentKind::MenuConfirm, pos).applied, "successful change acknowledged");
          for (int i = 0; i < 4; ++i)
            check(preview.gearStats[i] + preview.gearDelta[i] == copyGear.actorEffectiveStat(1, i + 6),
                  "all four displayed changes match equipped stats after displacement");
        }
        check(gear.runMainMenuAction(1, 1, 0, 483) && !knight[11] && gear.w.items[740] == 1 &&
                  gear.runMainMenuAction(1, 1, 1, 740) && !knight[10] && gear.w.items[483] == 1,
              "two-handed weapons and shields displace one another without loss");
        check(gear.canEquip(1, 4, 787) && !gear.canEquip(6, 4, 787) &&
                  !gear.runMainMenuAction(1, 6, 4, 787) && gear.w.items[787] == 1,
              "hero-only relic stays out of companion inventory slots");
        gear.w.items[481] = 1;
        check(gear.usesTwoWeapons(2) && !gear.canEquip(2, 1, 740) &&
                  !gear.canEquip(2, 1, 483) && gear.runMainMenuAction(1, 2, 1, 481) &&
                  gear.w.actors.at(2).values[11] == 481, "second weapon slot obeys actor rules");
      }
      {
        auto &vm = titleApp.vm();
        vm.enterMapClean(40, 0, 0);
        vm.w.sw(20) = 1;
        vm.w.canSave = false;
        vm.wait = Wait::Run;
        titleApp.step({});
        check(vm.wait == Wait::Choice, "scripted save point");
        for (int i = 0; i < (vm.lastPage == 2757 ? 2 : 1); ++i)
          keyPress(titleApp, btn::kDown);
        keyPress(titleApp, btn::kA);
        check(titleApp.lastView().menu.saveOnly && titleApp.lastView().menu.tabIndex == 0,
              "script opens save-only screen while general saving disabled");
        keyPress(titleApp, btn::kX);
        check(titleApp.lastView().menu.tabIndex == 0, "cannot load from event save");
        auto saves = vm.w.saveCount;
        tap(titleApp, Layout::saveSlotRect(3));
        check(vm.w.saveCount == saves, "selecting slot does not commit");
        tap(titleApp, Layout::kSaveAccept);
        check(vm.w.saveCount == saves + 1 && !vm.w.canSave && !copy.data[3][1].empty(),
              "event confirms only after actual storage");
        check(titleApp.loadSlot(copy, anns, 3, true, true).ok && vm.wait == Wait::Run &&
                  vm.w.saveCount == saves + 1 && !vm.w.canSave, "event snapshot resumes once");
        vm.stack = {{80, 0}};
        vm.wait = Wait::Run;
        titleApp.step({});
        check(titleApp.lastView().numberDigits == 5, "numeric entry uses script digit count");
        keyPress(titleApp, btn::kDown);
        keyPress(titleApp, btn::kLeft);
        keyPress(titleApp, btn::kUp);
        tap(titleApp, Layout::numberCell(4, 5, 0));
        keyPress(titleApp, btn::kL | btn::kA);
        check(titleApp.lastView().numberValue == 10019 && vm.wait == Wait::Number, "digit editing");
        tap(titleApp, Layout::kNumberAccept);
        check(vm.w.vars[71] == 10019, "numeric input committed");
        copy.data[3][1].clear();
      }
      copy.stamps[4] = 200;
      copy.stamps[0] = 100;
      copy.data[0][0] = Save::serialize(app.vm(), 0, 2, 160);
      MenuController menu;
      menu.refreshSlotSummaries(&copy, app.vm());
      check(menu.newestSaveSlot() == 4, "latest timestamp wins over unrelated slot generation");
      check(menu.continueSlot() == 4, "unique latest save supports direct continue");
      {
        MemSlots mixed = copy;
        mixed.data[3][1] = "truncated";
        menu.refreshSlotSummaries(&mixed, app.vm());
        check(menu.continueSlot() < 0 && menu.newestSaveSlot() == 4,
              "another damaged archive requires a picker even with a unique timestamp");
      }
      for (int stamp : {0, 200}) {
        MemSlots ambiguous = copy;
        ambiguous.stamps[0] = stamp;
        PresentationApp picker(boot, pages, ident, strings, 42, n3ds);
        picker.setStorage(&ambiguous, &notes);
        tap(picker, Layout::titleRect(1));
        check(picker.lastView().mode == SceneMode::SaveLoad &&
                  picker.lastView().menu.loadOnly && !picker.lastView().menu.awaitingConfirm,
              "unknown or tied dates require explicit read-only selection");
        tap(picker, Layout::saveSlotRect(0));
        if (!stamp)
          check(picker.lastView().menu.detail.find("00:02:40") != std::string::npos,
                "undated save detail shows play time including seconds");
        keyPress(picker, btn::kB);
        keyPress(picker, btn::kB);
        check(picker.lastView().mode == SceneMode::Title && picker.lastView().menu.focusIndex == 1,
              "cancel ambiguous continue restores title selection");
      }
      {
        MemSlots broken;
        broken.data[3][1] = "truncated";
        PresentationApp inspect(boot, pages, ident, strings, 42, n3ds);
        inspect.setStorage(&broken, &notes);
        check(!inspect.lastView().menu.items[1].enabled && inspect.lastView().menu.items[2].enabled,
              "unreadable archives are inspectable but cannot continue");
        keyPress(inspect, btn::kDown);
        check(inspect.lastView().menu.focusIndex == 1 && !inspect.lastView().menu.detail.empty(),
              "disabled reason reachable by D-pad");
        keyPress(inspect, btn::kDown);
        keyPress(inspect, btn::kA);
        check(inspect.lastView().mode == SceneMode::SaveLoad &&
                  inspect.lastView().menu.focusIndex == 3 && inspect.lastView().menu.archive[3].damaged,
              "keyboard load focuses first damaged slot when none are playable");
        keyPress(inspect, btn::kA);
        check(!inspect.lastView().menu.awaitingConfirm && broken.data[3][1] == "truncated",
              "cannot submit or modify damaged archive");
      }
      copy.data[4][0] = copy.data[4][1];
      copy.data[4][1].clear();
      auto &foreign = copy.data[0][0];
      foreign[24] ^= 1;
      foreign.resize(foreign.size() - 4);
      putU32(foreign, crc(foreign));
      menu.refreshSlotSummaries(&copy, app.vm());
      check(menu.continueSlot() < 0, "recovered generation requires explicit selection");
      check(!menu.slotSummaries()[4].exists && menu.slotSummaries()[4].damaged &&
                menu.slotSummaries()[0].generation == 1 && menu.slotSummaries()[0].damaged,
            "reject wrong parity and identity even with valid checksum");
      {
        PresentationApp repair(boot, pages, ident, strings, 42, n3ds);
        repair.setStorage(&copy, &notes);
        check(repair.loadSlot(copy, notes, 0, true).ok, "recover archive");
        repair.vm().w.canSave = true;
        const auto safe = copy.data[0][1];
        tap(repair, Layout::handbookEntryRect(4));
        tap(repair, Layout::saveTabRect(0));
        tap(repair, Layout::saveSlotRect(0));
        check(repair.lastView().menu.awaitingConfirm && copy.data[0][1] == safe &&
              repair.lastView().menu.detail.find("修复") != std::string::npos,
              "warn before repairing a damaged slot");
        keyPress(repair, btn::kA);
        check(copy.data[0][1] == safe && Save::inspect(repair.vm(), copy.data[0][0], 0, 0).generation == 2,
              "confirm repairs only broken generation");
      }
      PresentationApp fromTitle(boot, pages, ident, strings, 42, n3ds);
      fromTitle.setStorage(&copy, &notes);
      tap(fromTitle, Layout::titleRect(2));
      tap(fromTitle, Layout::saveTabRect(0));
      keyPress(fromTitle, btn::kX);
      check(fromTitle.lastView().menu.tabIndex == 1 && fromTitle.lastView().menu.loadOnly,
            "title cannot switch to save");

    }

    {
      PresentationApp shop(boot, pages, ident, strings, 42, n3ds);
      keyPress(shop, btn::kA);
      auto &v = shop.vm();
      v.wait = Wait::Shop;
      v.shop.type = 0;
      v.shop.items = {22};
      v.w.items.fill(0);
      v.w.gold = 50000;
      const int cost = v.itemPrice(22);
      shop.step({});
      check(shop.lastView().mode == SceneMode::Shop && !shop.lastView().menu.switchHint.empty(),
            "two-way shop exposes a touch tab");
      check(shop.lastView().menu.items.at(0).suffix.find(std::to_string(cost) + " G") == 0,
            "price has reserved space");
      tap(shop, Layout::menuItemRect(0));
      keyPress(shop, btn::kRight);
      check(shop.lastView().menu.confirmPrompt.find("2") != std::string::npos,"quantity two");
      const auto two = shop.lastView().menu.confirmPrompt;
      tap(shop, Layout::menuItemRect(0));
      check(shop.lastView().menu.confirmPrompt == two &&
            shop.lastView().menu.detail.find(std::to_string(50000 - 2 * cost) + " G") != std::string::npos,
            "purchase preview preserves quantity and shows remaining balance");
      tap(shop, Layout::kMenuSwitch);
      check(shop.lastView().menu.confirmPrompt == two && shop.lastView().menu.switchHint.empty(),
            "inactive shop tab must never adjust quantity");
      keyPress(shop, btn::kA | btn::kB);
      check(!shop.lastView().menu.awaitingConfirm && !v.w.items[22],
            "cancel wins over confirm on a purchase");
      InputFrame hold{};
      hold.held = hold.pressed = btn::kDown;
      shop.step(hold);
      hold.pressed = btn::kA;
      shop.step(hold);
      hold.pressed = 0;
      const auto one = shop.lastView().menu.confirmPrompt;
      for (int i=0; i<25; ++i) shop.step(hold);
      check(shop.lastView().menu.confirmPrompt == one, "list repeat cannot spill into quantity");
      tap(shop, Layout::kShopCancel);
      check(v.w.gold == 50000 && !v.w.items[22] && !shop.lastView().menu.awaitingConfirm,
            "shop cancel leaves money and inventory untouched");
      tap(shop, Layout::menuItemRect(0));
      tap(shop, Layout::kShopAccept);
      check(v.w.gold == 50000 - cost && v.w.items[22] == 1, "touch buys exactly one");
      tap(shop, Layout::kMenuSwitch);
      check(shop.lastView().menu.tabIndex == 1, "touch switches to sale");
      tap(shop, Layout::menuItemRect(0));
      tap(shop, Layout::kShopAccept);
      check(!v.w.items[22] && v.w.gold == 50000 - cost + cost / 2, "touch sells exactly one");
      check(cost >= 2, "nonzero resale price");
      v.w.items[22] = 4;
      v.w.gold = 999999 - cost / 2;
      shop.step({});
      keyPress(shop, btn::kA);
      keyPress(shop, btn::kUp);
      keyPress(shop, btn::kA);
      check(v.w.gold == 999999 && v.w.items[22] == 3, "cap sale at creditable proceeds");
      check(!shop.lastView().menu.items.front().enabled, "full wallet disables sale");
      keyPress(shop, btn::kA);
      check(!shop.lastView().menu.awaitingConfirm && !shop.lastView().statusBanner.empty(),
            "explain full wallet");
      v.w.gold = 50000;
      for (int protectedId : {20, 21, 201, 207, 253, 254, 255}) {
        v.w.items.fill(0);
        v.w.items[protectedId] = 1;
        int gold = v.w.gold;
        shop.step({});
        check(!shop.lastView().menu.items.front().enabled, "zero price item cannot be sold");
        tap(shop, Layout::menuItemRect(0));
        keyPress(shop, btn::kA);
        check(!shop.lastView().menu.awaitingConfirm && !shop.lastView().statusBanner.empty(),
              "protected item explains refusal and cannot arm");
        Input sell;
        sell.token = v.token;
        sell.choice = sell.number = 1;
        sell.target = protectedId;
        v.tick(sell);
        check(v.w.items[protectedId] == 1 && v.w.gold == gold, "VM enforces protected item rule");
      }
      v.shop.type = 1;
      shop.step({});
      check(shop.lastView().menu.switchHint.empty(), "one-way shop hides switch");
    }

    // Same seed and actual round resolution for each playback control.
    for (int inputMode = 0; inputMode < 6; ++inputMode) {
      PresentationApp bApp(boot, pages, ident, strings, 42, n3ds);
      InputFrame aPress{};
      aPress.pressed = btn::kA;
      bApp.step(aPress); // New Game
      std::vector<std::string> bseq = {"A", "1", "A", "0", "A", "0", "A", "0", "A", "A"};
      for (int i = 0; i < 15; ++i) bseq.push_back("A");
      bseq.push_back("0");
      for (int i = 0; i < 6; ++i) bseq.push_back("A");
      for (const auto &k : bseq) sendAppKey(bApp, k);
      // Walk to first cave battle
      auto stepDir = [&](uint32_t dbtn) {
        settleApp(bApp);
        InputFrame df{};
        df.pressed = dbtn;
        bApp.step(df);
        settleApp(bApp);
      };
      stepDir(btn::kRight);
      stepDir(btn::kDown);
      for (int i = 0; i < 5; ++i) sendAppKey(bApp, "A");
      for (int i = 0; i < 4; ++i) stepDir(btn::kUp);
      for (int i = 0; i < 3; ++i) sendAppKey(bApp, "A");
      check(bApp.vm().wait == Wait::Battle && bApp.lastView().mode == SceneMode::Battle,
            "PresentationApp entered first Cave battle");
      check(bApp.lastView().battle.backdropName == "戦闘背景" &&
                !bApp.lastView().bgmName.empty() && bApp.lastView().bgmName != "ダンジョン4" &&
                bApp.lastView().battle.active &&
                !bApp.lastView().battle.enemies.empty(),
            "BattleView populated backdrop and enemies");
      // Exercise all ten touch slots and party targeting without consuming a turn.
      auto &vm = bApp.vm();
      {
        VM autoTeam = vm;
        autoTeam.fight.actorIdx = autoTeam.w.party.size();
        autoTeam.fight.escape = 1;
        InputRouter router;
        auto route = [&](InputFrame frame) {
          return router.route(frame, autoTeam, SceneMode::Battle, 1, false, false, PenTool::Line, true);
        };
        InputFrame frame{};
        auto rect = Layout::battleCommandRect(3);
        frame.tx = rect.x + 4;
        frame.ty = rect.y + 4;
        frame.touchPhase = TouchPhase::Down;
        route(frame);
        frame.touchPhase = TouchPhase::Up;
        check(route(frame).kind == IntentKind::BattleNavigate, "touch escape previews first");
        frame.touchPhase = TouchPhase::Down;
        route(frame);
        frame.touchPhase = TouchPhase::Up;
        auto flee = route(frame);
        check(flee.kind == IntentKind::BattleCommit && flee.choice == 2, "touch escape without a manual actor");
        frame = {};
        frame.pressed = btn::kUp;
        route(frame);
        frame.pressed = btn::kA;
        check(route(frame).choice == 2, "D-pad selects party escape");
        autoTeam.fight.escape = 0;
        check(route(frame).choice == 0, "A still continues a forced fight");
      }
      const auto song = vm.fight.music;
      vm.fight.backdrop = "戦闘背景・玉座";
      vm.fight.music = {11510, "boss05", {1000, 80, 95, 45}};
      bApp.step({});
      check(bApp.lastView().battle.backdropName == "戦闘背景・玉座" &&
            bApp.lastView().bgmName == "boss05" && bApp.lastView().bgmVolume == 80 &&
            bApp.lastView().bgmTempo == 95, "event battle art and music outrank field defaults");
      vm.fight.backdrop.clear();
      vm.fight.music = song;
      auto saved = vm.fight.foes;
      vm.fight.foes.resize(1);
      bApp.step({});
      const auto duelName = bApp.lastView().battle.enemies.at(0).label;
      check(!duelName.empty() && duelName.front() != '#' && duelName.rfind("1 ", 0) != 0,
            "duel uses the enemy name alone");
      vm.fight.foes = saved;
      vm.fight.foes.resize(10, saved.front());
      keyPress(bApp, btn::kA);
      const auto &formation = bApp.lastView().battle.enemies;
      check(formation.at(0).label == "1 " + duelName && formation.at(9).label.rfind("10 ", 0) == 0,
            "formation numbers precede names, including the tenth foe");
      keyPress(bApp, btn::kDown);
      check(bApp.lastView().battle.previewTarget == 3, "down follows three-column enemy grid");
      vm.fight.foes[6].hidden = true;
      keyPress(bApp, btn::kDown);
      check(bApp.lastView().battle.previewTarget == 9, "skip hidden enemy in same column");
      keyPress(bApp, btn::kDown);
      check(bApp.lastView().battle.previewTarget == 0, "enemy column wraps upward");
      tap(bApp, Layout::battleEnemyRect(9, 10));
      check(bApp.lastView().battle.previewTarget == 9 && vm.fight.plans.empty(), "tenth foe can be tapped");
      vm.fight.foes[9].hidden = true;
      tap(bApp, Layout::battleEnemyRect(9, 10));
      check(!bApp.lastView().battle.selectingTarget && vm.fight.round == 0, "stale enemy cannot commit");
      vm.fight.foes = saved;
      auto originalSkills = vm.w.actors.at(vm.w.hero()).skills;
      auto originalItems = vm.w.items;
      auto &caster = vm.w.actors.at(vm.w.hero());
      const auto originalMP = caster.values[3];
      {
        VM group = vm;
        auto &actor = group.w.actors.at(group.w.hero());
        int skill = 1;
        while (skill < 400 && (!group.skillUsableInBattle(skill) || group.battleScope(3, skill) != 1))
          ++skill;
        check(skill < 400, "group spell fixture");
        actor.skills = {skill};
        actor.values[3] = 999;
        InputRouter input;
        auto press = [&](Rect r) {
          InputFrame f{};
          f.tx = r.x + 3; f.ty = r.y + 3;
          f.touchPhase = TouchPhase::Down;
          input.route(f, group, SceneMode::Battle, 1, false, false, PenTool::Line, true);
          f.touchPhase = TouchPhase::Up;
          return input.route(f, group, SceneMode::Battle, 1, false, false, PenTool::Line, true);
        };
        press(Layout::battleCommandRect(1));
        check(press(Layout::battleListRect(0)).kind == IntentKind::BattleNavigate,
              "all-enemy spell previews before commit");
        auto commit = press(Layout::battleListRect(0));
        check(commit.kind == IntentKind::BattleCommit && commit.skill == skill, "second tap casts");
      }
      caster.skills = {26, 201};
      caster.values[3] = 0;
      tap(bApp, Layout::battleCommandRect(1));
      tap(bApp, Layout::battleListRect(1));
      check(bApp.lastView().battle.skillItemFocus == 1 &&
                !bApp.lastView().battle.skillItems.at(1).disabledReason.empty() &&
                vm.fight.plans.empty(), "touch explains insufficient MP without committing");
      keyPress(bApp, btn::kB);
      caster.values[3] = originalMP;
      int companion = vm.w.hero() == 2 ? 3 : 2;
      vm.w.party.push_back(companion);
      auto &friendActor = vm.w.actors.at(companion);
      friendActor.values[2] = inputMode < 5 ? 10 : 1;
      friendActor.states.clear();
      vm.w.actors.at(vm.w.hero()).skills = {26};
      vm.w.actors.at(vm.w.hero()).values[3] = 20;
      vm.w.items.fill(0);
      vm.w.items[22] = vm.w.items[58] = 1;
      tap(bApp, Layout::battleCommandRect(4));
      check(bApp.lastView().battle.skillItems.size() == 1 &&
            bApp.lastView().battle.skillItems[0].id == 22, "field-only food is absent");
      tap(bApp, Layout::battleListRect(0));
      check(bApp.lastView().battle.targetingParty && vm.w.items[22] == 1, "medicine waits for recipient");
      tap(bApp, Layout::battleAllyRect(1));
      check(bApp.lastView().battle.previewTarget == 1 && vm.fight.plans.empty(), "ally touch previews");
      for (const auto &enemyView : bApp.lastView().battle.enemies)
        check(!enemyView.previewed, "no enemy highlight on ally screen");
      keyPress(bApp, btn::kB);
      check(bApp.lastView().battle.selectingItem && vm.w.items[22] == 1, "back returns to medicine");
      keyPress(bApp, btn::kB);
      tap(bApp, Layout::battleCommandRect(1));
      tap(bApp, Layout::battleListRect(0));
      keyPress(bApp, btn::kDown);
      check(bApp.lastView().battle.targetingParty && bApp.lastView().battle.previewTarget == 1,
            "keyboard can target companion");
      tap(bApp, Layout::battleAllyRect(1));
      keyPress(bApp, btn::kL | btn::kA);
      tap(bApp, Layout::battleAllyRect(1));
      check(vm.fight.plans.empty(), "language change disarms ally selection");
      tap(bApp, Layout::battleAllyRect(1));
      check(vm.fight.plans.size() == 1 && vm.fight.plans.front().target == 1 &&
            vm.fight.plans.front().id == 26, "second tap commits exact ally");
      if (inputMode < 5) {
        keyPress(bApp, btn::kDown);
        keyPress(bApp, btn::kA); // companion guards
        const auto draws = vm.w.draws;
        const auto token = vm.token;
        const auto hpAfter = friendActor.values[2];
        const auto mpAfter = caster.values[3];
        check(hpAfter == 31 && mpAfter == 16, "cave heal and cost fixture");
        bool sawHeal = false, sawFollowing = false;
        for (int t = 0; t < 200 && bApp.lastView().battle.playback.active; ++t) {
          const auto &v = bApp.lastView();
          const auto &p = v.battle.playback;
          InputFrame f{};
          if (p.tone == ReportTone::Recovery) {
            sawHeal = true;
            if (p.age == 0)
              check(v.party.at(1).hp == 10 && v.party.at(0).sp == 20,
                    "healing not revealed before impact");
            if (inputMode == 1 || (inputMode == 4 && p.impacted)) f.pressed = btn::kA;
            if (inputMode == 2) { f.touchPhase = p.age ? TouchPhase::Up : TouchPhase::Down; f.tx = 154; f.ty = 153; }
            if (inputMode == 3) f.held = btn::kA;
          } else if (sawHeal && !sawFollowing) {
            sawFollowing = true;
            // Skill 26 caps at 32, then an enemy hit takes 1 HP.
            check(v.party.at(1).hp == 32 && v.party.at(0).sp == mpAfter,
                  "healing and cost synchronized before next action");
          }
          bApp.step(f);
        }
        check(sawFollowing && !bApp.lastView().battle.playback.active &&
              vm.w.draws == draws && vm.token == token && friendActor.values[2] == hpAfter &&
              bApp.lastView().party.at(1).hp == hpAfter,
              "skip never changes resolved round or advances scripts");
        continue;
      }
      vm.fight.plans.clear();
      vm.fight.actorIdx = 0;
      vm.w.party.pop_back();
      vm.w.actors.at(vm.w.hero()).skills = originalSkills;
      vm.w.items = originalItems;
      bApp.step({});
      keyPress(bApp, btn::kDown);
      check(bApp.lastView().battle.commandFocus == 2, "down selects guard below attack");
      keyPress(bApp, btn::kUp);
      // A selects Attack, then touch requires a preview even for the first target.
      bApp.step(aPress);
      check(bApp.lastView().battle.selectingTarget, "first A enters battle target selection");
      int enemy = bApp.lastView().battle.previewTarget;
      tap(bApp, Layout::battleEnemyRect(enemy, int(vm.fight.foes.size())));
      check(bApp.lastView().battle.selectingTarget && bApp.lastView().battle.recentReports.empty(),
            "first tap on default keyboard target previews only");
      keyPress(bApp, btn::kL);
      check(bApp.lastView().battle.previewTarget == enemy, "L keeps target focus");
      tap(bApp, Layout::battleEnemyRect(enemy, int(vm.fight.foes.size())));
      check(bApp.lastView().battle.selectingTarget, "L disarms prior touch");
      tap(bApp, Layout::battleEnemyRect(enemy, int(vm.fight.foes.size())));
      check(bApp.lastView().battle.playback.active && !bApp.lastView().battle.playback.line.empty() &&
                !bApp.lastView().battle.selectingTarget, "committed turn presents the first action");
      const auto rngBeforeReport = vm.w.draws;
      const auto tokenBeforeReport = vm.token;
      const auto ageBeforeReport = bApp.lastView().battle.playback.age;
      const auto originalLine = bApp.lastView().battle.playback.line;
      keyPress(bApp, btn::kY);
      check(bApp.lastView().mode == SceneMode::Backlog && bApp.lastView().historyCount == 1 &&
            bApp.lastView().backlogLines.front() == originalLine,
            "live report contains only the first displayed action");
      keyPress(bApp, btn::kRight);
      check(bApp.lastView().backlogPage == 1 && bApp.lastView().backlogScroll == 0, "horizontal history paging");
      touchAt(bApp, TouchPhase::Down, 56, 102);
      touchAt(bApp, TouchPhase::Up, 193, 105);
      check(!bApp.lastView().backlogPage && bApp.lastView().battle.playback.age == ageBeforeReport,
            "swipe back without changing the entry");
      InputFrame slider{};
      slider.slider3d = 1.0f;
      const auto &raised = bApp.step(slider);
      check(raised.stereo.stereoActive && raised.battle.playback.age == ageBeforeReport &&
            raised.stereo.uiTextTotal == 0 && vm.w.draws == rngBeforeReport,
            "slider responds while report stops action playback");
      slider.slider3d = 0.0f;
      check(!bApp.step(slider).stereo.stereoActive && vm.token == tokenBeforeReport,
            "returning to 2D cannot dismiss a report or advance a script");
      keyPress(bApp, btn::kDown);
      keyPress(bApp, btn::kB);
      touchAt(bApp, TouchPhase::Down, 275, 15);
      check(bApp.lastView().pressed.is(Control::History), "report press feedback");
      touchAt(bApp, TouchPhase::Hold, 170, 97);
      touchAt(bApp, TouchPhase::Up, 275, 15);
      check(bApp.lastView().mode == SceneMode::Battle && bApp.lastView().battle.playback.age == ageBeforeReport,
            "drag away cancels without skipping");
      tap(bApp, Layout::kBattleBack);
      check(bApp.lastView().mode == SceneMode::Backlog, "touch opens report during playback");
      tap(bApp, Layout::kFooterRect);
      check(bApp.lastView().mode == SceneMode::Battle && bApp.lastView().battle.playback.active &&
            bApp.lastView().battle.playback.age == ageBeforeReport &&
            bApp.lastView().battle.playback.line == originalLine && vm.w.draws == rngBeforeReport &&
            vm.token == tokenBeforeReport, "report pauses animation and input without revealing later actions");
      bApp.setSleeping(true);
      bApp.step({});
      bApp.setSleeping(false);
      keyPress(bApp, btn::kL | btn::kA);
      check(bApp.lastView().battle.playback.age == ageBeforeReport &&
                bApp.lastView().seCues.empty(), "sleep and L preserve action without repeating its sound");
      keyPress(bApp, btn::kL);
      keyPress(bApp, btn::kL);
      bool sawWeaponEffect = bApp.lastView().effectId > 0;
      bool sawSound = false;
      size_t seen = 1;
      for (int i = 0; i < 600 && bApp.lastView().battle.playback.active; ++i) {
        auto &view = bApp.step({});
        if (view.battle.playback.active && view.effectId && view.effectTarget == enemy)
          sawWeaponEffect = true;
        if (view.battle.playback.active && !view.seCues.empty())
          sawSound = true;
        if (view.battle.playback.active && !view.battle.playback.age)
          ++seen;
      }
      check(sawWeaponEffect && sawSound, "the Japanese weapon animation and sound reach the selected slot");
      check(seen == vm.fight.turnLogs.size() && vm.w.draws == rngBeforeReport &&
                vm.token == tokenBeforeReport, "each action shown once with no VM advance");
      bApp.step({}); // Observe touch release after the simulated sleep before tapping.
      settleApp(bApp);
      check(!bApp.lastView().battle.recentReports.empty() || bApp.vm().wait != Wait::Battle,
            "battle attack recorded rich combat report");
      if (bApp.vm().wait == Wait::Battle) {
        auto round = bApp.vm().fight.round;
        tap(bApp, Layout::kBattleBack);
        check(bApp.lastView().mode == SceneMode::Backlog && bApp.lastView().historyCount > 0 &&
              !bApp.lastView().backlogLines.empty(), "tap the battle report without advancing");
        keyPress(bApp, btn::kUp);
        keyPress(bApp, btn::kY);
        check(bApp.vm().fight.round == round && bApp.lastView().mode == SceneMode::Battle,
              "reading a report never commits a turn");
      }
      const auto xp = bApp.preferences().language == Language::Ja ? "EXP+" : "经验+";
      bool sawReward = false;
      for (int i = 0; i < 30 && vm.wait == Wait::Battle; ++i) {
        keyPress(bApp, btn::kA);
        for (int j = 0; j < 100 && bApp.lastView().battle.playback.active; ++j) {
          const auto &playback = bApp.lastView().battle.playback;
          if (playback.terminal && playback.line.find(xp) != std::string::npos)
            sawReward = true;
          keyPress(bApp, btn::kA);
        }
        settleApp(bApp);
      }
      check(sawReward && vm.w.winCount && vm.wait == Wait::Text, "visible victory before story resumes");
      const auto afterWin = vm.token;
      keyPress(bApp, btn::kY);
      keyPress(bApp, btn::kX);
      const auto &report = bApp.lastView();
      check(report.previousBattle && !report.battle.active && !report.backlogLines.empty() &&
                report.backlogLines[0].find(xp) != std::string::npos &&
                report.backlogLines[0].find("HP -") != std::string::npos,
            "final hit and rewards survive into dialogue");
      check(Layout::kLastBattle.x + Layout::kLastBattle.w <= Layout::kFooterRect.x, "backlog hit boxes separate");
      touchAt(bApp, TouchPhase::Down, 50, 222);
      check(bApp.lastView().pressed.is(Control::History), "report switch highlights");
      touchAt(bApp, TouchPhase::Hold, 50, 170);
      touchAt(bApp, TouchPhase::Up, 50, 222);
      check(bApp.lastView().previousBattle, "report drag stays cancelled");
      tap(bApp, Layout::kLastBattle);
      check(!bApp.lastView().previousBattle && vm.token == afterWin, "back to same story page");
      keyPress(bApp, btn::kB);
      for (int i = 0; i < 8 && vm.wait == Wait::Text; ++i)
        sendAppKey(bApp, "A");
      keyPress(bApp, btn::kSelect);
      tap(bApp, Layout::kLastBattle);
      check(bApp.lastView().previousBattle && bApp.lastView().historyCount >= 2,
            "last battle available in guide");
      keyPress(bApp, btn::kB);
      check(bApp.lastView().mode == SceneMode::Explore, "return from last battle");
    }

    // L + A same-frame arbitration: language changes, NO confirm sent to VM!
    Language beforeL = app.preferences().language;
    U tokBefore = app.vm().token;
    InputFrame lAndA{};
    lAndA.pressed = btn::kL | btn::kA;
    const auto &svL = app.step(lAndA);
    check(svL.language == cycleLanguage(beforeL) && app.vm().token == tokBefore,
          "same-frame L+A only switches language without triggering A");

    {
      PresentationApp pen(boot, pages, ident, strings, 42, n3ds);
      check(pen.loadSlot(slots, anns, 0, true).ok, "map notes fixture");
      auto &v = pen.vm();
      v.enterMapClean(12, 16, 26);
      auto fixed = v.mapInstanceId;
      v.enterMapClean(51, 1, 1);
      auto random = v.mapInstanceId;
      v.enterMapClean(12, 16, 26);
      check(v.mapInstanceId == fixed, "fixed map retains instance across visits");
      v.enterMapClean(51, 1, 1);
      check(v.mapInstanceId != random, "regenerated dungeon gets fresh instance");
      v.enterMapClean(12, 16, 26);
      v.show.camera.y = -32;
      keyPress(pen, btn::kY);
      keyPress(pen, btn::kX);
      keyPress(pen, btn::kR);
      touchAt(pen, TouchPhase::Down, 125, 90);
      touchAt(pen, TouchPhase::Up, 150, 90);
      check(!pen.lastView().inkHidden && !pen.annotations().totalStrokes(), "hidden line only reveals ink");
      touchAt(pen, TouchPhase::Down, 125, 90);
      touchAt(pen, TouchPhase::Up, 150, 90);
      const auto &view = pen.lastView();
      check(view.annotations.size() == 1 &&
            view.annotations.front().points.front().wy == view.seenBounds.minWy + 90,
            "11060 camera offset applied to pen");
      touchAt(pen, TouchPhase::Down, 18, 20);
      touchAt(pen, TouchPhase::Up, 18, 20);
      touchAt(pen, TouchPhase::Down, 120, 120);
      touchAt(pen, TouchPhase::Up, 120, 120);
      check(pen.lastView().annotations.back().label == "?", "stamp from toolbar");
      v.enterMapClean(23, 1, 1);
      MemSlots archive;
      MemAnns ink;
      check(pen.saveSlot(archive, ink, 1, 20).ok, "save on different map");
      auto loaded = pen.loadSlot(archive, ink, 1, true);
      v.enterMapClean(12, 16, 26);
      auto notes = pen.annotations().strokesFor(12, v.mapInstanceId, loaded.generation);
      check(loaded.ok && notes.size() == 2 && notes.back().label == "?", "fixed stamps survive off-map save");
    }
    // Map touch expand + annotation clipping + random instance isolation + corrupt sidecar test
    app.displayNotice("Notice");
    app.step({});
    tap(app, Layout::kGuide);
    check(app.lastView().mode == SceneMode::Explore, "banner suppresses hidden guide");
    for (int i = 0; i < 152; ++i) app.step({});
    tap(app, Layout::kGuide);
    check(app.lastView().guideOpen && app.lastView().mode == SceneMode::Backlog, "touch guide");
    keyPress(app, btn::kSelect);
    check(app.lastView().mode == SceneMode::Explore, "guide closes to exploration");
    keyPress(app, btn::kSelect);
    check(app.lastView().guideOpen, "key guide");
    keyPress(app, btn::kB);
    InputFrame expand{};
    expand.pressed = btn::kY;
    const auto &svExp = app.step(expand);
    check(svExp.mapExpanded && svExp.mode == SceneMode::MapExpanded,
          "Y expands map");

    VisibleWorldRect seen = ViewportTransform::computeSeenBounds(
        svExp.mapWidth, svExp.mapHeight, svExp.playerX, svExp.playerY);
    keyPress(app, btn::kX);
    touchAt(app, TouchPhase::Down, 40, 50);
    touchAt(app, TouchPhase::Hold, 90, 90);
    check(app.lastView().annotations.size() == 1 && !app.annotations().totalStrokes(),
          "drag previews ink before committing");
    touchAt(app, TouchPhase::Up, 90, 90, btn::kL);
    check(app.lastView().annotations.empty() && !app.annotations().totalStrokes(),
          "L at pen release cancels preview");
    touchAt(app, TouchPhase::Down, 40, 50);
    touchAt(app, TouchPhase::Up, 90, 90);
    tap(app, Layout::kAnnHideRect);
    check(app.lastView().inkHidden && app.lastView().annotations.empty() &&
          app.annotations().totalStrokes() == 1, "hide ink without deleting it");
    keyPress(app, btn::kR);
    check(!app.lastView().inkHidden && app.lastView().annotations.size() == 1, "restore ink");
    touchAt(app, TouchPhase::Down, 160, 65);
    touchAt(app, TouchPhase::Up, 160, 100);
    tap(app, Layout::kAnnToolEraserRect);
    keyPress(app, btn::kR);
    touchAt(app, TouchPhase::Down, 40, 50);
    touchAt(app, TouchPhase::Hold, 160, 80);
    touchAt(app, TouchPhase::Up, 160, 80);
    check(!app.lastView().inkHidden && app.annotations().totalStrokes() == 2, "reveal before erasing");
    app.step({});
    touchAt(app, TouchPhase::Down, 40, 50);
    touchAt(app, TouchPhase::Hold, 160, 80);
    touchAt(app, TouchPhase::Up, 160, 80);
    check(!app.annotations().totalStrokes(), "one eraser drag touches both strokes");
    keyPress(app, btn::kSelect);
    check(app.annotations().totalStrokes() == 2 &&
          app.lastView().annotations.front().points.front().wx == seen.minWx + 40,
          "one undo restores both strokes in original order");
    tap(app, Layout::kAnnUndoRect);
    touchAt(app, TouchPhase::Down, 165, 220);
    touchAt(app, TouchPhase::Hold, 40, 50);
    touchAt(app, TouchPhase::Up, 165, 220);
    check(app.annotations().totalStrokes() == 1, "toolbar drag cannot undo or erase");
    tap(app, Layout::kAnnUndoRect);
    tap(app, Layout::kAnnToolCircleRect);
    touchAt(app, TouchPhase::Down, 80, 80);
    touchAt(app, TouchPhase::Hold, 110, 80);
    check(app.lastView().annotations.size() == 1 && !app.annotations().totalStrokes() &&
          app.lastView().annotations.front().points.front().wx == app.lastView().seenBounds.minWx + 110,
          "circle radius preview follows the stylus before lifting");
    touchAt(app, TouchPhase::Up, 110, 80);
    check(app.annotations().totalStrokes() == 1, "circle committed once");
    tap(app, Layout::kAnnUndoRect);
    tap(app, Layout::kAnnToolLineRect);
    keyPress(app, btn::kB);
    // Out-of-bounds stroke point clipped to seenBounds (never snaps to unknown events)
    app.annotations().addStroke(
        app.vm().w.map, app.vm().mapInstanceId, 1, PenTool::Line,
        {{static_cast<int16_t>(seen.maxWx + 200), static_cast<int16_t>(seen.maxWy + 200)},
         {static_cast<int16_t>(seen.minWx + 16), static_cast<int16_t>(seen.minWy + 16)}},
        seen, "Wall");
    auto strokes = app.annotations().strokesFor(app.vm().w.map, app.vm().mapInstanceId, 1);
    check(strokes.size() == 1 && strokes[0].points[0].wx == seen.maxWx &&
              strokes[0].points[0].wy == seen.maxWy,
          "annotation clipped strictly to seen bounds");

    // Different mapInstanceId (e.g. regenerated random dungeon) does not inherit old strokes
    check(app.annotations().strokesFor(app.vm().w.map, app.vm().mapInstanceId + 1, 1).empty(),
          "different map instance isolates annotations");

    // Atomic save + corrupt annotation sidecar isolation
    auto saveRes = app.saveSlot(slots, anns, 0, 100);
    check(saveRes.ok && saveRes.sidecarStatus == SidecarStatus::Ok,
          "atomic save with annotation sidecar");
    // Corrupt the sidecar bytes while keeping main RUIN save intact
    auto key = std::make_pair(U(0), saveRes.generation);
    check(!anns.files[key].empty(), "sidecar stored");
    auto intact = anns.files[key];
    check(AnnotationStore::savedTime(intact, 0, saveRes.generation) > 0 &&
              !AnnotationStore::savedTime(intact, 1, saveRes.generation),
          "timestamp bound to sidecar slot");
    auto reloaded = app.loadSlot(slots, anns, 0, false, true);
    check(reloaded.ok && app.annotations().strokesFor(app.vm().w.map, app.vm().mapInstanceId,
            reloaded.generation).size() == 1, "stroke survives generation advance and reload");
    std::string intactCorrupt = anns.files[key];
    intactCorrupt[15] ^= 0x55;
    anns.files[key] = intactCorrupt;

    // Mutate language preference and verify loadSlot preserves user preference & isolates corrupt sidecar
    app.preferences().language = Language::Bilingual;
    app.preferences().fontSize = 16;
    auto loadRes = app.loadSlot(slots, anns, 0, false, true);
    check(loadRes.ok && loadRes.sidecarStatus == SidecarStatus::Corrupt,
          "loadSlot succeeds with main world while reporting corrupt sidecar");
    check(app.annotations().totalStrokes() == 0 && app.lastView().errorCode.empty(),
          "bad sidecar cannot leak earlier strokes or block gameplay");
    check(anns.files[key] == intactCorrupt,
          "corrupt sidecar preserved intact for inspection");
    check(app.preferences().language == Language::Bilingual &&
              app.preferences().fontSize == 16,
          "loadSlot preserves user preferences");
    anns.throwOnAccess = true;
    const int gold = app.vm().w.gold;
    auto written = app.saveSlot(slots, anns, 0, 110);
    check(written.ok && written.sidecarStatus == SidecarStatus::IoError &&
              written.generation == saveRes.generation + 1, "annotation failure hid committed save");
    app.vm().w.gold = gold + 1;
    auto loaded = app.loadSlot(slots, anns, 0, false, true);
    check(loaded.ok && loaded.sidecarStatus == SidecarStatus::IoError &&
              loaded.generation == written.generation && app.vm().w.gold == gold &&
              !app.annotations().totalStrokes(), "annotation failure blocked valid save");
  }

  // 6. Observation Equivalence Test:
  //    Baseline VM vs PresentationApp with heavy L/PureMode/Stereo/Menu/ReadLog/Sleep interruptions
  //    must yield BIT-IDENTICAL core World state (map, x, y, seed, draws, gold, vars, switches, party, actors).
  {
    std::vector<Input> script;
    for (int i = 0; i < 20; ++i) {
      Input a{};
      if (i == 1)
        a.choice = 1; // Knight origin
      else if (i == 3 || i == 5 || i == 7 || i == 16)
        a.choice = 0;
      else
        a.confirm = true;
      script.push_back(a);
    }
    for (int i = 0; i < 6; ++i) {
      Input a{};
      a.confirm = true;
      script.push_back(a);
    }
    for (int d : {2, 0}) {
      Input mv{};
      mv.dir = d;
      script.push_back(mv);
    }
    for (int i = 0; i < 5; ++i) {
      Input a{};
      a.confirm = true;
      script.push_back(a);
    }

    VM baseVm(boot, pages, ident, 42);
    driveBaselineSequence(baseVm, script);

    PresentationApp obsApp(boot, pages, ident, strings, 42,
                           {true, true, true, true, "New 3DS XL"});
    {
      InputFrame startGame{};
      startGame.pressed = btn::kA;
      obsApp.step(startGame);
    }
    for (size_t idx = 0; idx < script.size(); ++idx) {
      settleVm(obsApp.vm());
      // Inject display-only perturbations before each logical input!
      if (idx % 3 == 0) {
        InputFrame lf{};
        lf.pressed = btn::kL;
        lf.slider3d = 0.8f;
        obsApp.step(lf);
      }
      if (idx % 5 == 0) {
        obsApp.preferences().pureMode = !obsApp.preferences().pureMode;
        obsApp.setSleeping(true);
        InputFrame sl{};
        sl.pressed = btn::kA; // Must be dropped while sleeping!
        obsApp.step(sl);
        obsApp.setSleeping(false);
      }
      if (obsApp.vm().wait == Wait::End) {
        // Open & close main menu without changing world
        InputFrame mo{};
        mo.pressed = btn::kX;
        obsApp.step(mo);
        InputFrame mc{};
        mc.pressed = btn::kB;
        obsApp.step(mc);
      }
      Input in = script[idx];
      in.token = obsApp.vm().token;
      obsApp.vm().tick(in);
      settleVm(obsApp.vm());
    }

    check(baseVm.w.map == obsApp.vm().w.map && baseVm.w.x == obsApp.vm().w.x &&
              baseVm.w.y == obsApp.vm().w.y,
          "observation equivalence: map/position identical");
    check(baseVm.w.seed == obsApp.vm().w.seed &&
              baseVm.w.draws == obsApp.vm().w.draws &&
              baseVm.w.gold == obsApp.vm().w.gold,
          "observation equivalence: RNG/draws/gold identical");
    check(baseVm.w.vars == obsApp.vm().w.vars &&
              baseVm.w.switches == obsApp.vm().w.switches &&
              baseVm.w.items == obsApp.vm().w.items &&
              baseVm.w.party == obsApp.vm().w.party,
          "observation equivalence: vars/switches/items/party identical");
    for (const auto &[aid, act] : baseVm.w.actors) {
      check(obsApp.vm().w.actors.at(aid).values == act.values,
            "observation equivalence: actor stats identical");
    }
  }

  std::cout << "presentation contract, 7-experience, parallel, and observation equivalence tests passed\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << "presentation_test failed: " << e.what() << "\n";
  return 1;
}
