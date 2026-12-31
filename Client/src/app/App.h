// Chatter - top level wiring and the message loop.
#pragma once

#include <windows.h>

#include <memory>
#include <string>

#include "chat/DirectInstall.h"
#include "chat/QuickChatManager.h"
#include "config/ConfigManager.h"
#include "config/ProfileManager.h"
#include "game/RocketLeagueWindow.h"
#include "game/OpponentContext.h"
#include "input/HotkeyManager.h"
#ifdef BINDLY_FLIPKIT
#include "mechanics/Trainer.h"
#endif
#include "net/AuthManager.h"
#include "net/UpdateChecker.h"
#include "ui/Host.h"

namespace chatter::ui {
class MainWindow;
class RadialWindow;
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
  game::OpponentContext& opponents() { return opponents_; }
  ui::MainWindow&     window() { return *window_; }
  ui::RadialWindow*   radialWindow() { return radialWindow_.get(); }
  net::UpdateChecker& updateChecker() { return updateChecker_; }
  net::AuthManager& auth() { return auth_; }
  ui::PageContext     pageContext();
  // Re-registers every global hotkey from the active profile + the cancel hotkey.
  // Conflicting binds are skipped and reported so the UI can demand a fix.
  void RebindHotkeys();
  void SetMasterEnabled(bool enabled);
  void RequestQuit();
  // Swaps in the verified download and restarts. Does nothing yet while a chat is in progress.
  void FinishUpdate();
  void SwitchProfile(bool next);
  void OpenRadialMenu(bool preview = false);
  void CloseRadialMenu();
  const std::wstring& bindingIssue() const { return bindingIssue_; }
  // Auto-queue: armed by the Stats API's MatchEnded, then driven by kAutoQueueTimer on the
  // main window until it presses the requeue key once or gives up.
  void OnMatchEnded();
  void TickAutoQueue();
  // Asks once, while the main window is open, whether Bindly may patch the game for instant chat.
  void OfferDirectChat();
#ifdef BINDLY_FLIPKIT
  mechanics::Trainer& mechanics() { return mechanics_; }
#endif

  inline static constexpr wchar_t kAppName[] = L"Bindly";
  inline static constexpr wchar_t kWindowClass[] = L"Chatter.MainWindow";
  inline static constexpr UINT_PTR kAutoQueueTimer = 0xA0;

 private:
  void OnHotkey(HotkeyKind kind);
  void StopAutoQueue(const wchar_t* outcome);

  struct AutoQueueRun {
    bool armed = false;
    std::wstring matchGuid;
    uint64_t endedAtMs = 0;
    bool padDown = false;  // requeue controller button held on the previous tick
    bool keyDown = false;  // requeue key held on the previous tick
    int lastReason = -1;
  };
  AutoQueueRun autoQueue_;

  ConfigManager                       config_;
  ProfileManager                      profiles_{config_};
  RocketLeagueWindow                  game_;
  game::OpponentContext                opponents_;
  QuickChatManager                    chat_{config_, profiles_, game_, opponents_};
  HotkeyManager                       hotkeys_;
  std::unique_ptr<ui::MainWindow>     window_;
  std::unique_ptr<ui::RadialWindow>   radialWindow_;
  net::UpdateChecker                  updateChecker_;
  net::AuthManager                    auth_;
  direct::Installer                   directChat_;
  bool                                directChatOffered_ = false;
  HANDLE                              singleInstanceMutex_ = nullptr;
  bool                                quitting_ = false;
  std::wstring                        bindingIssue_;
  bool                                hotkeysReady_ = false;
#ifdef BINDLY_FLIPKIT
  mechanics::Trainer::Hooks MechanicsHooks();
  // Last member: its worker reads hotkeys_, chat_ and radialWindow_, so it must stop first.
  mechanics::Trainer                  mechanics_{MechanicsHooks()};
#endif
};

}  // namespace chatter
