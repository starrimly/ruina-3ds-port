#include "renderer_3ds.hpp"
#include <algorithm>
#include <cmath>

namespace ruina::platform3ds {

void Renderer3DS::renderBottomBattle(const pres::SceneView &sv, uint8_t body) {
  using Layout = pres::ViewportTransform;
  using pres::Control;
  constexpr u32 panel = C2D_Color32(22, 13, 9, 58);
  constexpr u32 rule = C2D_Color32(194, 160, 107, 128);
  constexpr u32 ink = C2D_Color32(223, 212, 190, 255);
  constexpr u32 harm = C2D_Color32(200, 85, 73, 255);
  constexpr u32 muted = C2D_Color32(206, 184, 149, 255);
  constexpr u32 accent = C2D_Color32(246, 208, 128, 255);
  constexpr u32 selected = C2D_Color32(212, 174, 58, 42);
  constexpr u32 disabled = C2D_Color32(167, 150, 129, 255);
  constexpr u32 cinnabar = C2D_Color32(184, 65, 39, 255);
  constexpr u32 faded = C2D_Color32(208, 161, 87, 0);
  auto divider = [&](int y) {
    C2D_DrawRectSolid(16, y, .18f, 288, 1, rule);
  };
  const auto &b = sv.battle;
  auto label = [&](const char *zh, const char *ja) -> std::string {
    if (sv.language == pres::Language::Bilingual)
      return std::string(ja) == zh ? std::string(zh) : std::string(ja) + "/" + zh;
    return sv.language == pres::Language::Ja ? ja : zh;
  };
  const bool list = b.selectingSkill || b.selectingItem;
  const bool sub = list || b.selectingTarget;
  std::string title = b.selectingSkill ? label("技能", "特技")
                    : b.selectingItem ? label("道具", "道具")
                    : b.targetingParty ? label("选择同伴", "仲間選択")
                    : b.selectingTarget ? label("选择目标", "対象選択")
                    : label("战斗", "戦闘");
  drawTextSmart(19, 10, 137, ink, 1, 14, title, 1, 0.22f);
  drawTextRight(224, 12, 69, muted, 0, 12, (sv.language == pres::Language::Ja ? "" : "第") + std::to_string(b.round + 1) + (sv.language == pres::Language::Ja ? "ターン" : "回合"), 0.22f);
  if (!sub) {
    drawTextCentered(273, 12 + sv.pressed.is(Control::History), 72, accent, body, 12,
                     sv.language == pres::Language::Ja ? "Y 履歴" : "Y 战报", 0.24f);
  }
  if (sub) {
    auto r = Layout::kBattleBack;
    drawTextCentered(r.x + r.w / 2, 12 + sv.pressed.is(Control::Back), r.w, ink, 0, 12,
                     sv.language == pres::Language::Bilingual ? "B 戻る/返回" : label("B 返回", "B 戻る"), 0.24f);
  }
  divider(31);
  int n = std::min(4, int(sv.party.size()));
  const bool solo = n == 1 && b.activeActorIdx == 0 && !b.selectingTarget && !b.targetingParty && !b.playback.active;
  if (solo) {
    const char *stats[] = {"攻", "防", "魔", "速"};
    for (int i = 0; i < 4; ++i) {
      int x = 12 + 74 * i;
      drawTextSmart(x + 8, 43, 24, muted, body, 12, stats[i], 1, 0.24f);
      drawTextRight(x + 62, 42, 36, ink, 0, 14, std::to_string(b.activeStats[i]), 0.25f);
      if (i)
        C2D_DrawRectSolid(x, 43, 0.20f, 1, 13, rule);
    }
    C2D_DrawRectSolid(14, 65, 0.18f, 292, 1, rule);
  }
  for (int i = 0; !solo && i < n; ++i) {
    const auto &p = sv.party[i];
    int x = 16 + i * 292 / n;
    int w = 292 / n - 4;
    bool active = b.playback.active ? b.playback.partyTarget < 0 || b.playback.partyTarget == p.actorId
                                    : size_t(i) == b.activeActorIdx;
    const auto &play = b.playback;
    const int pulse = sv.pureMode ? 0 : play.pulse();
    if (active && n > 1)
      C2D_DrawRectSolid(x, 35, 0.20f, pulse ? 3 : 2, 14 + pulse,
                        play.active && play.tone == pres::ReportTone::Recovery
                            ? C2D_Color32(104, 168, 154, 255) : accent);
    const bool critical = p.hp * 4 <= p.maxHp;
    const u32 blood = critical ? harm : C2D_Color32(222, 155, 121, 255);
    const u32 mana = C2D_Color32(163, 185, 149, 255);
    auto meter = [&](int x, int y, int w, int cur, int max, u32 color) {
      int filled = w * std::clamp(cur, 0, std::max(0, max)) / std::max(1, max);
      C2D_DrawRectSolid(x, y, 0.20f, w, 2, C2D_Color32(15, 11, 9, 185));
      if (cur > 0 && max > 0) {
        filled = std::max(1, filled);
        C2D_DrawRectangle(x, y, .22f, filled, 2, color, color, rule, rule);
        C2D_DrawRectSolid(x + filled - 1, y, .225f, 1, 2, color);
      }
      // Preserve the exact numeric result and trace only the changed segment.
      if (pulse && max > 0) {
        const int prev = color == mana ? play.previousSp[i] : play.previousHp[i];
        const int old = w * std::clamp(prev, 0, max) / max;
        const int delta = (old - filled) * pulse / 8;
        if (delta)
          C2D_DrawRectSolid(x + filled + std::min(0, delta), y, 0.23f, std::abs(delta), 2,
                            delta > 0 ? C2D_Color32(197, 134, 63, 215)
                                      : C2D_Color32(111, 171, 133, 235));
      }
    };
    drawTextSmart(x + 5, n == 1 ? 37 : 33, n == 1 ? 101 : w - 6, !p.hp ? disabled : active ? accent : ink,
                  body, 12, p.displayName(font_, body, 12, n == 1 ? 101 : w - 6), 1, 0.24f);
    if (n == 1) {
      auto resource = [&](int left, const char *tag, int value, int limit, u32 tone) {
        std::string amount = std::to_string(value) + "/" + std::to_string(limit);
        const int width = font_.measureWidth(0, 12, amount);
        drawTextRight(left + 83, 37, 83, ink, 0, 12,
                      width <= 62 ? std::string(tag) + " " + amount : amount, 0.25f);
        meter(left, 55, 83, value, limit, tone);
      };
      resource(128, "HP", p.hp, p.maxHp, blood);
      resource(221, "MP", p.sp, p.maxSp, mana);
    } else {
      const auto hp = std::to_string(p.hp), mp = std::to_string(p.sp);
      const int half = w / 2 - 1;
      const bool tagged = font_.measureWidth(0, 12, "HP " + hp) <= half &&
                          font_.measureWidth(0, 12, "MP " + mp) <= half;
      drawTextSmart(x + 1, 49, half, blood, 0, 12, tagged ? "HP " + hp : hp, 1, 0.25f);
      drawTextRight(x + w, 49, half, mana, 0, 12, tagged ? "MP " + mp : mp, 0.25f);
      meter(x, 64, w, p.hp, p.maxHp, blood);
      meter(x, 68, w, p.sp, p.maxSp, mana);
    }
  }
  if (b.playback.active) {
    // The upper screen owns the current sentence. Reserve the lower page
    // for the target, the two preceding entries and the playback controls.
    const auto &p = b.playback;
    const bool hit = !sv.pureMode && p.pulse() > 0;
    const u32 good = C2D_Color32(104, 168, 154, 255);
    const u32 tone = p.guarded ? good : p.tone == pres::ReportTone::Harm ? harm :
                     p.tone == pres::ReportTone::Recovery ? good : ink;
    std::string target;
    if (p.partyTarget < 0) target = label("全体", "全員");
    for (const auto &member : sv.party)
      if (p.partyTarget == member.actorId) target = member.name;
    if (p.target >= 0 && p.target < int(b.enemies.size()))
      target = b.enemies[p.target].label;
    C2D_DrawRectSolid(13, 78, 0.20f, 294, 31, hit ? selected : panel);
    C2D_DrawRectSolid(13, 78, 0.23f, hit ? 4 : 2, 31, tone);
    std::string left = target.empty() ? title : target;
    drawTextSmart(22, 84, 166, ink, body, 14, font_.fitLine(body, 14, left, 166), 1, 0.25f);
    if (p.impacted && !p.number.empty()) {
      const bool jp = sv.language == pres::Language::Ja;
      std::string mark = p.guarded ? (jp ? "防御" : "格挡") :
                         p.critical ? (jp ? "会心" : "暴击") : p.weakness ? "弱点" : "";
      if (!mark.empty() && !p.missed) mark += " ";
      else mark.clear();
      const auto result = mark + p.number;
      const uint8_t size = font_.measureWidth(body, 14, result) > 107 ? 12 : 14;
      drawTextRight(300, 84, 107, p.critical || p.weakness ? accent : tone, body, size,
                    font_.fitLine(body, size, result, 107), 0.26f);
    } else {
      // Thin ink line tracks the duration of the action, not enemy health.
      const int elapsed = 88 * std::min(p.age + 1, p.duration) / std::max(1, p.duration);
      C2D_DrawRectSolid(205, 93, 0.22f, 88, 1, rule);
      C2D_DrawRectSolid(205, 93, 0.23f, elapsed, 1, tone);
      C2D_DrawCircleSolid(205 + elapsed, 93, 0.24f, hit ? 3 : 2, tone);
    }
    const int previous = std::max(0, int(b.recentReports.size()) - 1);
    for (int i = 0; i < previous; ++i) {
      const auto &line = b.recentReports[i];
      u32 textColor = b.reportTones[i] == pres::ReportTone::Harm ? harm :
                      b.reportTones[i] == pres::ReportTone::Recovery ? good : i ? ink : muted;
      int y = 115 + 43 * i;
      uint8_t px = std::min<uint8_t>(14, sv.fontSize);
      if (font_.countWrappedLines(282, body, px, line) > 2) px = 12;
      drawTextSmart(19, y, 282, textColor, body, px, line, 2, 0.26f);
    }
    if (hit && !p.missed && !p.number.empty()) {
      const int radius = 4 + 3 * (8 - p.pulse());
      C2D_DrawRectSolid(160 - radius, 108, .25f, radius * 2, 1, tone);
    }
    divider(204);
    drawTextCentered(160, 212, 292, muted, body, 12,
                     sv.language == pres::Language::Ja ? "A 次へ    長押し 早送り    Y 履歴" :
                                                          "A 继续    按住 A 快进    Y 战报", 0.26f);
    return;
  }
  auto row = [&](pres::Rect r, const std::string &text, Control control, int idx,
                 bool focus, bool enabled, const std::string &suffix = {}) {
    bool down = enabled && sv.pressed.is(control, idx);
    if (down)
      ++r.y;
    if (control == Control::BattleRow || control == Control::Ally || (control == Control::Enemy && r.h == 28))
      r.h -= 2;
    focus = down || (focus && sv.pressed.control != control);
    // Keep the cursor beside the word, as in the handbook.
    int mid = r.y + r.h / 2;
    int x = r.x + 3, end = r.x + r.w - 3;
    if (focus) {
      const auto wash = down ? rule : selected;
      int taper = std::min(32, r.w / 4);
      C2D_DrawRectangle(x, r.y+1, .20f, taper, r.h-2, faded, wash, faded, wash);
      C2D_DrawRectSolid(x+taper, r.y+1, .20f, end-x-taper*2, r.h-2, wash);
      C2D_DrawRectangle(end-taper, r.y+1, .20f, taper, r.h-2, wash, faded, wash, faded);
    }
    const u32 tone = !enabled ? disabled : focus ? accent : ink;
    int tail = suffix.empty() ? 0 : int(font_.measureWidth(0, 12, suffix)) + 10;
    int space = std::max(12, r.w - 20 - tail);
    if (focus && suffix.empty())
      space = std::max(12, r.w - 36);
    uint8_t px = font_.measureWidth(body, sv.fontSize, text) > space ? 12 : sv.fontSize;
    if (focus) {
      const int len = std::min(space, int(font_.measureWidth(body, px, text)));
      const int mark = suffix.empty() ? r.x + (r.w - len) / 2 - 12 : x;
      C2D_DrawTriangle(mark, mid-5, harm, mark+7, mid, accent, mark, mid+5, cinnabar, .24f);
    }
    float y = r.y + std::floor((r.h - font_.lineHeight(body, px)) / 2);
    if (suffix.empty()) {
      drawTextCentered(r.x + r.w / 2, y, space, tone, body, px, font_.fitLine(body, px, text, space), 0.26f);
    } else {
      drawTextSmart(r.x + 9, y, space, tone, body, px, font_.fitLine(body, px, text, space), 1, 0.26f);
      drawTextRight(r.x + r.w - 8, r.y + 5, tail, focus ? accent : muted, 0, 12, suffix, 0.26f);
    }
  };
  const bool noCommand = b.activeActorIdx >= sv.party.size();
  if (noCommand) {
    drawTextCentered(160, 90, 292, muted, body, 12, label("无人能听从指令", "指示できる仲間がいない"), 0.26f);
    const bool flee = b.canEscape && b.commandFocus == 3;
    if (b.canEscape)
      row(Layout::battleCommandRect(3), label("撤退", "逃走"), Control::Command, 3, flee, true);
    row(Layout::battleCommandRect(4), label("继续", "次へ"), Control::Command, 4, !flee, true);
  } else if (list) {
    int total = int(b.skillItems.size());
    int start = Layout::listStart(b.skillItemFocus, total, Layout::kBattleRows);
    for (int i = 0; i < Layout::kBattleRows && start + i < total; ++i) {
      const auto &it = b.skillItems[start + i];
      row(Layout::battleListRect(i), it.label, Control::BattleRow, i, it.selected, it.enabled, it.suffix);
    }
    if (total > Layout::kBattleRows)
      C2D_DrawRectSolid(310, 74 + 70 * start / (total - Layout::kBattleRows), 0.24f, 2, 26, accent);
  } else if (b.targetingParty) {
    for (int i = 0; i < n; ++i) {
      const auto &p = sv.party[i];
      std::string stats = "HP " + std::to_string(p.hp) + "/" + std::to_string(p.maxHp) +
                          "  MP " + std::to_string(p.sp) + "/" + std::to_string(p.maxSp);
      row(Layout::battleAllyRect(i), p.name, Control::Ally, i, i == b.previewTarget,
          i < int(b.partyTargets.size()) && b.partyTargets[i], stats);
    }
  } else if (b.selectingTarget) {
    int count = int(b.enemies.size());
    for (int i = 0; i < count; ++i) {
      const auto &enemy = b.enemies[i];
      if (enemy.present)
        row(Layout::battleEnemyRect(i, count), enemy.label, Control::Enemy, i, enemy.previewed, true);
    }
  } else {
    const std::string cmds[] = {label("攻击", "攻撃"), label("技能", "特技"),
                                label("防御", "防御"), label("撤退", "逃走"), label("道具", "道具")};
    const bool allowed[] = {b.canAttack, b.hasSkills, true, b.canEscape, b.hasItems};
    for (int i = 0; i < 5; ++i)
      row(Layout::battleCommandRect(i), cmds[i], Control::Command, i, b.commandFocus == i, allowed[i]);
  }
  const int line = int(font_.lineHeight(body, 12));
  const int top = Layout::reportTop(line);
  if (!b.selectingTarget) divider(top - 2);
  if (list && b.skillItemFocus >= 0 && b.skillItemFocus < int(b.skillItems.size())) {
    const auto &it = b.skillItems[b.skillItemFocus];
    auto hint = !it.disabledReason.empty() ? it.disabledReason : b.actionDetail;
    if (hint.empty())
      hint = it.label;
    const bool shortHint = font_.countWrappedLines(292, body, 14, hint) == 1;
    drawTextSmart(14, shortHint ? 199 : top, 292, it.enabled ? ink : accent, body,
                  shortHint ? 14 : 12, hint, 3, 0.26f);
  } else if (b.selectingTarget) {
    drawTextCentered(160, 201, 292, muted, body, 12, sv.language == pres::Language::Ja ? "A または再タッチで決定" : "按 A 或再点一次", 0.26f);
  } else if (!noCommand && b.commandFocus == 0 && b.attackCost) {
    std::string hint = b.canAttack ? label("攻击消耗 MP ", "攻撃の消費 MP ") : label("MP 不足，攻击需要 ", "MP 不足　攻撃に必要な MP ");
    drawTextCentered(160, 202, 292, b.canAttack ? muted : accent, body, 12,
                     hint + std::to_string(b.attackCost), 0.26f);
  } else if (!noCommand && (b.recentReports.empty() || b.commandFocus == 2 || b.commandFocus == 3 ||
             (b.commandFocus == 1 && !b.hasSkills) ||
             (b.commandFocus == 3 && !b.canEscape) ||
             (b.commandFocus == 4 && !b.hasItems))) {
    auto hint = b.attackAll ? label("攻击全体敌人", "敵全体を攻撃") : label("攻击一名敌人", "敵を選んで攻撃");
    if (b.commandFocus == 1)
      hint = label("施展技能", "特技と消費を確認");
    if (b.commandFocus == 2)
      hint = label("本回合受到的伤害减少", "このターンの被害を軽減");
    if (b.commandFocus == 3)
      hint = label("全队一起逃跑", "全員で逃走を試みる");
    if (b.commandFocus == 4)
      hint = label("使用道具", "道具と残数を確認");
    if (b.commandFocus == 1 && !b.hasSkills)
      hint = label("没有可用的技能", "使える特技がない");
    if (b.commandFocus == 4 && !b.hasItems)
      hint = label("没有可用的道具", "使える道具がない");
    if (b.commandFocus == 3 && !b.canEscape)
      hint = label("现在逃不掉", "今は逃げられない");
    const int px = font_.measureWidth(body, 14, hint) <= 292 ? 14 : 12;
    drawTextCentered(160, 200, 292, ink, body, px, hint, 0.26f);
  } else {
    for (int i = 0; i < int(b.recentReports.size()) && i < 3; ++i) {
      const u32 tone = b.reportTones[i] == pres::ReportTone::Harm ? harm :
                       b.reportTones[i] == pres::ReportTone::Recovery ? C2D_Color32(104, 168, 154, 255) :
                       i + 1 == int(b.recentReports.size()) ? ink : muted;
      drawTextSmart(14, top + line * i, 292, tone, body, 12,
                    font_.fitLine(body, 12, b.recentReports[i], 292), 1, 0.26f);
    }
  }
}

} // namespace ruina::platform3ds
