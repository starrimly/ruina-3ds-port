#include "message.hpp"
#include <algorithm>
#include <cctype>

namespace ruina::pres {

namespace {

size_t utf8CharBytes(unsigned char c) {
  if ((c & 0x80) == 0)
    return 1;
  if ((c & 0xE0) == 0xC0)
    return 2;
  if ((c & 0xF0) == 0xE0)
    return 3;
  if ((c & 0xF8) == 0xF0)
    return 4;
  return 1;
}

std::string sanitizeLiteralControls(const std::string &s) {
  // Player-entered actor names are treated literally, never interpreted as VM macros.
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      out.push_back(s[i + 1]);
      i += 2;
      continue;
    }
    out.push_back(s[i]);
    ++i;
  }
  return out;
}

// Parse [123] OR [\V[123]] (even nested \V[\V[n]]) cleanly.
bool parseBracketExpr(const std::string &s, size_t pos,
                      const std::map<int, int32_t> &vars, int &value,
                      size_t &endPos, int depth = 0) {
  if (depth > 4 || pos >= s.size() || s[pos] != '[')
    return false;
  size_t i = pos + 1;
  if (i >= s.size())
    return false;
  // Nested \V[...] inside brackets (e.g., \N[\V[2]], \N[\V[81]])
  if (i + 2 < s.size() && s[i] == '\\' && (s[i + 1] == 'V' || s[i + 1] == 'v') &&
      s[i + 2] == '[') {
    int varId = 0;
    size_t innerEnd = 0;
    if (parseBracketExpr(s, i + 2, vars, varId, innerEnd, depth + 1) &&
        innerEnd < s.size() && s[innerEnd] == ']') {
      auto it = vars.find(varId);
      value = (it == vars.end()) ? 0 : it->second;
      endPos = innerEnd + 1;
      return true;
    }
    return false;
  }
  bool neg = false;
  if (s[i] == '-') {
    neg = true;
    ++i;
  }
  if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i])))
    return false;
  long long acc = 0;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
    acc = acc * 10 + (s[i] - '0');
    if (acc > 9999999)
      acc = 9999999;
    ++i;
  }
  if (i >= s.size() || s[i] != ']')
    return false;
  value = static_cast<int>(neg ? -acc : acc);
  endPos = i + 1;
  return true;
}

struct ExpandContext {
  int leader;
  const std::map<int, std::string> &names;
  const std::map<int, int32_t> &vars;
  const std::set<int> &playerRenamed;
  const BilingualStore &store;
  Language lang;
  uint8_t curColor = 0;
  ExpandedText result;
};

void appendSpanText(ExpandedText &res, uint8_t color, const std::string &s) {
  if (s.empty())
    return;
  res.text += s;
  if (!res.spans.empty() && res.spans.back().colorIndex == color) {
    res.spans.back().text += s;
  } else {
    res.spans.push_back({s, color});
  }
}

