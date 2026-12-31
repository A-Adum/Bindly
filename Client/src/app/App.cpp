#include "app/App.h"
#include "app/Messages.h"

#include <shellapi.h>
#include <algorithm>
#include <vector>

#include "core/CrashHandler.h"
#include "game/AutoQueue.h"
#include "input/InputSender.h"
#include "core/Logger.h"
#include "core/PathUtil.h"
#include "input/KeyNames.h"
#include "net/UsageAnalytics.h"
#include "ui/MainWindow.h"
#include "ui/RadialWindow.h"
namespace chatter {
namespace {
constexpr wchar_t kUpdatedArgument[] = L"--updated=";
constexpr UINT kAutoQueueTickMs = 50;
// Rocket League's default Post Match Requeue button on a controller (Y / Triangle). A fresh
// press means the player already queued, and a second requeue would cancel that search.
constexpr uint32_t kRequeuePadButton = Pad::Y;

// The previous version starts this one before it exits. Let it save and release the instance lock.
bool WaitForPreviousVersion(const std::wstring& commandLine) {
  const size_t at = commandLine.find(kUpdatedArgument);
  if (at == commandLine.npos) return false;
  const DWORD pid = wcstoul(commandLine.c_str() + at + ARRAYSIZE(kUpdatedArgument) - 1, nullptr, 10);
  if (HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, pid)) {
    WaitForSingleObject(previous, 30000);
    CloseHandle(previous);
  }
  return true;
}

bool StartupRequested(const std::wstring& commandLine) {
  int count = 0;
  const std::wstring full = L"Bindly.exe " + commandLine;
  auto args = CommandLineToArgvW(full.c_str(), &count);
  if (!args) return false;
  bool minimized = false;
  for (int i = 1; i < count; ++i)
    if (wcscmp(args[i], L"--minimized") == 0 || wcscmp(args[i], L"--startup") == 0)
      minimized = true;
  LocalFree(args);
  return minimized;
}
}

App::App() = default;
App::~App() {
  auth_.SetNotifyWindow(nullptr);
#ifdef BINDLY_FLIPKIT
  mechanics_.Shutdown();
#endif
  hotkeys_.Shutdown();
  chat_.Stop();
  opponents_.Stop();
  directChat_.Stop();
  if (radialWindow_) radialWindow_->Destroy();
  if (window_) window_->Destroy();
  if (singleInstanceMutex_) CloseHandle(singleInstanceMutex_);
}

#ifdef BINDLY_FLIPKIT
mechanics::Trainer::Hooks App::MechanicsHooks() {
  return {[this] { return hotkeys_.GamepadButtons(); },
          [this] { return chat_.Status().busy || (radialWindow_ && radialWindow_->IsOpen()); },
          // PacketSendRate is at least 1 per second while a session runs.
          [this] { return opponents_.LiveOnlinePlaylist(std::chrono::milliseconds(1500)); },
          [this] { return opponents_.TakeKickoff(std::chrono::milliseconds(1500)); }};
}
#endif

ui::PageContext App::pageContext() {
  return {config_, profiles_, chat_, hotkeys_, game_, opponents_, *window_, updateChecker_, auth_, directChat_};
}

