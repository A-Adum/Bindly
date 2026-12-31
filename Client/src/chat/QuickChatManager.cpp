#include "chat/QuickChatManager.h"
#include "chat/OpponentTemplate.h"
#ifdef BINDLY_FLIPKIT
#include "chat/DirectChat.h"
#include "core/PathUtil.h"
#endif
#include "config/Serialize.h"
#include "core/Logger.h"
#include "core/StringUtil.h"
#include "input/KeyNames.h"
#include "net/UsageAnalytics.h"
#include <algorithm>
#include <chrono>
#include <exception>
namespace chatter {
#ifdef BINDLY_CHAT_TEST
HWND TestForegroundWindow();
#endif
namespace {
HWND ForegroundWindow() {
#ifdef BINDLY_CHAT_TEST
  return TestForegroundWindow();
#else
  return GetForegroundWindow();
#endif
}
using Clock = std::chrono::steady_clock;
uint64_t ElapsedMs(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}
const wchar_t* StageName(DispatchResult result) {
  switch (result) {
    case DispatchResult::Prepare: return L"prepare";
    case DispatchResult::Open: return L"open";
    case DispatchResult::Type: return L"type";
    case DispatchResult::Enter: return L"enter";
    case DispatchResult::Completed: return L"complete";
  }
  return L"unknown";
}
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

std::wstring LiveDataError(const QuickChatSlot& slot, const game::OpponentSnapshot& snapshot,
                           bool hasTarget, const std::wstring& missing) {
  if (!snapshot.statsConnected)
    return L"Stats API offline: enable PacketSendRate and restart Rocket League";
  if (!snapshot.localTeamKnown)
    return snapshot.status.empty() ? L"Waiting to identify your team" : snapshot.status;
  if (slot.opponentTarget != OpponentTarget::None && snapshot.opponents.empty())
    return L"No live opponents found yet";
  if ((slot.opponentTarget == OpponentTarget::HighestRanked ||
       slot.opponentTarget == OpponentTarget::LowestRanked) &&
      std::none_of(snapshot.opponents.begin(), snapshot.opponents.end(),
                   [](const game::OpponentPlayer& p) { return p.mmr >= 0; }))
    return snapshot.rankLookupConfigured ? L"Opponent MMR not available yet"
                                         : L"Highest/lowest target needs a configured rank API";
  if (slot.opponentTarget != OpponentTarget::None && !hasTarget) {
    switch (slot.opponentTarget) {
      case OpponentTarget::LastScorer: return L"No opponent scored the last goal";
      case OpponentTarget::LastCrossbar: return L"No opponent hit the last crossbar";
      case OpponentTarget::BiggestRankGap: return L"Compare MMR needs your rank and an opponent's rank";
      case OpponentTarget::MostShotsNoGoals: return L"No opponent has shots without a goal";
      case OpponentTarget::WorstAccuracy: return L"No shooting accuracy available yet";
      default: return L"Waiting for the selected opponent or match stats";
    }
  }
  if (!missing.empty()) return missing;
  return L"No matching rule or usable message for these stats";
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
    case BlockReason::DynamicTargetUnavailable: return L"Waiting for live data or a matching rule";
    case BlockReason::PreviewChanged: return L"Live chat changed. Reselect to preview it.";
  }
  return L"Activation refused";
}
QuickChatManager::QuickChatManager(ConfigManager& c, ProfileManager& p, RocketLeagueWindow& g,
                                   game::OpponentContext& opponents)
    : config_(c), profiles_(p), game_(g), opponents_(opponents) {}
QuickChatManager::~QuickChatManager() { Stop(); }
void QuickChatManager::Start(HWND uiWindow) {
  if (worker_.joinable()) return;
  uiWindow_ = uiWindow; stopping_ = false; abort_ = false;
#ifndef BINDLY_CHAT_TEST
  foregroundOwner = this;
  // Public accessibility window event, delivered out of process; no game function hook.
  foregroundHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
      nullptr, ForegroundEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
  if (!foregroundHook_) LogWarn(L"game", L"Foreground event subscription unavailable; real sends disabled");
#endif
  worker_ = std::thread(&QuickChatManager::WorkerMain, this);
}
void QuickChatManager::Stop() {
  stopping_ = true; CancelCurrent(false); cv_.notify_all();
  if (worker_.joinable()) worker_.join();
  if (foregroundHook_) { UnhookWinEvent(foregroundHook_); foregroundHook_ = nullptr; }
  if (foregroundOwner == this) foregroundOwner = nullptr;
  uiWindow_ = nullptr;
}
void CALLBACK QuickChatManager::ForegroundEvent(HWINEVENTHOOK, DWORD, HWND w, LONG idObject,
                                                LONG idChild, DWORD, DWORD) {
  if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !w) return;
  auto self = foregroundOwner;
  if (!self) return;
  std::lock_guard lock(self->mutex_);
  HWND target = self->target_.load(std::memory_order_acquire);
  if (!target || (!self->running_ && self->queue_.empty())) return;
  // Crucial: verify with GetForegroundWindow() to avoid false aborts during transient
  // window manager focus handoffs (e.g. radial overlay hiding or caret/IME events).
  if (w != target && ForegroundWindow() != target) {
    self->focusLost_ = true;
    self->abort_ = true;
    // If the worker hasn't picked up the activation yet, let it report the
    // prepare-stage focus abort and discard the rest just like an in-flight job.
    if (self->running_) self->DropQueuedJobs();
    self->cv_.notify_all();
  }
}
void QuickChatManager::Notify(ChatterEvent tag, uint32_t slot) {
  if (uiWindow_) PostMessageW(uiWindow_, WM_CHATTER_EVENT, static_cast<WPARAM>(tag), slot);
}
QuickChatManager::ResolvedPool QuickChatManager::BuildPool(
    const QuickChatSlot& slot, const Settings& settings) const {
  ResolvedPool pool;
  // Only one read per activation: never mix data from two roster revisions.
  const auto snapshot = opponents_.Snapshot();
  std::optional<game::OpponentPlayer> target;
  if (slot.opponentTarget == OpponentTarget::Random) {
    auto& draw = randomTarget_[slot.id];
    const auto index = game::OpponentContext::PickRandomOpponent(
        snapshot, draw.current, draw.previous, [](int count) { return RandomInt(0, count - 1); });
    if (index) {
      target = snapshot.opponents[*index];
      draw.current = game::OpponentContext::OpponentKey(*target);
    }
  } else {
    target = game::OpponentContext::ResolveFromSnapshot(snapshot, slot.opponentTarget);
  }
  SmartChatContext context{snapshot.playlistId, target.has_value(), target && target->hasRank()};
  if (target) {
    context.mmr = target->mmr;
    context.tier = target->tier;
    context.score = target->score;
    context.goals = target->goals;
    context.shots = target->shots;
    context.saves = target->saves;
    context.touches = target->touches;
    context.demos = target->demos;
    context.accuracy = target->accuracy();
    context.crossbarHits = target->crossbarHits;
  }
  pool.dynamic = slot.opponentTarget != OpponentTarget::None || !slot.smartRules.empty();
  // Ordered rules: a matching rule whose messages cannot currently be resolved
  // (e.g. rank is known but the MMR placeholder is still missing) is skipped.
  // The original messages are the final fallback in every case.
  auto collect = [&](const std::vector<std::wstring>& source) {
    pool.candidates.clear();
    for (size_t i = 0; i < source.size(); ++i) {
      const auto& raw = source[i];
      auto resolved = ResolveOpponentTemplate(raw, target ? &*target : nullptr, snapshot);
      pool.dynamic |= resolved.dynamic;
      if (!resolved.valid) {
        if (pool.unavailableReason.empty()) pool.unavailableReason = std::move(resolved.error);
        continue;
      }
      if (resolved.text.empty() ||
          SanitizeMessage(resolved.text) != resolved.text ||
          CodePointCount(resolved.text) > static_cast<size_t>(settings.maxMessageLength)) continue;
      try { (void)WideToUtf8(resolved.text); } catch (...) { continue; }
      pool.candidates.push_back({i, raw, std::move(resolved.text)});
    }
    return !pool.candidates.empty();
  };
  bool found = false;
  for (size_t i = 0; i < slot.smartRules.size(); ++i) {
    if (!SmartRuleMatches(slot.smartRules[i], context)) continue;
    if (collect(slot.smartRules[i].messages)) {
      pool.ruleIndex = i;
      found = true;
      break;
    }
  }
  if (!found) {
    pool.ruleIndex = kFallbackSmartRule;
    collect(slot.messages);
  }
  if (pool.dynamic) {
    if (pool.candidates.empty()) {
      pool.unavailableReason = LiveDataError(slot, snapshot, target.has_value(), pool.unavailableReason);
    } else {
      pool.matchGuid = snapshot.matchGuid;
      if (target) pool.opponentKey = game::OpponentContext::OpponentKey(*target);
    }
  }
  return pool;
}
std::wstring QuickChatManager::CooldownKey(uint32_t slotId) const {
  const auto* profile = config_.activeProfile();
  if (!profile) return {};
  return profile->id + L":" + std::to_wstring(slotId);
}
size_t QuickChatManager::PickVariant(uint32_t slotId, const std::vector<size_t>& candidates) {
  const auto* profile = config_.activeProfile();
  const auto* slot = profiles_.FindSlot(slotId);
  const VariantMode mode = ResolveVariantMode(config_.settings(), profile, slot);
  return variants_.Next(slotId, mode, candidates,
                        [](int n) { return n <= 1 ? 0 : RandomInt(0, n - 1); });
}
const QuickChatManager::ResolvedMessage* QuickChatManager::LockedCandidate(
    uint32_t slotId, const ResolvedPool& pool) const {
  const auto it = previewLock_.find(slotId);
  if (it == previewLock_.end()) return nullptr;
  const auto& lock = it->second;
  // Ignore unrelated clock and scoreboard updates, but never substitute a new target.
  if (pool.ruleIndex != lock.ruleIndex || pool.matchGuid != lock.matchGuid ||
      pool.opponentKey != lock.opponentKey) return nullptr;
  for (const auto& candidate : pool.candidates) {
    if (candidate.index == lock.variantIndex && candidate.source == lock.sourceTemplate &&
        candidate.text == lock.resolvedText) return &candidate;
  }
  return nullptr;
}
MessagePreview QuickChatManager::PreviewSlot(uint32_t slotId) {
  MessagePreview out;
  const auto* slot = profiles_.FindSlot(slotId);
  if (!slot) return out;
  Settings settings = config_.settings();
  ClampSettings(settings);
  const auto pool = BuildPool(*slot, settings);
  if (pool.candidates.empty()) {
    out.unavailableReason = pool.unavailableReason;
    return out;
  }
  out.variantCount = pool.candidates.size();
  if (const auto* same = LockedCandidate(slotId, pool)) {
    out.variantIndex = same->index;
    out.text = same->text;
  } else {
    std::vector<size_t> indices;
    for (const auto& candidate : pool.candidates) indices.push_back(candidate.index);
    const size_t picked = PickVariant(slotId, indices);
    const auto found = std::find_if(pool.candidates.begin(), pool.candidates.end(),
                                    [&](const ResolvedMessage& item) { return item.index == picked; });
    if (found == pool.candidates.end()) return out;
    previewLock_[slotId] = PreviewLock{found->index, pool.ruleIndex, found->source,
                                       found->text, pool.matchGuid, pool.opponentKey};
    out.variantIndex = found->index;
    out.text = found->text;
  }
  out.valid = true;
  return out;
}
void QuickChatManager::EndRandomTarget(uint32_t slotId) {
  const auto it = randomTarget_.find(slotId);
  if (it == randomTarget_.end() || it->second.current.empty()) return;
  it->second.previous = std::move(it->second.current);
  it->second.current.clear();
}
void QuickChatManager::ReleasePreview(uint32_t slotId) {
  previewLock_.erase(slotId);
  EndRandomTarget(slotId);
}
void QuickChatManager::ReleaseAllPreviews() {
  previewLock_.clear();
  for (const auto& [slotId, draw] : randomTarget_) EndRandomTarget(slotId);
}
CooldownInfo QuickChatManager::SlotCooldown(uint32_t slotId) const {
  CooldownInfo out;
  const auto key = CooldownKey(slotId);
  if (key.empty()) return out;
  Settings settings = config_.settings();
  ClampSettings(settings);
  std::lock_guard lock(mutex_);
  const auto found = slotCooldownUntil_.find(key);
  if (found == slotCooldownUntil_.end()) return out;
  out.remainingMs = Remaining(found->second);
  out.totalMs = settings.perMessageCooldownMs;
  return out;
}
CooldownInfo QuickChatManager::GlobalCooldown() const {
  std::lock_guard lock(mutex_);
  return {Remaining(globalCooldownUntil_), globalCooldownTotal_};
}
TriggerResult QuickChatManager::Trigger(uint32_t slotId, TriggerSource source) {
  auto block = [&](BlockReason reason, int ms = 0, std::unique_lock<std::mutex>* heldLock = nullptr) {
    // If the caller already acquired mutex_ (to check cooldowns or worker state), drop
    // it before recording the blocked event so this lambda never re-locks mutex_
    // recursively on the same thread.
    if (heldLock && heldLock->owns_lock()) heldLock->unlock();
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
      // Sending again too quickly says nothing about whether the previous send worked.
      if (!testMode() && reason != BlockReason::GlobalCooldown && reason != BlockReason::SlotCooldown &&
          reason != BlockReason::Busy && reason != BlockReason::QueueFull)
        lastSend_ = {nextJobId_++, false, {}, s ? s->channel : ChatChannel::All, 0, lastBlockText_};
      if (activityHistory_.size() > 20) activityHistory_.pop_back();
    }
    UsageAnalytics::Get().Blocked();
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
  // Match ordered rules against one live snapshot. Ineligible rules fall through
  // to the original slot variants, which remain backwards-compatible fallback text.
  const auto pool = BuildPool(*slot, settings);
  if (pool.candidates.empty()) {
    return block(pool.dynamic ? BlockReason::DynamicTargetUnavailable : BlockReason::EmptyMessage);
  }
  std::wstring chosen;
  if (const auto* same = LockedCandidate(slotId, pool)) {
    chosen = same->text;
  } else {
    // A late update must never substitute a new line or turn a blocked preview into a send.
    if (source == TriggerSource::Radial && (pool.dynamic || previewLock_.contains(slotId)))
      return block(BlockReason::PreviewChanged);
    std::vector<size_t> indices;
    for (const auto& candidate : pool.candidates) indices.push_back(candidate.index);
    const size_t index = PickVariant(slotId, indices);
    const auto candidate = std::find_if(pool.candidates.begin(), pool.candidates.end(),
         [&](const ResolvedMessage& item) { return item.index == index; });
    if (candidate == pool.candidates.end()) return block(BlockReason::EmptyMessage);
    chosen = candidate->text;
  }
  previewLock_.erase(slotId);
  EndRandomTarget(slotId);
  HWND window = test ? nullptr : game_.Window();
  if (!test && !window) return block(BlockReason::GameNotRunning);
#ifndef BINDLY_CHAT_TEST
  if (!test && !foregroundHook_) return block(BlockReason::GameNotForeground);
#endif
  if (!test && ForegroundWindow() != window) return block(BlockReason::GameNotForeground);
  const auto* profile = config_.activeProfile();
  if (!profile) return block(BlockReason::SlotDisabled);
  std::wstring key = CooldownKey(slotId);
  std::unique_lock lock(mutex_);
  if (!worker_.joinable()) return block(BlockReason::MasterDisabled, 0, &lock);
  if (!test) {
    int global = Remaining(globalCooldownUntil_);
    if (global) return block(BlockReason::GlobalCooldown, global, &lock);
    auto found = slotCooldownUntil_.find(key);
    if (found != slotCooldownUntil_.end() && Remaining(found->second))
      return block(BlockReason::SlotCooldown, Remaining(found->second), &lock);
  }
  if (running_ || !queue_.empty()) {
    if (!settings.queueMessages || abort_) return block(BlockReason::Busy, 0, &lock);
    if (queue_.size() >= static_cast<size_t>(settings.maxQueueLength))
      return block(BlockReason::QueueFull, 0, &lock);
  }
  Job job;
  const uint64_t id = nextJobId_++;
  job.id = id; job.profileName = profile->name;
  job.slotId = slotId; job.slotName = slot->name; job.message = std::move(chosen);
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
  LogInfo(L"chat", L"#%llu accepted channel=%ls source=%ls mode=%ls", id,
          ChannelShortName(slot->channel), source == TriggerSource::Radial ? L"radial" : L"UI",
          test ? L"test" : L"live");
  cv_.notify_one(); Notify(ChatterEvent::StateChanged, slotId);
  return {true, BlockReason::None, 0};
}
void QuickChatManager::DropQueuedJobs() {
  if (queue_.empty()) return;
  LogInfo(L"chat", L"Cancelled queued jobs #%llu-#%llu before dispatch (%ls)",
          queue_.front().id, queue_.back().id, focusLost_ ? L"focus lost" : L"cancelled");
  queue_.clear();
}
void QuickChatManager::CancelCurrent(bool) {
  std::lock_guard lock(mutex_);
  ++generation_; abort_ = true; DropQueuedJobs(); cv_.notify_all();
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
  if (!job.test && (ForegroundWindow() != job.target || game_.Window() != job.target)) {
    focusLost_ = true; abort_ = true;
    if (why) *why = L"Message aborted because focus changed or Rocket League closed";
    return false;
  }
  return true;
}
bool QuickChatManager::WaitOrAbort(int ms, const Job& job, int pollMs) {
  const auto until = Clock::now() + std::chrono::milliseconds(ms);
  for (;;) {
    if (!StillSafe(job, nullptr)) return false;
    const auto now = Clock::now();
    if (now >= until) return true;
    std::unique_lock lock(mutex_);
    cv_.wait_until(lock, std::min(until, now + std::chrono::milliseconds(pollMs)),
                   [&] { return stopping_ || abort_; });
  }
}
bool QuickChatManager::WaitForStableFocus(int ms, const Job& job) {
  return job.test ? StillSafe(job, nullptr) : WaitOrAbort(ms, job, 5);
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
    Execute(job);
    {
      std::lock_guard lock(mutex_); running_ = false; phase_ = ExecPhase::Idle;
      if (abort_) DropQueuedJobs();
      if (queue_.empty()) target_ = nullptr;
    }
    Notify(ChatterEvent::StateChanged, job.slotId);
  }
  sender_.ReleaseHeldModifiers();
}
struct QuickChatManager::DispatchTrace {
  Clock::time_point start = Clock::now();
  DispatchResult result = DispatchResult::Prepare;
  enum class Stop { Cancelled, Input, Modifier, Worker, Direct } stop = Stop::Cancelled;
  bool direct = false;  // handed to the game's Stats API instead of typed
  unsigned retries = 0;
  unsigned recovered = 0;
  unsigned unicode = 0;
  uint64_t prepModifierMs = 0;
  uint64_t openWaitMs = 0;
  uint64_t enterWaitMs = 0;
  bool enterAttempted = false;
  const wchar_t* failedMethod = L"none";
};