void expandRecursive(const std::string &raw, ExpandContext &ctx,
                     std::set<int> &visitingNames, int depth,
                     bool allowLiteralOnly) {
  if (depth > MessageInstance::kMaxMacroDepth) {
    ctx.result.cycleDetected = true;
    std::string fb = "[MACRO_DEPTH]";
    appendSpanText(ctx.result, ctx.curColor, fb);
    ctx.result.codepoints += utf8Length(fb);
    return;
  }
  for (size_t i = 0; i < raw.size();) {
    // RM2k ExFont symbols $A..$Z, $a..$z
    if (!allowLiteralOnly && raw[i] == '$' && i + 1 < raw.size()) {
      if (const char *glyph = exFontGlyph(raw[i + 1])) {
        std::string g(glyph);
        appendSpanText(ctx.result, ctx.curColor, g);
        ctx.result.codepoints += utf8Length(g);
        i += 2;
        continue;
      }
    }
    if (raw[i] == '\\' && i + 1 < raw.size()) {
      char code = raw[i + 1];
      char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(code)));
      if (allowLiteralOnly) {
        std::string lit;
        lit.push_back('\\');
        lit.push_back(code);
        appendSpanText(ctx.result, ctx.curColor, lit);
        ctx.result.codepoints += 2;
        i += 2;
        continue;
      }
      if (code == '\\') {
        appendSpanText(ctx.result, ctx.curColor, "\\");
        ++ctx.result.codepoints;
        i += 2;
        continue;
      }
      if (code == '_') {
        appendSpanText(ctx.result, ctx.curColor, " ");
        ++ctx.result.codepoints;
        i += 2;
        continue;
      }
      if (code == '$') {
        ctx.result.showGoldWindow = true;
        ctx.result.anchors.push_back({ctx.result.codepoints, '$', 0, false});
        i += 2;
        continue;
      }
      if (code == '.' || code == '|' || code == '!' || code == '^' ||
          code == '>' || code == '<') {
        if (code == '^')
          ctx.result.autoClose = true;
        ctx.result.anchors.push_back({ctx.result.codepoints, code, 0, false});
        i += 2;
        continue;
      }
      if (upper == 'C') {
        int param = 0;
        size_t endPos = 0;
        if (parseBracketExpr(raw, i + 2, ctx.vars, param, endPos)) {
          ctx.curColor = static_cast<uint8_t>(std::clamp(param, 0, 19));
          ctx.result.anchors.push_back(
              {ctx.result.codepoints, 'C', int(ctx.curColor), false});
          i = endPos;
          continue;
        }
      }
      if (upper == 'S') {
        int param = 0;
        size_t endPos = 0;
        if (parseBracketExpr(raw, i + 2, ctx.vars, param, endPos)) {
          int spd = std::clamp(param, 0, 20);
          ctx.result.anchors.push_back({ctx.result.codepoints, 'S', spd, false});
          i = endPos;
          continue;
        }
      }
      if (upper == 'V') {
        int id = 0;
        size_t endPos = 0;
        if (parseBracketExpr(raw, i + 2, ctx.vars, id, endPos)) {
          auto it = ctx.vars.find(id);
          std::string val = std::to_string(it == ctx.vars.end() ? 0 : it->second);
          appendSpanText(ctx.result, ctx.curColor, val);
          ctx.result.codepoints += val.size();
          i = endPos;
          continue;
        }
      }
      if (upper == 'N') {
        int id = 0;
        size_t endPos = 0;
        if (parseBracketExpr(raw, i + 2, ctx.vars, id, endPos)) {
          if (!id) id = ctx.leader;
          if (visitingNames.count(id) || depth >= MessageInstance::kMaxMacroDepth) {
            ctx.result.cycleDetected = true;
            std::string fb = "\\N[" + std::to_string(id) + "]";
            appendSpanText(ctx.result, ctx.curColor, fb);
            ctx.result.codepoints += fb.size();
            i = endPos;
            continue;
          }
          auto it = ctx.names.find(id);
          if (it != ctx.names.end() && !it->second.empty()) {
            visitingNames.insert(id);
            const std::string &rawName = it->second;
            const bool isPlayerInput = ctx.playerRenamed.count(id) != 0;
            const bool trustedMacro = (id >= 27) && !isPlayerInput;
            if (trustedMacro) {
              // If actor slot contains control codes (e.g. Actor 27 = \S[1] / \> / \>\^),
              // expand them directly; if plain Japanese word and target is Zh, localize if available.
              if (rawName.find('\\') != std::string::npos ||
                  rawName.find('$') != std::string::npos) {
                expandRecursive(rawName, ctx, visitingNames, depth + 1, false);
              } else {
                std::string resolved = rawName;
                if (ctx.lang == Language::Zh) {
                  std::string zh;
                  if (ctx.store.lookup(rawName, zh) && !zh.empty())
                    resolved = zh;
                }
                appendSpanText(ctx.result, ctx.curColor, resolved);
                ctx.result.codepoints += utf8Length(resolved);
              }
            } else {
              // Actor 1..26: player-renamed names stay strictly literal; default DB names localize in Zh.
              std::string resolved;
              if (!isPlayerInput && ctx.lang == Language::Zh) {
                std::string zh;
                if (ctx.store.lookup(rawName, zh) && !zh.empty())
                  resolved = sanitizeLiteralControls(zh);
              }
              if (resolved.empty())
                resolved = sanitizeLiteralControls(rawName);
              appendSpanText(ctx.result, ctx.curColor, resolved);
              ctx.result.codepoints += utf8Length(resolved);
            }
            visitingNames.erase(id);
          }
          i = endPos;
          continue;
        }
      }
      // Unrecognized escape falls back safely without infinite loop.
      auto one = raw.substr(i + 1, utf8CharBytes(static_cast<unsigned char>(code)));
      appendSpanText(ctx.result, ctx.curColor, one);
      ++ctx.result.codepoints;
      i += 1 + one.size();
      continue;
    }
    size_t step = utf8CharBytes(static_cast<unsigned char>(raw[i]));
    step = std::min(step, raw.size() - i);
    appendSpanText(ctx.result, ctx.curColor, raw.substr(i, step));
    ++ctx.result.codepoints;
    i += step;
  }
}

} // namespace

