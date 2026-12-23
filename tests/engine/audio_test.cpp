#include "app.hpp"
#include "audio_decode.hpp"
#include "audio_envelope.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

using namespace ruina;
using namespace ruina::pres;
using namespace ruina::platform3ds;

namespace {
std::string readFile(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  check(input.good(), "missing test data");
  return {std::istreambuf_iterator<char>(input), {}};
}

uint16_t half(Bytes b, size_t pos) {
  return uint16_t(word(b, pos));
}

void auditEnvelope() {
  BgmEnvelope fade;
  constexpr uint64_t hz = 268111856;
  fade.gain = 0;
  fade.ramp(1, 2000, 0, hz);
  fade.advance(hz / 2);
  check(fade.gain == .25f, "fade-in timing");
  fade.last += 3600 * hz;
  fade.advance(3601 * hz);
  check(fade.gain == .5f, "fade advanced during suspend");
  fade.ramp(0, 1000, 3601 * hz, hz);
  fade.advance(3601 * hz + hz / 2);
  check(fade.gain == .25f, "interrupted fade-in jumped");
  fade.advance(3602 * hz);
  check(!fade.gain && !fade.duration, "fade-out did not stop");
  fade.ramp(1, 0, 3602 * hz, hz);
  check(fade.gain == 1, "immediate play");
  std::cout << "Script fades, interruption and one-hour simulated suspend passed\n";
}

void auditAudio(const std::string &root, Bytes identity) {
  std::string dir = root + "audio/";
  auto index = readFile(dir + "audio_index.bin");
  check(index.substr(0, 8) == "RUINAIDX", "audio index");
  U count = word(index, 8);
  size_t pos = 12;
  U music = 0, sounds = 0, longSounds = 0, longest = 0;
  uint64_t totalFrames = 0;
  int loudestEdge = 0, musicPeak = 0;
  U adaptiveTracks = 0;
  std::vector<int16_t> pcm;
  for (U i = 0; i < count; ++i) {
    auto keyLen = half(index, pos), fileLen = half(index, pos + 2);
    auto rate = word(index, pos + 4), expectedFrames = word(index, pos + 8);
    auto expectedCh = half(index, pos + 12);
    auto blocks = word(index, pos + 16);
    pos += 20;
    auto key = index.substr(pos, keyLen);
    auto file = dir + index.substr(pos + keyLen, fileLen);
    pos += keyLen + fileLen;
    auto bytes = readFile(file);
    if (half(bytes,8) == 2) {
      check(half(bytes,10)==24 && word(bytes,12)<expectedFrames &&
            word(bytes,16)==expectedFrames && word(bytes,20)<=1, "loop header");
      bytes.erase(0,24);
    }
    Archive track(bytes, "RUINAUD", identity);
    U frames = 0, next = 1;
    bool adaptive = false;
    track.each([&](U id, Bytes raw) {
      uint16_t n = 0, ch = 0;
      check(id == next++ && ImaDecoder::decodeBlock(raw, pcm, n, ch) &&
                ch == expectedCh && pcm.size() == size_t(n) * ch &&
                (n == 1024 || id == blocks), "IMA block mismatch");
      const auto stride = paddedLength(imaBlockLength(1024, ch));
      check(raw.size() == imaBlockLength(n, ch) &&
                raw.data() == bytes.data() + 124 + blocks * 12 + (id - 1) * stride,
            "streaming block offset");
      if (key.find("music/") == 0) {
        for (int c = 0; c < ch; ++c)
          adaptive |= raw[6 + 4 * c] != 0;
        for (auto sample : pcm)
          musicPeak = std::max(musicPeak, std::abs(int(sample)));
      }
      if (key.find("music/") == 0 && (id == 1 || id == blocks)) {
        for (U c = 0; c < ch; ++c) {
          int sample = id == 1 ? pcm[c] : pcm[pcm.size() - ch + c];
          loudestEdge = std::max(loudestEdge, std::abs(sample));
        }
        taperTrackEdges(pcm.data(), n, ch, rate, id == 1, id == blocks);
        for (U c = 0; c < ch; ++c)
          check((id != 1 || !pcm[c]) && (id != blocks || !pcm[pcm.size() - ch + c]),
                "nonzero loop boundary");
      }
      frames += n;
    });
    check(next == blocks + 1 && frames == expectedFrames, "track length mismatch");
    totalFrames += frames;
    if (key.find("music/") == 0) {
      adaptiveTracks += adaptive;
      ++music;
      continue;
    }
    check(key.find("sound/") == 0 && frames > 1, "SE key");
    ++sounds;
    longest = std::max(longest, frames);
    longSounds += frames > 48000;
    std::vector<int16_t> wave(frames + 1, 123);
    check(readOneShot(file.c_str(), wave.data(), frames, rate, identity) &&
              !wave[0] && !wave[frames - 1] && wave.back() == 123, "SE edges");
    if (key == "sound/スイッチ2") {
      check(frames == 3995 &&
                !readOneShot(file.c_str(), wave.data(), frames - 1, rate, identity) &&
                !readOneShot(file.c_str(), wave.data(), frames, rate, "wrong identity"),
            "opening SE validation");
      auto peak = std::max_element(wave.begin(), wave.end() - 1);
      check(*peak > 100, "silent switch");
      std::cout << "Switch: " << frames << " frames, positive peak " << *peak << "\n";
    }
  }
  // The inspection corpus includes 19 files absent from the runtime index.
  const bool runtime = count == 286;
  check(pos == index.size() && music == (runtime ? 104u : 106u) &&
            sounds == (runtime ? 182u : 199u) && longSounds == 15,
        "1.21 audio corpus mismatch");
  // PC development trees can contain the old R27 archive. Never mix
  // legacy and adaptive encodings in the same tested package.
  check(!adaptiveTracks || (adaptiveTracks == music && musicPeak <= 29490),
        "inconsistent adaptive audio cache or missing peak protection");
  std::cout << "Adaptive BGM tracks " << adaptiveTracks << ", PCM peak " << musicPeak << "\n";
  std::cout << "All track boundaries zero, original max absolute endpoint "
            << loudestEdge << "\n";
  std::cout << "Music " << music << ", SE " << sounds << ", total frames "
            << totalFrames << ", >2s SE " << longSounds << ", longest SE " << longest << "\n";
}

void auditChoices(const std::string &root, Bytes identity) {
  auto boot = readFile(root + "boot.bin"), pages = readFile(root + "pages.bin"),
       text = readFile(root + "ruina.strings");
  PresentationApp app(boot, pages, identity, text, 42);
  U switches = 0, fades = 0, dungeonStarts = 0;
  bool reached = false;
  for (U t = 1; t <= 1600; ++t) {
    InputFrame in{};
    in.tick = t;
    // Leave the first selection on screen for ten seconds, cycling languages
    // and resuming after a suspend. None of these redraws can replay the cue.
    if (t == 100 || t == 120 || t == 140)
      in.pressed = btn::kL;
    if (t == 1 || t == 31 || (t >= 631 && t % 30 == 1))
      in.pressed = btn::kA;
    if (t == 300)
      in.pressed = btn::kDown;
    if (t == 330) {
      app.preferences().pureMode = true;
      in.pressed = btn::kUp;
    }
    if (t == 360)
      app.preferences().pureMode = false;
    if (t == 210 || t == 270)
      app.setSuspended(t == 210);
    in.held = in.pressed;
    const auto &scene = app.step(in);
    if (scene.bgmFadeOutMs >= 0) {
      check(scene.bgmName == "scene19" && scene.bgmFadeOutMs == 1000,
            "unexpected opening music fade");
      ++fades;
    }
    if (scene.bgmPlayEvent && scene.bgmName == "ダンジョン4") {
      // The map reissues same-track plays with no fade. These must not
      // be confused with a repeated fade-in from the preceding cutscene.
      check(fades == 1 && scene.bgmFadeMs == (dungeonStarts ? 0 : 1000), "dungeon fade order");
      ++dungeonStarts;
    }
    if (t == 31)
      check(scene.mode == SceneMode::Choice && scene.seCues.size() == 1 &&
                scene.seCues.front().name == "スイッチ2", "expected first choice");
    if (t == 300)
      check(scene.seCues.size() == 1 && scene.seCues[0].name == "カーソル1" &&
                scene.seCues[0].volume == 55, "missing or duplicated cursor sound");
    else if (t > 31 && t < 631)
      check(scene.seCues.empty(), "redraw or pure mode repeated an effect");
    for (const auto &se : scene.seCues)
      if (se.name == "スイッチ2")
        ++switches;
    if (scene.mapId == 23 && scene.mode == SceneMode::Explore && app.vm().wait == Wait::End) {
      reached = true;
      break;
    }
  }
  check(reached && switches == 5, "opening sequence mismatch");
  check(fades == 1 && dungeonStarts >= 1, "missing or repeated music command");
  std::cout << "Opening scene19 fade-out and dungeon fade-in delivered once each\n";
  std::cout << "First choice held for 600 ticks, zero retriggers, "
            << switches << " switch events before map 23\n";
}
} // namespace

int main(int argc, char **argv) {
  std::string root = std::string(argc > 1 ? argv[1] : "baked_romfs") + "/";
  auto identity = readFile(root + "identity.bin");
  auditEnvelope();
  auditChoices(root, identity);
  auditAudio(root, identity);
}
