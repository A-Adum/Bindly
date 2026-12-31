// Bindly - installs, reapplies and removes direct chat's game patch, only after the player agreed.
#pragma once

#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "chat/DirectChat.h"

namespace chatter::direct {

enum class Choice { Unasked, Yes, No };

// Every outside effect, so the loop runs in tests without a game.
struct InstallEnv {
  // nullopt when Rocket League isn't running; its exe path otherwise, empty if unreadable.
  std::function<std::optional<std::wstring>()> runningGame;
  // Runs the patcher; `message` receives what it printed.
  std::function<bool(const std::wstring& arguments, std::wstring& message)> patcher;
  uint64_t pollMs = 3000;
  uint64_t retryMs = 60000;
  // A launcher may still be writing the file, so leave a fresh one alone this long.
  uint64_t settleMs = 30000;
};
InstallEnv WindowsInstallEnv(const std::wstring& dir);

class Installer {
 public:
  ~Installer() { Stop(); }
  void Start(std::wstring dir, HWND notify, InstallEnv env);
  // Waits for a patcher that already started, normally a few seconds.
  void Stop();
  // The player's answer. Turning it off goes back to typing at once and restores the game file later.
  void Choose(bool on);

  struct View {
    Choice choice = Choice::Unasked;
    State state = State::NotInstalled;
    std::wstring note;  // what is pending or went wrong
  };
  View Snapshot() const;

 private:
  void Run();
  bool Tick();  // true while something is pending
  void SaveLocked() const;
  void Publish(State state, std::wstring note);

  std::wstring dir_;
  HWND notify_ = nullptr;
  InstallEnv env_;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::thread thread_;
  bool stop_ = false;
  bool changed_ = false;
  bool ready_ = false;  // the first look at the disk is done
  View view_;
  std::wstring game_;
  // worker only, reset by Choose
  int failures_ = 0;
  uint64_t failedFile_ = 0;
  uint64_t retryAt_ = 0;
  std::wstring error_;
};

}  // namespace chatter::direct
