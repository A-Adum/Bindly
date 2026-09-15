// Chatter - message execution.
//
// One worker thread, one message at a time. Every gate is evaluated on the UI thread in
// Trigger() (master switch, slot state, cooldowns, busy/queue policy), then an immutable
// job carrying its own copy of the relevant settings is handed to the worker, so the
// worker never reads live configuration.
//
// Nothing here can send a message without an explicit user activation: there is no timer,
// no schedule, no game-event trigger. Trigger() is only ever called from the radial menu
// the user opened, or from a Test-mode Simulate button the user clicked.
#pragma once

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "app/Messages.h"
#include "config/ConfigManager.h"
#include "config/Model.h"
#include "config/ProfileManager.h"
#include "game/RocketLeagueWindow.h"
#include "input/InputSender.h"

namespace chatter {

// Quick chats are radial-only in production. Ui exists solely for Test mode simulation.
enum class TriggerSource { Radial, Ui };

enum class ExecPhase { Idle, OpeningChat, Typing, WaitingBeforeSend, Sending, Complete, Cancelled, Cooldown };

enum class ActivityKind { Sent, Cancelled, Blocked, Aborted, Simulated };

struct SessionActivity {
  std::wstring time;        // "14:23:05"
  std::wstring slotName;    // "Nice shot!"
  std::wstring profileName; // "Ranked"
  std::wstring channel;     // "Team"
  std::wstring status;      // "Sent" / "Cancelled" / "Blocked" / "Aborted"
  std::wstring source;      // "Hotkey" / "Controller" / "Radial" / "Test"
  ActivityKind kind = ActivityKind::Sent;
};
// Why an activation did not produce a message. Surfaced in the UI and the log.
enum class BlockReason {
  None,
  MasterDisabled,
  SlotDisabled,
  EmptyMessage,
  Busy,
  QueueFull,
  GlobalCooldown,
  SlotCooldown,
  GameNotRunning,
  GameNotForeground,
};

const wchar_t* BlockReasonText(BlockReason r);

struct TriggerResult {
  bool        accepted = false;
  BlockReason reason = BlockReason::None;
  int         cooldownRemainingMs = 0;
};

struct ExecStatus {
  ExecPhase    phase = ExecPhase::Idle;
  uint32_t     slotId = 0;
  std::wstring slotName;
  ChatChannel  channel = ChatChannel::All;
  int          typedChars = 0;
  int          totalChars = 0;
  int          globalCooldownRemainingMs = 0;
  int          globalCooldownTotalMs = 0;
  int          queueDepth = 0;
  bool         busy = false;
};

struct TestSnapshot {
  bool                      active = false;
  bool                      aborted = false;
  std::wstring              header;  // "Team Chat (Y) - Nice Shot"
  std::wstring              text;    // characters "typed" so far
  std::vector<std::wstring> notes;   // newest last, bounded
};

class QuickChatManager {
 public:
  QuickChatManager(ConfigManager& config, ProfileManager& profiles, RocketLeagueWindow& game);
  ~QuickChatManager();

  void Start(HWND uiWindow);
  // Aborts any in-flight message, releases modifiers, joins the worker. Safe to call twice.
  void Stop();

  // The only entry point that can produce keyboard output.
  TriggerResult Trigger(uint32_t slotId, TriggerSource source);
  // Cancellation clears queued activations. No further printable/Enter/Escape input;
  // the user closes any partially opened game chat manually.
  void CancelCurrent(bool userRequested);
  void ClearCooldowns();

  void SetTestMode(bool enabled);
  bool testMode() const { return testMode_.load(std::memory_order_relaxed); }

  ExecStatus   Status() const;
  TestSnapshot TestState() const;
  void         ClearTest();

  // True while the UI needs an animation timer (typing progress / cooldown ring).
  bool NeedsAnimation() const;

  uint64_t sentCount() const { return sentCount_.load(std::memory_order_relaxed); }
  uint64_t abortedCount() const { return abortedCount_.load(std::memory_order_relaxed); }
  uint64_t testSentCount() const { return testSentCount_.load(std::memory_order_relaxed); }
  uint64_t testAbortedCount() const { return testAbortedCount_.load(std::memory_order_relaxed); }
  std::vector<SessionActivity> GetActivityHistory() const;
  const std::wstring& lastBlockText() const { return lastBlockText_; }

 private:
  struct Job {
    uint32_t     slotId = 0;
    std::wstring slotName;
    std::wstring message;
    ChatChannel  channel = ChatChannel::All;
    Hotkey       chatKey;
    Settings     settings;
    bool         test = false;
    TriggerSource source = TriggerSource::Radial;
    std::wstring cooldownKey;
    HWND target = nullptr;
    uint64_t generation = 0;
  };

  // Chooses which message variant to send for this slot. Avoids repeating the previous
  // pick when the slot offers an alternative, so repeated use does not look scripted.
  // UI thread only, like Trigger().
  size_t PickVariant(uint32_t slotId, const std::vector<size_t>& candidates);

  void WorkerMain();
  void Execute(const Job& job);
  void Finish(const Job& job, bool success, const wchar_t* reason);
  bool WaitOrAbort(int ms, const Job& job);      // false -> abort requested / focus lost
  bool StillSafe(const Job& job, const wchar_t** why);
  void Notify(ChatterEvent tag, uint32_t slotId);
  void SetPhase(ExecPhase phase);
  static void CALLBACK ForegroundEvent(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

  ConfigManager&      config_;
  ProfileManager&     profiles_;
  RocketLeagueWindow& game_;
  InputSender         sender_;

  HWND                    uiWindow_ = nullptr;
  std::thread             worker_;
  mutable std::mutex      mutex_;
  std::condition_variable cv_;
  std::deque<Job>         queue_;
  bool                    running_ = false;
  std::atomic<bool>       stopping_{false};
  std::atomic<bool>       abort_{false};
  std::atomic<bool>       testMode_{false};

  // status (guarded by mutex_)
  ExecPhase    phase_ = ExecPhase::Idle;
  uint32_t     currentSlot_ = 0;
  std::wstring currentName_;
  ChatChannel  currentChannel_ = ChatChannel::All;
  int          typed_ = 0;
  int          total_ = 0;
  uint64_t     globalCooldownUntil_ = 0;
  int          globalCooldownTotal_ = 0;
  std::unordered_map<std::wstring, uint64_t> slotCooldownUntil_;
  std::unordered_map<uint32_t, size_t>       lastVariant_;
  TestSnapshot test_;
  std::wstring lastBlockText_;
  std::atomic<uint64_t> sentCount_{0};
  std::atomic<uint64_t> abortedCount_{0};
  std::atomic<uint64_t> testSentCount_{0};
  std::atomic<uint64_t> testAbortedCount_{0};
  std::deque<SessionActivity> activityHistory_;
  HWINEVENTHOOK foregroundHook_ = nullptr;
  std::atomic<HWND> target_{nullptr};
  std::atomic<bool> focusLost_{false};
  uint64_t generation_ = 0; // guarded by mutex_
};

}  // namespace chatter
