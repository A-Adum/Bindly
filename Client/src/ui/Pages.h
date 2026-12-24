// Chatter - navigation pages plus the test bench.
//
// Every page is a plain object that keeps only its own view state (selection, scroll,
// which modal is open). Model data always comes from ConfigManager, so there is no
// duplicated state to keep in sync.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ui/Host.h"
#include "ui/Ui.h"
#include "ui/WheelEditor.h"
#include "input/ControllerCalibration.h"

namespace chatter::ui {

class DashboardPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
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
  enum class Modal { None, Create, Rename, Delete, Import, Export };
  Modal        modal_ = Modal::None;
  std::wstring nameBuffer_;
  std::wstring targetId_;
  std::wstring error_;
  std::wstring path_;
  // Which profile's radial overrides are expanded. View state only.
  std::wstring radialEditId_;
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
  void DrawSearch(Context& ui, Rect bar);
  bool modalOpen() const { return confirmReset_; }
  void Draw(Context& ui, const Rect& body, PageContext& ctx);

 private:
  std::wstring query_;
  float contentHeight_ = 0;
  bool confirmReset_ = false;
  bool showAdvancedTiming_ = false;
  bool showRadialAdvanced_ = false;
};

// Live controller monitor, overlay placement and optional deadzone calibration.
class CalibrationPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
  // True while the page needs a repaint timer (live values / running calibration).
  bool NeedsAnimation() const { return live_; }

 private:
  void DrawSkins(Context& ui, Rect area, PageContext& ctx);
  size_t skinPart_ = 0;
  std::wstring skinHex_;
  DeadzoneCalibrator calibrator_;
  bool               live_ = true;      // sample the controller every repaint
  bool               applied_ = false;  // recommendation accepted, show confirmation
  bool               useLeftStickView_ = false;
};

class MappingPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);

 private:
  size_t selected_ = 0;
  uint32_t previous_ = 0;
};

class TestPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
};

class AboutPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
};

}  // namespace chatter::ui
