#include "chat/QuickChatManager.h"
#include "config/Serialize.h"
#include "core/Logger.h"
#include "core/StringUtil.h"
#include "input/KeyNames.h"
#include <algorithm>
#include <chrono>
#include <exception>
namespace chatter {
namespace {
QuickChatManager* foregroundOwner = nullptr; // installed/called/removed on UI thread
int Remaining(uint64_t end) {
  uint64_t now = GetTickCount64();
  return end > now ? static_cast<int>(std::min<uint64_t>(end - now, 60000)) : 0;
}
std::wstring CurrentTimeStr() {
  SYSTEMTIME st{};
  GetLocalTime(&st);
  wchar_t buf[32];
  swprintf_s(buf, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
  return buf;
}
}  // namespace
const wchar_t* BlockReasonText(BlockReason r) {
  switch (r) {
    case BlockReason::None: return L"Ready";
    case BlockReason::MasterDisabled: return L"Quick chats are disabled";
    case BlockReason::SlotDisabled: return L"This quick chat is disabled";
    case BlockReason::EmptyMessage: return L"Enter a valid, single-line Unicode message";
    case BlockReason::Busy: return L"A message is already being typed";
    case BlockReason::QueueFull: return L"The message queue is full";
    case BlockReason::GlobalCooldown: return L"Global cooldown prevented activation";
    case BlockReason::SlotCooldown: return L"Message cooldown prevented activation";
    case BlockReason::GameNotRunning: return L"Rocket League not detected; no input sent";
    case BlockReason::GameNotForeground: return L"Rocket League must be foreground; no input sent";
  }
  return L"Activation refused";
}
QuickChatManager::QuickChatManager(ConfigManager& c, ProfileManager& p, RocketLeagueWindow& g)
    : config_(c), profiles_(p), game_(g) {}
QuickChatManager::~QuickChatManager() { Stop(); }
void QuickChatManager::Start(HWND uiWindow) {
  if (worker_.joinable()) return;
  uiWindow_ = uiWindow; stopping_ = false; abort_ = false;
  foregroundOwner = this;
  // Public accessibility window event, delivered out of process; no game function hook.
  foregroundHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
      nullptr, ForegroundEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
  if (!foregroundHook_) LogWarn(L"game", L"Foreground event subscription unavailable; real sends disabled");
  worker_ = std::thread(&QuickChatManager::WorkerMain, this);
}
void QuickChatManager::Stop() {
  stopping_ = true; CancelCurrent(false); cv_.notify_all();
  if (worker_.joinable()) worker_.join();
  if (foregroundHook_) { UnhookWinEvent(foregroundHook_); foregroundHook_ = nullptr; }
  if (foregroundOwner == this) foregroundOwner = nullptr;
  uiWindow_ = nullptr;
}
void CALLBACK QuickChatManager::ForegroundEvent(HWINEVENTHOOK, DWORD, HWND w, LONG, LONG,
                                                DWORD, DWORD) {
  auto self = foregroundOwner;
  if (!self) return;
  HWND target = self->target_.load(std::memory_order_acquire);
  if (target && w != target) {
    self->focusLost_ = true;
    self->CancelCurrent(false);
  }
}
void QuickChatManager::Notify(ChatterEvent tag, uint32_t slot) {
  if (uiWindow_) PostMessageW(uiWindow_, WM_CHATTER_EVENT, static_cast<WPARAM>(tag), slot);
}
size_t QuickChatManager::PickVariant(uint32_t slotId, const std::vector<size_t>& candidates) {
  const auto previous = lastVariant_.find(slotId);
  const size_t last = previous == lastVariant_.end() ? kNoPreviousVariant : previous->second;
  const auto roll = static_cast<size_t>(RandomInt(0, static_cast<int>(candidates.size()) - 1));
  const size_t chosen = PickMessageVariant(candidates, last, roll);
  lastVariant_[slotId] = chosen;
  return chosen;
}
TriggerResult QuickChatManager::Trigger(uint32_t slotId, TriggerSource source) {
  auto block = [&](BlockReason reason, int ms = 0) {
    lastBlockText_ = BlockReasonText(reason);
    static uint32_t lastBlockSlot = 0;
    static BlockReason lastReason = BlockReason::None;
    static uint64_t lastLogMs = 0;
    uint64_t nowMs = GetTickCount64();
    if (lastBlockSlot != slotId || lastReason != reason || nowMs - lastLogMs > 1500) {
      LogInfo(L"chat", L"Slot %u: %ls", slotId, lastBlockText_.c_str());
      lastBlockSlot = slotId;
      lastReason = reason;
      lastLogMs = nowMs;
    }
    {
      std::lock_guard lock(mutex_);
      SessionActivity act;
      act.time = CurrentTimeStr();
      const auto* s = profiles_.FindSlot(slotId);
      act.slotName = s ? s->name : L"Slot " + std::to_wstring(slotId);
      const auto* p = config_.activeProfile();
      act.profileName = p ? p->name : L"";
      act.channel = s ? ChannelShortName(s->channel) : L"";
      act.status = BlockReasonText(reason);
      act.source = (source == TriggerSource::Radial ? L"Radial" : L"UI");
      act.kind = ActivityKind::Blocked;
      activityHistory_.push_front(std::move(act));
      if (activityHistory_.size() > 20) activityHistory_.pop_back();
    }
    return TriggerResult{false, reason, ms};
  };
  const auto* slot = profiles_.FindSlot(slotId);
  if (!slot || !slot->enabled) return block(BlockReason::SlotDisabled);
  Settings settings = config_.settings(); ClampSettings(settings);
  if (!settings.quickChatEnabled || stopping_) return block(BlockReason::MasterDisabled);
  const bool test = testMode();
  // No production-send UI buttons or tray sends.
  // Radial menu is the only production path that can produce keyboard output.
  if (!test && source != TriggerSource::Radial)
    return block(BlockReason::GameNotForeground);
  // A slot holds interchangeable phrasings. Collect the ones that are actually sendable,
  // then pick one, so a single over-long or unencodable variant does not block the slot.
  std::vector<size_t> sendable;
  for (size_t i = 0; i < slot->messages.size(); ++i) {
    const auto& candidate = slot->messages[i];
    if (candidate.empty() || SanitizeMessage(candidate) != candidate) continue;
    if (CodePointCount(candidate) > static_cast<size_t>(settings.maxMessageLength)) continue;
    try { (void)WideToUtf8(candidate); } catch (...) { continue; }
    sendable.push_back(i);
  }
  if (sendable.empty()) return block(BlockReason::EmptyMessage);
  const std::wstring& chosen = slot->messages[PickVariant(slotId, sendable)];
  HWND window = test ? nullptr : game_.Window();
  if (!test && !window) return block(BlockReason::GameNotRunning);
  if (!test && (!foregroundHook_ || GetForegroundWindow() != window))
    return block(BlockReason::GameNotForeground);
  const auto* profile = config_.activeProfile();
  if (!profile) return block(BlockReason::SlotDisabled);
  std::wstring key = profile->id + L":" + std::to_wstring(slotId);
  std::unique_lock lock(mutex_);
  if (!worker_.joinable()) return block(BlockReason::MasterDisabled);
  if (!test) {
    int global = Remaining(globalCooldownUntil_);
    if (global) return block(BlockReason::GlobalCooldown, global);
    auto found = slotCooldownUntil_.find(key);
    if (found != slotCooldownUntil_.end() && Remaining(found->second))
      return block(BlockReason::SlotCooldown, Remaining(found->second));
  }
  if (running_ || !queue_.empty()) {
    if (!settings.queueMessages || abort_) return block(BlockReason::Busy);
    if (queue_.size() >= static_cast<size_t>(settings.maxQueueLength)) return block(BlockReason::QueueFull);
  }
  Job job;
  job.slotId = slotId; job.slotName = slot->name; job.message = chosen;
  job.channel = slot->channel; job.settings = settings; job.test = test;
  job.source = source; job.cooldownKey = std::move(key);
  job.target = window; job.generation = generation_;
  switch (job.channel) {
    case ChatChannel::All: job.chatKey = settings.allChatKey; break;
    case ChatChannel::Team: job.chatKey = settings.teamChatKey; break;
    case ChatChannel::Party: job.chatKey = settings.partyChatKey; break;
  }
  if (!running_ && queue_.empty()) {
    abort_ = false; focusLost_ = false; target_ = window;
  }
  queue_.push_back(std::move(job));
  lastBlockText_.clear(); lock.unlock();
  LogInfo(L"chat", L"Activation accepted for slot %u (%ls)", slotId,
          source == TriggerSource::Radial ? L"radial menu" : L"test button");
  cv_.notify_one(); Notify(ChatterEvent::StateChanged, slotId);
  return {true, BlockReason::None, 0};
}
void QuickChatManager::CancelCurrent(bool) {
  std::lock_guard lock(mutex_);
  ++generation_; abort_ = true; queue_.clear(); cv_.notify_all();
}
void QuickChatManager::SetTestMode(bool enabled) {
  CancelCurrent(false); testMode_.store(enabled); Notify(ChatterEvent::StateChanged, 0);
}
void QuickChatManager::ClearCooldowns() {
  std::lock_guard lock(mutex_);
  globalCooldownUntil_ = 0; slotCooldownUntil_.clear();
  Notify(ChatterEvent::StateChanged, 0);
}
void QuickChatManager::ClearTest() {
  std::lock_guard lock(mutex_);
  // Do not silently erase an active stream. Cancel first, then clear once idle.
  if (!test_.active) test_ = {};
  Notify(ChatterEvent::TestOutput, 0);
}
TestSnapshot QuickChatManager::TestState() const { std::lock_guard lock(mutex_); return test_; }
ExecStatus QuickChatManager::Status() const {
  std::lock_guard lock(mutex_);
  ExecStatus s;
  s.phase = phase_; s.slotId = currentSlot_; s.slotName = currentName_;
  s.channel = currentChannel_; s.typedChars = typed_; s.totalChars = total_;
  s.globalCooldownRemainingMs = Remaining(globalCooldownUntil_);
  s.globalCooldownTotalMs = globalCooldownTotal_;
  s.queueDepth = static_cast<int>(queue_.size()); s.busy = running_ || !queue_.empty();
  if (!s.busy) s.phase = s.globalCooldownRemainingMs ? ExecPhase::Cooldown : ExecPhase::Idle;
  return s;
}
bool QuickChatManager::NeedsAnimation() const {
  auto s = Status(); return s.busy || s.globalCooldownRemainingMs > 0;
}
void QuickChatManager::SetPhase(ExecPhase phase) {
  { std::lock_guard lock(mutex_); phase_ = phase; }
  Notify(ChatterEvent::StateChanged, 0);
}
bool QuickChatManager::StillSafe(const Job& job, const wchar_t** why) {
  if (stopping_) { if (why) *why = L"Shutdown"; return false; }
  if (focusLost_) { if (why) *why = L"Message aborted because focus changed"; return false; }
  if (abort_) { if (why) *why = L"Message cancelled; close partial game chat manually"; return false; }
  if (!job.test && (GetForegroundWindow() != job.target || game_.Window() != job.target)) {
    focusLost_ = true; abort_ = true;
    if (why) *why = L"Message aborted because focus changed or Rocket League closed";
    return false;
  }
  return true;
}
bool QuickChatManager::WaitOrAbort(int ms, const Job& job) {
  uint64_t until = GetTickCount64() + static_cast<uint64_t>(std::max(0, ms));
  for (;;) {
    if (!StillSafe(job, nullptr)) return false;
    uint64_t now = GetTickCount64();
    if (now >= until) return true;
    std::unique_lock lock(mutex_);
    cv_.wait_for(lock, std::chrono::milliseconds(std::min<uint64_t>(8, until - now)),
                 [&] { return stopping_ || abort_; });
  }
}
void QuickChatManager::WorkerMain() {
  for (;;) {
    Job job;
    {
      std::unique_lock lock(mutex_);
      cv_.wait(lock, [&] { return stopping_ || !queue_.empty(); });
      if (stopping_) break;
      job = std::move(queue_.front()); queue_.pop_front();
      if (job.generation != generation_) continue;
      running_ = true; currentSlot_ = job.slotId; currentName_ = job.slotName;
      currentChannel_ = job.channel; typed_ = 0;
      total_ = static_cast<int>(CodePointCount(job.message)); phase_ = ExecPhase::OpeningChat;
    }
    try { Execute(job); }
    catch (const std::exception&) { Finish(job, false, L"Input worker error; message stopped"); }
    catch (...) { Finish(job, false, L"Unexpected input error; message stopped"); }
    {
      std::lock_guard lock(mutex_); running_ = false; phase_ = ExecPhase::Idle;
      if (abort_) queue_.clear();
      if (queue_.empty()) target_ = nullptr;
    }
    Notify(ChatterEvent::StateChanged, job.slotId);
  }
  sender_.ReleaseHeldModifiers();
}
void QuickChatManager::Execute(const Job& job) {
  const wchar_t* reason = L"Message cancelled";
  int wait = 0;
  {
    std::lock_guard lock(mutex_);
    wait = Remaining(globalCooldownUntil_);
    auto it = slotCooldownUntil_.find(job.cooldownKey);
    if (it != slotCooldownUntil_.end()) wait = std::max(wait, Remaining(it->second));
  }
  if (!WaitOrAbort(wait, job)) { StillSafe(job, &reason); Finish(job, false, reason); return; }
  if (!job.test) {
    uint64_t until = GetTickCount64() + 1500;
    // Radial activation is a controller chord, so only stuck physical keyboard modifiers
    // can corrupt the synthetic keystrokes that follow.
    while (InputSender::PhysicalModifiersDown()) {
      if (!WaitOrAbort(8, job)) { StillSafe(job, &reason); Finish(job, false, reason); return; }
      if (GetTickCount64() >= until) { Finish(job, false, L"Release the activation key and modifiers"); return; }
    }
    sender_.ClearError(); sender_.SetTarget(job.target, &abort_);
    sender_.SetTypingMode(job.settings.typingMode);
  }
  SetPhase(ExecPhase::OpeningChat);
  LogInfo(L"chat", L"Message started: slot %u, channel %ls, %ls", job.slotId,
          ChannelDisplayName(job.channel), job.test ? L"internal test" : L"foreground verified");
  if (job.test) {
    std::lock_guard lock(mutex_);
    test_.active = true; test_.aborted = false; test_.text.clear();
    test_.header = std::wstring(ChannelDisplayName(job.channel)) + L" (" + HotkeyDisplay(job.chatKey) + L")";
  } else if (!sender_.TapKey(job.chatKey.vk, job.chatKey.mods)) {
    Finish(job, false, sender_.lastError().c_str()); return;
  }
  if (job.settings.chatOpenDelayMs > 0 && !WaitOrAbort(job.settings.chatOpenDelayMs, job)) {
    StillSafe(job, &reason); Finish(job, false, reason); return;
  }
  SetPhase(ExecPhase::Typing);
  for (size_t i = 0; i < job.message.size();) {
    if (!StillSafe(job, &reason)) { Finish(job, false, reason); return; }
    size_t count = CharLengthAt(job.message, i);
    if (job.test) { std::lock_guard lock(mutex_); test_.text.append(job.message, i, count); }
    else if (!sender_.TypeCodePoint(job.message, i)) {
      Finish(job, false, sender_.lastError().c_str()); return;
    }
    i += count;
    { std::lock_guard lock(mutex_); ++typed_; }
    Notify(job.test ? ChatterEvent::TestOutput : ChatterEvent::StateChanged, job.slotId);
    int delay = job.settings.charDelayMs;
    if (job.settings.randomizeTyping && delay > 0) {
      int jitter = delay * job.settings.charJitterPercent / 100;
      delay += RandomInt(-jitter, jitter);
    }
    delay = std::max(0, delay);
    if (delay > 0 && !WaitOrAbort(delay, job)) {
      StillSafe(job, &reason); Finish(job, false, reason); return;
    }
  }
  SetPhase(ExecPhase::WaitingBeforeSend);
  if (job.settings.sendDelayMs > 0 && !WaitOrAbort(job.settings.sendDelayMs, job)) {
    StillSafe(job, &reason); Finish(job, false, reason); return;
  }
  SetPhase(ExecPhase::Sending);
  if (!job.test && !sender_.TapKey(VK_RETURN)) {
    Finish(job, false, sender_.lastError().c_str()); return;
  }
  Finish(job, true, job.test ? L"Simulation completed (no Windows input sent)" : L"Message completed");
}
void QuickChatManager::Finish(const Job& job, bool success, const wchar_t* reason) {
  // Copy before cleanup, which can replace the sender's error string.
  std::wstring description = reason;
  sender_.ReleaseHeldModifiers();
  if (job.test) {
    if (success) ++testSentCount_; else ++testAbortedCount_;
  } else {
    if (success) ++sentCount_; else ++abortedCount_;
  }
  {
    std::lock_guard lock(mutex_);
    if (!job.test) {
      uint64_t now = GetTickCount64();
      globalCooldownTotal_ = job.settings.globalCooldownMs;
      globalCooldownUntil_ = now + job.settings.globalCooldownMs;
      for (auto it = slotCooldownUntil_.begin(); it != slotCooldownUntil_.end();) {
        if (it->second <= now) it = slotCooldownUntil_.erase(it); else ++it;
      }
      slotCooldownUntil_[job.cooldownKey] = now + job.settings.perMessageCooldownMs;
    }
    if (!success) { abort_ = true; queue_.clear(); }
    if (job.test) {
      test_.active = false; test_.aborted = !success;
      test_.notes.push_back(description);
      if (test_.notes.size() > 12) test_.notes.erase(test_.notes.begin());
    }
    SessionActivity act;
    act.time = CurrentTimeStr();
    act.slotName = job.slotName;
    const auto* prof = config_.activeProfile();
    act.profileName = prof ? prof->name : L"";
    act.channel = ChannelShortName(job.channel);
    act.status = success ? (job.test ? L"Simulated" : L"Sent") : (job.test ? L"Test Aborted" : L"Cancelled");
    act.source = (job.test ? L"Test" : job.source == TriggerSource::Radial ? L"Radial" : L"UI");
    act.kind = success ? (job.test ? ActivityKind::Simulated : ActivityKind::Sent) : (job.test ? ActivityKind::Aborted : ActivityKind::Cancelled);
    activityHistory_.push_front(std::move(act));
    if (activityHistory_.size() > 20) activityHistory_.pop_back();
  }
  Notify(success ? (job.test ? ChatterEvent::TestOutput : ChatterEvent::MessageSent)
                 : ChatterEvent::MessageAborted, job.slotId);
}

std::vector<SessionActivity> QuickChatManager::GetActivityHistory() const {
  std::lock_guard lock(mutex_);
  return std::vector<SessionActivity>(activityHistory_.begin(), activityHistory_.end());
}
}  // namespace chatter