size_t utf8Length(const std::string &s) {
  size_t count = 0;
  for (size_t i = 0; i < s.size();) {
    size_t step = utf8CharBytes(static_cast<unsigned char>(s[i]));
    i += std::min(step, s.size() - i);
    ++count;
  }
  return count;
}

std::string utf8Take(const std::string &s, size_t maxCodepoints) {
  size_t count = 0;
  size_t i = 0;
  while (i < s.size() && count < maxCodepoints) {
    size_t step = utf8CharBytes(static_cast<unsigned char>(s[i]));
    i += std::min(step, s.size() - i);
    ++count;
  }
  return s.substr(0, i);
}

std::vector<std::string> utf8Codepoints(const std::string &s) {
  std::vector<std::string> cps;
  for (size_t i = 0; i < s.size();) {
    size_t step = utf8CharBytes(static_cast<unsigned char>(s[i]));
    step = std::min(step, s.size() - i);
    cps.push_back(s.substr(i, step));
    i += step;
  }
  return cps;
}

std::vector<ColoredSpan> sliceSpansByCodepoints(
    const std::vector<ColoredSpan> &spans, size_t maxCodepoints) {
  std::vector<ColoredSpan> out;
  size_t rem = maxCodepoints;
  for (const auto &sp : spans) {
    if (rem == 0)
      break;
    size_t len = utf8Length(sp.text);
    if (len <= rem) {
      out.push_back(sp);
      rem -= len;
    } else {
      out.push_back({utf8Take(sp.text, rem), sp.colorIndex});
      rem = 0;
    }
  }
  return out;
}

ExpandedText expandControlText(
    const std::string &raw, const VM &vm, const BilingualStore &store,
    Language lang, const std::map<int, std::string> *namesOverride,
    const std::map<int, int32_t> *varsOverride,
    const std::set<int> *playerRenamedOverride) {
  std::map<int, int32_t> localVars;
  if (!varsOverride) {
    for (size_t i = 1; i < vm.w.vars.size(); ++i) {
      if (vm.w.vars[i] != 0)
        localVars[static_cast<int>(i)] = vm.w.vars[i];
    }
  }
  ExpandContext ctx{vm.w.party.empty() ? 0 : vm.w.party.front(),
                    namesOverride ? *namesOverride : vm.w.names,
                    varsOverride ? *varsOverride : localVars,
                    playerRenamedOverride ? *playerRenamedOverride
                                          : vm.playerRenamedActors,
                    store,
                    lang,
                    0,
                    {}};
  std::set<int> visiting;
  expandRecursive(raw, ctx, visiting, 0, false);
  return std::move(ctx.result);
}

