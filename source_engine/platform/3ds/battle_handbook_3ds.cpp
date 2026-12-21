#include "renderer_3ds.hpp"
#include <algorithm>
#include <cmath>

namespace ruina::platform3ds {

void Renderer3DS::renderBottomBattle(const pres::SceneView &sv, uint8_t body) {
  using Layout = pres::ViewportTransform;
  using pres::Control;
  constexpr u32 panel = C2D_Color32(110, 88, 62, 19);
  constexpr u32 rule = C2D_Color32(110, 88, 62, 85);
  constexpr u32 ink = C2D_Color32(43, 33, 24, 255);
  constexpr u32 muted = C2D_Color32(94, 72, 52, 255);
  constexpr u32 accent = C2D_Color32(142, 47, 42, 255);
  constexpr u32 selected = C2D_Color32(177, 69, 34, 28);
  constexpr u32 disabled = C2D_Color32(115, 103, 87, 255);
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
  drawTextSmart(15, 8, 140, ink, 1, 14, title, 1, 0.22f);
  drawTextRight(224, 11, 69, muted, 0, 12, std::to_string(b.round + 1) + " " + (sv.language == pres::Language::Ja ? "ターン" : "回合"), 0.22f);
  if (!sub) {
    drawTextCentered(276, 10 + sv.pressed.is(Control::History), 72, accent, body, 12,
                     sv.language == pres::Language::Ja ? "Y 履歴" : "Y 战报", 0.24f);
  }
  if (sub) {
    auto r = Layout::kBattleBack;
    drawTextCentered(r.x + r.w / 2, 10 + sv.pressed.is(Control::Back), r.w, ink, 0, 12,
                     sv.language == pres::Language::Bilingual ? "B 戻る/返回" : label("B 返回", "B 戻る"), 0.24f);
  }
  drawRule(12, 31, 296, 0.18f);
  int n = std::min(4, int(sv.party.size()));
  const bool solo = n == 1 && b.activeActorIdx == 0 && !b.targetingParty && !b.playback.active;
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
    int x = 12 + i * 300 / n;
    int w = 300 / n - 5;
    bool active = b.playback.active ? b.playback.partyTarget < 0 || b.playback.partyTarget == p.actorId
                                    : size_t(i) == b.activeActorIdx;
    const auto &play = b.playback;
    const int pulse = sv.pureMode ? 0 : play.pulse();
    if (active)
      C2D_DrawRectSolid(x, 35, 0.20f, pulse ? 3 : 2, 14 + pulse,
                        play.active && play.tone == pres::ReportTone::Recovery
                            ? C2D_Color32(41, 90, 79, 255) : accent);
    const bool critical = p.hp * 4 <= p.maxHp;
    const u32 blood = critical ? accent : C2D_Color32(115, 61, 48, 255);
    const u32 mana = C2D_Color32(48, 92, 97, 255);
    auto meter = [&](int y, int cur, int max, u32 color) {
      int filled = w * std::clamp(cur, 0, std::max(0, max)) / std::max(1, max);
      C2D_DrawRectSolid(x, y, 0.20f, w, 3, rule);
      if (filled)
        C2D_DrawRectSolid(x, y, 0.22f, filled, 3, color);
      // Preserve the exact numeric result and trace only the changed segment.
      if (pulse && max > 0) {
        const int prev = color == mana ? play.previousSp[i] : play.previousHp[i];
        const int old = w * std::clamp(prev, 0, max) / max;
        const int delta = (old - filled) * pulse / 8;
        if (delta)
          C2D_DrawRectSolid(x + filled + std::min(0, delta), y, 0.23f, std::abs(delta), 3,
                            delta > 0 ? C2D_Color32(197, 134, 63, 215)
                                      : C2D_Color32(111, 171, 133, 235));
      }
    };
    drawTextSmart(x + 5, 33, n == 1 ? 110 : w - 6, !p.hp ? disabled : active ? accent : ink,
                  body, 12, font_.fitLine(body, 12, p.name, n == 1 ? 110 : w - 6), 1, 0.24f);
    if (n == 1) {
      std::string stats = "HP " + std::to_string(p.hp) + "/" + std::to_string(p.maxHp)
                        +  "    MP " + std::to_string(p.sp) + "/" + std::to_string(p.maxSp);
      drawTextRight(x + w, 33, 175, ink, 0, 12, stats, 0.25f);
      meter(53, p.hp, p.maxHp, blood);
      meter(61, p.sp, p.maxSp, mana);
    } else {
      drawTextSmart(x + 1, 49, w / 2, blood, 0, 12, (n < 4 ? "HP " : "") + std::to_string(p.hp), 1, 0.25f);
      drawTextRight(x + w, 49, w / 2, mana, 0, 12, (n < 4 ? "MP " : "") + std::to_string(p.sp), 0.25f);
      meter(64, p.hp, p.maxHp, blood);
      meter(68, p.sp, p.maxSp, mana);
    }
  }
  if (b.playback.active) {
    // The upper screen owns the current sentence. Reserve the lower page
    // for the target, the two preceding entries and the playback controls.
    const auto &p = b.playback;
    const bool hit = !sv.pureMode && p.pulse() > 0;
    const u32 good = C2D_Color32(41, 90, 79, 255);
    const u32 tone = p.guarded ? good : p.tone == pres::ReportTone::Harm ? accent :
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
      u32 textColor = b.reportTones[i] == pres::ReportTone::Harm ? accent :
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
    if (!previous && !sv.pureMode)
      drawRule(94, 153, 132, 0.21f);
    int accentWidth = sv.pureMode ? 0 : p.pulse() * 2;
    drawRule(12 + accentWidth, 204, 296 - accentWidth * 2, 0.18f);
    drawTextCentered(160, 212, 292, muted, body, 12,
                     sv.language == pres::Language::Ja ? "A 次へ    長押し 早送り    Y 履歴" :
                                                          "A 继续    长按快进    Y 战报", 0.26f);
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
    C2D_DrawRectSolid(r.x, r.y, 0.20f, r.w, r.h, down ? rule : focus ? selected : panel);
    if (focus) {
      drawCornerBrackets(r.x, r.y, r.w, r.h, 6, accent, 0.23f);
      if (suffix.empty() && control == Control::Command) {
        int mid = r.y + r.h / 2;
        C2D_DrawTriangle(r.x + 11, mid - 4, accent, r.x + 17, mid, accent,
                         r.x + 11, mid + 4, accent, 0.24f);
      }
    }
    const u32 tone = !enabled ? disabled : focus ? accent : ink;
    int tail = suffix.empty() ? 0 : int(font_.measureWidth(0, 12, suffix)) + 10;
    int space = std::max(12, r.w - 16 - tail);
    uint8_t px = font_.measureWidth(body, sv.fontSize, text) > space ? 12 : sv.fontSize;
    float y = r.y + std::floor((r.h - font_.lineHeight(body, px)) / 2);
    if (suffix.empty()) {
      drawTextCentered(r.x + r.w / 2, y, space, tone, body, px, text, 0.26f);
    } else {
      drawTextSmart(r.x + 9, y, space, tone, body, px, text, 1, 0.26f);
      drawTextRight(r.x + r.w - 8, r.y + 5, tail, focus ? accent : muted, 0, 12, suffix, 0.26f);
    }
  };
  const bool noCommand = b.activeActorIdx >= sv.party.size();
  if (noCommand) {
    drawTextCentered(160, 90, 292, muted, body, 12, label("无人能听从指令", "指示できる仲間がいない"), 0.26f);
    auto next = Layout::battleCommandRect(4);
    row(next, label("A 继续", "A 次へ"), Control::Command, 4, true, true);
  } else if (list) {
    int total = int(b.skillItems.size());
    int start = Layout::listStart(b.skillItemFocus, total, Layout::kBattleRows);
    for (int i = 0; i < Layout::kBattleRows && start + i < total; ++i) {
      const auto &it = b.skillItems[start + i];
      row(Layout::battleListRect(i), it.label, Control::BattleRow, i, it.selected, it.enabled, it.suffix);
    }
    if (total > Layout::kBattleRows)
      C2D_DrawRectSolid(310, 72 + 84 * start / (total - Layout::kBattleRows), 0.24f, 2, 26, accent);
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
  drawRule(12, 186, 296, 0.18f);
  if (list && b.skillItemFocus >= 0 && b.skillItemFocus < int(b.skillItems.size())) {
    const auto &it = b.skillItems[b.skillItemFocus];
    auto hint = !it.disabledReason.empty() ? it.disabledReason : b.actionDetail;
    if (hint.empty())
      hint = it.label;
    const bool shortHint = font_.countWrappedLines(292, body, 14, hint) == 1;
    drawTextSmart(14, shortHint ? 199 : 188, 292, it.enabled ? ink : accent, body,
                  shortHint ? 14 : 12, hint, 3, 0.26f);
  } else if (b.selectingTarget) {
    drawTextCentered(160, 201, 292, muted, body, 12, label("A 或再点一次确认", "A か再タッチで決定"), 0.26f);
  } else if (!noCommand && b.commandFocus == 0 && b.attackCost) {
    std::string hint = b.canAttack ? label("攻击消耗 MP ", "攻撃の消費 MP ") : label("MP 不足，攻击需要 ", "MP 不足　攻撃に必要な MP ");
    drawTextCentered(160, 202, 292, b.canAttack ? muted : accent, body, 12,
                     hint + std::to_string(b.attackCost), 0.26f);
  } else if (!noCommand && (b.recentReports.empty() ||
             (b.commandFocus == 1 && !b.hasSkills) ||
             (b.commandFocus == 3 && !b.canEscape) ||
             (b.commandFocus == 4 && !b.hasItems))) {
    auto hint = b.attackAll ? label("攻击全体敌人", "敵全体を攻撃") : label("选定敌人后攻击", "敵を選んで攻撃");
    if (b.commandFocus == 1)
      hint = label("查看技能和消耗", "特技と消費を確認");
    if (b.commandFocus == 2)
      hint = label("本回合减轻伤害", "このターンの被害を軽減");
    if (b.commandFocus == 3)
      hint = label("全队尝试撤退", "全員で逃走を試みる");
    if (b.commandFocus == 4)
      hint = label("查看道具和余量", "道具と残数を確認");
    if (b.commandFocus == 1 && !b.hasSkills)
      hint = label("没有可用的技能", "使える特技がない");
    if (b.commandFocus == 4 && !b.hasItems)
      hint = label("没有可用的道具", "使える道具がない");
    if (b.commandFocus == 3 && !b.canEscape)
      hint = label("此时无法撤退", "今は逃げられない");
    const int px = font_.measureWidth(body, 14, hint) <= 292 ? 14 : 12;
    drawTextCentered(160, 200, 292, ink, body, px, hint, 0.26f);
  } else {
    for (int i = 0; i < int(b.recentReports.size()) && i < 3; ++i) {
      const u32 tone = b.reportTones[i] == pres::ReportTone::Harm ? accent :
                       b.reportTones[i] == pres::ReportTone::Recovery ? C2D_Color32(41, 90, 79, 255) :
                       i + 1 == int(b.recentReports.size()) ? ink : muted;
      drawTextSmart(14, 187 + 16 * i, 292, tone, body, 12,
                    font_.fitLine(body, 12, b.recentReports[i], 292), 1, 0.26f);
    }
  }
}

} // namespace ruina::platform3ds
