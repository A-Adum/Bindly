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
  bool modalOpen() const { return confirmDelete_ != 0 || wheelModal_ != WheelModal::None; }
  // Identifies the sub-view on screen, so switching between them animates.
  uint64_t view() const { return uint64_t{editing_} << 1 | (listView_ ? 1 : 0); }

 private:
  void DrawEditor(Context& ui, const Rect& body, PageContext& ctx);
  // The visual wheel: click a sector to edit it, drag to move or swap.
  void DrawWheel(Context& ui, const Rect& box, PageContext& ctx);

  enum class WheelModal { None, Rename, Delete, CopyToProfile, SaveTemplate, ImportTemplate };

  float        editorHeight_ = 0;
  uint32_t     editing_ = 0;         // slot id, 0 = list view
  uint32_t     confirmDelete_ = 0;
  std::wstring filter_;
  std::wstring editingProfile_;
  int          targetMoveProfile_ = 0;
  int          targetMoveWheel_ = 0;
  // Wheel editor view state. Which page is on screen is view state, not config: it must
  // not follow the user into the next session or across profiles.
  size_t           visibleWheel_ = 0;
  WheelEditorState drag_;
  int              hoverSector_ = kWheelNoSector;
  bool             listView_ = false;   // fall back to the flat list
  WheelModal       wheelModal_ = WheelModal::None;
  size_t           wheelModalTarget_ = kWheelNone;
  std::wstring     wheelNameBuffer_;
  std::wstring     wheelModalError_;
  int              copyTargetProfile_ = 0;
  int              templateChoice_ = 0;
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
