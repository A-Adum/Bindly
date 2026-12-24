#include "ui/MainWindow.h"

#include <windowsx.h>
#include <shellscalingapi.h>
#include "ui/WindowLayout.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "app/App.h"
#include "app/Messages.h"
#include "app/UsageConsent.h"
#include "core/Logger.h"
#include "core/PathUtil.h"
#include "input/KeyNames.h"
#include "input/RadialControls.h"
#include "net/UsageAnalytics.h"
#include "resource.h"
namespace chatter::ui {
namespace {
UINT QueryDpiForWindow(HWND hwnd) {
  using Fn = UINT(WINAPI*)(HWND);
  static auto pFn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
  if (pFn && hwnd) return pFn(hwnd);
  using SysFn = UINT(WINAPI*)();
  static auto pSysFn = reinterpret_cast<SysFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem")));
  if (pSysFn) return pSysFn();
  HDC dc = GetDC(nullptr);
  UINT d = dc ? static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX)) : 96;
  if (dc) ReleaseDC(nullptr, dc);
  return d ? d : 96;
}

int QueryMetricForDpi(int metric, UINT dpi) {
  using Fn = int(WINAPI*)(int, UINT);
  static auto pFn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetSystemMetricsForDpi")));
  if (pFn) return pFn(metric, dpi);
  return MulDiv(GetSystemMetrics(metric), dpi, 96);
}
constexpr UINT_PTR kCaretTimer = 1;
constexpr UINT_PTR kAnimTimer = 2;
constexpr UINT_PTR kStatusTimer = 3;
constexpr UINT_PTR kSaveTimer = 4;
constexpr UINT kTrayOpen = 2001;
constexpr UINT kTrayEnable = 2002;
constexpr UINT kTrayExit = 2003;
constexpr UINT kProfileFirst = 3000;
constexpr float kChromeButtonW = 46.0f;
constexpr float kChromeButtonH = 32.0f;

struct PageInfo {
  PageId         id;
  const wchar_t* title;
  const wchar_t* subtitle;
};
// Header copy for every page. Pages draw no title of their own: the header bar is the
// single place a page names itself.
constexpr PageInfo kPages[] = {
  {PageId::Dashboard, L"Dashboard", L"Your active profile, connection status and recent messages."},
  {PageId::QuickChats, L"Quick chats", L"Build the radial wheels. Changes save automatically."},
  {PageId::Profiles, L"Profiles", L"Switch layouts and tune the radial per profile."},
  {PageId::Account, L"Account", L"Your account is optional. Profiles and quick chats work offline."},
  {PageId::Settings, L"Settings", L"Changes save automatically."},
  {PageId::Calibration, L"Controller", L"Skins, in-game overlay, live input and stick calibration."},
  {PageId::TestMode, L"Test mode", L"Rehearse messages safely. Nothing is typed into the game."},
  {PageId::About, L"About & logs", L"Version, diagnostics and the event log."},
  {PageId::Mapping, L"Button mapping", L"Assign keyboard keys and mouse buttons to your controller across all profiles."},
  {PageId::Community, L"Community", L"Preview and install chat packs and controller skins. Sign in only to publish."},
};
static_assert(sizeof(kPages) / sizeof(kPages[0]) == static_cast<size_t>(PageId::Count));

struct NavGroup {
  const wchar_t* label;
  PageId         pages[4];
  int            count;
};
constexpr NavGroup kNav[] = {
  {L"Chat", {PageId::Dashboard, PageId::QuickChats, PageId::Profiles, PageId::Community}, 4},
  {L"Input & testing", {PageId::Calibration, PageId::Mapping, PageId::TestMode}, 3},
  {L"Application", {PageId::Settings, PageId::Account, PageId::About}, 3},
};
constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"Chatter";  // Keep existing startup registrations across rebrands.

uint32_t Modifiers() {
  uint32_t mods = 0;
  if (GetKeyState(VK_CONTROL) & 0x8000) mods |= Mod::Ctrl;
  if (GetKeyState(VK_SHIFT) & 0x8000) mods |= Mod::Shift;
  if (GetKeyState(VK_MENU) & 0x8000) mods |= Mod::Alt;
  if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) mods |= Mod::Win;
  return mods;
}
TextStyle Style(FontRole font, D2D1_COLOR_F color = theme::kText, Align align = Align::Left) {
  TextStyle s; s.font = font; s.color = color; s.align = align; return s;
}
constexpr float kLogoWidth = 96.0f;

ComPtr<ID2D1SvgDocument> LoadLogo(HINSTANCE instance, ID2D1DeviceContext5* context) {
  HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(IDR_BINDLY_LOGO), RT_RCDATA);
  if (!resource) return {};
  auto data = static_cast<const BYTE*>(LockResource(LoadResource(instance, resource)));
  if (!data) return {};
  ComPtr<IStream> stream;
  *stream.put() = SHCreateMemStream(data, SizeofResource(instance, resource));
  if (!stream) return {};
  ComPtr<ID2D1SvgDocument> logo;
  const auto size = D2D1::SizeF(kLogoWidth, theme::kCaptionHeight);
  if (FAILED(context->CreateSvgDocument(stream.get(), size, logo.put()))) return {};
  return logo;
}

std::wstring StartupCommand() { return L"\"" + ExecutablePath() + L"\" --startup"; }

std::wstring StartupEntry() {
  DWORD type = 0, bytes = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, &type, nullptr, &bytes) != ERROR_SUCCESS ||
      bytes < sizeof(wchar_t) || bytes > 65536) return {};
  std::wstring value(bytes / sizeof(wchar_t), L'\0');
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, &type, value.data(), &bytes) != ERROR_SUCCESS)
    return {};
  value.resize(wcsnlen(value.c_str(), value.size()));
  return value;
}

// Neither usage consent nor imported artwork should roam with settings or backups.
std::wstring LocalDirectory() {
  PWSTR local = nullptr;
  const HRESULT result = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local);
  std::wstring directory;
  if (SUCCEEDED(result) && local) directory = std::wstring(local) + L"\\Bindly";
  CoTaskMemFree(local);
  return directory;
}

std::wstring UsageConsentPath(bool createDirectory) {
  const auto directory = LocalDirectory();
  if (directory.empty() || (createDirectory && !EnsureDirectory(directory))) return {};
  return directory + L"\\usage-consent.txt";
}
}

MainWindow::MainWindow(App& app) : app_(app), textures_(LocalDirectory()), overlay_(app) {}
MainWindow::~MainWindow() { Destroy(); }

bool MainWindow::Create(HINSTANCE instance, bool startMinimized) {
  instance_ = instance;
  taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
  iconLarge_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
  iconSmall_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_TRAYICON), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = WndProcThunk;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512) /* IDC_ARROW */);
  wc.hIcon = iconLarge_;
  wc.hIconSm = iconSmall_;
  wc.lpszClassName = App::kWindowClass;
  if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
  const auto& s = app_.config().settings();
  const bool positioned = s.windowX != -1 || s.windowY != -1;
  const POINT origin{s.windowX, s.windowY};
  HMONITOR display = positioned ? MonitorFromPoint(origin, MONITOR_DEFAULTTONULL) : nullptr;
  const bool restore = display != nullptr;
  if (!display) display = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
  if (!GetMonitorInfoW(display, &monitor)) return false;
  UINT dpiY = 96;
  if (FAILED(GetDpiForMonitor(display, MDT_EFFECTIVE_DPI, &dpi_, &dpiY))) dpi_ = QueryDpiForWindow(nullptr);
  const RECT initial = window_layout::Restore(monitor.rcWork, s.windowX, s.windowY,
                                               s.windowWidth, s.windowHeight, dpi_, restore);
  const DWORD style = WS_OVERLAPPEDWINDOW;
  hwnd_ = CreateWindowExW(WS_EX_APPWINDOW, App::kWindowClass, App::kAppName, style,
                          initial.left, initial.top, initial.right - initial.left, initial.bottom - initial.top,
                          nullptr, nullptr, instance, this);
  if (!hwnd_) return false;
  dpi_ = QueryDpiForWindow(hwnd_);
  ApplyDarkFrame();
  if (!renderer_.Initialize(hwnd_)) {
    MessageBoxW(hwnd_, renderer_.lastError().c_str(), L"Bindly — renderer unavailable", MB_ICONERROR);
    Destroy();
    return false;
  }
  UpdateCanvasDpi();
  rememberPosition_ = true;
  const bool trayCreated = tray_.Create(hwnd_, iconSmall_, WM_CHATTER_TRAY, L"Bindly");
  if (!trayCreated) LogWarn(L"ui", L"Notification icon unavailable; window will remain accessible.");
  RefreshTrayTooltip();
  lastGameStatus_ = app_.game().Snapshot();
  overlay_.Sync();
  if (s.firstRun) ShowOnboarding();
  if (s.firstRun || !startMinimized || !trayCreated) ShowAndFocus();
  UpdateTimers();
  return true;
}

void MainWindow::Destroy() {
  if (closing_) return;
  closing_ = true;
  app_.hotkeys().CancelCapture();
  capturing_ = false;
  if (hwnd_) {
    KillTimer(hwnd_, kCaretTimer); KillTimer(hwnd_, kAnimTimer);
    KillTimer(hwnd_, kStatusTimer); KillTimer(hwnd_, kSaveTimer);
  }
  overlay_.Destroy();
  tray_.Destroy();
  renderer_.Shutdown();
  if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
  hwnd_ = nullptr;
  if (iconLarge_) { DestroyIcon(iconLarge_); iconLarge_ = nullptr; }
  if (iconSmall_) { DestroyIcon(iconSmall_); iconSmall_ = nullptr; }
}

