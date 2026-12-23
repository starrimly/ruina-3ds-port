#include "font_3ds.hpp"
#include "scene_view.hpp"
#include <fstream>
#include <iostream>
using namespace ruina::pres;
static std::string read(const char *path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error(path);
  return {std::istreambuf_iterator<char>(in), {}};
}
int main() {
  ruina::platform3ds::Font3DS font;
  auto data = read("work/bake/font/font.bin"), identity = read("work/bake/identity.bin");
  if (!font.init(data, identity)) return 2;
  int errors = 0;
  auto check = [&](bool ok, const char *why) {
    if (!ok && ++errors <= 12) std::cerr << why << '\n';
  };
  using L = ViewportTransform;
  for (int lang : {0, 1, 2}) for (int family : {0, 1}) for (int px : {12, 14, 16}) {
    int h = int(font.lineHeight(family, 12));
    std::cout << lang << ' ' << family << ' ' << px << " line=" << font.lineHeight(family, px) << '\n';
    check(L::reportTop(h) + 3 * h <= 228 && L::reportTop(h) > L::battleCommandRect(4).y + L::battleCommandRect(4).h && L::reportTop(h) > L::battleListRect(L::kBattleRows - 1).y + L::battleListRect(L::kBattleRows - 1).h, "battle report overlap or overflow");
    check(L::nameTop >= 33 && L::nameTop + font.lineHeight(family, 14) <= L::spellingTop, "pinyin name collides");
    const auto cell = L::nameCell(0);
    check(L::spellingTop + font.lineHeight(0, 12) <= cell.y, "spelling hits keyboard");
    for (int i = 0; i < 4; ++i) {
      auto r = L::choiceRect(i, 4);
      check(r.y >= 32 && r.y + r.h <= 210 && r.h >= h + font.lineHeight(family, 14), "choice rows");
    }
    check(font.measureWidth(0, 12, "999999 → 999999 G") <= 164, "shop balance");
    check(font.measureWidth(0, 12, "A  ×99  +999999 G") <= L::kShopAccept.w-10, "shop receipt");
    if (lang == 2) {
      PartyMemberView hero;
      hero.name = "キャシアス / 卡西乌斯";
      hero.shortName = "卡西乌斯";
      check(hero.displayName(font, family, 12, 64) == hero.shortName, "compact party name");
      check(hero.displayName(font, family, 12, 167) == hero.name, "full party name");
      hero.shortName.clear();
      check(hero.displayName(font, family, 12, 64) != "卡西乌斯", "preserve custom name");
      check(font.measureWidth(family, 12, L::portCredit) <= 268, "bilingual port credit");
      check(font.measureWidth(family, 12, L::featureCredit) <= 268, "bilingual feature credit");
    }
    for (auto credit : {"Noto Sans SC / Noto Serif SC", "SIL Open Font License 1.1"})
      check(font.measureWidth(family, 12, credit) <= 268, "font credit");
    check(L::dialoguePadding >= 9 + 18, "message marker");
    std::string ja = "廃都物語の迷宮から滝の洞窟へ戻って魔法を使う。";
    std::string zh = "从废都的迷宫返回瀑布洞窟并使用魔法。";
    std::string original, translation, seenJa, seenZh;
    for (int i = 0; i < 24; ++i) {
      original += ja;
      translation += zh;
    }
    int count = font.pairedPage(original, translation, 236, family, 0).count;
    check(count > 1, "paired page fixture");
    for (int turn = 0; turn < count; ++turn) {
      auto page = font.pairedPage(original, translation, 236, family, turn);
      check(page.index == turn && font.countWrappedLines(282, family, 12, page.zh) * h <= 98 &&
            font.countWrappedLines(236, family, 12, page.ja) * h <= 156, "paired page height");
      seenJa += page.ja;
      seenZh += page.zh;
    }
    check(original == seenJa && translation == seenZh, "paired dialogue loss");
    const auto label = lang == 0 ? ja : lang == 1 ? zh : ja + " / " + zh;
    for (int width : {110, 134, 151, 238, 266, 292}) {
      auto fitted = font.fitLine(family, px, label, width);
      check(!fitted.empty() && font.measureWidth(family, px, fitted) <= width, "fitLine");
    }
    for (auto tail : {"。」", "……", "ー", "っ", "ョ", "〕", "｝", "］", "～"}) {
      std::string text = std::string("花花花花花") + tail + "風";
      std::vector<size_t> starts;
      font.countWrappedLines(font.measureWidth(family, px, "花花花花花"), family, px,
                             text, 16, false, &starts);
      for (size_t offset : starts)
        check(offset < 15 || offset >= text.size() - 3, "kinsoku split");
    }
  }
  std::cout << "18 configurations, errors=" << errors << '\n';
  return errors != 0;
}
