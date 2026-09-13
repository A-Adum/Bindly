// Chatter - top level wiring and the message loop.
#pragma once

#include <windows.h>

#include <memory>
#include <string>

#include "chat/QuickChatManager.h"
#include "config/ConfigManager.h"
#include "config/ProfileManager.h"
#include "game/RocketLeagueWindow.h"
#include "input/HotkeyManager.h"
#include "ui/Host.h"

namespace chatter::ui {
class MainWindow;
}

namespace chatter {

class App {
 public:
  App();
  ~App();

  // Returns the process exit code. Handles single-instance activation.
  int Run(HINSTANCE instance, const std::wstring& commandLine);

  ConfigManager&      config() { return config_; }
  ProfileManager&     profiles() { return profiles_; }
  QuickChatManager&   chat() { return chat_; }
  HotkeyManager&      hotkeys() { return hotkeys_; }
  RocketLeagueWindow& game() { return game_; }
  ui::MainWindow&     window() { return *window_; }
  ui::PageContext     pageContext();

  // Re-registers every global hotkey from the active profile + the cancel hotkey.
  // Conflicting binds are skipped and reported so the UI can demand a fix.
  void RebindHotkeys();
  void SetMasterEnabled(bool enabled);
  void RequestQuit();
  const std::wstring& bindingIssue() const { return bindingIssue_; }

  inline static constexpr wchar_t kVersion[] = L"1.0.0";
  inline static constexpr wchar_t kAppName[] = L"Chatter";
  inline static constexpr wchar_t kWindowClass[] = L"Chatter.MainWindow";

 private:
  void OnHotkey(HotkeyKind kind, uint64_t token);

  ConfigManager                       config_;
  ProfileManager                      profiles_{config_};
  RocketLeagueWindow                  game_;
  QuickChatManager                    chat_{config_, profiles_, game_};
  HotkeyManager                       hotkeys_;
  std::unique_ptr<ui::MainWindow>     window_;
  HANDLE                              singleInstanceMutex_ = nullptr;
  bool                                quitting_ = false;
  std::wstring                        bindingIssue_;
  bool                                hotkeysReady_ = false;
};

}  // namespace chatter
