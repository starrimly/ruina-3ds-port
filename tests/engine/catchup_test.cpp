#include "app.hpp"
#include <fstream>
#include <iostream>
#include <tuple>
using namespace ruina;
using namespace ruina::pres;
static std::string read(const char *path) {
  std::ifstream f(path, std::ios::binary);
  check(bool(f), path);
  return {std::istreambuf_iterator<char>(f), {}};
}
int main() {
  auto boot=read("work/bake/boot.bin"), pages=read("work/bake/pages.bin");
  auto id=read("work/bake/identity.bin"), raw=read("work/bake/ruina.strings");
  BilingualStore copy;
  {
    BilingualStore owner;
    auto begin = raw.data();
    const auto length = raw.size();
    owner.loadOwned(std::move(raw),id);
    copy = owner;
    auto entry=copy.findById(1);
    check(entry && entry->ja.data()>=begin && entry->ja.data()<begin+length,"shared storage");
  }
  check(copy.findByJa(std::string(copy.findById(1)->ja))!=nullptr,"copy owns buffer");
  raw=read("work/bake/ruina.strings");
  PresentationApp a(boot,pages,id,raw,42), b(boot,pages,id,raw,42);
  auto sound=[](const SceneView &v) {
    return std::tie(v.bgmName,v.bgmFadeOutMs,v.bgmRemember,v.bgmRecall,v.bgmBattleLayer,
                    v.bgmPlayEvent,v.bgmVolume,v.bgmTempo,v.bgmBalance,v.bgmFadeMs);
  };
  int cues=0;
  for (U i=1; i<=1800; ++i) {
    InputFrame f{};
    f.tick=i;
    if(i%23==1) f.pressed=btn::kA;
    if(i%131==0) f.pressed=btn::kL;
    auto &x=a.step(f);
    auto &y=b.step(f,i%3==0);
    if (sound(x)!=sound(y)||x.seCues.size()!=y.seCues.size()||a.vm().ticks!=b.vm().ticks||
        a.vm().wait!=b.vm().wait||(i%3==0 && (x.mode!=y.mode||x.messageVisibleText!=y.messageVisibleText))) {
      std::cerr<<"divergence tick "<<i<<" "<<x.bgmName<<" vs "<<y.bgmName<<"\n";
      return 1;
    }
    for(size_t j=0;j<x.seCues.size();++j) {
      check(x.seCues[j].name==y.seCues[j].name,"cue order");
      ++cues;
    }
  }
  check(cues>0 && a.vm().ticks>1000,"opening must advance");
  std::cout<<"entries "<<copy.size()<<" ticks "<<a.vm().ticks<<" map "<<a.vm().w.map<<" cues "<<cues<<"\n";
}