bool MainWindow::visible() const {
  return hwnd_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_);
}
bool MainWindow::bindingsSuspended() const {
  if (closing_ || modalDialog_ || capturing_ || onboardingOpen_) return true;
  HWND foreground = GetForegroundWindow();
  const bool focused = foreground && (foreground == hwnd_ || GetAncestor(foreground, GA_ROOTOWNER) == hwnd_);
  return focused && !app_.chat().testMode();
}
void MainWindow::ShowAndFocus() {
  if (!hwnd_ || closing_) return;
  const bool maximize = !IsWindowVisible(hwnd_) && app_.config().settings().windowMaximized;
  ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : maximize ? SW_SHOWMAXIMIZED : SW_SHOW);
  SetForegroundWindow(hwnd_);
  UpdateTimers();
  RequestRepaint();
}
void MainWindow::HideToTray() {
  if (!tray_.created()) { ShowWindow(hwnd_, SW_MINIMIZE); return; }
  app_.hotkeys().CancelCapture();
  ui_.ClearFocus();
  input_ = {};
  ShowWindow(hwnd_, SW_HIDE);
  UpdateTimers();
  app_.RebindHotkeys();
}
void MainWindow::ToggleVisible() { if (visible()) HideToTray(); else ShowAndFocus(); }
void MainWindow::NavigateTo(PageId page) {
  if (page < PageId::Dashboard || page >= PageId::Count || page == page_) return;
  if (page_ == PageId::Community) community_.Leave();
  app_.hotkeys().CancelCapture();
  ui_.ClearFocus();
  input_.ClearTransient();
  page_ = page;
  RequestRepaint();
}
void MainWindow::EditSlot(uint32_t slotId) {
  if (!app_.profiles().FindSlot(slotId)) return;
  NavigateTo(PageId::QuickChats);
  quickChats_.OpenEditor(slotId);
  RequestRepaint();
}
void MainWindow::Toast(std::wstring text, ToastKind kind) {
  if (closing_) return;
  toastText_ = std::move(text);
  toastKind_ = kind;
  toastUntilMs_ = GetTickCount64() + (kind == ToastKind::Error ? 9000 : 4500);
  if ((!visible() || GetForegroundWindow() != hwnd_) && (kind == ToastKind::Error || kind == ToastKind::Warning))
    tray_.ShowBalloon(App::kAppName, toastText_, true);
  UpdateTimers();
  RequestRepaint();
}
void MainWindow::RequestRepaint() { if (visible() && !closing_) InvalidateRect(hwnd_, nullptr, FALSE); }
void MainWindow::ToggleControllerPlacement() {
  if (overlay_.placing()) {
    overlay_.EndPlacement(true);
  } else if (!overlay_.BeginPlacement(hwnd_)) {
    Toast(L"Could not open the controller overlay for placement.", ToastKind::Error);
  }
  RequestRepaint();
}

void MainWindow::RestoreUsageConsent() {
  const auto path = UsageConsentPath(true);
  const auto preference = ReadUsagePreference(path);
  if (preference == UsagePreference::Disabled) return;
  if (preference == UsagePreference::DefaultOn) {
    if (!SaveUsageConsent(path, true)) return;
    const auto notice = L"Usage analytics are on. Turn off in Settings → Diagnostics & backup.";
    if (visible()) Toast(notice);
    else tray_.ShowBalloon(App::kAppName, notice);
  }
  StartUsageReporting();
}

void MainWindow::StartUsageReporting() {
  auto& usage = UsageAnalytics::Get();
  usage.SetEnabled(true, LocalDirectory() + L"\\usage-last-day.txt");
  if (usage.Enabled()) {
    ObserveUsage();
    UpdateTimers();
  } else {
    Toast(L"Could not start usage analytics. Reporting is off.", ToastKind::Error);
    SetUsageConsent(false);
  }
}

void MainWindow::SetUsageConsent(bool enabled) {
  if (enabled) {
    if (SaveUsageConsent(UsageConsentPath(true), true)) StartUsageReporting();
    else Toast(L"Could not save consent. Usage analytics remain off.", ToastKind::Error);
  } else {
    UsageAnalytics::Get().SetEnabled(false);
    observedProfileId_.clear();
    if (!SaveUsageConsent(UsageConsentPath(false), false))
      Toast(L"Analytics off for this run only. Could not save your choice. Check local file permissions and retry.", ToastKind::Error);
    UpdateTimers();
  }
  RequestRepaint();
}

void MainWindow::ObserveUsage() {
  auto& usage = UsageAnalytics::Get();
  if (!usage.Enabled()) return;
  const auto& config = app_.config().config();
  if (observedProfileId_ != config.activeProfileId) {
    if (!observedProfileId_.empty()) usage.Switch();
    observedProfileId_ = config.activeProfileId;
  }
  unsigned wheels = 0, slots = 0;
  for (const auto& profile : config.profiles) {
    wheels += static_cast<unsigned>(profile.wheels.size());
    slots += static_cast<unsigned>(ProfileSlotCount(profile));
  }
  usage.Observe(app_.hotkeys().ConnectedGamepadCount() > 0,
                config.settings.controllerOverlayEnabled, config.settings.mappingsEnabled,
                app_.opponents().StatsConnected(), static_cast<unsigned>(config.profiles.size()),
                wheels, slots);
}

void MainWindow::ConfigChanged(bool) {
  app_.chat().CancelCurrent(false);
  auto& settings = app_.config().settings();
  app_.opponents().SetCompareOwnMmr(settings.compareOwnMmr);
  settings.requireForeground = true;
  settings.processName = L"RocketLeague.exe";
  app_.game().SetProcessName(settings.processName);
  app_.game().SetRescanInterval(settings.detectIntervalMs);
  Logger::Get().SetFileEnabled(settings.logToFile);
  Logger::Get().SetMinLevel(static_cast<LogLevel>(std::clamp(settings.logLevel, 0, 4)));
  app_.RebindHotkeys();
  ObserveUsage();
  UpdateTimers();
  AppearanceChanged();
}

void MainWindow::AppearanceChanged() {
  overlay_.Sync();
  app_.config().MarkDirty();
  ScheduleSave();
}

void MainWindow::ScheduleSave() {
  if (!SetTimer(hwnd_, kSaveTimer, ConfigManager::kAutoSaveDelayMs + 30, nullptr)) {
    if (!app_.config().SaveNow()) Toast(app_.config().lastError(), ToastKind::Error);
  }
  RequestRepaint();
}

void MainWindow::BeginBindCapture(std::function<void(bool, Hotkey)> done) {
  app_.hotkeys().CancelCapture();
  app_.chat().CancelCurrent(false);
  ui_.ClearFocus();
  input_ = {};
  capturing_ = true;
  UpdateTimers();
  app_.hotkeys().BeginCapture([this, done = std::move(done)](bool captured, Hotkey key) mutable {
    capturing_ = false;
    UpdateTimers();
    input_ = {};
    if (closing_) return;
    if (done) done(captured, key);
    app_.RebindHotkeys();
    RequestRepaint();
  });
  RequestRepaint();
}

void MainWindow::BrowseCommunity(bool skins) {
  community_.Browse(skins);
  NavigateTo(PageId::Community);
}

bool MainWindow::PickFile(bool save, const wchar_t* title, const std::wstring& suggestedName,
                          std::wstring* out, FileKind kind) {
  if (!out || modalDialog_) return false;
  app_.hotkeys().CancelCapture();
  app_.chat().CancelCurrent(false);
  ui_.ClearFocus(); input_ = {};
  modalDialog_ = true;
  app_.RebindHotkeys();
  ComPtr<IFileDialog> dialog;
  HRESULT hr = save
      ? CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()))
      : CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()));
  if (SUCCEEDED(hr)) {
    DWORD flags = 0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                       (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    const bool png = kind == FileKind::SkinPng;
    const COMDLG_FILTERSPEC filter = png ? COMDLG_FILTERSPEC{L"Controller skin (*.png)", L"*.png"}
                                       : COMDLG_FILTERSPEC{L"Bindly profile (*.json)", L"*.json"};
    dialog->SetFileTypes(1, &filter);
    dialog->SetDefaultExtension(png ? L"png" : L"json");
    dialog->SetTitle(title ? title : (save ? L"Export profile" : L"Import profile"));
    if (!suggestedName.empty()) dialog->SetFileName(suggestedName.c_str());
    hr = dialog->Show(hwnd_);
    if (SUCCEEDED(hr)) {
      ComPtr<IShellItem> item;
      hr = dialog->GetResult(item.put());
      if (SUCCEEDED(hr)) {
        PWSTR path = nullptr;
        hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (SUCCEEDED(hr)) { *out = path; CoTaskMemFree(path); }
      }
    }
  }
  modalDialog_ = false;
  input_ = {};
  app_.RebindHotkeys();
  RequestRepaint();
  if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    Toast(L"The file dialog could not complete. Try a writable local folder.", ToastKind::Error);
  return SUCCEEDED(hr);
}