size_t MessageInstance::countUtf8Codepoints(const std::string &s) {
  return utf8Length(s);
}

std::string MessageInstance::prefixUtf8Codepoints(const std::string &s,
                                                  size_t n) {
  return utf8Take(s, n);
}

MessageInstance::MessageInstance(U id, U token, U generation, const VM &vm,
                                 const std::string &rawJa,
                                 const BilingualStore &store, Language lang,
                                 std::string speaker)
    : instanceId(id), mapInstance(vm.mapInstanceId), waitToken(token), saveGeneration(generation),
      speakerSource(std::move(speaker)), namesSnapshot(vm.w.names),
      playerRenamedSnapshot(vm.playerRenamedActors), goldSnapshot(vm.w.gold),
      activeLang_(lang) {
  for (size_t i = 1; i < vm.w.vars.size(); ++i) {
    if (vm.w.vars[i] != 0)
      varsSnapshot[static_cast<int>(i)] = vm.w.vars[i];
  }
  segment_.rawJa = rawJa;
  TranslationStatus st = TranslationStatus::Missing;
  std::string foundZh;
  if (store.lookup(rawJa, foundZh, &st)) {
    segment_.status = st;
    segment_.rawZh = std::move(foundZh);
  }

  auto expJa = expandControlText(segment_.rawJa, vm, store, Language::Ja,
                                 &namesSnapshot, &varsSnapshot,
                                 &playerRenamedSnapshot);
  segment_.expandedJa = std::move(expJa.text);
  segment_.anchorsJa = std::move(expJa.anchors);
  segment_.spansJa = std::move(expJa.spans);
  segment_.codepointsJa = expJa.codepoints;
  cycleDetected = cycleDetected || expJa.cycleDetected;
  autoClose = autoClose || expJa.autoClose;
  showGoldWindow = showGoldWindow || expJa.showGoldWindow;

  if (!segment_.rawZh.empty()) {
    auto expZh = expandControlText(segment_.rawZh, vm, store, Language::Zh,
                                   &namesSnapshot, &varsSnapshot,
                                   &playerRenamedSnapshot);
    segment_.expandedZh = std::move(expZh.text);
    segment_.anchorsZh = std::move(expZh.anchors);
    segment_.spansZh = std::move(expZh.spans);
    segment_.codepointsZh = expZh.codepoints;
    cycleDetected = cycleDetected || expZh.cycleDetected;
    autoClose = autoClose || expZh.autoClose;
    showGoldWindow = showGoldWindow || expZh.showGoldWindow;
  }
}

