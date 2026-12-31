// Bindly - Flipkit mechanics trainer: the armed worker. Private builds only (BINDLY_FLIPKIT).
//
// While armed, the worker watches the assigned triggers, but only after the foreground
// window is RocketLeague.exe and the guard accepts the session (Free Play or an online
// session). One trigger press plays one sequence. Every outside effect goes through
// RuntimeEnv, so the whole event loop runs in tests with a fake clock, window, log and
// devices.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "mechanics/Mechanics.h"
#include "mechanics/Playback.h"

namespace chatter::mechanics {

struct RunInfo {
  std::wstring state = L"Playback off";
  std::wstring last = L"Choose a mechanic, then check Game binds.";
  bool ready = false;  // armed and the last check found an allowed session
  bool armed = false;
};

class RuntimeEnv {
 public:
  virtual ~RuntimeEnv() = default;
  using Window = void*;
  virtual Window Foreground() = 0;
  // Pid when the window belongs to RocketLeague.exe and is not minimized, else 0.
  virtual unsigned long GameProcess(Window window) = 0;
  virtual unsigned long WindowProcess(Window window) = 0;
  virtual bool KeyDown(int vk) = 0;
  virtual uint32_t PadButtons() = 0;  // Pad::* of Bindly's active controller
  // True once per RoundStarted of the live online match.
  virtual bool TakeKickoff() = 0;
  // Ctrl, Alt, Windows or Esc is held, or Bindly is typing a quick chat.
  virtual bool Blocked() = 0;
  virtual bool GuardCheck(unsigned long pid) = 0;
  virtual std::wstring GuardStatus() = 0;
  virtual PlaybackResult Play(const std::vector<InputStep>& steps, const std::function<bool()>& allowed) = 0;
  virtual uint64_t NowMs() = 0;
  virtual void SleepMs(int ms) = 0;
  // True: wait for Arm() on a condition variable. Tests return false and step a fake clock.
  virtual bool BlockWhileIdle() = 0;
  virtual void Note(const std::wstring& line) = 0;
};

// Rising edges of trigger bits, ignoring anything already held when tracking (re)starts.
struct Edge {
  bool validPrevious = false;
  uint64_t previous = 0;
  uint64_t Read(uint64_t bits, bool eligible) {
    const uint64_t rises = eligible && validPrevious ? (bits & ~previous) : 0;
    previous = bits;
    validPrevious = eligible;
    return rises;
  }
};

class Runtime {
 public:
  explicit Runtime(RuntimeEnv& env) : env_(env) {}
  Runtime(const Runtime&) = delete;
  Runtime& operator=(const Runtime&) = delete;

  // `config` must pass Validate(); anything else is refused.
  bool Arm(const MechanicsConfig& config);
  void Stop(std::wstring why = L"Playback stopped.");
  // Cancels the move in progress without disarming.
  void Cancel(std::wstring why = L"Playback stopped.");
  void Shutdown();
  RunInfo Status() const;
  bool armed() const;
  bool playing() const { return playing_.load(std::memory_order_relaxed); }
  // The worker loop. Returns after Shutdown().
  void Run();

 private:
  void Report(std::wstring state, bool ready = false, std::wstring last = {});

  RuntimeEnv& env_;
  std::atomic<bool> quit_{false};
  std::atomic<bool> playing_{false};
  std::atomic<bool> cancel_{false};
  mutable std::mutex lock_;
  std::condition_variable wake_;
  RunInfo info_;
  std::shared_ptr<const MechanicsConfig> profile_;
};

}  // namespace chatter::mechanics