void QuickChatManager::Execute(const Job& job) {
  DispatchTrace trace;
  try {
    Dispatch(job, trace);
  } catch (const std::exception&) {
    trace.stop = DispatchTrace::Stop::Worker;
  }
  // One cleanup and outcome even on an interrupted wait or a worker error.
  Finish(job, trace);
}

#ifdef BINDLY_FLIPKIT
// True when the job is finished, sent or not. False means nothing left Bindly, so type it.
bool QuickChatManager::SendDirect(const Job& job, DispatchTrace& trace) {
  const auto install = direct::Load(AppDataDir());
  const auto command = direct::Command(install, job.channel, job.message);
  if (command.empty()) {
    if (install.state == direct::State::Ready || install.state == direct::State::Outdated)
      LogInfo(L"chat", L"#%llu typing instead of direct chat: %ls", job.id,
              install.state == direct::State::Ready ? L"the game wouldn't accept this line"
                                                    : L"TAGame.upk changed since it was patched");
    return false;
  }
  if (!StillSafe(job, nullptr)) return true;
  SetPhase(ExecPhase::Sending);
  switch (direct::Send(install.port, command)) {
    case direct::SendResult::Unavailable:
      LogWarn(L"chat", L"#%llu direct chat unavailable on port %d; typing instead", job.id, install.port);
      return false;
    case direct::SendResult::Interrupted:
      trace.result = DispatchResult::Enter;
      trace.stop = DispatchTrace::Stop::Direct;
      return true;
    case direct::SendResult::Sent:
      break;
  }
  { std::lock_guard lock(mutex_); typed_ = total_; }
  trace.direct = true;
  trace.result = DispatchResult::Completed;
  return true;
}
#endif

