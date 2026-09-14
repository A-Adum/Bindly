#include "app/App.h"

#include <shellapi.h>
#include <algorithm>
#include <limits>
#include <unordered_set>
#include <vector>

#include "core/Logger.h"
#include "core/PathUtil.h"
#include "input/KeyNames.h"
#include "ui/MainWindow.h"
#include "ui/RadialWindow.h"
namespace chatter {
namespace {
bool StartupRequested(const std::wstring& commandLine) {
  int count = 0;
  const std::wstring full = L"Chatter.exe " + commandLine;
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
  hotkeys_.Shutdown();
  chat_.Stop();
  if (radialWindow_) radialWindow_->Destroy();
  if (window_) window_->Destroy();
  if (singleInstanceMutex_) CloseHandle(singleInstanceMutex_);
}

ui::PageContext App::pageContext() {
  return {config_, profiles_, chat_, hotkeys_, game_, *window_, updateChecker_};
}

int App::Run(HINSTANCE instance, const std::wstring& commandLine) {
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
      PostMessageW(existing, WM_APP + 0x110, 0, 0);
    } else {
      MessageBoxW(nullptr, L"Chatter is already starting. Open it from the notification area.",
                  kAppName, MB_OK | MB_ICONINFORMATION);
    }
    return 0;
  }

  const bool loaded = config_.Load();
  auto& settings = config_.settings();
  settings.requireForeground = true;
  settings.processName = L"RocketLeague.exe";
  Logger::Get().Init(LogPath(), settings.logToFile,
                    static_cast<LogLevel>(std::clamp(settings.logLevel, 0, 4)));
  LogInfo(L"app", L"Chatter %s started", kVersion);
  game_.SetProcessName(L"RocketLeague.exe");
  game_.SetRescanInterval(settings.detectIntervalMs);
  window_ = std::make_unique<ui::MainWindow>(*this);
  if (!window_->Create(instance, settings.startMinimized || StartupRequested(commandLine))) {
    Logger::Get().Shutdown();
    return 1;
  }
  radialWindow_ = std::make_unique<ui::RadialWindow>(*this);
  radialWindow_->Create(instance);
  chat_.Start(window_->hwnd());
  hotkeysReady_ = hotkeys_.Initialize(instance, [this](HotkeyKind kind, uint64_t token) {
    OnHotkey(kind, token);
  });
  RebindHotkeys();
  if (!loaded || !config_.lastError().empty())
    window_->Toast(config_.lastError().empty() ? L"Default configuration created." : config_.lastError(),
                   ui::ToastKind::Warning);
  if (!hotkeysReady_) {
    bindingIssue_ = L"Global hotkeys could not initialize. Quick chat is unavailable.";
    LogError(L"hotkey", L"%s", bindingIssue_.c_str());
  }
  if (!bindingIssue_.empty()) window_->Toast(bindingIssue_, ui::ToastKind::Error);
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
  hotkeys_.Shutdown();
  chat_.Stop();
  if (config_.dirty() && !config_.SaveNow())
    MessageBoxW(window_->hwnd(), config_.lastError().c_str(), L"Chatter — save failed", MB_ICONERROR);
  window_->Destroy();
  LogInfo(L"app", L"Chatter stopped");
  Logger::Get().Shutdown();
  return result;
}

void App::RebindHotkeys() {
  if (!window_ || quitting_ || !hotkeysReady_) return;
  const std::wstring previous = bindingIssue_;
  bindingIssue_.clear();
  const auto conflicts = profiles_.Conflicts();
  std::unordered_set<BindingKey> conflictingKeys;
  for (const auto& conflict : conflicts) conflictingKeys.insert(conflict.key.bindingKey());
  std::vector<HotkeyRequest> requests;
  const auto& s = config_.settings();
  const auto cancel = s.cancelHotkey;
  if (cancel.valid() && !conflictingKeys.contains(cancel.bindingKey()))
    requests.push_back({HotkeyKind::Cancel, cancel, 0});
  const auto nextProf = s.nextProfileHotkey;
  if (nextProf.valid() && !conflictingKeys.contains(nextProf.bindingKey()))
    requests.push_back({HotkeyKind::NextProfile, nextProf, 0});
  const auto prevProf = s.prevProfileHotkey;
  if (prevProf.valid() && !conflictingKeys.contains(prevProf.bindingKey()))
    requests.push_back({HotkeyKind::PrevProfile, prevProf, 0});
  const auto radial = s.radialHotkey;
  if (s.enableRadialMenu && radial.valid() && !conflictingKeys.contains(radial.bindingKey()))
    requests.push_back({HotkeyKind::RadialMenu, radial, 0});

  if (!window_->bindingsSuspended() && s.quickChatEnabled) {
    if (const auto* profile = config_.activeProfile()) {
      requests.reserve(profile->slots.size() + requests.size());
      for (const auto& slot : profile->slots)
        if (slot.enabled && slot.bind.valid() && !conflictingKeys.contains(slot.bind.bindingKey()))
          requests.push_back({HotkeyKind::QuickChat, slot.bind, slot.id});
    }
  }
  hotkeys_.SetBindings(std::move(requests));
  if (!conflicts.empty())
    bindingIssue_ = std::to_wstring(conflicts.size()) +
                    L" conflicting bind(s) disabled, including cancel when conflicting. Fix in Quick Chats / Settings.";
  for (const auto& status : hotkeys_.status()) {
    if (status.registered) continue;
    if (!bindingIssue_.empty()) bindingIssue_ += L"  ";
    bindingIssue_ += HotkeyDisplay(status.key) + L": " + status.error;
  }
  if (!bindingIssue_.empty() && bindingIssue_ != previous) {
    LogError(L"hotkey", L"%s", bindingIssue_.c_str());
    window_->Toast(bindingIssue_, ui::ToastKind::Error);
  }
  window_->RefreshTrayTooltip();
  window_->RequestRepaint();
}

void App::OnHotkey(HotkeyKind kind, uint64_t token) {
  if (quitting_) return;
  if (kind == HotkeyKind::Cancel) { chat_.CancelCurrent(true); return; }
  if (kind == HotkeyKind::NextProfile) { SwitchProfile(true); return; }
  if (kind == HotkeyKind::PrevProfile) { SwitchProfile(false); return; }
  if (kind == HotkeyKind::RadialMenu) { OpenRadialMenu(); return; }
  if (!window_ || window_->bindingsSuspended() || token > std::numeric_limits<uint32_t>::max()) return;
  const auto result = chat_.Trigger(static_cast<uint32_t>(token), TriggerSource::Hotkey);
  if (!result.accepted) window_->Toast(BlockReasonText(result.reason), ui::ToastKind::Warning);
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
  if (radialWindow_) radialWindow_->Destroy();
  hotkeys_.Shutdown();
  chat_.Stop();
  PostQuitMessage(0);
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
  config_.MarkDirty();
  RebindHotkeys();
  if (window_) {
    window_->Toast(L"Profile: " + profiles[target].name, ui::ToastKind::Info);
    window_->RefreshTrayTooltip();
    window_->RequestRepaint();
  }
}

void App::OpenRadialMenu(bool preview) {
  if (quitting_) return;
  if (!preview && !config_.settings().enableRadialMenu) return;
  if (!radialWindow_) return;
  radialWindow_->Show(game_.Window(), preview);
}

void App::CloseRadialMenu() {
  if (radialWindow_) radialWindow_->Hide();
}
}  // namespace chatter
