#include "audio_mixer.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>
using namespace ruina;
using namespace ruina::pres;
using namespace ruina::platform3ds;

namespace ruina::platform3ds {
struct MixerProbe {
#ifdef RUINA_OPUS
  static void corpus(AudioMixer &m) {
    int tracks=0, opus=0, sounds=0, once=0, loops=0;
    uint64_t total=0;
    for (auto &[name, e] : m.index_) {
      if (name.find("sound/")==0) {
        std::vector<int16_t> wave(e.totalFrames);
        check(readOneShot(e.relPath.c_str(), wave.data(), e.totalFrames, e.sampleRate, m.identity_),
              "bad one-shot");
        ++sounds;
        continue;
      }
      m.closeBgmStream();
      m.requestedStart_=0;
      check(name.find("music/")==0 && m.openBgmStream(name.substr(6)), "bad music");
      check((m.decoder_!=nullptr)==(e.relPath.substr(e.relPath.size()-4)==".rop"),"wrong codec");
      opus+=m.decoder_!=nullptr;
      ++tracks;
      m.seekMusic(0);
      std::vector<int16_t> pcm(e.totalFrames*2);
      check(m.fillStreamBlock(pcm.data(),e.totalFrames),"truncated music");
      check(std::any_of(pcm.begin(),pcm.end(),[](auto sample){return sample!=0;}),"silent music");
      total+=e.totalFrames;
      if (!m.decoder_) continue;
      int16_t tail[512], start[512];
      check(m.fillStreamBlock(tail,256),"end");
      if (m.oneShot_) {
        check(std::all_of(tail,tail+512,[](auto x){return !x;}),"jingle did not stop");
        ++once;
      } else {
        m.seekMusic(m.loopStart_);
        check(m.fillStreamBlock(start,256) && std::equal(start,start+512,tail),"seam offset");
        ++loops;
      }
      for (uint32_t pos : {1u,479u,480u,1023u,15351u,e.totalFrames/2,e.totalFrames-256,m.loopStart_}) {
        if (pos+256>e.totalFrames) continue;
        m.seekMusic(pos);
        check(m.fillStreamBlock(start,256),"seek");
        double error=0, energy=0;
        for(int i=0;i<512;i++) {
          double ref=pcm[2*pos+i];
          energy+=ref*ref;
          error+=(ref-start[i])*(ref-start[i]);
        }
        check(error < 512*100.*100.+.05*energy,"seek diverged from sequential decode");
      }
    }
    m.closeBgmStream();
    check(tracks==104 && opus==98 && sounds==182 && once+loops==98,"corpus");
    std::cout<<"tracks="<<tracks<<" opus="<<opus<<" se="<<sounds<<" loops="<<loops
             <<" once="<<once<<" frames="<<total<<std::endl;
  }
#endif
  static void checkLoop(AudioMixer &m) {
    m.closeBgmStream();
    check(m.openBgmStream("ds-ba02") && m.loopStart_ == 411927,"loop metadata");
    auto seek = [&](unsigned n) {
      m.seekMusic(n);
    };
    int16_t cross[512], start[256];
    seek(m.bgmFrames_-128);
    check(m.fillStreamBlock(cross,256),"cross seam");
    seek(m.loopStart_);
    check(m.fillStreamBlock(start,128) && std::equal(start,start+256,cross+256),"intro replay");
    check(std::any_of(start,start+256,[](auto x){return x!=0;}),"silent fixture");
    m.closeBgmStream();
    check(m.openBgmStream("J戦闘終了1") && m.oneShot_,"jingle");
    seek(m.bgmFrames_-128);
    check(m.fillStreamBlock(cross,256) &&
          std::all_of(cross+256,cross+512,[](auto x){return x==0;}),"jingle repeats");
    m.closeBgmStream();
  }
  static void remember(AudioMixer &m, SceneView &s) {
    s.bgmRemember = true;
    m.syncBgm(s);
    auto at = m.remembered_.at(s.bgmName);
    s.bgmRemember = false;
    s.bgmRecall = true;
    m.syncBgm(s);
    check(at > 0 && m.ringStartFrame_ == at,"recall position");
    s.bgmRecall = false;
  }
};
}

int main() try {
  auto &out = sink::output;
  std::ifstream id("work/bake/identity.bin", std::ios::binary);
  std::string identity(std::istreambuf_iterator<char>(id), {});
  AudioMixer audio;
  csndAvailable = false;
  check(!audio.init() && audio.diagnostics().retrySuggested, "both unavailable");
  csndAvailable = true;
  check(audio.retryInit() && audio.loadIndex("work/bake/audio/audio_index.bin",identity), "retry");
  SceneView sv{};
  sv.bgmName = "1stEnemy";
  sv.bgmVolume = 100;
  audio.syncFromView(sv);
  out.render();
  audio.stepFrame();
  check(!out.voices[0].queued.empty(), "CSND fixture");
  auto pos = audio.diagnostics().savedBgmSamplePos;
  check(pos > 0, "clock did not advance");
  audio.pauseForLifecycle();
  out.render();
  audio.resumeFromLifecycle();
  check(!out.voices[0].position && !out.voices[0].gain[0], "CSND ring not re-primed muted");
  out.render();
  audio.stepFrame();
  check(audio.diagnostics().savedBgmSamplePos > pos && out.voices[0].gain[0] > 0, "resume ramp");
  MixerProbe::remember(audio, sv);
  MixerProbe::checkLoop(audio);
  audio.shutdown();
  out = {};
  out.dsp = true;
  check(audio.init(), "NDSP");
#ifdef RUINA_OPUS
  MixerProbe::corpus(audio);
#endif
  sv.bgmName.clear();
  sv.seCues = {{"スイッチ2"}};
  for (int i=0;i<4;++i) audio.syncFromView(sv);
  check(out.starts == 4, "SE fixture");
  dmaBusy = true;
  audio.syncFromView(sv);
  check(out.starts == 4, "premature channel reuse");
  out.render();
  out.render();
  out.render();
  audio.syncFromView(sv);
  check(out.starts == 4, "busy DMA reused");
  dmaBusy = false;
  audio.syncFromView(sv);
  check(out.starts == 5, "retired slot never reclaimed");
  sv.seCues = {{"missing"}};
  auto errors = audio.diagnostics().seErrors;
  auto play = [&] { for (int i=0;i<500;++i) audio.syncFromView(sv); };
  std::thread a(play), b(play);
  a.join(); b.join();
  check(audio.diagnostics().seErrors == errors+1000, "lost SE errors");
  audio.shutdown();
  check(out.allocations.empty(), "linear leak");
  std::cout << "retry, CSND resume, NDSP quarantine and concurrent SE passed\\n";
} catch (const std::exception &e) {
  std::cerr << e.what() << std::endl;
  return 1;
}
