#pragma once
#include "bilingual.hpp"
#include "experience.hpp"
#include "input_router.hpp"
#include "menu.hpp"
#include "message.hpp"
#include "save.hpp"
#include "scene_view.hpp"
#include <memory>
#include <string>
#include <vector>

namespace ruina::pres {

const std::vector<std::string> &nameGridForPage(int page, bool lamp);

struct SaveTransactionResult {
  bool ok = false;
  U generation = 0;
  SidecarStatus sidecarStatus = SidecarStatus::Ok;
  std::string errorCode;
};

class PresentationApp {
  Bytes bootBin_;
  Bytes pagesBin_;
  Bytes identBin_;
  U initialSeed_ = 1;

  VM vm_;
  BilingualStore strings_;
  HardwareCaps caps_;
  UserPreferences prefs_;
  StereoController stereo_;
  InputRouter router_;
  MenuController menu_;
  ReadLog readLog_;
  AnnotationStore annotations_;

  SlotFiles *slots_ = nullptr;
  AnnotationFiles *annFiles_ = nullptr;

  U sessionGen_ = 1;
  U nextMsgId_ = 1;
  uint64_t playTicks_ = 0;
  U bindingTick_ = 0, displayedMap_ = 0;
  int appliedTicks_ = 0, arrivalTicks_ = 0;
  bool titleActive_ = true;
  int titleFocus_ = 0;
  bool creditsOpen_ = false;
  bool suspended_ = false;
  bool sleeping_ = false;
  bool mapExpanded_ = false;
  bool backlogOpen_ = false;
  bool guideOpen_ = false, inkHidden_ = false;
  bool suppressEraser_ = false, previousBattle_ = false;
  int backlogScroll_ = 0, returnScroll_ = 0, backlogPage_ = 0, returnPage_ = 0;
  int dialoguePage_ = 0;
  int choiceFocus_ = 0;

  // Shop UI state
  int shopTab_ = 0;
  int shopFocus_ = 0;
  int shopQuantity_ = 1;
  bool shopAwaitConfirm_ = false;

  // Number input UI state
  int numberInputVal_ = 0, numberCursor_ = 0;

  // In-app NameInput UI state
  bool nameInputInitialized_ = false;
  std::string nameInputBuffer_;
  void syncDefaultName();
  int nameCursorRow_ = 0;
  int nameCursorCol_ = 0;
  int nameCharsetPage_ = 0;
  bool nameEdited_ = false;
  std::string namePinyin_;
  int nameCandidatePage_ = 0;
  bool chineseNameEntry() const;

  std::unique_ptr<MessageInstance> activeMessage_;
  std::unique_ptr<MessageInstance> choicePrompt_;
  U promptToken_ = 0;
  U lastMsgToken_ = 0;
  std::string lastRawText_;
  std::vector<BattleLogEvent> battleLogHistory_;
  std::deque<BattleLogEvent> battleQueue_;
  void advanceBattlePlayback(const InputFrame &frame);
  void describeBattleAction();
  void applyBattleImpact();
  void populateBattleHistory();
  bool playbackHistory_ = false;
  int skipX_ = -1, skipY_ = -1;
  bool reportTouch_ = false, reportCancelled_ = false;
  void mixBattleSound(std::vector<SeCue> &cues);
  void addBattleReport(const BattleLogEvent &e);
  void collectBattleReports(BattleView &bv) const;
  void actionSound(const BattleLogEvent &e);
  void resetBattlePlayback();
  std::vector<SeCue> pendingSeCues_;
  std::deque<SeCue> battleSounds_;
  int soundDelay_ = 0;
  void systemSound(int id, const BattleLogEvent *impact = nullptr);
  int pendingFadeOutMs_ = -1;
  bool rememberMusic_ = false, recallMusic_ = false;
  bool pendingBgmPlay_ = false;

  SceneView cachedView_;
  int noticeFrames_ = 0;
  std::string statusBanner_;
  std::string errorCode_;

  void tickVm(Input input);
  void startNewGame();
  void syncMessageWithVm();
  void rebuildView(float slider3d);
  void deliverAudio();
  SceneMode currentMode() const;
  std::string formatBattleLogEvent(const BattleLogEvent &ev) const;
  NameInputView buildNameInputView() const;
  void handleNameInput(const Intent &intent);
  void handleShopIntent(const Intent &intent);
  void handleTitleIntent(const Intent &intent);

public:
  PresentationApp(Bytes bootBin, Bytes pagesBin, Bytes identityBin,
                  std::string stringsBin, U seed, HardwareCaps caps = {});

  void setStorage(SlotFiles *slots, AnnotationFiles *annFiles);

  // An ambiguous or damaged archive must still go through the slot picker.
  int continueSlot() const { return menu_.continueSlot(); }
  const SaveSlotSummary *continuePreview() const {
    const int slot = menu_.continueSlot();
    return slot < 0 ? nullptr : &menu_.slotSummaries()[slot];
  }
  VM &vm() { return vm_; }
  const VM &vm() const { return vm_; }
  const BilingualStore &strings() const { return strings_; }
  const HardwareCaps &caps() const { return caps_; }
  UserPreferences &preferences() { return prefs_; }
  const UserPreferences &preferences() const { return prefs_; }
  ReadLog &readLog() { return readLog_; }
  const ReadLog &readLog() const { return readLog_; }
  AnnotationStore &annotations() { return annotations_; }
  const AnnotationStore &annotations() const { return annotations_; }
  const MessageInstance *activeMessage() const { return activeMessage_.get(); }
  const SceneView &lastView() const { return cachedView_; }
  U sessionGeneration() const { return sessionGen_; }
  void displayNotice(const std::string &message) {
    statusBanner_ = message;
    noticeFrames_ = 150;
  }
  bool isOnTitleScreen() const { return titleActive_; }

  // Lifecycle hooks (APT suspend/restore/sleep)
  void notifyLifecycleResume();
  void setSuspended(bool on);
  void setSleeping(bool on);
  bool isPausedByLifecycle() const { return suspended_ || sleeping_; }

  // Authoritative once-per-frame step producing one shared immutable SceneView.
  const SceneView &step(const InputFrame &frame, bool present = true);

  // Atomic save/load transactions binding primary RUIN slot and RUINANN sidecar.
  SaveTransactionResult saveSlot(SlotFiles &slots, AnnotationFiles &annFiles,
                                 U slot, U seconds, bool confirmRebuild = false);
  SaveTransactionResult loadSlot(SlotFiles &slots, AnnotationFiles &annFiles,
                                 U slot, bool allowRecovery = false,
                                 bool hideCorruptSidecar = false);
};

} // namespace ruina::pres
