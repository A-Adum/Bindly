// Chatter - navigation pages plus the test bench.
//
// Every page is a plain object that keeps only its own view state (selection, scroll,
// which modal is open). Model data always comes from ConfigManager, so there is no
// duplicated state to keep in sync.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "ui/Host.h"
#ifdef BINDLY_FLIPKIT
#include "mechanics/Trainer.h"
#endif
#include "ui/Ui.h"
#include "ui/WheelEditor.h"
#include "input/ControllerCalibration.h"

namespace chatter::ui {

class DashboardPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);

 private:
  bool activity_ = false;
  size_t wheel_ = 0;
  std::wstring profileId_;
};

class QuickChatsPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
  void OpenEditor(uint32_t slotId);
  bool modalOpen() const { return modal_ != Modal::None || menu_ != Menu::None; }
  uint64_t view() const { return uint64_t{editing_} << 1 | (listView_ ? 1 : 0); }

 private:
  enum class Menu { None, NewWheel, Manage, Advanced, Slot };
  enum class Modal { None, Rename, Delete, CopyToProfile, SaveTemplate, ReplaceTemplate, ImportTemplate,
                     RemoveSlot, ReplaceSlot, RemoveVariant, RemoveRule, RemoveRuleVariant, Preview, Shortcuts };
  void DrawWheel(Context& ui, Rect area, PageContext& ctx);
  void DrawPanel(Context& ui, Rect area, PageContext& ctx);
  void DrawList(Context& ui, Rect area, PageContext& ctx);
  void DrawEditor(Context& ui, const Rect& body, PageContext& ctx);
  void OpenMenu(Context& ui, Menu menu, const Rect& anchor);
  void DrawMenu(Context& ui, const Rect& body, PageContext& ctx);
  void OpenModal(Context& ui, Modal modal, PageContext& ctx);
  void DrawModal(Context& ui, const Rect& body, PageContext& ctx);
  void Select(Context& ui, WheelSelection selection);
  void Advanced(Context& ui, PageContext& ctx);
  void Copy(Context& ui, PageContext& ctx);
  void Paste(Context& ui, PageContext& ctx, bool confirmed = false);
  void Duplicate(Context& ui, PageContext& ctx);
  void AddWheel(Context& ui, PageContext& ctx, size_t index);
  QuickChatSlot* EnsureSector(PageContext& ctx, size_t sector);
  void Prepare(PageContext& ctx, Id text = 0, const Profile* destination = nullptr);
  void Changed(PageContext& ctx, Id text = 0);
  bool HistoryControls(Context& ui, Rect& bar, PageContext& ctx);
  bool TextField(Context& ui, PageContext& ctx, Id id, Rect box, std::wstring& text,
                 const TextBoxOpts& opts);

  std::wstring profileId_;
  uint64_t revision_ = 0;
  WheelSelection selection_;
  WheelHistory history_;
  Id textGroup_ = 0;
  WheelEditorState drag_;
  QuickChatSlot clipboard_;
  MessagePreview preview_;
  uint32_t open_ = 0;
  uint32_t editing_ = 0;
  float editorHeight_ = 0;
  int targetMoveProfile_ = 0;
  int targetMoveWheel_ = 0;
  std::wstring filter_;
  bool listView_ = false;
  Menu menu_ = Menu::None;
  Rect menuAnchor_;
  Modal modal_ = Modal::None;
  size_t ruleIndex_ = 0;
  size_t ruleVersion_ = 0;
  std::wstring wheelNameBuffer_;
  std::wstring wheelModalError_;
  std::vector<std::wstring> wheelNames_;
  std::vector<std::wstring> templates_;
  int copyTargetProfile_ = 0;
  int templateChoice_ = 0;
};

class ProfilesPage {
 public:
  bool modalOpen() const { return modal_ != Modal::None; }
  void Draw(Context& ui, const Rect& body, PageContext& ctx);

 private:
  enum class Modal { None, Create, Rename, Delete, Import, Export, ResetControls };
  Modal        modal_ = Modal::None;
  std::wstring nameBuffer_;
  std::wstring targetId_;
  std::wstring error_;
  std::wstring path_;
  // Which profile's radial overrides are expanded. View state only.
  std::wstring radialEditId_;
  bool favoritesOnly_ = false;
  Profile deleted_;
  size_t deletedIndex_ = 0;
  bool deletedFavorite_ = false;
  bool deletedActive_ = false;
  uint64_t deletionRevision_ = 0;
  std::vector<int64_t> deletedPacks_;
};


class AccountPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
  uint64_t view() const { return static_cast<uint64_t>(mode_); }

 private:
  enum class Mode { SignIn, SignUp, ForgotPassword };
  Mode mode_ = Mode::SignIn;
  std::wstring email_;
  std::wstring username_;
  std::wstring password_;
  std::wstring confirmPassword_;
  std::wstring localError_;
  uint64_t lastRevision_ = 0;
  bool showSignInOverPending_ = false;
};

void DrawHotkeyControl(Context& ui, Rect control, PageContext& ctx, Id id, Hotkey& key);
void DrawWheelControl(Context& ui, Rect control, PageContext& ctx, Id id, uint32_t& buttons);