void App::OfferDirectChat() {
  if (directChatOffered_ || quitting_ || window_->onboardingOpen() || game_.Snapshot().foreground ||
      directChat_.Snapshot().choice != direct::Choice::Unasked) return;
  directChatOffered_ = true;
  const int answer = MessageBoxW(window_->hwnd(),
      L"Bindly can now send chat instantly, without opening the chat box or typing.\n\n"
      L"To do that, it modifies one of Rocket League's files (TAGame.upk). This can break Epic's rules and "
      L"could get your account banned.\n\n"
      L"If you turn it on, Bindly installs the change the next time Rocket League is closed and reapplies it after "
      L"game updates. Turning it off in Settings restores the original file.\n\n"
      L"Choose No to keep typing as before.\n\nTurn on instant chat?",
      L"Bindly — Instant chat", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
  if (quitting_ || (answer != IDYES && answer != IDNO)) return;
  directChat_.Choose(answer == IDYES);
}

int App::Run(HINSTANCE instance, const std::wstring& commandLine) {
  const bool updated = WaitForPreviousVersion(commandLine);
  singleInstanceMutex_ = CreateMutexW(nullptr, FALSE, L"Local\\Chatter.SingleInstance");
  if (!singleInstanceMutex_) {
    MessageBoxW(nullptr, L"Unable to create the application instance lock.", kAppName, MB_ICONERROR);
    return 1;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    HWND existing = FindWindowW(kWindowClass, nullptr);
    if (existing) {
      DWORD processId = 0;
      GetWindowThreadProcessId(existing, &processId);
      AllowSetForegroundWindow(processId);
      PostMessageW(existing, WM_CHATTER_ACTIVATE, 0, 0);
    } else {
      MessageBoxW(nullptr, L"Bindly is already starting. Open it from the notification area.",
                  kAppName, MB_OK | MB_ICONINFORMATION);
    }
    return 0;
  }

  config_.Load();
  bool restoredBackup = false;
  // Never run with temporary defaults while a real config or backup is unreadable:
  // ordinary app shutdown and UI changes must not overwrite a user's data.
  if (config_.needsRecovery()) {
    if (config_.hasValidBackup()) {
      const std::wstring question = config_.lastError() +
          L"\n\nRestore this backup now? The rejected original will first be copied to "
          L"config.corrupt-<timestamp>.json and the backup will be kept intact. "
          L"Choose No to exit without changing any files.";
      if (MessageBoxW(nullptr, question.c_str(), L"Bindly — Settings recovery",
                      MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND) != IDYES)
        return 1;
      std::wstring recoveryError;
      if (!config_.RecoverFromBackup(&recoveryError)) {
        const auto message = L"Recovery failed. Existing settings and backup have not been "
                             L"replaced.\n\n" + recoveryError;
        MessageBoxW(nullptr, message.c_str(), L"Bindly — Settings recovery failed",
                    MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        return 1;
      }
      restoredBackup = true;
    } else {
      const auto message = config_.lastError() +
          L"\n\nBindly will exit to prevent replacing your settings with defaults. "
          L"Repair config.json, or restore a valid config.json.bak, then launch again.";
      MessageBoxW(nullptr, message.c_str(), L"Bindly — Settings cannot be loaded",
                  MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
      return 1;
    }
  }
  auto& settings = config_.settings();
  settings.requireForeground = true;
  settings.processName = L"RocketLeague.exe";
  Logger::Get().Init(LogPath(), settings.logToFile,
                    static_cast<LogLevel>(std::clamp(settings.logLevel, 0, 4)));
  // From here on a fault leaves a dump and a log line instead of a silently gone process.
  InstallCrashHandler();
  LogInfo(L"app", L"Bindly %ls started", kAppVersion);
  game_.SetProcessName(L"RocketLeague.exe");
  game_.SetRescanInterval(settings.detectIntervalMs);
  window_ = std::make_unique<ui::MainWindow>(*this);
  if (!window_->Create(instance, settings.startMinimized || StartupRequested(commandLine))) {
    Logger::Get().Shutdown();
    return 1;
  }
  auth_.SetNotifyWindow(window_->hwnd());
  auth_.InitializeAsync();
  radialWindow_ = std::make_unique<ui::RadialWindow>(*this);
  radialWindow_->Create(instance);
  opponents_.SetCompareOwnMmr(settings.compareOwnMmr);
  opponents_.Start(window_->hwnd());
  chat_.Start(window_->hwnd());
  directChat_.Start(AppDataDir(), window_->hwnd(), direct::WindowsInstallEnv(AppDataDir()));
  hotkeysReady_ = hotkeys_.Initialize(instance, [this](HotkeyKind kind) { OnHotkey(kind); });
  RebindHotkeys();
#ifdef BINDLY_FLIPKIT
  mechanics_.Start();
#endif
  window_->RestoreUsageConsent();
  window_->MoveStartupEntry();
  if (restoredBackup || !config_.lastError().empty())
    window_->Toast(restoredBackup ? L"Settings recovered from validated backup; original preserved." :
                   config_.lastError(), ui::ToastKind::Warning);
  if (!hotkeysReady_) {
    bindingIssue_ = L"Global hotkeys could not initialize. Quick chat is unavailable.";
    LogError(L"hotkey", L"%s", bindingIssue_.c_str());
    window_->Toast(bindingIssue_, ui::ToastKind::Error);
  }
  DeleteFileW((ExecutablePath() + L".old").c_str());
  if (updated) window_->Toast(std::wstring(L"Updated to Bindly ") + kAppVersion + L".", ui::ToastKind::Success);
  if (settings.autoCheckUpdates) updateChecker_.CheckForUpdatesAsync(false);
  MSG msg{};
  int result = 0;
  while (true) {
    const BOOL received = GetMessageW(&msg, nullptr, 0, 0);
    if (received == -1) { result = 1; break; }
    if (!received) { result = static_cast<int>(msg.wParam); break; }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  hotkeysReady_ = false;
  window_->ObserveUsage();
#ifdef BINDLY_FLIPKIT
  mechanics_.Shutdown();
#endif
  hotkeys_.Shutdown();
  chat_.Stop();
  UsageAnalytics::Get().Shutdown();
  opponents_.Stop();
  directChat_.Stop();
  if (config_.dirty() && !config_.SaveNow())
    MessageBoxW(window_->hwnd(), config_.lastError().c_str(), L"Bindly — save failed", MB_ICONERROR);
  auth_.SetNotifyWindow(nullptr);
  window_->Destroy();
  LogInfo(L"app", L"Bindly stopped");
  Logger::Get().Shutdown();
  return result;
}

void App::RebindHotkeys() {
  if (!window_ || quitting_ || !hotkeysReady_) return;
  hotkeys_.SetPreferredController(config_.settings().preferredController);
  // Haptics follow the same rebind path as bindings, so toggling them in Settings takes
  // effect without restarting the controller stack.
  hotkeys_.SetGamepadRumble(config_.settings().rumbleEnabled,
                            config_.settings().rumbleStrengthPercent);
  const std::wstring previous = bindingIssue_;
  bindingIssue_.clear();

  // Only the four control actions are bindable. Quick chat messages are reached exclusively
  // through the radial menu, so a profile can hold far more of them than keys exist.
  // HotkeyManager refuses every duplicate combination, which is the conflict check.
  std::vector<HotkeyRequest> requests;
  const auto& s = config_.settings();
  if (s.cancelHotkey.valid()) requests.push_back({HotkeyKind::Cancel, s.cancelHotkey});
  if (s.nextProfileHotkey.valid()) requests.push_back({HotkeyKind::NextProfile, s.nextProfileHotkey});
  if (s.prevProfileHotkey.valid()) requests.push_back({HotkeyKind::PrevProfile, s.prevProfileHotkey});
  if (s.enableRadialMenu && s.radialHotkey.valid())
    requests.push_back({HotkeyKind::RadialMenu, s.radialHotkey});
  hotkeys_.SetBindings(std::move(requests));
  if (s.mappingsEnabled && !chat_.testMode() && (!window_->onboardingOpen() || window_->checkingSend())) {
    hotkeys_.SetButtonMappings(s.buttonMap, [this]() -> HWND {
      if (quitting_ || chat_.testMode() || (radialWindow_ && radialWindow_->IsOpen()) ||
          window_->bindingsSuspended() || chat_.Status().busy) return nullptr;
      return game_.Window();
    });
  }

  for (const auto& status : hotkeys_.status()) {
    if (status.registered) continue;
    if (!bindingIssue_.empty()) bindingIssue_ += L"  ";
    bindingIssue_ += HotkeyDisplay(status.key) + L": " + status.error;
  }
  if (!bindingIssue_.empty() && bindingIssue_ != previous) {
    LogError(L"hotkey", L"%s", bindingIssue_.c_str());
    if (!window_->onboardingOpen() && window_->currentPage() != ui::PageId::Dashboard)
      window_->Toast(L"A shortcut is unavailable. Check Chat & controls in Settings.", ui::ToastKind::Warning);
  }
  window_->RefreshTrayTooltip();
  window_->RequestRepaint();
}

void App::OnHotkey(HotkeyKind kind) {
  if (quitting_ || (window_->onboardingOpen() && kind != HotkeyKind::Cancel &&
                    !(kind == HotkeyKind::RadialMenu && window_->checkingSend()))) return;
  if (window_->currentPage() == ui::PageId::Mapping && GetForegroundWindow() == window_->hwnd() &&
      kind != HotkeyKind::Cancel) return;
  switch (kind) {
    case HotkeyKind::Cancel:
      hotkeys_.ReleaseMappings();
      chat_.CancelCurrent(true);
      StopAutoQueue(L"cancelled by the emergency cancel shortcut");
#ifdef BINDLY_FLIPKIT
      mechanics_.Cancel(L"Stopped by the emergency cancel shortcut.");
#endif
      break;
    case HotkeyKind::NextProfile: SwitchProfile(true); break;
    case HotkeyKind::PrevProfile: SwitchProfile(false); break;
    case HotkeyKind::RadialMenu:  OpenRadialMenu(); break;
  }
}

void App::SetMasterEnabled(bool enabled) {
  config_.settings().quickChatEnabled = enabled;
  chat_.CancelCurrent(false);
  if (window_) window_->ConfigChanged(true);
}

void App::RequestQuit() {
  if (quitting_) return;
  quitting_ = true;
  hotkeysReady_ = false;
#ifdef BINDLY_FLIPKIT
  mechanics_.Shutdown();
#endif
  if (radialWindow_) radialWindow_->Destroy();
  hotkeys_.Shutdown();
  chat_.Stop();
  opponents_.Stop();
  PostQuitMessage(0);
}

void App::FinishUpdate() {
  if (quitting_ || chat_.Status().busy || (radialWindow_ && radialWindow_->IsOpen())) return;
  if (config_.dirty() && !config_.SaveNow()) {
    updateChecker_.InstallFailed(L"Your settings could not be saved, so the update was not installed.");
    return;
  }
  const std::wstring exe = ExecutablePath();
  if (!net::UpdateChecker::SwapExecutable(exe)) {
    updateChecker_.InstallFailed(L"Windows did not allow the program file to be replaced. Your current version still works.");
    return;
  }
  std::wstring command = L"\"" + exe + L"\" " + kUpdatedArgument + std::to_wstring(GetCurrentProcessId());
  // Never bring the new window up over the game.
  if (!window_->visible() || game_.Snapshot().foreground) command += L" --minimized";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
    net::UpdateChecker::RestoreExecutable(exe);
    updateChecker_.InstallFailed(L"The new version could not start, so your current version was restored.");
    return;
  }
  AllowSetForegroundWindow(process.dwProcessId);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  LogInfo(L"update", L"Restarting into the new version");
  RequestQuit();
}

void App::SwitchProfile(bool next) {
  auto& profiles = config_.config().profiles;
  if (profiles.empty()) return;
  size_t current = 0;
  for (size_t i = 0; i < profiles.size(); ++i) {
    if (profiles[i].id == config_.config().activeProfileId) {
      current = i;
      break;
    }
  }
  size_t target = next ? ((current + 1) % profiles.size())
                       : ((current + profiles.size() - 1) % profiles.size());
  if (target == current && profiles.size() == 1) return;
  chat_.CancelCurrent(false);
  config_.SetActiveProfile(profiles[target].id);
  if (window_) {
    window_->ConfigChanged(true);
    window_->Toast(L"Profile: " + profiles[target].name, ui::ToastKind::Info);
  }
}

void App::OpenRadialMenu(bool preview) {
  if (quitting_ || (window_->onboardingOpen() && (preview || !window_->checkingSend()))) return;
  if (!preview && !config_.settings().enableRadialMenu) return;
  if (!radialWindow_) return;
#ifdef BINDLY_FLIPKIT
  if (!preview && mechanics_.playing()) return;  // its held keys would end up in the chat box
#endif
  hotkeys_.ReleaseMappings();
  radialWindow_->Show(game_.Window(), preview);
}

void App::CloseRadialMenu() {
  if (radialWindow_) radialWindow_->Hide();
}

void App::OnMatchEnded() {
  if (quitting_ || !window_) return;
  const auto& s = config_.settings();
  const auto live = opponents_.Snapshot();
  const auto reason = game::AutoQueueArmReason({s.autoQueue, chat_.testMode(), live.matchEnded,
                                                !live.matchGuid.empty(), live.localTeamKnown, live.playlistId});
  if (reason != game::AutoQueueReason::None) {
    if (s.autoQueue) LogInfo(L"game", L"Auto-queue skipped: %ls", game::AutoQueueReasonText(reason));
    return;
  }
  // Presses already in progress when the match ends are not a request to queue.
  autoQueue_ = {true, live.matchGuid, GetTickCount64(),
                (hotkeys_.GamepadButtons() & kRequeuePadButton) != 0,
                (GetAsyncKeyState(static_cast<int>(s.autoQueueKey.vk)) & 0x8000) != 0};
  if (!SetTimer(window_->hwnd(), kAutoQueueTimer, kAutoQueueTickMs, nullptr)) {
    autoQueue_ = {};
    LogWarn(L"game", L"Auto-queue unavailable: Windows refused the timer");
    return;
  }
  LogInfo(L"game", L"Auto-queue armed after %ls", game::PlaylistName(live.playlistId).c_str());
}

void App::TickAutoQueue() {
  if (!autoQueue_.armed) {
    if (window_) KillTimer(window_->hwnd(), kAutoQueueTimer);
    return;
  }
  const auto& s = config_.settings();
  const auto live = opponents_.Snapshot();
  const int vk = static_cast<int>(s.autoQueueKey.vk);
  const bool padDown = (hotkeys_.GamepadButtons() & kRequeuePadButton) != 0;
  const bool keyDown = (GetAsyncKeyState(vk) & 0x8000) != 0;
  const bool playerQueued = (padDown && !autoQueue_.padDown) || (keyDown && !autoQueue_.keyDown);
  autoQueue_.padDown = padDown;
  autoQueue_.keyDown = keyDown;
  LASTINPUTINFO lastInput{sizeof(lastInput), 0};
  const bool recentInput = GetLastInputInfo(&lastInput) &&
                           GetTickCount() - lastInput.dwTime < game::kAutoQueueQuietMs;
  game::AutoQueueTick tick;
  tick.elapsedMs = GetTickCount64() - autoQueue_.endedAtMs;
  tick.delayMs = static_cast<uint64_t>(s.autoQueueDelayMs);
  tick.enabled = s.autoQueue;
  tick.practice = chat_.testMode();
  tick.sameMatch = live.matchEnded && live.matchGuid == autoQueue_.matchGuid;
  tick.playerQueued = playerQueued;
  tick.gameForeground = game_.IsForeground();
  tick.busy = chat_.Status().busy || (radialWindow_ && radialWindow_->IsOpen());
  tick.playerActive = recentInput || keyDown || InputSender::PhysicalModifiersDown();
  const auto step = game::NextAutoQueueStep(tick);
  switch (step.action) {
    case game::AutoQueueAction::Wait:
      if (autoQueue_.lastReason != static_cast<int>(step.reason)) {
        autoQueue_.lastReason = static_cast<int>(step.reason);
        LogDebug(L"game", L"Auto-queue waiting: %ls", game::AutoQueueReasonText(step.reason));
      }
      return;
    case game::AutoQueueAction::Cancel:
      StopAutoQueue(game::AutoQueueReasonText(step.reason));
      return;
    case game::AutoQueueAction::Press: {
      // Exactly one attempt: a second requeue press would cancel the search.
      autoQueue_ = {};
      KillTimer(window_->hwnd(), kAutoQueueTimer);
      InputSender sender;
      sender.SetTarget(game_.Window(), nullptr);
      if (sender.TapKey(s.autoQueueKey.vk, s.autoQueueKey.mods))
        LogInfo(L"game", L"Auto-queue pressed the requeue key");
      else
        LogWarn(L"game", L"Auto-queue could not press the requeue key: %ls", sender.lastError().c_str());
      return;
    }
  }
}

void App::StopAutoQueue(const wchar_t* outcome) {
  if (!autoQueue_.armed) return;
  autoQueue_ = {};
  if (window_) KillTimer(window_->hwnd(), kAutoQueueTimer);
  LogInfo(L"game", L"Auto-queue skipped: %ls", outcome);
}
}  // namespace chatter