std::vector<ControlAnchor> MessageInstance::advance(size_t budget, bool fast) {
  std::vector<ControlAnchor> fired;
  if (pendingPauseFrames > 0) {
    --pendingPauseFrames;
    return fired;
  }
  if (waitingForKeyAnchor)
    return fired;

  // Execute the source script once, even when both translations are visible.
  auto &anchors = segment_.anchorsJa;
  const auto total = segment_.codepointsJa;
  while (true) {
    const auto limit = executedAnchorCount == anchors.size()
                           ? total : anchors[executedAnchorCount].codepointOffset;
    const auto step = fast || instantMode ? limit - visibleJa_
                                          : std::min(budget, limit - visibleJa_);
    visibleJa_ += step;
    if (!fast && !instantMode)
      budget -= step;
    if (visibleJa_ < limit || executedAnchorCount == anchors.size())
      break;
    auto &a = anchors[executedAnchorCount++];
    a.executed = true;
    fired.push_back(a);
    if (a.kind == '>')
      instantMode = true;
    else if (a.kind == '<') {
      instantMode = false;
      if (!fast) budget = 0;
    } else if (a.kind == 'S')
      textSpeed = a.param;
    else if (a.kind == '!')
      waitingForKeyAnchor = true;
    else if (!fast && (a.kind == '.' || a.kind == '|'))
      pendingPauseFrames = a.kind == '.' ? 15 : 60;
    if (waitingForKeyAnchor || pendingPauseFrames)
      break;
  }

  // Interpolate only within the corresponding phrase, never past a pending stop.
  size_t ja0 = 0, zh0 = 0, ja1 = total, zh1 = segment_.codepointsZh;
  size_t j = 0;
  for (const auto &a : anchors) {
    if (a.kind != '!' && a.kind != '.' && a.kind != '|') continue;
    const auto &zh = segment_.anchorsZh;
    while (j < zh.size() && zh[j].kind != a.kind) ++j;
    if (j == zh.size()) break;
    const auto offset = zh[j++].codepointOffset;
    if (!a.executed) {
      ja1 = a.codepointOffset;
      zh1 = offset;
      break;
    }
    ja0 = a.codepointOffset;
    zh0 = offset;
  }
  visibleZh_ = ja1 == ja0 ? zh1 : zh0 + (zh1 - zh0) * (visibleJa_ - ja0) / (ja1 - ja0);
  if (waitingForKeyAnchor || pendingPauseFrames)
    visibleZh_ = zh0;
  revealedRatioPermille = total ? (visibleJa_ * 1000 + total - 1) / total : 1000;
  return fired;
}

std::vector<ControlAnchor> MessageInstance::revealStep(size_t codepoints) {
  return advance(codepoints, false);
}

std::vector<ControlAnchor> MessageInstance::revealAll() {
  pendingPauseFrames = 0;
  waitingForKeyAnchor = false;
  return advance(0, true);
}

bool MessageInstance::isFullyRevealed() const {
  return visibleJa_ == segment_.codepointsJa && !waitingForKeyAnchor &&
         !pendingPauseFrames && executedAnchorCount == segment_.anchorsJa.size();
}

void MessageInstance::relayout(Language newLang) {
  activeLang_ = newLang;
}

std::string MessageInstance::fullDisplayText() const {
  const bool hasZh = !segment_.expandedZh.empty();
  switch (activeLang_) {
  case Language::Ja:
    return segment_.expandedJa;
  case Language::Zh:
    return hasZh ? segment_.expandedZh : segment_.expandedJa;
  case Language::Bilingual:
    if (!hasZh || segment_.expandedZh == segment_.expandedJa)
      return segment_.expandedJa;
    return segment_.expandedJa + "\n" + segment_.expandedZh;
  }
  return segment_.expandedJa;
}

size_t MessageInstance::totalVisibleCodepoints() const {
  const bool hasZh = !segment_.expandedZh.empty();
  switch (activeLang_) {
  case Language::Ja:
    return segment_.codepointsJa;
  case Language::Zh:
    return hasZh ? segment_.codepointsZh : segment_.codepointsJa;
  case Language::Bilingual:
    if (!hasZh || segment_.expandedZh == segment_.expandedJa)
      return segment_.codepointsJa;
    return segment_.codepointsJa + 1 + segment_.codepointsZh;
  }
  return segment_.codepointsJa;
}

size_t MessageInstance::revealedCodepoints() const {
  if (activeLang_ == Language::Zh && !segment_.expandedZh.empty()) return visibleZh_;
  if (activeLang_ == Language::Bilingual && visibleZh_ && segment_.expandedZh != segment_.expandedJa)
    return visibleJa_ + 1 + visibleZh_;
  return visibleJa_;
}

std::string MessageInstance::visibleJaText() const {
  return prefixUtf8Codepoints(segment_.expandedJa, visibleJa_);
}

std::string MessageInstance::visibleZhText() const {
  return prefixUtf8Codepoints(segment_.expandedZh, visibleZh_);
}

std::vector<ColoredSpan> MessageInstance::visibleJaSpans() const {
  return sliceSpansByCodepoints(segment_.spansJa, visibleJa_);
}

