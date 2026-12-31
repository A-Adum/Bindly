// Chatter - interface the pages use to talk back to the shell, plus the page context.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "config/ConfigManager.h"
#include "config/Model.h"
#include "config/ProfileManager.h"
#include "chat/DirectInstall.h"
#include "chat/QuickChatManager.h"
#include "game/RocketLeagueWindow.h"
#include "game/OpponentContext.h"
#include "input/HotkeyManager.h"
#include "net/AuthManager.h"
#include "net/UpdateChecker.h"

namespace chatter::ui {

enum class PageId {
  Dashboard = 0, QuickChats, Profiles, Account, Settings, Calibration, TestMode, About, Mapping, Community,
#ifdef BINDLY_FLIPKIT
  Mechanics,
#endif
  Count
};

enum class ControllerTab { Appearance, Overlay, Buttons, Calibration, Diagnostics };
enum class ToastKind { Info, Success, Warning, Error };
enum class FileKind { Json, SkinPng, FlipkitSettings };
class ControllerTextures;

class IAppHost {
 public:
  virtual ~IAppHost() = default;

  virtual void   NavigateTo(PageId page) = 0;
  virtual void   OpenController(ControllerTab tab) = 0;
  virtual void   OpenControls() = 0;
  virtual PageId currentPage() const = 0;
  // Navigate to Quick Chats and open the editor for this slot.
  virtual void   EditSlot(uint32_t slotId) = 0;

  virtual void Toast(std::wstring text, ToastKind kind = ToastKind::Info) = 0;
  virtual void RequestRepaint() = 0;

  // Marks the configuration dirty (debounced atomic save). `rebindHotkeys` also
  // re-registers the global hotkey set.
  virtual void ConfigChanged(bool rebindHotkeys = false) = 0;
  // Save visual changes without interrupting chat or re-registering hotkeys.
  virtual void AppearanceChanged() = 0;

  // "Set Bind": grabs the next key/mouse combination. The callback runs on the UI thread
  // with captured=false when the user cancelled or the capture timed out.
  virtual void BeginBindCapture(std::function<void(bool captured, Hotkey key)> done) = 0;
  virtual bool capturingBind() const = 0;
  virtual void BeginControllerEditor(std::function<void(bool, Hotkey)> done, Hotkey initial = {}) = 0;
  void EditRadialBinding(Settings& settings) {
    BeginControllerEditor([this, &settings](bool accepted, Hotkey key) {
      if (accepted && !(key == settings.radialHotkey)) {
        settings.radialHotkey = key;
        ConfigChanged(true);
      }
    }, settings.radialHotkey);
  }
  virtual bool controllerEditorOpen() const = 0;
  // Opens setup, or only its last step: the real send check.
  virtual void ShowOnboarding(bool sendCheck = false) = 0;
  virtual void CopyToClipboard(const std::wstring& text) = 0;
  virtual void PreviewRadialMenu() = 0;
  virtual bool placingControllerOverlay() const = 0;
  virtual void ToggleControllerPlacement() = 0;
  // Common file dialog. Returns false when the user cancelled.
  virtual bool PickFile(bool save, const wchar_t* title, const std::wstring& suggestedName,
                        std::wstring* out, FileKind kind = FileKind::Json) = 0;
  virtual ControllerTextures& controllerTextures() = 0;
  virtual void BrowseCommunity(bool skins) = 0;

  virtual void SetUsageConsent(bool enabled) = 0;
  virtual void ApplyStartWithWindows(bool enabled) = 0;
  virtual bool startWithWindowsActive() const = 0;
};

struct PageContext {
  ConfigManager&      config;
  ProfileManager&     profiles;
  QuickChatManager&   chat;
  HotkeyManager&      hotkeys;
  RocketLeagueWindow& game;
  game::OpponentContext& opponents;
  IAppHost&           host;
  net::UpdateChecker& updates;
  net::AuthManager&    auth;
  direct::Installer&   directChat;
};

}  // namespace chatter::ui
