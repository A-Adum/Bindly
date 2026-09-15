// Chatter - the five navigation pages plus the test bench.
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

namespace chatter::ui {

class DashboardPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
};

class QuickChatsPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);
  void OpenEditor(uint32_t slotId);

 private:
  void DrawEditor(Context& ui, const Rect& body, PageContext& ctx);

  uint32_t     editing_ = 0;         // slot id, 0 = list view
  uint32_t     confirmDelete_ = 0;
  std::wstring filter_;
  std::wstring editingProfile_;
  int          targetMoveProfile_ = 0;
  int          targetMoveWheel_ = 0;
};

class ProfilesPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);

 private:
  enum class Modal { None, Create, Rename, Delete, Import, Export };
  Modal        modal_ = Modal::None;
  std::wstring nameBuffer_;
  std::wstring targetId_;
  std::wstring error_;
  std::wstring path_;
};

class SettingsPage {
 public:
  void Draw(Context& ui, const Rect& body, PageContext& ctx);

 private:
  bool confirmReset_ = false;
  bool showAdvancedTiming_ = false;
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
