// Compile with this directory first on the test include path. No real sound
// output or system audio input is used. See run.sh for the standalone build.
#include "audio_mixer.hpp"
#include "app.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

using namespace ruina;
using namespace ruina::pres;
using namespace ruina::platform3ds;
namespace {
std::string read(const std::string &name) {
  std::ifstream in("romfs:/" + name, std::ios::binary);
  check(in.good(), "missing ROMFS input");
  return std::string(std::istreambuf_iterator<char>(in), {});
}

struct Assets {
  std::string boot = read("boot.bin"), pages = read("pages.bin"),
              identity = read("identity.bin"), strings = read("ruina.strings");
  std::vector<int16_t> expected;
  Assets() {
    auto index = read("audio/audio_index.bin");
    size_t pos = 12;
    for (U k = 0; k < word(index, 8); ++k) {
      auto key = uint16_t(word(index, pos)), path = uint16_t(word(index, pos + 2));
      auto hz = word(index, pos + 4), frames = word(index, pos + 8);
      pos += 20;
      if (index.substr(pos, key) == "sound/スイッチ2") {
        auto file = "romfs:/audio/" + index.substr(pos + key, path);
        std::vector<int16_t> pcm(frames);
        check(hz == 24000 && frames == 3995 &&
              readOneShot(file.c_str(), pcm.data(), frames, hz, identity),
              "Japanese switch source");
        expected = pcm;
        for (U j = 1; j < frames - 1; ++j)
          expected[j] = int16_t((4 * pcm[j] + pcm[j-1] + pcm[j+1]) / 6);
        check(expected != pcm && !expected.front() && !expected.back(), "switch reference");
        return;
      }
      pos += key + path;
    }
    throw std::runtime_error("switch index entry missing");
  }
  void auditSwitch() const {
    auto &out = sink::output;
    for (int i = 1; i <= 4; ++i) {
      auto &v = out.voices[i];
      if (v.queued.empty())
        continue;
      auto &b = v.queued.front();
      check(b.frames == expected.size() + (out.dsp ? 0u : 1u) &&
            std::equal(expected.begin(), expected.end(), b.pcm) &&
            (!b.pcm[b.frames-1]), "switch changed length, overfiltered or nonzero padding");
      return;
    }
    throw std::runtime_error("no switch buffer");
  }
};

void simulate(const Assets &a, bool dsp, bool fast) {
  auto &out = sink::output;
  out = {};
  out.dsp = dsp;
  AudioMixer mixer;
  check(mixer.init() && mixer.loadIndex("romfs:/audio/audio_index.bin", a.identity),
        "offline backend init");
  PresentationApp app(a.boot, a.pages, a.identity, a.strings, 42);
  auto name = std::string(dsp ? "ndsp" : "csnd") + (fast ? "_rapid" : "_story");
  std::ofstream trace(name + ".tsv");
  trace << "tick\tframe\tbgm\tse\tvolume\ttempo\tpan\n";
  int cursor = 0, switches = 0, submitted = 0;
  int frames = fast ? 300 : 1600;
  unsigned step = fast ? 2 : 10;
  int moves = fast ? 90 : 12;
  bool reached = false;
  std::string previous;
  for (int t = 1; t <= frames; ++t) {
    InputFrame in{};
    in.tick = t;
    // Enter via the title, leave the first choice visible, then move in
    // opposite pairs so that the actual command sequence stays unchanged.
    if (t == 1 || t == 31 || (!fast && t >= 631 && t % 30 == 1))
      in.pressed = btn::kA;
    if (t >= 61 && t < 61 + int(step) * moves && (t - 61) % step == 0)
      in.pressed = ((t - 61) / step) % 2 == 0 ? btn::kDown : btn::kUp;
    if (!fast && (t == 260 || t == 300))
      in.pressed = btn::kL;
    in.held = in.pressed;
    const auto &v = app.step(in);
    if (t == 31)
      check(v.mode == SceneMode::Choice && v.seCues.size() == 1 &&
            v.seCues[0].name == "スイッチ2", "opening prompt");
    if (v.bgmName != previous) {
      trace << t << '\t' << out.frames.size() << '\t' << v.bgmName << "\tBGM\t" << v.bgmVolume
            << '\t' << v.bgmTempo << '\t' << v.bgmBalance << '\n';
      previous = v.bgmName;
    }
    for (const auto &se : v.seCues) {
      trace << t << '\t' << out.frames.size() << '\t' << v.bgmName << '\t' << se.name << '\t'
            << se.volume << '\t' << se.tempo << '\t' << se.balance << '\n';
      cursor += se.name == "カーソル1";
      switches += se.name == "スイッチ2";
      submitted += se.volume > 0 && se.name != "(OFF)";
    }
    mixer.syncFromView(v);
    if (!v.seCues.empty() && v.seCues.front().name == "スイッチ2")
      a.auditSwitch();
    mixer.stepFrame();
    out.render();
    if (v.mapId == 23 && v.mode == SceneMode::Explore && app.vm().wait == Wait::End) {
      reached = true;
      break;
    }
  }
  auto diag = mixer.diagnostics();
  std::ofstream raw(name + ".f32", std::ios::binary);
  raw.write(reinterpret_cast<const char *>(out.frames.data()),
            std::streamsize(out.frames.size() * sizeof(out.frames.front())));
  raw.close();
  check(raw.good() && trace.good(), "output write failed");
  std::cout << name << ": frames=" << out.frames.size() << " map23=" << reached
            << " switch=" << switches << " cursor=" << cursor << " requested=" << submitted
            << " started=" << out.starts << " maxVoices=" << out.maxVoices
            << " nonzeroEndpoints=" << out.peakEdge << " forcedStops=" << out.forcedStops
            << " audibleCuts=" << out.cuts << " largestCut=" << out.loudestCut
            << " underruns=" << diag.underruns << " errors=" << diag.seErrors << std::endl;
  check(cursor == moves && switches == (fast ? 1 : 5) && reached == !fast, "route mismatch");
  check(submitted == out.starts && !out.peakEdge && !out.cuts, "SE overlap or discontinuity");
  check(!diag.underruns && !diag.seErrors && !diag.retrySuggested, "mixer failure");
  mixer.shutdown();
  check(out.allocations.empty(), "PCM allocation leak");
}

void impactMix(const Assets &a, bool dsp) {
  auto &out = sink::output;
  out = {};
  out.dsp = dsp;
  AudioMixer mixer;
  check(mixer.init() && mixer.loadIndex("romfs:/audio/audio_index.bin", a.identity),
        "impact backend init");
  SceneView v;
  v.bgmName = "魔王魂-2-ラストボス02";
  v.bgmVolume = 100;
  v.bgmTempo = 200;
  // Worst supported tempo. Ignore main-thread refills for six frames at a
  // time. The fake sink models queue shape, not the DSP polyphase filter.
  float peak = 0;
  for (int i = 0; i < 120; ++i) {
    if (i == 18)
      v.seCues = {{"雷8",100,110,50}, {"大地5",100,70,50}, {"消滅2",100,50,50}, {"戦闘1"}};
    if (i == 30)
      v.bgmTempo = 100;
    if (i == 60)
      v.bgmName = "scene19";
    mixer.syncFromView(v);
    v.seCues.clear();
    if (!(i % 7))
      mixer.stepFrame();
    if (i == 60)
      check(mixer.diagnostics().activeBgm == "魔王魂-2-ラストボス02", "cut BGM before release");
    if (i == 65)
      check(mixer.diagnostics().activeBgm == "scene19", "release never completed");
    if (i == 85) {
      mixer.pauseForLifecycle();
      out.render();
      mixer.resumeFromLifecycle();
    }
    out.render();
  }
  for (const auto &frame : out.frames)
    for (int ear : {0,1})
      peak = std::max(peak,std::abs(frame[ear]+frame[2+ear]));
  auto d = mixer.diagnostics();
  check(out.starts == 4 && !d.underruns && !d.seErrors && !d.retrySuggested &&
            peak > 2000 && peak < 32767, "impact mix or refill");
  std::cout << (dsp ? "ndsp" : "csnd") << "_impact peak=" << peak << " starts=" << out.starts
            << " maxVoices=" << out.maxVoices << " underruns=" << d.underruns << std::endl;
  mixer.shutdown();
  check(out.allocations.empty(), "impact leak");
}

void duplicates(const Assets &a, bool dsp) {
  auto &out = sink::output;
  out = {};
  out.dsp = dsp;
  AudioMixer mixer;
  check(mixer.init() && mixer.loadIndex("romfs:/audio/audio_index.bin", a.identity),
        "duplicate backend init");
  SceneView v;
  // Deliberately duplicated VM event. Only one submission may reach the bus.
  for (int n = 0; n < 120; ++n) {
    v.seCues = {{"カーソル1", 55, 100, 50}, {"カーソル1", 55, 100, 50}};
    mixer.syncFromView(v);
    mixer.stepFrame();
    out.render();
  }
  for (int i = 0; i < 20; ++i)
    out.render();
  check(out.starts == 120 && !out.cuts && !out.peakEdge, "same-frame duplicate replayed");
  std::cout << (dsp ? "ndsp" : "csnd") << "_duplicates: requests=240 starts=" << out.starts
            << " maxVoices=" << out.maxVoices << " cuts=" << out.cuts << std::endl;
  mixer.shutdown();
  check(out.allocations.empty(), "duplicate PCM allocation leak");
}
} // namespace

int main() try {
  Assets a;
  for (bool dsp : {true, false}) {
    simulate(a, dsp, false);
    simulate(a, dsp, true);
    duplicates(a, dsp);
    impactMix(a, dsp);
  }
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