void QuickChatManager::Dispatch(const Job& job, DispatchTrace& trace) {
  auto senderFailure = [&] {
    if (trace.result == DispatchResult::Type)
      trace.failedMethod = sender_.UsedUnicode() ? L"unicode" : L"layout";
    if (sender_.SafetyAborted()) {
      if (!abort_ && !stopping_) focusLost_ = true;
    } else {
      trace.stop = sender_.ModifierBlocked() ? DispatchTrace::Stop::Modifier
                                             : DispatchTrace::Stop::Input;
    }
  };
  if (!job.test) {
    sender_.ClearError();
    sender_.SetTarget(job.target, &abort_);
    sender_.SetTypingMode(job.settings.typingMode);
  }
  int wait = 0;
  {
    std::lock_guard lock(mutex_);
    wait = Remaining(globalCooldownUntil_);
    auto it = slotCooldownUntil_.find(job.cooldownKey);
    if (it != slotCooldownUntil_.end()) wait = std::max(wait, Remaining(it->second));
  }
  if (!WaitOrAbort(wait, job)) return;
#ifdef BINDLY_FLIPKIT
  if (!job.test && SendDirect(job, trace)) return;
#endif
  if (!job.test && InputSender::PhysicalModifiersDown()) {
    const auto started = Clock::now();
    do {
      const bool safe = WaitOrAbort(8, job);
      trace.prepModifierMs = ElapsedMs(started);
      if (!safe) return;
      if (!InputSender::PhysicalModifiersDown()) break;
      if (trace.prepModifierMs >= 1500) {
        trace.stop = DispatchTrace::Stop::Modifier;
        return;
      }
    } while (true);
  }
  if (!WaitForStableFocus(job.settings.focusStabilityMs, job)) return;
  SetPhase(ExecPhase::OpeningChat);
  trace.result = DispatchResult::Open;
  if (job.test) {
    std::lock_guard lock(mutex_);
    test_.active = true; test_.aborted = false; test_.text.clear();
    test_.header = std::wstring(ChannelDisplayName(job.channel)) + L" (" + HotkeyDisplay(job.chatKey) + L")";
  } else {
    LogInfo(L"chat", L"#%llu focus verified channel=%ls codePoints=%d mode=%ls "
            L"configuredMs(open/char/send/focus)=%d/%d/%d/%d", job.id,
            ChannelShortName(job.channel), total_, TypingModeName(job.settings.typingMode),
            job.settings.chatOpenDelayMs, job.settings.charDelayMs, job.settings.sendDelayMs,
            job.settings.focusStabilityMs);
    if (!StillSafe(job, nullptr)) return;
    if (!sender_.TapKey(job.chatKey.vk, job.chatKey.mods)) return senderFailure();
  }
  const auto opened = Clock::now();
  if (!job.test) LogInfo(L"chat", L"#%llu opener dispatched; waiting for typing", job.id);
  const bool ready = WaitOrAbort(job.settings.chatOpenDelayMs, job);
  trace.openWaitMs = ElapsedMs(opened);
  if (!ready) return;

  trace.result = DispatchResult::Type;
  SetPhase(ExecPhase::Typing);
  for (size_t i = 0; i < job.message.size();) {
    if (!StillSafe(job, nullptr)) return;
    size_t count = CharLengthAt(job.message, i);
    if (job.test) {
      std::lock_guard lock(mutex_);
      test_.text.append(job.message, i, count);
    } else {
      if (!sender_.TypeCodePoint(job.message, i)) {
        if (!job.settings.retryFailedKeystroke || !sender_.CanRetry()) return senderFailure();
        if (!trace.retries)
          LogWarn(L"chat", L"#%llu type rejected after %d/%d code points; retry pending: %ls",
                  job.id, typed_, total_, sender_.lastError().c_str());
        if (!WaitOrAbort(12, job) || !StillSafe(job, nullptr)) return;
        sender_.ClearError();
        ++trace.retries;
        if (!sender_.TypeCodePoint(job.message, i)) return senderFailure();
        ++trace.recovered;
      }
      if (sender_.UsedUnicode()) ++trace.unicode;
      if (!i)
        LogInfo(L"chat", L"#%llu first code point dispatched via %ls; opener-to-first=%llu ms",
                job.id, sender_.UsedUnicode() ? L"unicode" : L"layout", ElapsedMs(opened));
    }
    const wchar_t typedChar = job.message[i];
    i += count;
    { std::lock_guard lock(mutex_); ++typed_; }
    Notify(job.test ? ChatterEvent::TestOutput : ChatterEvent::StateChanged, job.slotId);
    int delay = job.settings.charDelayMs;
    if (job.settings.adaptiveTyping && delay > 0) {
      if (typedChar == L' ' || typedChar == L'\t') delay = std::max(1, delay * 3 / 4);
      else if (typedChar == L'.' || typedChar == L',' || typedChar == L'!' || typedChar == L'?' ||
               typedChar == L':' || typedChar == L';') delay += std::max(4, delay / 2);
      else if (typedChar > 0x7f) delay += std::max(3, delay / 3);
    }
    if (job.settings.randomizeTyping && delay > 0) {
      int jitter = delay * job.settings.charJitterPercent / 100;
      delay += RandomInt(-jitter, jitter);
    }
    delay = std::max(0, delay);
    if (delay > 0 && !WaitOrAbort(delay, job)) return;
  }
  trace.result = DispatchResult::Enter;
  SetPhase(ExecPhase::WaitingBeforeSend);
  const auto waiting = Clock::now();
  const bool readyToSend = WaitOrAbort(job.settings.sendDelayMs, job) &&
                           WaitForStableFocus(job.settings.focusStabilityMs, job);
  trace.enterWaitMs = ElapsedMs(waiting);
  if (!readyToSend) return;
  SetPhase(ExecPhase::Sending);
  if (!job.test) {
    if (!StillSafe(job, nullptr)) return;
    trace.enterAttempted = true;
    if (!sender_.TapKey(VK_RETURN)) return senderFailure();
  }
  trace.result = DispatchResult::Completed;
}
void QuickChatManager::Finish(const Job& job, const DispatchTrace& trace) {
  using Stop = DispatchTrace::Stop;
  const bool success = trace.result == DispatchResult::Completed;
  const bool cancelled = !success && trace.stop == Stop::Cancelled;
  const bool modifier = !success && trace.stop == Stop::Modifier;
  sender_.ReleaseHeldModifiers();
  const wchar_t* reason = trace.direct ? L"Handed to Rocket League without typing; game receipt unknown"
                                       : L"Windows input dispatched; game receipt unknown";
  if (cancelled) {
    reason = L"Message cancelled";
    StillSafe(job, &reason);
  } else if (modifier) {
    reason = L"Modifier held too long";
  } else if (!success) {
    reason = trace.stop == Stop::Worker   ? L"Input worker error"
             : trace.stop == Stop::Direct ? L"Direct chat was cut off; check the game before sending again"
                                          : sender_.lastError().c_str();
  }
  auto& usage = UsageAnalytics::Get();
  if (job.test) {
    if (success) {
      ++testSentCount_;
      reason = L"Simulation completed (no Windows input sent)";
      usage.Simulated();
    } else ++testAbortedCount_;
    LogInfo(L"chat", L"#%llu simulation: %ls", job.id, reason);
  } else {
    if (success) ++sentCount_; else ++abortedCount_;
    const auto elapsed = ElapsedMs(trace.start);
    usage.RecordDispatch(trace.result, job.channel, trace.retries, trace.recovered, elapsed);
    Logger::Get().Writef(success ? LogLevel::Info : LogLevel::Warn, L"chat",
        L"#%llu channel=%ls stage=%ls codePoints=%d/%d unicode=%u retries=%u recovered=%u "
        L"openWaitMs=%llu preEnterMs=%llu modifierWaitMs=%llu elapsedMs=%llu failedMethod=%ls Enter=%ls: %ls",
        job.id, ChannelShortName(job.channel), StageName(trace.result), typed_, total_,
        trace.unicode, trace.retries, trace.recovered, trace.openWaitMs, trace.enterWaitMs,
        trace.prepModifierMs + sender_.ModifierWaitMs(), elapsed, trace.failedMethod,
        success ? L"dispatched" : trace.enterAttempted ? L"not confirmed" : L"skipped", reason);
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
      lastSend_ = {job.id, success, job.message, job.channel, trace.unicode, reason};
    }
    if (!success) { abort_ = true; DropQueuedJobs(); }
    if (job.test) {
      test_.active = false; test_.aborted = !success;
      test_.notes.emplace_back(reason);
      if (test_.notes.size() > 12) test_.notes.erase(test_.notes.begin());
    }
    SessionActivity act;
    act.time = CurrentTimeStr();
    act.slotName = job.slotName;
    act.profileName = job.profileName;
    act.channel = ChannelShortName(job.channel);
    act.status = success ? (job.test ? L"Simulated" : L"Dispatched")
                         : job.test ? L"Test Aborted" : cancelled ? L"Cancelled"
                         : modifier ? L"Modifier timeout" : L"Input failed";
    act.source = (job.test ? L"Test" : job.source == TriggerSource::Radial ? L"Radial" : L"UI");
    act.kind = success ? (job.test ? ActivityKind::Simulated : ActivityKind::Sent)
                       : (!job.test && cancelled ? ActivityKind::Cancelled : ActivityKind::Aborted);
    activityHistory_.push_front(std::move(act));
    if (activityHistory_.size() > 20) activityHistory_.pop_back();
  }
  Notify(success ? (job.test ? ChatterEvent::TestOutput : ChatterEvent::MessageSent)
                 : cancelled || job.test ? ChatterEvent::MessageAborted
                 : modifier ? ChatterEvent::ModifierTimeout : ChatterEvent::MessageFailed, job.slotId);
}

SendReport QuickChatManager::LastSend() const { std::lock_guard lock(mutex_); return lastSend_; }
std::vector<SessionActivity> QuickChatManager::GetActivityHistory() const {
  std::lock_guard lock(mutex_);
  return std::vector<SessionActivity>(activityHistory_.begin(), activityHistory_.end());
}
}  // namespace chatter