std::vector<ColoredSpan> MessageInstance::visibleZhSpans() const {
  return sliceSpansByCodepoints(segment_.spansZh, visibleZh_);
}

std::vector<ColoredSpan> MessageInstance::visibleSpans() const {
  const bool hasZh = !segment_.expandedZh.empty();
  switch (activeLang_) {
  case Language::Ja:
    return visibleJaSpans();
  case Language::Zh:
    return hasZh ? visibleZhSpans() : visibleJaSpans();
  case Language::Bilingual: {
    auto out = visibleJaSpans();
    auto zh = visibleZhSpans();
    if (!zh.empty() && segment_.expandedZh != segment_.expandedJa) {
      out.push_back({"\n", 0});
      out.insert(out.end(), zh.begin(), zh.end());
    }
    return out;
  }
  }
  return visibleJaSpans();
}

std::string MessageInstance::visibleText() const {
  if (isFullyRevealed())
    return fullDisplayText();
  const bool hasZh = !segment_.expandedZh.empty();
  if (activeLang_ == Language::Bilingual && hasZh &&
      segment_.expandedZh != segment_.expandedJa) {
    std::string left = visibleJaText();
    std::string right = visibleZhText();
    return right.empty() ? left : (left + "\n" + right);
  }
  return prefixUtf8Codepoints(fullDisplayText(), revealedCodepoints());
}

void ReadLog::record(const MessageInstance &msg) {
  if (!msg.revealedCodepoints())
    return; // Never record completely unrevealed messages.
  std::string ja = msg.visibleJaText();
  std::string zh = msg.visibleZhText();
  if (!entries_.empty() && entries_.back().instanceId == msg.instanceId &&
      entries_.back().saveGeneration == msg.saveGeneration) {
    entries_.back().expandedJa = std::move(ja);
    entries_.back().expandedZh = std::move(zh);
    entries_.back().revealedPermille = msg.revealedRatioPermille;
    entries_.back().cycleDetected = msg.cycleDetected;
    return;
  }
  if (entries_.size() >= kMaxEntries)
    entries_.pop_front();
  // Preserve system prompts in history, but never use them as narrative context.
  // Match the Japanese source even when the player changes languages.
  const auto &raw = msg.segment().rawJa;
  const bool partyStats = raw.find("HP") != std::string::npos && raw.find("MP") != std::string::npos &&
                          raw.find("\\V[") != std::string::npos;
  const bool narrative = !partyStats && !msg.showGoldWindow && !msg.autoClose &&
      raw.find("※") == std::string::npos && raw.find("TTEXP") == std::string::npos &&
      raw.find("ＴＴＥＸＰ") == std::string::npos && raw.find("CP") == std::string::npos &&
      raw.find("ＣＰ") == std::string::npos;
  entries_.push_back({msg.instanceId, msg.saveGeneration, msg.speakerSource,
                      std::move(ja), std::move(zh), msg.revealedRatioPermille,
                      msg.cycleDetected, msg.mapInstance, narrative});
}

void ReadLog::rollbackToGeneration(U generation) {
  while (!entries_.empty() && entries_.back().saveGeneration > generation)
    entries_.pop_back();
}

std::string ReadLog::formatEntry(size_t index, Language lang) const {
  if (index >= entries_.size())
    return {};
  const auto &e = entries_[index];
  const bool hasZh = !e.expandedZh.empty();
  std::string body;
  switch (lang) {
  case Language::Ja:
    body = e.expandedJa;
    break;
  case Language::Zh:
    body = hasZh ? e.expandedZh : e.expandedJa;
    break;
  case Language::Bilingual:
    body = (!hasZh || e.expandedZh == e.expandedJa)
               ? e.expandedJa
               : (e.expandedJa + "\n" + e.expandedZh);
    break;
  }
  return e.speaker.empty() ? body : (e.speaker + ": " + body);
}

} // namespace ruina::pres