void MainWindow::ApplyStartWithWindows(bool enabled) {
  HKEY key = nullptr;
  LSTATUS result = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE,
                                  nullptr, &key, nullptr);
  if (result == ERROR_SUCCESS) {
    if (enabled) {
      const auto command = StartupCommand();
      result = RegSetValueExW(key, kRunValue, 0, REG_SZ,
                              reinterpret_cast<const BYTE*>(command.c_str()),
                              static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
      result = RegDeleteValueW(key, kRunValue);
      if (result == ERROR_FILE_NOT_FOUND) result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
  }
  app_.config().settings().startWithWindows = startWithWindowsActive();
  if (result != ERROR_SUCCESS) Toast(L"Windows startup setting could not be changed for this user.", ToastKind::Error);
  ConfigChanged(false);
}
bool MainWindow::startWithWindowsActive() const { return StartupEntry() == StartupCommand(); }

void MainWindow::MoveStartupEntry() {
  const std::wstring entry = StartupEntry(), exe = ExecutablePath();
  const size_t end = entry.find(L'"', 1);
  if (entry == StartupCommand() || !entry.starts_with(L'"') || end == entry.npos) return;
  // Releases before 1.6.0 were named Chatter.exe. Leave a working copy in another folder alone.
  const std::wstring registered = entry.substr(1, end - 1);
  const std::wstring formerName = exe.substr(0, exe.find_last_of(L'\\') + 1) + L"Chatter.exe";
  if (!FileExists(registered) || _wcsicmp(registered.c_str(), formerName.c_str()) == 0) ApplyStartWithWindows(true);
}

void MainWindow::BeginControllerEditor(std::function<void(bool, Hotkey)> done, Hotkey initial) {
  controllerEditorOpen_ = true;
  controllerEditorDone_ = std::move(done);
  controllerEditorChord_ = initial.isGamepad() ? initial.gamepadButtons : 0;
  originalChord_ = controllerEditorChord_;
  controllerEditorStyle_ = (controllerEditorChord_ & Pad::Touchpad)
      ? 1 : app_.config().settings().controllerNamingStyle;
  ui_.ClearFocus();
  RequestRepaint();
}

void MainWindow::ShowOnboarding() {
  onboardingOpen_ = true;
  onboardingStep_ = 0;
  onboardingCalibrator_.Cancel();
  onboardingTestRan_ = false;
  ui_.ClearFocus();
  RequestRepaint();
}

void MainWindow::CopyToClipboard(const std::wstring& text) {
  if (!OpenClipboard(hwnd_)) return;
  EmptyClipboard();
  size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (hMem) {
    void* ptr = GlobalLock(hMem);
    if (ptr) {
      memcpy(ptr, text.c_str(), bytes);
      GlobalUnlock(hMem);
      SetClipboardData(CF_UNICODETEXT, hMem);
    }
  }
  CloseClipboard();
  Toast(L"Copied to clipboard.", ToastKind::Success);
}

void MainWindow::PreviewRadialMenu() {
  app_.OpenRadialMenu(true);
}
void MainWindow::UpdateCanvasDpi() {
  RECT client{};
  GetClientRect(hwnd_, &client);
  renderer_.SetDpi(window_layout::CanvasDpi(dpi_, client.right, client.bottom));
}

void MainWindow::SaveWindowPosition() {
  if (!rememberPosition_ || closing_ || IsIconic(hwnd_)) return;
  auto& s = app_.config().settings();
  const bool maximized = IsZoomed(hwnd_) != FALSE;
  bool changed = s.windowMaximized != maximized;
  s.windowMaximized = maximized;
  RECT r{};
  if (maximized) {
    // Restore bounds from Windows are workspace-relative. Keep them on the
    // maximized monitor even when Win+Shift+Arrow skipped a normal move.
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    MONITORINFO display{sizeof(MONITORINFO), {}, {}, 0};
    if (GetWindowPlacement(hwnd_, &placement) &&
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &display)) {
      r = placement.rcNormalPosition;
      OffsetRect(&r, display.rcWork.left - display.rcMonitor.left, display.rcWork.top - display.rcMonitor.top);
      r = window_layout::Fit(r, display.rcWork);
    }
  } else {
    GetWindowRect(hwnd_, &r);
  }
  if (!IsRectEmpty(&r)) {
    const int width = MulDiv(r.right - r.left, 96, dpi_);
    const int height = MulDiv(r.bottom - r.top, 96, dpi_);
    changed |= s.windowX != r.left || s.windowY != r.top || s.windowWidth != width || s.windowHeight != height;
    s.windowX = r.left; s.windowY = r.top;
    s.windowWidth = width; s.windowHeight = height;
  }
  if (changed) {
    app_.config().MarkPlacementDirty();
    ScheduleSave();
  }
}

void MainWindow::RefreshTrayTooltip() {
  std::wstring tip = L"Bindly — ";
  tip += app_.config().settings().quickChatEnabled ? L"Enabled" : L"Disabled";
  if (app_.chat().testMode()) tip += L" (test mode)";
  if (auto* profile = app_.config().activeProfile()) tip += L" — " + profile->name;
  if (!app_.bindingIssue().empty()) tip += L" — Bind errors";
  tray_.SetTooltip(tip);
}
void MainWindow::OnBackgroundEvent(WPARAM tag, LPARAM) {
  switch (static_cast<ChatterEvent>(tag)) {
    case ChatterEvent::MessageSent:
      if (app_.config().settings().notifyOnSend && !app_.chat().testMode())
        tray_.ShowBalloon(App::kAppName, L"Quick chat input completed.");
      break;
    case ChatterEvent::MessageAborted:
      Toast(L"Chat cancelled. Close any open game chat before trying again.", ToastKind::Warning);
      break;
    case ChatterEvent::ModifierTimeout:
      Toast(L"Chat stopped. Release Ctrl, Alt, Shift or Win and close any open chat.", ToastKind::Warning);
      break;
    case ChatterEvent::MessageFailed:
      Toast(L"Chat input failed. Close any open game chat and check About & logs.", ToastKind::Error);
      break;
    case ChatterEvent::AuthChanged: break;
    case ChatterEvent::OpponentContextChanged: break;
    default: break;
  }
  UpdateTimers();
  RequestRepaint();
}

void MainWindow::UpdateTimers() {
  if (!hwnd_ || closing_) return;
  auto update = [this](UINT_PTR id, bool needed, bool& running, UINT interval) {
    if (needed == running) return;
    if (needed) running = SetTimer(hwnd_, id, interval, nullptr) != 0;
    else { KillTimer(hwnd_, id); running = false; }
  };
  const bool shown = visible();
  update(kCaretTimer, shown && !modalDialog_ && ui_.wantsCaretTimer(), caretTimerOn_, 500);
  // The Controller page renders live stick values, so it needs the same repaint cadence
  // as an in-flight message; it reuses this timer rather than owning one.
  const bool liveController = (page_ == PageId::Calibration && calibration_.NeedsAnimation()) ||
                              (page_ == PageId::Mapping && app_.hotkeys().ConnectedGamepadCount() > 0);
  update(kAnimTimer, textures_.busy() || app_.updateChecker().busy() || (shown && ((page_ == PageId::Community && community_.busy()) ||
      app_.chat().NeedsAnimation() || GetTickCount64() < toastUntilMs_ ||
      capturing_ || controllerEditorOpen_ || liveController || onboardingOpen_ || ui_.tooltipPending())), animTimerOn_, 33);
  update(kStatusTimer, shown || UsageAnalytics::Get().Enabled(), statusTimerOn_, 1000);
}

void MainWindow::Paint() {
  PAINTSTRUCT ps{};
  BeginPaint(hwnd_, &ps);
  if (!painting_ && visible() && renderer_.Begin()) {
    painting_ = true;
    ui_.BeginFrame(renderer_, input_);
    input_.ClearTransient();
    DrawFrame(ui_);
    ui_.EndFrame();
    renderer_.End();
    painting_ = false;
    if (paintedTestMode_ != app_.chat().testMode()) {
      paintedTestMode_ = app_.chat().testMode();
      app_.RebindHotkeys();
    }
    UpdateTimers();
    if (ui_.repaintRequested()) RequestRepaint();
  }
  EndPaint(hwnd_, &ps);
}

void MainWindow::DrawFrame(Context& ui) {
  theme::ApplyTheme(app_.config().settings().appTheme);
  const Rect bounds = ui.bounds();
  ui.FillRect(bounds, theme::kBackground);
  const bool hasModal = capturing_ || controllerEditorOpen_ || onboardingOpen_;
  if (hasModal) ui.BeginInert();
  Rect content = bounds;
  DrawHeader(ui, content.CutTop(theme::kCaptionHeight));
  const Rect footer = content.CutBottom(theme::kFooterHeight);
  const bool pageModal = (page_ == PageId::QuickChats && quickChats_.modalOpen()) ||
                         (page_ == PageId::Profiles && profiles_.modalOpen()) ||
                         (page_ == PageId::Settings && settings_.modalOpen());
  if (pageModal) ui.BeginInert();
  DrawSidebar(ui, content.CutLeft(theme::kSidebarWidth));
  DrawFooter(ui, footer);
  if (pageModal) ui.EndInert();
  auto ctx = app_.pageContext();
  // Pages and their sub-views rise into place; the key changes with what is on screen.
  const uint64_t view = page_ == PageId::QuickChats ? quickChats_.view() :
                        page_ == PageId::Community ? community_.view() :
                        page_ == PageId::Account ? account_.view() : 0;
  ui.PushClip(content);
  const size_t fx = ui.Enter(Id2("page.view", static_cast<uint64_t>(page_) << 40 | view), 0, 12);
  switch (page_) {
    case PageId::Dashboard: dashboard_.Draw(ui, content, ctx); break;
    case PageId::QuickChats: quickChats_.Draw(ui, content, ctx); break;
    case PageId::Profiles: profiles_.Draw(ui, content, ctx); break;
    case PageId::Community: community_.Draw(ui, content, ctx); break;
    case PageId::Account: account_.Draw(ui, content, ctx); break;
    case PageId::Settings: settings_.Draw(ui, content, ctx); break;
    case PageId::Calibration: calibration_.Draw(ui, content, ctx); break;
    case PageId::Mapping: mapping_.Draw(ui, content, ctx, calibration_); break;
    case PageId::TestMode: test_.Draw(ui, content, ctx); break;
    case PageId::About: about_.Draw(ui, content, ctx); break;
    default: break;
  }
  ui.EndFx(fx);
  ui.PopClip();
  if (!onboardingOpen_) DrawToast(ui, content);
  if (hasModal) {
    ui.EndInert();
    if (capturing_) {
      ui.Defer([this, bounds] {
        if (!capturing_) return;
        const bool mapping = page_ == PageId::Mapping;
        Rect inner = ui_.Modal(bounds, 460, 236, mapping ? L"Record key" : L"Set binding",
                               mapping ? L"Press one keyboard key. Use the on-screen buttons for modifiers."
                                       : L"Press a key or mouse button, or hold a controller chord.");
        Rect live = inner.CutTop(64);
        ui_.FillRound(live, theme::kRadiusControl, theme::kInput);
        ui_.StrokeRound(live.inset(0.5f), theme::kRadiusControl, theme::kBorderStrong);
        const uint32_t liveChord = app_.hotkeys().GetCaptureLiveChord();
        const std::wstring lockedCtrl = app_.hotkeys().GetCaptureControllerName();
        if (liveChord != 0) {
          ui_.Text(live.inset(14, 0).withH(40), HotkeyDisplay(Hotkey{InputDevice::Gamepad, 0, 0, liveChord},
                   app_.config().settings().controllerNamingStyle), Style(FontRole::Heading, theme::kText, Align::Center));
        } else {
          ui_.Text(live.inset(14, 0).withH(40), L"Waiting for input…", Style(FontRole::Body, theme::kTextDim, Align::Center));
        }
        ui_.Text({live.x, live.y + 36, live.w, 20},
                 lockedCtrl.empty() ? std::wstring(L"Esc cancels · expires after 8 seconds") : L"Listening to " + lockedCtrl,
                 Style(FontRole::Small, theme::kTextMuted, Align::Center));
        Rect actions = inner.CutBottom(theme::kControlHeight + 2);
        if (ui_.Button(Hash("capture.cancel"), actions.CutRight(96), L"Cancel"))
          app_.hotkeys().CancelCapture();
      });
    } else if (controllerEditorOpen_) {
      ui.Defer([this, bounds] {
        DrawControllerEditorModal(ui_, bounds);
      });
    } else if (onboardingOpen_) {
      ui.Defer([this, bounds] {
        DrawOnboardingModal(ui_, bounds);
        ui_.EndFx();
        if (toastKind_ == ToastKind::Warning || toastKind_ == ToastKind::Error) DrawToast(ui_, bounds);
      });
    }
  }
}

