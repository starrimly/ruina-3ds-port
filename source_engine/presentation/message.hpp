#pragma once
#include "bilingual.hpp"
#include "vm.hpp"
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ruina::pres {

struct ColoredSpan {
  std::string text;
  uint8_t colorIndex = 0; // RM2k System palette color 0..19
};

struct ControlAnchor {
  size_t codepointOffset = 0;
  char kind = 0; // 'C' color, 'S' speed, '.' pause15, '|' pause60, '!' waitKey, '^' autoClose, '>' instantOn, '<' instantOff, '$' goldWindow
  int param = 0;
  bool executed = false;
};

struct ExpandedText {
  std::string text;
  std::vector<ControlAnchor> anchors;
  std::vector<ColoredSpan> spans;
  size_t codepoints = 0;
  bool autoClose = false;
  bool showGoldWindow = false;
  bool cycleDetected = false;
};

// Unified RM2k control-code expander (\N[n], \N[\V[n]], \V[n], \C[n], \S[n], \$, \., \|, \!, \^, \>, \<, \_, \\, ExFont $A..$z).
ExpandedText expandControlText(
    const std::string &raw, const VM &vm, const BilingualStore &store,
    Language lang, const std::map<int, std::string> *namesOverride = nullptr,
    const std::map<int, int32_t> *varsOverride = nullptr,
    const std::set<int> *playerRenamedOverride = nullptr);

std::vector<ColoredSpan> sliceSpansByCodepoints(
    const std::vector<ColoredSpan> &spans, size_t maxCodepoints);

struct MessageSegment {
  std::string rawJa;
  std::string rawZh;
  std::string expandedJa;
  std::string expandedZh;
  std::vector<ControlAnchor> anchorsJa;
  std::vector<ControlAnchor> anchorsZh;
  std::vector<ColoredSpan> spansJa;
  std::vector<ColoredSpan> spansZh;
  size_t codepointsJa = 0;
  size_t codepointsZh = 0;
  TranslationStatus status = TranslationStatus::Missing;
};

class MessageInstance {
public:
  static constexpr int kMaxMacroDepth = 8;

  U instanceId = 0;
  U mapInstance = 0;
  U waitToken = 0;
  U saveGeneration = 0;
  std::string speakerSource;
  std::map<int, std::string> namesSnapshot;
  std::map<int, int32_t> varsSnapshot;
  std::set<int> playerRenamedSnapshot;
  int goldSnapshot = 0;
  bool cycleDetected = false;
  bool autoClose = false;
  bool showGoldWindow = false;
  bool instantMode = false;
  int textSpeed = 1;
  int pendingPauseFrames = 0;
  bool waitingForKeyAnchor = false;
  size_t revealedRatioPermille = 0; // 0..1000 proportional reveal boundary across languages
  size_t executedAnchorCount = 0;

private:
  MessageSegment segment_;
  size_t visibleJa_ = 0, visibleZh_ = 0;
  std::vector<ControlAnchor> advance(size_t budget, bool fast);
  Language activeLang_ = Language::Zh;

  static size_t countUtf8Codepoints(const std::string &s);
  static std::string prefixUtf8Codepoints(const std::string &s, size_t n);

public:
  MessageInstance() = default;
  MessageInstance(U id, U token, U generation, const VM &vm,
                  const std::string &rawJa, const BilingualStore &store,
                  Language lang, std::string speaker = {});

  // Reveal up to N codepoints (returns newly triggered anchors that were not executed yet).
  std::vector<ControlAnchor> revealStep(size_t codepoints);
  std::vector<ControlAnchor> revealAll();
  bool isFullyRevealed() const;
  void clearWaitKeyAnchor() { waitingForKeyAnchor = false; }

  // Relayout when L switches language: never replays control codes or leaks unrevealed tail.
  void relayout(Language newLang);
  Language language() const { return activeLang_; }

  std::string fullDisplayText() const;
  std::string visibleText() const;
  std::string visibleJaText() const;
  std::string visibleZhText() const;
  std::vector<ColoredSpan> visibleSpans() const;
  std::vector<ColoredSpan> visibleJaSpans() const;
  std::vector<ColoredSpan> visibleZhSpans() const;
  size_t totalVisibleCodepoints() const;
  size_t revealedCodepoints() const;
  const MessageSegment &segment() const { return segment_; }
};

struct ReadLogEntry {
  U instanceId = 0;
  U saveGeneration = 0;
  std::string speaker;
  std::string expandedJa;
  std::string expandedZh;
  size_t revealedPermille = 1000;
  bool cycleDetected = false;
  U mapInstance = 0;
  bool narrative = false;
};

class ReadLog {
  static constexpr size_t kMaxEntries = 512;
  std::deque<ReadLogEntry> entries_;

public:
  void record(const MessageInstance &msg);
  void rollbackToGeneration(U generation);
  void clear() { entries_.clear(); }
  size_t size() const { return entries_.size(); }
  const std::deque<ReadLogEntry> &entries() const { return entries_; }

  std::string formatEntry(size_t index, Language lang) const;
};

// Public UTF-8 helpers shared by presentation text layout.
size_t utf8Length(const std::string &s);
std::string utf8Take(const std::string &s, size_t maxCodepoints);
std::vector<std::string> utf8Codepoints(const std::string &s);

} // namespace ruina::pres
