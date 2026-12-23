#pragma once
#include "input_router.hpp"
#include "save.hpp"
#include "scene_view.hpp"
#include <array>
#include <string>
#include <vector>

namespace ruina::pres {

struct SaveSlotSummary {
  bool exists = false;
  bool damaged = false;
  int64_t modified = 0;
  U slot = 0;
  U generation = 0;
  U playSeconds = 0;
  U mapId = 0;
  int gold = 0;
  bool isQuick = false;
  int leader = 0;
};

struct MenuActionResult {
  bool closed = false;
  bool stateChanged = false;
  bool requestSaveSlot = false;
  bool requestLoadSlot = false;
  U targetSlot = 0;
  std::string notice;
  bool applied = false;
};

class MenuController {
  bool stereoAvailable_ = true;
  bool open_ = false;
  bool subMenuMode_ = false;
  bool returnToTitle_ = false;
  TabCategory category_ = TabCategory::MainMenu;
  int tabIndex_ = 0;
  int focusIndex_ = 0, scrollAnchor_ = -1;
  bool awaitingConfirm_ = false;
  int pendingConfirmAction_ = -1;
  int pendingConfirmTarget_ = -1;
  // A sublist is transient. Never save its cursor as a slot or inventory ID.
  int equipSlot_ = -1;
  int targetAction_ = -1;
  int parentFocus_ = 0;
  int member_ = 0;
  std::vector<std::pair<std::string, U>> scenery_;
  TabMemory tabMemory_;
  std::array<SaveSlotSummary, 6> slotSummaries_{};

  std::vector<int> validIdsFor(const VM &vm, TabCategory cat) const;
  void restoreFocus(const VM &vm, U generation, TabCategory cat);
  void saveFocus(const VM &vm, U generation);

public:
  bool isOpen() const { return open_; }
  bool isSubMenu() const { return subMenuMode_; }
  bool returnsToTitle() const { return returnToTitle_; }
  void setStereoAvailable(bool enabled) { stereoAvailable_ = enabled; }
  TabCategory category() const { return category_; }
  int focusIndex() const { return focusIndex_; }
  TabMemory &tabMemory() { return tabMemory_; }
  const TabMemory &tabMemory() const { return tabMemory_; }

  bool rememberScenery(const SceneView &view);
  std::string galleryData() const;
  bool mergeGallery(Bytes data);
  void refreshSlotSummaries(SlotFiles *slots, const VM &vm, int onlySlot = -1);
  const std::array<SaveSlotSummary, 6> &slotSummaries() const { return slotSummaries_; }
  int newestSaveSlot() const;
  int continueSlot() const;
  bool hasArchive() const;

  void open(const VM &vm, U generation, TabCategory cat, bool isSubMenu = false,
            bool returnToTitle = false, int forcedTabIndex = -1);
  void close(const VM &vm, U generation, bool remember = true);
  void rollbackAbove(U generation) { tabMemory_.rollbackAbove(generation); }

  MenuActionResult handleIntent(const Intent &intent, VM &vm,
                                UserPreferences &prefs,
                                const HardwareCaps &caps, U generation);

  MenuView buildView(const VM &vm, const BilingualStore &store,
                     const UserPreferences &prefs,
                     const HardwareCaps &caps) const;

  MenuView buildTitleView(int focusIdx, const UserPreferences &prefs) const;
  static MenuView buildCreditsView(const UserPreferences &prefs);
  static int saleLimit(const VM &vm, int id);
  static MenuView buildShopView(const VM &vm, const BilingualStore &store,
                                const UserPreferences &prefs, int shopTab,
                                int focusIdx, bool awaitingConfirm);
};

} // namespace ruina::pres