void MainWindow::DrawHeader(Context& ui, const Rect& r) {
  ui.FillRect(r, theme::kCaption);
  ui.HLine(r.x, r.right(), r.bottom() - 0.5f);
  // Direct2D SVG documents belong to the device, not the swap-chain surface.
  if (logoGeneration_ != renderer_.deviceGeneration()) {
    logoGeneration_ = renderer_.deviceGeneration();
    logo_.reset();
    if (SUCCEEDED(renderer_.d2dContext()->QueryInterface(__uuidof(ID2D1DeviceContext5), logoContext_.putVoid())))
      logo_ = LoadLogo(instance_, logoContext_.get());
    if (!logo_) LogWarn(L"ui", L"Unable to load the header logo.");
  }
  if (logo_) {
    D2D1_MATRIX_3X2_F previous;
    logoContext_->GetTransform(&previous);
    logoContext_->SetTransform(D2D1::Matrix3x2F::Translation(r.x + (theme::kSidebarWidth - kLogoWidth) / 2, r.y));
    logoContext_->DrawSvgDocument(logo_.get());
    logoContext_->SetTransform(previous);
    ui.VLine(r.x + theme::kSidebarWidth - 0.5f, r.y, r.bottom());
  }
  const PageInfo& info = kPages[static_cast<size_t>(page_)];
  const float textX = r.x + (logo_ ? theme::kSidebarWidth : 0) + theme::kPagePadding;
  const float textW = std::max(0.0f, r.right() - 3 * kChromeButtonW - theme::kPagePadding - textX);
  const size_t fx = ui.Enter(Id2("page.title", static_cast<uint64_t>(page_)), -10, 0);
  ui.Text({textX, r.y + 7, textW, 28}, info.title, Style(FontRole::Title));
  ui.Text({textX, r.y + 34, textW, 17}, info.subtitle, Style(FontRole::Small, theme::kTextDim));
  ui.EndFx(fx);

  ButtonOpts chrome; chrome.variant = ButtonVariant::Ghost; chrome.radius = 0;
  const float x = r.right() - 3 * kChromeButtonW;
  if (ui.IconButton(Hash("caption.min"), {x, r.y, kChromeButtonW, kChromeButtonH}, icon::kMinimize, chrome))
    PostMessageW(hwnd_, WM_SYSCOMMAND, SC_MINIMIZE, 0);
  if (ui.IconButton(Hash("caption.max"), {x + kChromeButtonW, r.y, kChromeButtonW, kChromeButtonH},
                    IsZoomed(hwnd_) ? icon::kRestore : icon::kMaximize, chrome))
    PostMessageW(hwnd_, WM_SYSCOMMAND, IsZoomed(hwnd_) ? SC_RESTORE : SC_MAXIMIZE, 0);
  // Close gets the conventional red wash on hover rather than the neutral one.
  const Rect close{x + 2 * kChromeButtonW, r.y, kChromeButtonW, kChromeButtonH};
  const bool closeHot = ui.input().mouseInside && close.contains(ui.input().mouseX, ui.input().mouseY) &&
                        !capturing_ && !controllerEditorOpen_ && !onboardingOpen_;
  if (closeHot) ui.FillRect(close, Rgb(0xC42B1C));
  if (ui.IconButton(Hash("caption.close"), close, icon::kClose, chrome))
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

void MainWindow::DrawSidebar(Context& ui, const Rect& r) {
  ui.FillRect(r, theme::kSidebar);
  ui.VLine(r.right() - 0.5f, r.y, r.bottom());
  Rect list = r.insetLTRB(6, 8, 7, 8);
  settings_.DrawSearch(ui, list.CutTop(theme::kControlHeight));
  if (page_ != PageId::Settings && ui.HasFocus(Hash("settings.search"))) {
    NavigateTo(PageId::Settings);
    ui.SetFocus(Hash("settings.search"), true);
  }
  list.CutTop(6);
  ui.NavHighlight();
  for (const auto& group : kNav) {
    ui.SectionLabel(list.CutTop(22).insetLTRB(6, 2, 0, 0), group.label);
    for (int i = 0; i < group.count; ++i) {
      const PageId page = group.pages[i];
      if (page == PageId::Account && !app_.auth().configured()) continue;
      const auto& info = kPages[static_cast<size_t>(page)];
      if (ui.NavItem(Id2("sidebar.page", static_cast<uint64_t>(page)), list.CutTop(30), nullptr, info.title, page == page_))
        NavigateTo(page);
      list.CutTop(2);
    }
    list.CutTop(10);
  }
  ui.Text(list.CutBottom(20).insetLTRB(6, 0, 0, 0), L"Version " BINDLY_VERSION_STRING,
          Style(FontRole::Small, theme::kTextDim));
  const auto update = app_.updateChecker().GetInfo();
  const bool available = update.status == net::UpdateStatus::UpdateAvailable;
  if (available || update.status == net::UpdateStatus::Downloading || update.status == net::UpdateStatus::Ready) {
    const std::wstring label = available ? L"Update to " + update.latestVersion :
        update.status == net::UpdateStatus::Ready ? std::wstring(L"Restarting…") :
        L"Updating… " + std::to_wstring(update.progress) + L"%";
    if (ui.Button(Hash("sidebar.update"), list.CutBottom(36).centeredV(28), label,
                  {.variant = ButtonVariant::Primary, .enabled = available}))
      app_.updateChecker().InstallAsync();
  }
  if (list.h >= 76 && ui.Button(Hash("sidebar.discord"), list.CutBottom(36).centeredV(28),
                               L"Join Discord", {.variant = ButtonVariant::Outline})) {
    constexpr wchar_t invite[] = L"https://discord.gg/P55K2KwMmy";
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"open", invite, nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
      Toast(std::wstring(L"Could not open your browser. Visit ") + invite, ToastKind::Error);
  }
  if (list.h >= 40 && ui.Button(Hash("sidebar.preview"), list.CutBottom(36).centeredV(28),
                               L"Preview wheel", {.variant = ButtonVariant::Outline}))
    PreviewRadialMenu();
}

void MainWindow::DrawFooter(Context& ui, const Rect& r) {
  ui.FillRect(r, theme::kCaption);
  ui.HLine(r.x, r.right(), r.y + 0.5f);
  Rect bar = r.inset(12, 7);

  // Right: master switch, then the active profile. Both are things you change mid-session.
  Rect toggle = bar.CutRight(44);
  bool enabled = app_.config().settings().quickChatEnabled;
  if (ui.Toggle(Hash("footer.master"), toggle, &enabled)) app_.SetMasterEnabled(enabled);
  bar.CutRight(8);
  ui.Text(bar.CutRight(72), L"Quick chat", Style(FontRole::BodyStrong, theme::kText, Align::Right));
  bar.CutRight(18);
  auto& config = app_.config().config();
  if (!config.profiles.empty()) {
    std::vector<std::wstring> names;
    names.reserve(config.profiles.size());
    int active = 0;
    for (size_t i = 0; i < config.profiles.size(); ++i) {
      names.push_back(config.profiles[i].name);
      if (config.profiles[i].id == config.activeProfileId) active = static_cast<int>(i);
    }
    Rect drop = bar.CutRight(190);
    if (ui.Dropdown(Hash("footer.profile"), drop, &active, names)) {
      app_.chat().CancelCurrent(false);
      app_.config().SetActiveProfile(config.profiles[static_cast<size_t>(active)].id);
      ConfigChanged(true);
    }
    bar.CutRight(8);
    ui.Text(bar.CutRight(48), L"Profile", Style(FontRole::Small, theme::kTextDim, Align::Right));
    bar.CutRight(12);
  }

  // Left: one status line, coloured by what it means for sending.
  std::wstring status;
  D2D1_COLOR_F color = theme::kTextMuted;
  bool idle = false;
  if (!app_.bindingIssue().empty()) { status = app_.bindingIssue(); color = theme::kDanger; }
  else if (app_.chat().testMode()) { status = L"Test mode — messages are simulated, nothing is typed"; color = theme::kWarning; }
  else if (!enabled) { status = L"Quick chat is off"; idle = true; }
  else if (lastGameStatus_.running && bindingsSuspended()) status = L"Editing — hotkeys paused while Bindly has focus";
  else if (lastGameStatus_.foreground) { status = L"Rocket League is focused — ready to send"; color = theme::kSuccess; }
  else if (lastGameStatus_.running) { status = L"Rocket League is running — focus the game to send"; color = theme::kWarning; }
  else { status = L"Waiting for Rocket League"; idle = true; }
  ui.StatusDot(bar.x + 5, bar.cy(), color, 3.5f);
  ui.Text(bar.insetLTRB(18, 0, 0, 0), status, Style(FontRole::Small, idle ? theme::kTextDim : theme::kText));
}

void MainWindow::DrawToast(Context& ui, const Rect& body) {
  if (toastText_.empty()) return;
  const float shown = Smooth(ui.Animate(Hash("toast"), GetTickCount64() < toastUntilMs_ ? 1.0f : 0.0f, 190, 0));
  if (shown <= 0 && GetTickCount64() >= toastUntilMs_) { toastText_.clear(); return; }
  D2D1_COLOR_F accent = theme::kAccentText;
  const wchar_t* glyph = icon::kInfo;
  if (toastKind_ == ToastKind::Warning) { accent = theme::kWarning; glyph = icon::kWarning; }
  else if (toastKind_ == ToastKind::Error) { accent = theme::kDanger; glyph = icon::kError; }
  else if (toastKind_ == ToastKind::Success) { accent = theme::kSuccess; glyph = icon::kCheckCircle; }
  const float width = std::min(420.0f, body.w - 32);
  const float textH = ui.Measure(toastText_, FontRole::Body, width - 52, true).height;
  const float height = std::max(44.0f, std::ceil(textH) + 24);
  Rect box{body.right() - width - 16, body.bottom() - height - 16, width, height};
  const size_t fx = ui.BeginFx(shown, 0, 18 * (1 - shown));
  ui.Shadow(box, 8, 16, 0.45f);
  ui.FillRound(box, 8, theme::kSurfaceRaised);
  ui.StrokeRound(box.inset(0.5f), 8, theme::kBorderStrong);
  ui.Icon({box.x + 12, box.y, 20, std::min(box.h, 44.0f)}, glyph, accent);
  ui.Text(box.insetLTRB(40, 12, 14, 12), toastText_, TextStyle{FontRole::Body, theme::kText, Align::Left, false, true, false});
  ui.EndFx(fx);
}

void MainWindow::DrawControllerEditorModal(Context& ui, const Rect& bounds) {
  Rect inner = ui.Modal(bounds, 800, 580);
  Rect head = inner.CutTop(34);
  static const std::vector<std::wstring> styles{L"Xbox", L"PlayStation"};
  if (ui.Segmented(Hash("pad.editor.style"), head.CutRight(216), &controllerEditorStyle_, styles) &&
      controllerEditorStyle_ == 0)
    controllerEditorChord_ &= ~Pad::Touchpad;
  ui.Text(head, L"Controller binding", Style(FontRole::Title));

  inner.CutTop(8.0f);

  // Bottom action buttons
  Rect bot = inner.CutBottom(38.0f);
  inner.CutBottom(14);
  Rect clearBtn = bot.CutLeft(110.0f);
  Rect applyBtn = bot.CutRight(140.0f);
  bot.CutRight(10.0f);
  Rect cancelBtn = bot.CutRight(100.0f);

  if (ui.Button(Hash("pad.editor.clear"), clearBtn, L"Clear")) {
    controllerEditorChord_ = 0;
  }
  if (ui.Button(Hash("pad.editor.cancel"), cancelBtn, L"Cancel") || ui.ConsumeKey(VK_ESCAPE)) {
    controllerEditorOpen_ = false;
    controllerEditorChord_ = 0;
    if (controllerEditorDone_) controllerEditorDone_(false, {});
    controllerEditorDone_ = nullptr;
  }
  if (ui.Button(Hash("pad.editor.apply"), applyBtn, L"Apply binding",
                {.variant = ButtonVariant::Primary, .enabled = controllerEditorChord_ != 0})) {
    controllerEditorOpen_ = false;
    Hotkey hk{InputDevice::Gamepad, 0, 0, controllerEditorChord_};
    auto& style = app_.config().settings().controllerNamingStyle;
    if (style != controllerEditorStyle_) {
      style = controllerEditorStyle_;
      ConfigChanged(false);
    }
    if (controllerEditorDone_) controllerEditorDone_(true, hk);
    controllerEditorDone_ = nullptr;
  }

  Rect rightCol = inner.CutRight(254);
  inner.CutRight(18);
  ui.FillRound(inner, 10, theme::kBackground);
  ui.StrokeRound(inner.inset(0.5f), 10, theme::kBorder);
  Rect canvas = inner.inset(16);
  const auto input = app_.hotkeys().GamepadDiagnostics();
  Rect device = canvas.CutTop(24);
  ui.StatusDot(device.x + 5, device.cy(), input.present ? theme::kSuccess : theme::kTextMuted, 3.5f);
  ui.Text(device.insetLTRB(17, 0, 0, 0), input.present ? input.name : L"No controller connected",
          Style(FontRole::SmallStrong, theme::kTextDim));
  Rect hint = canvas.CutBottom(32);
  const auto& skin = app_.config().settings().controllerSkins[controllerEditorStyle_];
  const auto& colors = skin.Colors(controllerEditorStyle_);
  ui.FillCircle(hint.x + 5, hint.cy(), 4, Rgb(colors.selected));
  ui.Text(hint.CutLeft(90).insetLTRB(17, 0, 0, 0), L"Selected", Style(FontRole::SmallStrong));
  ui.FillCircle(hint.x + 5, hint.cy(), 4, Rgb(colors.live));
  ui.Text(hint.CutLeft(80).insetLTRB(17, 0, 0, 0), L"Live", Style(FontRole::SmallStrong));
  ui.Text(hint, L"Click buttons to add or remove them.", Style(FontRole::Small, theme::kTextDim, Align::Right));
  ui.Controller(canvas, controllerEditorStyle_, skin, textures_.Get(controllerEditorStyle_), input, &controllerEditorChord_);

  // Right Column: Current Chord & Presets
  ui.SectionLabel(rightCol.CutTop(24.0f), L"Selected buttons");
  Rect chordCard = rightCol.CutTop(52.0f);
  ui.Card(Hash("pad.editor.chord.card"), chordCard, false);
  std::wstring chordText = controllerEditorChord_ != 0
      ? HotkeyDisplay(Hotkey{InputDevice::Gamepad, 0, 0, controllerEditorChord_}, controllerEditorStyle_)
      : L"(No buttons selected)";
  ui.Text(chordCard.inset(8.0f), chordText,
          Style(FontRole::BodyStrong, controllerEditorChord_ != 0 ? theme::kAccentText : theme::kTextDim, Align::Center));

  // Conflict Check
  rightCol.CutTop(8.0f);
  std::wstring conflictWarning;
  if (controllerEditorChord_ != 0 && controllerEditorChord_ != originalChord_) {
    Hotkey hk{InputDevice::Gamepad, 0, 0, controllerEditorChord_};
    const auto& s = app_.config().settings();
    if (hk == s.cancelHotkey) conflictWarning = L"Conflicts with: Cancel hotkey";
    else if (hk == s.nextProfileHotkey) conflictWarning = L"Conflicts with: Next Profile";
    else if (hk == s.prevProfileHotkey) conflictWarning = L"Conflicts with: Previous Profile";
    else if (s.enableRadialMenu && hk == s.radialHotkey) conflictWarning = L"Conflicts with: Radial Menu";
  }

  if (!conflictWarning.empty()) {
    ui.Text(rightCol.CutTop(28.0f), conflictWarning, Style(FontRole::Small, theme::kWarning));
  } else if (controllerEditorChord_ != 0) {
    const bool unchanged = controllerEditorChord_ == originalChord_;
    ui.Text(rightCol.CutTop(28), unchanged ? L"Current binding" : L"Binding available",
            Style(FontRole::Small, unchanged ? theme::kTextDim : theme::kSuccess));
  } else {
    rightCol.CutTop(28.0f);
  }

  rightCol.CutTop(10.0f);
  ui.SectionLabel(rightCol.CutTop(24.0f), L"Presets");

  struct PresetItem {
    const wchar_t* name;
    uint32_t chord;
  };
  const PresetItem presets[] = {
    {controllerEditorStyle_ == 1 ? L"Share + D-Pad Up" : L"View + D-Pad Up", Pad::Back | Pad::DPadUp},
    {controllerEditorStyle_ == 1 ? L"Share + D-Pad Down" : L"View + D-Pad Down", Pad::Back | Pad::DPadDown},
    {controllerEditorStyle_ == 1 ? L"Share + D-Pad Left" : L"View + D-Pad Left", Pad::Back | Pad::DPadLeft},
    {controllerEditorStyle_ == 1 ? L"Share + D-Pad Right" : L"View + D-Pad Right", Pad::Back | Pad::DPadRight},
    {controllerEditorStyle_ == 1 ? L"Share + Cross" : L"View + A", Pad::Back | Pad::A},
    {controllerEditorStyle_ == 1 ? L"Share + Circle" : L"View + B", Pad::Back | Pad::B},
    {controllerEditorStyle_ == 1 ? L"Share + Square" : L"View + X", Pad::Back | Pad::X},
    {controllerEditorStyle_ == 1 ? L"Share + Triangle" : L"View + Y", Pad::Back | Pad::Y},
    {controllerEditorStyle_ == 1 ? L"Share + L1" : L"View + LB", Pad::Back | Pad::LB},
    {controllerEditorStyle_ == 1 ? L"Share + R1" : L"View + RB", Pad::Back | Pad::RB},
    {controllerEditorStyle_ == 1 ? L"L1 + D-Pad Up" : L"LB + D-Pad Up", Pad::LB | Pad::DPadUp},
    {controllerEditorStyle_ == 1 ? L"L1 + Cross" : L"LB + A", Pad::LB | Pad::A},
  };

  const float pScroll = ui.BeginScroll(Hash("pad.editor.preset.scroll"), rightCol, sizeof(presets)/sizeof(presets[0]) * 34.0f);
  float py = rightCol.y - pScroll;
  for (size_t i = 0; i < sizeof(presets)/sizeof(presets[0]); ++i) {
    Rect pRect{rightCol.x, py, rightCol.w - 8.0f, 30.0f};
    py += 34.0f;
    if (ui.Button(Id2("pad.preset", i), pRect, presets[i].name,
                  {.variant = ButtonVariant::Ghost, .active = controllerEditorChord_ == presets[i].chord, .align = Align::Left})) {
      controllerEditorChord_ = presets[i].chord;
    }
  }
  ui.EndScroll();
}

void MainWindow::DrawOnboardingModal(Context& ui, const Rect& bounds) {
  Rect inner = ui.Modal(bounds, 680, 510);
  Rect steps = inner.CutTop(28);
  ui.Text(steps, L"Setup   /   " + std::to_wstring(onboardingStep_ + 1) + L" of 6",
          Style(FontRole::Caption, theme::kTextDim));
  for (int step = 0; step < 6; ++step)
    ui.FillRound({steps.right() - 114 + 20 * float(step), steps.cy() - 2, 14, 4}, 2,
                 step <= onboardingStep_ ? theme::kAccent : theme::kBorderStrong);
  Rect bot = inner.CutBottom(32);
  ui.HLine(bot.x, bot.right(), bot.y - 14);
  Rect nextBtn = bot.CutRight(160.0f);
  Rect prevBtn = bot.CutLeft(100.0f);
  auto& settings = app_.config().settings();

  if (onboardingStep_ > 0) {
    if (ui.Button(Hash("onboard.prev"), prevBtn, L"Back")) {
      if (onboardingStep_ == 2) onboardingCalibrator_.Cancel();
      if (onboardingStep_ == 4) app_.chat().SetTestMode(false);
      --onboardingStep_;
    }
  }

  auto ctx = app_.pageContext();
  auto bind = [&](const wchar_t* title, Hotkey& key, Id id) {
    DrawHotkeyControl(ui, ui.FieldRow(inner.CutTop(36), title, L"", 338), ctx, id, key);
  };
  auto advance = [&](std::wstring_view warning) {
    if (!warning.empty())
      ui.Text(inner.CutTop(38), warning, {FontRole::Small, theme::kWarning, Align::Left, false, true, false});
    if (ui.Button(Hash("onboard.continue"), nextBtn, L"Continue",
                  {.variant = ButtonVariant::Primary, .enabled = warning.empty()}))
      ++onboardingStep_;
  };

  ui.Enter(Id2("onboard.step", static_cast<uint64_t>(onboardingStep_)), 16, 0);
  if (onboardingStep_ == 0) {
    ui.Text(inner.CutTop(32), L"Choose your binds", Style(FontRole::Title));
    ui.Text(inner.CutTop(22), L"Use Set bind to record an input or the gamepad icon to pick buttons. Keep any defaults you like.",
            Style(FontRole::Body, theme::kTextDim));
    bind(L"Open quick chat wheel", settings.radialHotkey, Hash("setup.open"));
    bind(L"Emergency cancel", settings.cancelHotkey, Hash("setup.cancel"));
    bind(L"Next profile", settings.nextProfileHotkey, Hash("setup.next"));
    bind(L"Previous profile", settings.prevProfileHotkey, Hash("setup.prev"));

    ui.SectionLabel(inner.CutTop(26), L"While the wheel is open  /  Each listed button works separately");
    auto wheel = [&](const wchar_t* title, uint32_t& buttons, Id id) {
      DrawWheelControl(ui, ui.FieldRow(inner.CutTop(36), title, L"", 338), ctx, id, buttons);
    };
    wheel(L"Next wheel", settings.radialNextWheelButtons, Hash("setup.wheel.next"));
    wheel(L"Previous wheel", settings.radialPrevWheelButtons, Hash("setup.wheel.prev"));
    wheel(L"Confirm selection (optional)", settings.radialConfirmButtons, Hash("setup.wheel.confirm"));

    const auto* profile = app_.config().activeProfile();
    const auto issue = ValidateRadialControls({settings.radialHotkey.isGamepad(), settings.radialHotkey.gamepadButtons,
        settings.radialNextWheelButtons, settings.radialPrevWheelButtons, settings.radialConfirmButtons,
        profile && profile->wheels.size() > 1});
    const auto& bindings = ctx.hotkeys.status();
    const auto failed = std::find_if(bindings.begin(), bindings.end(), [](const auto& b) { return !b.registered; });
    if (failed != bindings.end()) {
      advance(HotkeyDisplay(failed->key, settings.controllerNamingStyle) + L": " + failed->error);
    } else {
      advance(RadialControlIssueText(issue));
    }
  } else if (onboardingStep_ == 1) {
    ui.Text(inner.CutTop(32), L"Match your chat keys", Style(FontRole::Title));
    ui.Text(inner.CutTop(22), L"Use the same keyboard keys that open each chat channel in Rocket League.",
            Style(FontRole::Body, theme::kTextDim));
    bind(L"All chat", settings.allChatKey, Hash("setup.all"));
    bind(L"Team chat", settings.teamChatKey, Hash("setup.team"));
    bind(L"Party chat", settings.partyChatKey, Hash("setup.party"));

    inner.CutTop(8);
    ui.Text(inner.CutTop(26), L"Choose a stick", Style(FontRole::Heading));
    const auto diag = app_.hotkeys().GamepadDiagnostics();
    ui.Text(inner.CutTop(22), diag.present ? L"Detected: " + diag.name : L"No controller connected. You can connect one later.",
            Style(FontRole::Small, diag.present ? theme::kSuccess : theme::kTextDim));
    Rect left = inner.CutTop(54);
    if (ui.Card(Hash("onboard.stick.left"), left, true, settings.radial.stick == RadialStick::Left)) {
      settings.radial.stick = RadialStick::Left;
      app_.config().MarkDirty();
    }
    Rect li = left.inset(14, 6);
    ui.Text(li.CutTop(22), L"Left stick", Style(FontRole::BodyStrong));
    ui.Text(li, L"Aim at a message with the left stick while the wheel is open.", Style(FontRole::Small, theme::kTextDim));

    inner.CutTop(6);
    Rect right = inner.CutTop(54);
    if (ui.Card(Hash("onboard.stick.right"), right, true, settings.radial.stick == RadialStick::Right)) {
      settings.radial.stick = RadialStick::Right;
      app_.config().MarkDirty();
    }
    Rect ri = right.inset(14, 6);
    ui.Text(ri.CutTop(22), L"Right stick", Style(FontRole::BodyStrong));
    ui.Text(ri, L"Keep steering with the left stick while the wheel is open.", Style(FontRole::Small, theme::kTextDim));

    std::wstring_view warning;
    if (settings.allChatKey == settings.teamChatKey || settings.teamChatKey == settings.partyChatKey ||
        settings.allChatKey == settings.partyChatKey)
      warning = L"Choose a different keyboard key for each chat channel.";
    for (const auto& key : {settings.allChatKey, settings.teamChatKey, settings.partyChatKey}) {
      if (!key.valid() || key.isGamepad() || IsMouseVk(key.vk))
        warning = L"Each chat channel needs a keyboard key.";
      else if (key == settings.radialHotkey || key == settings.cancelHotkey ||
               key == settings.nextProfileHotkey || key == settings.prevProfileHotkey)
        warning = L"A chat key is also a control bind. Change the key or go Back to change the bind.";
    }
    advance(warning);
  } else if (onboardingStep_ == 2) {
    ui.Text(inner.CutTop(34.0f), L"Calibrate your stick", Style(FontRole::Title));
    ui.Text(inner.CutTop(24.0f), L"Optional. Bindly measures stick noise, then the travel you can reach.",
            Style(FontRole::Body, theme::kTextDim));
    inner.CutTop(14.0f);

    const auto diag = app_.hotkeys().GamepadDiagnostics();
    const bool useLeft = settings.radial.stick == RadialStick::Left;
    const float x = useLeft ? diag.leftX : diag.rightX;
    const float y = useLeft ? diag.leftY : diag.rightY;
    const float mag = std::sqrt(x * x + y * y);
    if (onboardingCalibrator_.running() && diag.present)
      onboardingCalibrator_.Sample(mag, GetTickCount64());
    else if (onboardingCalibrator_.running() && !diag.present)
      onboardingCalibrator_.Cancel();

    Rect status = inner.CutTop(150.0f);
    ui.Card(Hash("onboard.cal.status"), status, false);
    Rect si = status.inset(14.0f);
    if (!diag.present) {
      ui.Text(si.CutTop(26.0f), L"No controller detected", Style(FontRole::Heading, theme::kWarning));
      ui.Text(si.CutTop(48.0f), L"Connect a controller to calibrate, or skip this step and keep the safe defaults.",
              {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
    } else if (onboardingCalibrator_.running()) {
      const bool resting = onboardingCalibrator_.phase() == CalibrationPhase::Resting;
      ui.Text(si.CutTop(26.0f), resting ? L"Hands off the stick" : L"Rotate the stick around its full edge",
              Style(FontRole::Heading, theme::kAccent));
      ui.Text(si.CutTop(24.0f), L"About " + std::to_wstring(onboardingCalibrator_.phaseSecondsLeft()) + L" second(s) remaining",
              Style(FontRole::Body, theme::kTextDim));
      ui.ProgressBar(si.CutTop(18.0f), onboardingCalibrator_.progress(), theme::kAccent);
    } else if (onboardingCalibrator_.complete()) {
      const auto rec = onboardingCalibrator_.Result();
      if (rec.valid) {
        ui.Text(si.CutTop(26.0f), L"Calibration complete", Style(FontRole::Heading, theme::kSuccess));
        ui.Text(si.CutTop(24.0f), L"Recommended enter deadzone: " + std::to_wstring(rec.enterDeadzone),
                Style(FontRole::Body, theme::kTextDim));
        ui.Text(si.CutTop(24.0f), L"Recommended exit deadzone: " + std::to_wstring(rec.exitDeadzone),
                Style(FontRole::Body, theme::kTextDim));
        if (ui.Button(Hash("onboard.cal.apply"), si.CutTop(34.0f).withW(190.0f), L"Apply Recommendation",
                      {.variant = ButtonVariant::Primary})) {
          settings.radial.enterDeadzone = rec.enterDeadzone;
          settings.radial.exitDeadzone = rec.exitDeadzone;
          app_.config().MarkDirty();
        }
      } else {
        ui.Text(si.CutTop(26.0f), L"Calibration needs another pass", Style(FontRole::Heading, theme::kWarning));
        ui.Text(si.CutTop(48.0f), L"Not enough stick travel was measured. You can retry or keep the defaults.",
                {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
      }
    } else {
      ui.Text(si.CutTop(26.0f), L"Ready to measure", Style(FontRole::Heading));
      ui.Text(si.CutTop(48.0f), L"The first phase measures resting drift. The second asks you to rotate the selected stick.",
              {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
    }

    Rect actions = inner.CutTop(38.0f);
    if (ui.Button(Hash("onboard.cal.start"), actions.CutLeft(160.0f),
                  onboardingCalibrator_.complete() ? L"Run Again" : L"Start Calibration",
                  {.enabled = diag.present}))
      onboardingCalibrator_.Begin(GetTickCount64());

    if (ui.Button(Hash("onboard.next2"), nextBtn, L"Continue", {.variant = ButtonVariant::Primary})) {
      onboardingCalibrator_.Cancel();
      ++onboardingStep_;
    }
  } else if (onboardingStep_ == 3) {
    ui.Text(inner.CutTop(34.0f), L"Choose a starter layout", Style(FontRole::Title));
    ui.Text(inner.CutTop(24.0f), L"This only chooses which built-in profile starts active. You can edit everything later.",
            Style(FontRole::Body, theme::kTextDim));
    inner.CutTop(18.0f);

    auto choose = [&](const char* id, const wchar_t* title, const wchar_t* desc, const wchar_t* profileId) {
      Rect c = inner.CutTop(72.0f);
      const bool active = app_.config().config().activeProfileId == profileId;
      if (ui.Card(Hash(id), c, true, active)) {
        app_.config().SetActiveProfile(profileId);
        app_.config().MarkDirty();
        ObserveUsage();
      }
      Rect ci = c.inset(13.0f);
      ui.Text(ci.CutTop(24.0f), title, Style(FontRole::Heading, active ? theme::kAccent : theme::kText));
      ui.Text(ci, desc, Style(FontRole::Small, theme::kTextDim));
      inner.CutTop(10.0f);
    };
    choose("onboard.layout.standard", L"Standard", L"Compliments + callouts, mixed All/Team chat defaults.", L"stock-1");
    choose("onboard.layout.team", L"Team-focused", L"Starts with the Team profile so every stock slot is team-oriented.", L"stock-6");

    if (ui.Button(Hash("onboard.next3"), nextBtn, L"Continue", {.variant = ButtonVariant::Primary}))
      ++onboardingStep_;
  } else if (onboardingStep_ == 4) {
    ui.Text(inner.CutTop(34.0f), L"Try a simulated send", Style(FontRole::Title));
    ui.Text(inner.CutTop(24.0f), L"This exercises the full Bindly queue and typing pipeline without sending Windows input.",
            Style(FontRole::Body, theme::kTextDim));
    inner.CutTop(18.0f);

    Rect testCard = inner.CutTop(156.0f);
    ui.Card(Hash("onboard.test.card"), testCard, false);
    Rect ti = testCard.inset(14.0f);
    const auto snap = app_.chat().TestState();
    ui.Text(ti.CutTop(24.0f), onboardingTestRan_ ? L"Test result" : L"Ready", Style(FontRole::Heading));
    std::wstring result = L"No test has run yet.";
    if (onboardingTestRan_) {
      if (snap.active) result = L"Simulating: " + snap.text;
      else if (snap.aborted) result = L"The simulation was aborted. Check Settings or the Test bench for details.";
      else result = L"Simulation completed without producing game input.";
    }
    ui.Text(ti.CutTop(54.0f), result, {FontRole::Body, onboardingTestRan_ && !snap.aborted ? theme::kSuccess : theme::kTextDim,
                                      Align::Left, false, true, false});

    if (ui.Button(Hash("onboard.test.run"), ti.CutTop(36.0f).withW(180.0f), L"Run Safe Test",
                  {.variant = ButtonVariant::Primary})) {
      app_.chat().SetTestMode(true);
      const auto* p = app_.config().activeProfile();
      if (p && !p->wheels.empty() && !p->wheels.front().slots.empty()) {
        onboardingTestRan_ = true;
        app_.chat().Trigger(p->wheels.front().slots.front().id, TriggerSource::Ui);
      } else {
        Toast(L"The active profile has no message to test.", ToastKind::Warning);
      }
    }

    if (ui.Button(Hash("onboard.next4"), nextBtn, L"Finish Setup", {.variant = ButtonVariant::Primary})) {
      app_.chat().SetTestMode(false);
      ++onboardingStep_;
    }
  } else {
    ui.Text(inner.CutTop(34.0f), L"Setup Complete", Style(FontRole::Title));
    ui.Text(inner.CutTop(24.0f), L"Review your controls. You can change them later in Settings.", Style(FontRole::Body, theme::kTextDim));
    inner.CutTop(20.0f);
    Rect summary = inner.CutTop(228);
    ui.Card(Hash("onboard.summary"), summary, false);
    Rect si = summary.inset(14.0f);
    ui.Text(si.CutTop(24.0f), L"What was configured", Style(FontRole::BodyStrong));
    ui.Text(si.CutTop(25), L"• Open wheel: " + HotkeyDisplay(settings.radialHotkey, settings.controllerNamingStyle),
            Style(FontRole::Small, theme::kTextDim));
    ui.Text(si.CutTop(25), L"• All / Team / Party: " + HotkeyDisplay(settings.allChatKey) + L" / " +
            HotkeyDisplay(settings.teamChatKey) + L" / " + HotkeyDisplay(settings.partyChatKey),
            Style(FontRole::Small, theme::kTextDim));
    ui.Text(si.CutTop(25.0f), L"• Selection stick: " + std::wstring(RadialStickName(settings.radial.stick)), Style(FontRole::Small, theme::kTextDim));
    ui.Text(si.CutTop(25.0f), L"• Enter deadzone: " + std::to_wstring(settings.radial.enterDeadzone), Style(FontRole::Small, theme::kTextDim));
    const auto* p = app_.config().activeProfile();
    ui.Text(si.CutTop(25.0f), L"• Starter profile: " + (p ? p->name : std::wstring(L"Default")), Style(FontRole::Small, theme::kTextDim));
    ui.Text(si.CutTop(25.0f), L"• Sender: adaptive pacing + guarded keystroke retry enabled", Style(FontRole::Small, theme::kTextDim));

    if (ui.Button(Hash("onboard.finish"), nextBtn, L"Open Bindly", {.variant = ButtonVariant::Primary})) {
      app_.chat().SetTestMode(false);
      const bool wasFirstRun = settings.firstRun;
      settings.firstRun = false;
      app_.config().MarkDirty();
      if (!app_.config().SaveNow()) {
        settings.firstRun = wasFirstRun;
        Toast(app_.config().lastError(), ToastKind::Error);
        return;
      }
      onboardingOpen_ = false;
      app_.RebindHotkeys();
    }
  }
}

void MainWindow::ShowTrayMenu() {
  app_.hotkeys().CancelCapture();
  HMENU menu = CreatePopupMenu();
  HMENU profiles = CreatePopupMenu();
  if (!menu || !profiles) { if (menu) DestroyMenu(menu); if (profiles) DestroyMenu(profiles); return; }
  AppendMenuW(menu, MF_STRING, kTrayOpen, L"Open Bindly");
  AppendMenuW(menu, MF_STRING | (app_.config().settings().quickChatEnabled ? MF_CHECKED : 0), kTrayEnable, L"Enable quick chat");
  std::vector<std::wstring> ids;
  for (const auto& profile : app_.config().config().profiles) {
    if (ids.size() >= std::numeric_limits<UINT>::max() - kProfileFirst) break;
    const UINT id = kProfileFirst + static_cast<UINT>(ids.size());
    ids.push_back(profile.id);
    // Menu labels interpret ampersands as accelerators; escape user-provided names.
    std::wstring label;
    for (wchar_t ch : profile.name) { label += ch; if (ch == L'&') label += ch; }
    AppendMenuW(profiles, MF_STRING | (profile.id == app_.config().config().activeProfileId ? MF_CHECKED : 0), id, label.c_str());
  }
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(profiles), L"Active profile");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kTrayExit, L"Exit Bindly");
  POINT pt{}; GetCursorPos(&pt);
  SetForegroundWindow(hwnd_);
  const UINT command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                        pt.x, pt.y, hwnd_, nullptr);
  DestroyMenu(menu);
  PostMessageW(hwnd_, WM_NULL, 0, 0);
  if (command == kTrayOpen) ShowAndFocus();
  else if (command == kTrayEnable) app_.SetMasterEnabled(!app_.config().settings().quickChatEnabled);
  else if (command == kTrayExit) app_.RequestQuit();
  else if (command >= kProfileFirst && static_cast<size_t>(command - kProfileFirst) < ids.size()) {
    app_.chat().CancelCurrent(false);
    if (app_.config().SetActiveProfile(ids[command - kProfileFirst])) ConfigChanged(true);
  }
}

void MainWindow::ApplyDarkFrame() {
  BOOL dark = TRUE;
  DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
  const MARGINS margins{1, 1, 1, 1};
  DwmExtendFrameIntoClientArea(hwnd_, &margins);
  SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}
LRESULT MainWindow::HitTestFrame(POINT point) {
  RECT window{}; GetWindowRect(hwnd_, &window);
  const int border = QueryMetricForDpi(SM_CXSIZEFRAME, dpi_) + QueryMetricForDpi(SM_CXPADDEDBORDER, dpi_);
  if (!IsZoomed(hwnd_)) {
    const bool left = point.x < window.left + border, right = point.x >= window.right - border;
    const bool top = point.y < window.top + border, bottom = point.y >= window.bottom - border;
    if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
    if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
  }
  ScreenToClient(hwnd_, &point);
  RECT client{}; GetClientRect(hwnd_, &client);
  const float scale = renderer_.scale();
  // The whole header bar drags the window, except the caption buttons in its top-right.
  const bool inButtons = point.x >= client.right - 3 * kChromeButtonW * scale && point.y < kChromeButtonH * scale;
  if (!capturing_ && point.y < theme::kCaptionHeight * scale && !inButtons)
    return HTCAPTION;
  return HTCLIENT;
}

void MainWindow::OnMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
  POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
  if (msg == WM_MOUSEWHEEL) ScreenToClient(hwnd_, &pt);
  const float scale = renderer_.scale();
  input_.mouseX = pt.x / scale; input_.mouseY = pt.y / scale;
  input_.mouseInside = true;
  if (!trackingMouse_) {
    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
    trackingMouse_ = TrackMouseEvent(&track) != FALSE;
  }
  switch (msg) {
    case WM_LBUTTONDOWN: SetFocus(hwnd_); SetCapture(hwnd_); input_.leftDown = true; input_.leftPressed = true; break;
    case WM_LBUTTONDBLCLK: SetCapture(hwnd_); input_.leftDown = true; input_.leftPressed = true; input_.leftDoubleClick = true; break;
    case WM_LBUTTONUP: input_.leftDown = false; input_.leftReleased = true; break;
    case WM_RBUTTONDOWN: input_.rightPressed = true; break;
    case WM_MOUSEWHEEL: input_.wheel += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA; break;
    default: break;
  }
  RequestRepaint();
  // Preserve input transitions even when the OS delivers down/up before idle WM_PAINT.
  if (!painting_ && visible()) UpdateWindow(hwnd_);
  if (msg == WM_LBUTTONUP && GetCapture() == hwnd_) ReleaseCapture();
}
void MainWindow::OnKeyDown(WPARAM vk) {
  if (capturing_ || modalDialog_) return;
  input_.keys.push_back({static_cast<uint32_t>(vk), Modifiers()});
  RequestRepaint();
}
void MainWindow::OnChar(wchar_t ch) {
  if (capturing_ || modalDialog_) return;
  if (ch >= 32 || ch == L'\r' || ch == L'\n' || ch == L'\t') input_.chars += ch;
  RequestRepaint();
}

LRESULT CALLBACK MainWindow::WndProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
    self->hwnd_ = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
  const LRESULT result = self->WndProc(hwnd, msg, wParam, lParam);
  if (msg == WM_NCDESTROY) { SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0); self->hwnd_ = nullptr; }
  return result;
}

LRESULT MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (taskbarCreatedMessage_ && msg == taskbarCreatedMessage_) { tray_.Restore(); return 0; }
  switch (msg) {
    case WM_NCCALCSIZE: {
      // Windows maximizes the resize frame past the monitor. Only the part
      // inside rcWork belongs to our borderless client, including at high DPI.
      RECT& client = wParam ? reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0]
                            : *reinterpret_cast<RECT*>(lParam);
      if (IsZoomed(hwnd)) {
        MONITORINFO info{sizeof(MONITORINFO), {}, {}, 0};
        if (GetMonitorInfoW(MonitorFromRect(&client, MONITOR_DEFAULTTONEAREST), &info))
          client = window_layout::MaximizedClient(client, info.rcWork);
      }
      return 0;
    }
    case WM_NCHITTEST: return HitTestFrame(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
    case WM_GETMINMAXINFO: {
      auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
      MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
      if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT& work = monitor.rcWork;
        info->ptMinTrackSize.x = std::min<LONG>(MulDiv(window_layout::minWidth, dpi_, 96), work.right - work.left);
        info->ptMinTrackSize.y = std::min<LONG>(MulDiv(window_layout::minHeight, dpi_, 96), work.bottom - work.top);
      }
      return 0;
    }
    case WM_DPICHANGED: {
      dpi_ = HIWORD(wParam);
      RECT next = *reinterpret_cast<const RECT*>(lParam);
      MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
      if (!IsZoomed(hwnd) && GetMonitorInfoW(MonitorFromRect(&next, MONITOR_DEFAULTTONEAREST), &monitor))
        next = window_layout::Fit(next, monitor.rcWork);
      SetWindowPos(hwnd, nullptr, next.left, next.top, next.right - next.left, next.bottom - next.top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      UpdateCanvasDpi();
      RequestRepaint(); return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE: {
      RECT r{};
      MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
      if (IsIconic(hwnd) || !GetWindowRect(hwnd, &r) ||
          !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) break;
      if (IsZoomed(hwnd)) {
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
      } else {
        const RECT next = window_layout::Fit(r, monitor.rcWork);
        if (!EqualRect(&r, &next))
          SetWindowPos(hwnd, nullptr, next.left, next.top, next.right - next.left, next.bottom - next.top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
      }
      RequestRepaint();
      break;
    }
    case WM_SIZE:
      if (wParam != SIZE_MINIMIZED) {
        UpdateCanvasDpi();
        if (renderer_.valid()) renderer_.Resize(LOWORD(lParam), HIWORD(lParam));
      }
      UpdateTimers(); RequestRepaint(); return 0;
    case WM_SHOWWINDOW: UpdateTimers(); break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: Paint(); return 0;
    case WM_ACTIVATE:
      if (LOWORD(wParam) == WA_INACTIVE) {
        app_.hotkeys().CancelCapture(); ui_.ClearFocus(); input_ = {};
      } else app_.chat().CancelCurrent(false);
      app_.RebindHotkeys(); UpdateTimers(); RequestRepaint(); return 0;
    case WM_KILLFOCUS:
      app_.hotkeys().CancelCapture(); ui_.ClearFocus(); input_ = {}; UpdateTimers(); return 0;
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
    case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_MOUSEWHEEL:
      OnMouseMessage(msg, wParam, lParam); return 0;
    case WM_MOUSELEAVE:
      trackingMouse_ = false; input_.mouseInside = false; input_.mouseX = input_.mouseY = -1;
      RequestRepaint(); return 0;
    case WM_CAPTURECHANGED:
      if (input_.leftDown) { input_.leftDown = false; input_.leftReleased = true; RequestRepaint(); }
      return 0;
    case WM_KEYDOWN: OnKeyDown(wParam); return 0;
    case WM_CHAR: OnChar(static_cast<wchar_t>(wParam)); return 0;
    case WM_SETCURSOR:
      if (LOWORD(lParam) == HTCLIENT) {
        LPCWSTR cursor = MAKEINTRESOURCEW(32512); // IDC_ARROW
        switch (ui_.cursor()) {
          case Context::Cursor::Hand: cursor = MAKEINTRESOURCEW(32649); break; // IDC_HAND
          case Context::Cursor::Text: cursor = MAKEINTRESOURCEW(32513); break; // IDC_IBEAM
          case Context::Cursor::SizeWE: cursor = MAKEINTRESOURCEW(32644); break; // IDC_SIZEWE
          case Context::Cursor::SizeNS: cursor = MAKEINTRESOURCEW(32645); break; // IDC_SIZENS
          default: break;
        }
        SetCursor(LoadCursorW(nullptr, cursor)); return TRUE;
      }
      break;
    case WM_TIMER:
      if (wParam == kAnimTimer && textures_.busy()) {
        std::wstring error;
        if (textures_.Poll(error)) {
          if (error.empty()) overlay_.Sync();
          else Toast(std::move(error), ToastKind::Error);
        }
      }
      if (wParam == kAnimTimer) {
        if (auto error = app_.updateChecker().TakeInstallError(); !error.empty()) Toast(std::move(error), ToastKind::Error);
        if (app_.updateChecker().Status() == net::UpdateStatus::Ready) app_.FinishUpdate();
      }
      if (wParam == kSaveTimer) {
        KillTimer(hwnd, kSaveTimer);
        RequestRepaint();
        if (app_.config().dirty() && !app_.config().SaveNow()) Toast(app_.config().lastError(), ToastKind::Error);
      } else if (wParam == kStatusTimer) {
        ObserveUsage();
        if (!visible()) return 0;
        const auto state = app_.game().Snapshot();
        const auto revision = Logger::Get().revision();
        if (state.running != lastGameStatus_.running || state.foreground != lastGameStatus_.foreground ||
            state.pid != lastGameStatus_.pid || state.title != lastGameStatus_.title || revision != lastLogRevision_) {
          lastGameStatus_ = state; lastLogRevision_ = revision; RequestRepaint();
        }
      } else if ((wParam == kCaretTimer || wParam == kAnimTimer) && visible()) RequestRepaint();
      UpdateTimers(); return 0;
    case WM_CHATTER_EVENT: OnBackgroundEvent(wParam, lParam); return 0;
    case WM_CHATTER_TRAY:
      switch (LOWORD(lParam)) {
        case NIN_SELECT: case NIN_KEYSELECT: ShowAndFocus(); break;
        case WM_CONTEXTMENU: ShowTrayMenu(); break;
        default: break;
      }
      return 0;
    case WM_CHATTER_ACTIVATE: ShowAndFocus(); return 0;
    case WM_SYSCOMMAND:
      if ((wParam & 0xFFF0) == SC_MINIMIZE && app_.config().settings().minimizeToTray) { HideToTray(); return 0; }
      break;
    case WM_EXITSIZEMOVE:
      SaveWindowPosition();
      break;
    case WM_WINDOWPOSCHANGED:
      if (rememberPosition_ && (IsZoomed(hwnd) || app_.config().settings().windowMaximized)) SaveWindowPosition();
      break;
    case WM_CLOSE:
      SaveWindowPosition();
      if (app_.config().settings().closeToTray && tray_.created()) {
        HideToTray();
      } else {
        app_.RequestQuit();
      }
      return 0;
    case WM_QUERYENDSESSION:
      app_.chat().CancelCurrent(false);
      if (app_.config().dirty()) app_.config().SaveNow();
      return TRUE;
    case WM_ENDSESSION: if (wParam) app_.RequestQuit(); return 0;
    case WM_DESTROY: if (!closing_) app_.RequestQuit(); return 0;
    default: break;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}
}  // namespace chatter::ui