class SettingsPage {
 public:
  void FocusSearch(Context& ui);
  void OpenControls(Context& ui);
  void OpenTroubleshooting(Context& ui);
  void OpenUpdates(Context& ui);
  bool modalOpen() const;
  void Draw(Context& ui, const Rect& body, PageContext& ctx);

 private:
  void Show(Context& ui, int section, std::wstring_view query = {});
  std::wstring query_;
  float contentHeight_ = 0;
  int section_ = 0;
  int resetSection_ = -1;
};

class CalibrationPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
  bool DrawTabs(Context& ui, Rect& area, PageContext& ctx, bool mapping);
  void OpenTab(ControllerTab tab);
  void OnLeave();
  bool NeedsAnimation() const { return true; }  // Live inputs on every tab.
  bool modalOpen() const { return dialog_ != Dialog::None; }

 private:
  enum class Dialog { None, Gallery, Save, Duplicate, Rename, Remove, Artwork, RemoveArtwork };
  struct Change {
    ControllerSkin skin;
    SkinPart part;
  };
  struct History {
    std::vector<Change> undo, redo;
    ControllerSkin last;
    bool dragging = false;
  };
  void DrawSkins(Context& ui, Rect area, PageContext& ctx);
  void DrawSkinDialog(Context& ui, PageContext& ctx);
  void DrawGallery(Context& ui, PageContext& ctx);
  void DrawCalibration(Context& ui, Rect area, PageContext& ctx, const ControllerDiagnostics& diag);
  void ApplySkin(PageContext& ctx, const ControllerSkin& next, bool dragging = false);
  void CloseDialog(Context& ui);
  ControllerTab tab_ = ControllerTab::Appearance;
  Dialog dialog_ = Dialog::None;
  History history_[2];
  SkinPart part_ = SkinPart::Shell;
  bool colorValues_ = false;
  std::wstring skinHex_, channels_[3], skinName_;
  size_t savedIndex_ = 0;
  std::vector<ControllerArt> thumbnails_;
  DeadzoneCalibrator calibrator_;
  GamepadDeviceId calibrationDevice_ = kNoDevice;
  RadialStick calibrationStick_ = RadialStick::Right;
  bool applied_ = false;
};

class MappingPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx, CalibrationPage& controller);

 private:
  size_t selected_ = 0;
  uint32_t previous_ = 0;
};

class TestPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
  // The setup wizard supplies a controller selection. Only callers decide what a click does.
  static uint32_t DrawWheel(Context& ui, const Rect& box, const QuickChatWheel& wheel,
                            Id widgetId, int selected = -1, bool editing = false);
  static const QuickChatWheel& PickWheel(Context& ui, Rect bar, const Profile& profile,
                                         size_t& index, Id widgetId);

 private:
  bool advanced_ = false;
  bool list_ = false;
  size_t wheel_ = 0;
  std::wstring profileId_;
};

#ifdef BINDLY_FLIPKIT
// Flipkit mechanics trainer. Private builds only.
class MechanicsPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx, mechanics::Trainer& trainer);
  bool modalOpen() const { return modal_ != Modal::None; }
  void OnLeave();

 private:
  enum class Modal { None, Arm, Reset, RestoreBinds, Capture, Import };
  void DrawHeader(Context& ui, Rect& area, PageContext& ctx, mechanics::Trainer& trainer);
  void DrawEditor(Context& ui, Rect area, PageContext& ctx, mechanics::Trainer& trainer);
  void DrawMoveList(Context& ui, Rect area, PageContext& ctx, mechanics::Trainer& trainer);
  void DrawTimeline(Context& ui, Rect area, const Rect& view, const mechanics::Move& move, int previewAt);
  void DrawSteps(Context& ui, Rect area, PageContext& ctx, mechanics::Trainer& trainer);
  void DrawInspector(Context& ui, Rect area, PageContext& ctx, mechanics::Trainer& trainer);
  void DrawBinds(Context& ui, Rect area, mechanics::Trainer& trainer);
  void DrawSetup(Context& ui, Rect area, PageContext& ctx, mechanics::Trainer& trainer);
  void DrawModal(Context& ui, const Rect& body, PageContext& ctx, mechanics::Trainer& trainer);
  void PollCapture(Context& ui, const Rect& box, PageContext& ctx, mechanics::Trainer& trainer);
  void Assign(const Hotkey& key, PageContext& ctx, mechanics::Trainer& trainer);
  void OpenModal(Context& ui, Modal modal);
  void OpenCapture(Context& ui, int listen, mechanics::Trainer& trainer);
  void Pick(size_t index);
  void SetDuration(int ms, PageContext& ctx, mechanics::Trainer& trainer);

  int tab_ = 0;
  size_t index_ = 0;
  int side_ = 0;
  int selected_ = 0;
  bool previewing_ = false;
  uint64_t previewStart_ = 0;
  Modal modal_ = Modal::None;
  int listen_ = -1;  // -1 = the selected move's trigger, else a game bind
  std::array<bool, 256> heldAtOpen_{};
  uint32_t padAtOpen_ = 0;
  std::wstring warning_;
  std::wstring importPath_;
};
#endif

class AboutPage {
 public:
  bool modalOpen() const { return !pendingImport_.empty(); }
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
  static void DrawUpdateRow(Context& ui, Rect area, PageContext& ctx, const net::UpdateInfo& update);

 private:
  std::wstring pendingImport_;
};

}  // namespace chatter::ui
