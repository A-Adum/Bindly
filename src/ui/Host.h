// Chatter - interface the pages use to talk back to the shell, plus the page context.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "config/ConfigManager.h"
#include "config/Model.h"
#include "config/ProfileManager.h"
#include "chat/QuickChatManager.h"
#include "game/RocketLeagueWindow.h"
#include "input/HotkeyManager.h"

namespace chatter::ui {

enum class PageId { Dashboard = 0, QuickChats, Profiles, Settings, TestMode, About, Count };

enum class ToastKind { Info, Success, Warning, Error };

class IAppHost {
 public:
  virtual ~IAppHost() = default;

  virtual void   NavigateTo(PageId page) = 0;
  virtual PageId currentPage() const = 0;
  // Navigate to Quick Chats and open the editor for this slot.
  virtual void   EditSlot(uint32_t slotId) = 0;

  virtual void Toast(std::wstring text, ToastKind kind = ToastKind::Info) = 0;
  virtual void RequestRepaint() = 0;

  // Marks the configuration dirty (debounced atomic save). `rebindHotkeys` also
  // re-registers the global hotkey set.
  virtual void ConfigChanged(bool rebindHotkeys = false) = 0;

  // "Set Bind": grabs the next key/mouse combination. The callback runs on the UI thread
  // with captured=false when the user cancelled or the capture timed out.
  virtual void BeginBindCapture(std::function<void(bool captured, Hotkey key)> done) = 0;
  virtual bool capturingBind() const = 0;

  // Common file dialog. Returns false when the user cancelled.
  virtual bool PickFile(bool save, const wchar_t* title, const std::wstring& suggestedName,
                        std::wstring* out) = 0;

  virtual void ApplyStartWithWindows(bool enabled) = 0;
  virtual bool startWithWindowsActive() const = 0;
};

struct PageContext {
  ConfigManager&      config;
  ProfileManager&     profiles;
  QuickChatManager&   chat;
  HotkeyManager&      hotkeys;
  RocketLeagueWindow& game;
  IAppHost&           host;
};

}  // namespace chatter::ui
