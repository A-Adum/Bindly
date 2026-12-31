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
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "app/Messages.h"
#include "config/ConfigManager.h"
#include "chat/VariantSelector.h"
#include "chat/SmartChatRules.h"
#include "game/OpponentContext.h"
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
  DynamicTargetUnavailable,
  PreviewChanged,
};

const wchar_t* BlockReasonText(BlockReason r);

struct TriggerResult {
  bool        accepted = false;
  BlockReason reason = BlockReason::None;
  int         cooldownRemainingMs = 0;
};

// What a send would produce right now. The radial shows this verbatim, which is only
// honest if the same variant is the one that actually goes out - hence the lock below.
struct MessagePreview {
  bool         valid = false;
  std::wstring text;
  // Shown in the radial footer when a dynamic slot has no sendable variants.
  std::wstring unavailableReason;
  size_t       variantIndex = 0;
  size_t       variantCount = 0;  // sendable variants, not raw list size
};

struct CooldownInfo {
  int remainingMs = 0;
  int totalMs = 0;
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

// Outcome of the latest live attempt. `sent` means Windows accepted the input; only the
// player can tell whether the game showed it.
struct SendReport {
  uint64_t     id = 0;  // grows with every attempt
  bool         sent = false;
  std::wstring message;
  ChatChannel  channel = ChatChannel::All;
  unsigned     unicode = 0;  // characters without a key on this layout; the game may drop them
  std::wstring reason;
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
  QuickChatManager(ConfigManager& config, ProfileManager& profiles, RocketLeagueWindow& game,
                   game::OpponentContext& opponents);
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

  // Resolves and *locks* the variant a send would use for this slot, so the overlay can
  // show the exact outgoing text. Repeated calls return the same variant until the lock
  // is released, which is what stops the preview rerolling every frame. Trigger()
  // consumes the lock, so the previewed line is the line that gets typed.
  // UI thread only, like Trigger().
  MessagePreview PreviewSlot(uint32_t slotId);
  // The user moved off this sector: the next entry resolves a fresh variant.
  void ReleasePreview(uint32_t slotId);
  void ReleaseAllPreviews();

  CooldownInfo SlotCooldown(uint32_t slotId) const;
  CooldownInfo GlobalCooldown() const;
  uint64_t sentCount() const { return sentCount_.load(std::memory_order_relaxed); }
  uint64_t abortedCount() const { return abortedCount_.load(std::memory_order_relaxed); }
  uint64_t testSentCount() const { return testSentCount_.load(std::memory_order_relaxed); }
  uint64_t testAbortedCount() const { return testAbortedCount_.load(std::memory_order_relaxed); }
  std::vector<SessionActivity> GetActivityHistory() const;
  SendReport LastSend() const;
  const std::wstring& lastBlockText() const { return lastBlockText_; }

 private:
  struct Job {
    uint64_t     id = 0;
    std::wstring profileName;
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

  // Build one immutable pool from a single roster snapshot, so rule selection and
  // every placeholder use exactly the same opponent, rank, and playlist data.
  struct ResolvedMessage {
    size_t index = 0;
    std::wstring source;
    std::wstring text;
  };
  struct ResolvedPool {
    size_t ruleIndex = kFallbackSmartRule;
    std::wstring matchGuid;
    std::wstring opponentKey;
    std::wstring unavailableReason;
    bool dynamic = false;
    std::vector<ResolvedMessage> candidates;
  };
  ResolvedPool BuildPool(const QuickChatSlot& slot, const Settings& settings) const;
  const ResolvedMessage* LockedCandidate(uint32_t slotId, const ResolvedPool& pool) const;
  // Chooses which message variant to send for this slot, honouring the configured
  // variant mode. UI thread only, like Trigger().
  size_t PickVariant(uint32_t slotId, const std::vector<size_t>& candidates);
  // Cooldown bucket key. Slot ids are unique per profile, so the profile id is part of it.
  std::wstring CooldownKey(uint32_t slotId) const;

  void WorkerMain();
  void Execute(const Job& job);
  struct DispatchTrace;
  void Dispatch(const Job& job, DispatchTrace& trace);
#ifdef BINDLY_FLIPKIT
  bool SendDirect(const Job& job, DispatchTrace& trace);
#endif
  void Finish(const Job& job, const DispatchTrace& trace);
  void DropQueuedJobs();  // mutex_ held; these never reached dispatch
  bool WaitOrAbort(int ms, const Job& job, int pollMs = 8);
  bool WaitForStableFocus(int ms, const Job& job);
  bool StillSafe(const Job& job, const wchar_t** why);
  void Notify(ChatterEvent tag, uint32_t slotId);
  void SetPhase(ExecPhase phase);
  static void CALLBACK ForegroundEvent(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

  ConfigManager&      config_;
  ProfileManager&     profiles_;
  RocketLeagueWindow& game_;
  game::OpponentContext& opponents_;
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
  // Variant selection state and the radial's preview lock are UI-thread only, exactly
  // like Trigger(): no worker ever reads them.
  VariantSelector variants_;
  struct PreviewLock {
    size_t variantIndex = kNoPreviousVariant;
    size_t ruleIndex = kFallbackSmartRule;
    std::wstring sourceTemplate;
    std::wstring resolvedText;
    std::wstring matchGuid;
    std::wstring opponentKey;
  };
  std::unordered_map<uint32_t, PreviewLock> previewLock_;
  // Random-target draws, per slot. `current` lives until the preview is released or the
  // message is sent, so both name the same opponent; `previous` avoids an immediate repeat.
  // BuildPool draws lazily, hence mutable; UI thread only like the preview lock.
  struct RandomTarget {
    std::wstring current;
    std::wstring previous;
  };
  mutable std::unordered_map<uint32_t, RandomTarget> randomTarget_;
  void EndRandomTarget(uint32_t slotId);
  TestSnapshot test_;
  std::wstring lastBlockText_;
  std::atomic<uint64_t> sentCount_{0};
  std::atomic<uint64_t> abortedCount_{0};
  std::atomic<uint64_t> testSentCount_{0};
  std::atomic<uint64_t> testAbortedCount_{0};
  std::deque<SessionActivity> activityHistory_;
  SendReport lastSend_;  // guarded by mutex_
  HWINEVENTHOOK foregroundHook_ = nullptr;
  std::atomic<HWND> target_{nullptr};
  std::atomic<bool> focusLost_{false};
  uint64_t generation_ = 0; // guarded by mutex_
  uint64_t nextJobId_ = 1;
};

}  // namespace chatter
