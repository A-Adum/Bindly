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
  {PageId::Dashboard, L"Home", L"Your controls and game status."},
  {PageId::QuickChats, L"My wheels", L"Select a message to edit it. Drag to rearrange."},
  {PageId::Profiles, L"Profiles", L"Keep a different set of wheels for each playstyle."},
  {PageId::Account, L"Account", L"Your wheels and settings work without an account."},
  {PageId::Settings, L"Settings", L"Changes save automatically."},
  {PageId::Calibration, L"Controller", L"Customize your controller and the in-game overlay."},
  {PageId::TestMode, L"Practice", L"Try your wheel without sending a message."},
  {PageId::About, L"About & logs", L"Version, backups and support."},
  {PageId::Mapping, L"Controller", L"Assign keys or mouse buttons across all profiles."},
  {PageId::Community, L"Community", L"Explore shared wheels and controller skins."},
#ifdef BINDLY_FLIPKIT
  {PageId::Mechanics, L"Mechanics", L"Flipkit sequences for offline and online Free Play."},
#endif
};
static_assert(std::size(kPages) == static_cast<size_t>(PageId::Count));

struct NavItem {
  PageId page;
  const wchar_t* glyph;
};
const NavItem kNav[] = {
  {PageId::Dashboard, icon::kHome}, {PageId::QuickChats, icon::kChat},
  {PageId::Calibration, icon::kGame}, {PageId::TestMode, icon::kPlay},
#ifdef BINDLY_FLIPKIT
  {PageId::Mechanics, icon::kBolt},
#endif
  {PageId::Community, icon::kPeople}, {PageId::Settings, icon::kSettings}
};
PageId ParentPage(PageId page) {
  if (page == PageId::Mapping) return PageId::Calibration;
  if (page == PageId::Profiles) return PageId::QuickChats;
  if (page == PageId::About) return PageId::Settings;
  return page;
}
PageId HeaderLink(PageId page) {
  if (page == PageId::QuickChats) return PageId::Profiles;
  if (page == PageId::Settings) return PageId::About;
  return ParentPage(page);
}
Rect HeaderAction(const Rect& bounds) {
  return {bounds.right() - 3 * kChromeButtonW - 162, bounds.y + 15, 138, 34};
}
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
  if (s.firstRun) ShowOnboarding(false);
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
  if (closing_ || modalDialog_ || capturing_ || (onboardingOpen_ && !checkingSend())) return true;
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
  if (page_ == PageId::Calibration) calibration_.OnLeave();
#ifdef BINDLY_FLIPKIT
  if (page_ == PageId::Mechanics) mechanics_.OnLeave();
#endif
  if (toastKind_ == ToastKind::Info || toastKind_ == ToastKind::Success) toastText_.clear();
  if (page == PageId::TestMode && !app_.chat().testMode()) {
    app_.CloseRadialMenu();
    app_.chat().CancelCurrent(false);
    app_.chat().SetTestMode(true);
    app_.RebindHotkeys();
  }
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
    const auto notice = L"Usage analytics are on. You can turn them off in Settings → Privacy.";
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
  if (paintedTestMode_ != app_.chat().testMode()) app_.CloseRadialMenu();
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
  theme::ApplyTheme(app_.config().settings());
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
    const bool flipkit = kind == FileKind::FlipkitSettings;
    const COMDLG_FILTERSPEC filter = png ? COMDLG_FILTERSPEC{L"Controller skin (*.png)", L"*.png"}
                                   : flipkit ? COMDLG_FILTERSPEC{L"Flipkit settings (*.settings)", L"*.settings"}
                                             : COMDLG_FILTERSPEC{L"Bindly profile (*.json)", L"*.json"};
    dialog->SetFileTypes(1, &filter);
    dialog->SetDefaultExtension(png ? L"png" : flipkit ? L"settings" : L"json");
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

void MainWindow::ShowOnboarding(bool sendCheck) {
  if (onboardingOpen_) return;
  onboardingOpen_ = true;
  app_.CloseRadialMenu();
  app_.chat().CancelCurrent(false);
  app_.hotkeys().ReleaseMappings();
  app_.hotkeys().ClearRadialOwner();
  onboarding_ = app_.config().BeginSetup();
  onboardingFallback_ = 0;
  sendCheckOnly_ = sendCheck;
  if (sendCheck) StartSendCheck();
  else app_.RebindHotkeys();
  onboardingDevice_ = kNoDevice;
  onboardingChatKeys_ = onboarding_.chat != SetupDraft(Settings{}).chat;
  onboardingIssue_.clear();
  onboardingPractice_ = {};
  ui_.ClearFocus();
  UpdateTimers();
  RequestRepaint();
}

void MainWindow::StartSendCheck() {
  onboarding_.step = kSendCheckStep;
  sendCheck_ = SendCheck::Waiting;
  // A practice message would prove nothing.
  if (app_.chat().testMode()) app_.chat().SetTestMode(false);
  sendCheckFrom_ = app_.chat().LastSend().id;
  app_.RebindHotkeys();
  UpdateTimers();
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
void MainWindow::OnBackgroundEvent(WPARAM tag, LPARAM slotId) {
  switch (static_cast<ChatterEvent>(tag)) {
    case ChatterEvent::MessageSent:
      if (const auto* profile = app_.config().activeProfile()) {
        RecordFavorite(app_.config().config().favoriteSends[profile->id], *profile, static_cast<uint32_t>(slotId));
        app_.config().MarkPlacementDirty();
        ScheduleSave();
      }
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
    case ChatterEvent::MatchEnded: app_.OnMatchEnded(); break;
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
  // Mechanics shows the worker's live status, a preview playhead and polled key capture.
  const bool liveController = page_ == PageId::TestMode ||
#ifdef BINDLY_FLIPKIT
                              page_ == PageId::Mechanics ||
#endif
                              (page_ == PageId::Calibration && calibration_.NeedsAnimation()) ||
                              (page_ == PageId::Mapping && app_.hotkeys().ConnectedGamepadCount() > 0);
  update(kAnimTimer, textures_.busy() || app_.updateChecker().busy() || (shown && ((page_ == PageId::Community && community_.busy()) ||
      app_.chat().NeedsAnimation() || GetTickCount64() < toastUntilMs_ ||
      capturing_ || controllerEditorOpen_ || liveController || (onboardingOpen_ && !checkingSend()) || ui_.tooltipPending())), animTimerOn_, 33);
  update(kStatusTimer, shown || UsageAnalytics::Get().Enabled(), statusTimerOn_, 1000);
}

void MainWindow::Paint() {
  PAINTSTRUCT ps{};
  BeginPaint(hwnd_, &ps);
  if (!painting_ && visible() && renderer_.Begin()) {
    painting_ = true;
    theme::ApplyTheme(app_.config().settings());
    ui_.BeginFrame(renderer_, input_);
    input_.ClearTransient();
    DrawFrame(ui_);
    ui_.EndFrame();
    renderer_.End();
    painting_ = false;
    if (paintedTestMode_ != app_.chat().testMode()) {
      app_.CloseRadialMenu();
      paintedTestMode_ = app_.chat().testMode();
      app_.RebindHotkeys();
    }
    UpdateTimers();
    if (ui_.repaintRequested()) RequestRepaint();
  }
  EndPaint(hwnd_, &ps);
}

bool MainWindow::PageModalOpen() const {
  switch (page_) {
    case PageId::QuickChats: return quickChats_.modalOpen();
    case PageId::Profiles: return profiles_.modalOpen();
    case PageId::Settings: return settings_.modalOpen();
    case PageId::Calibration: return calibration_.modalOpen();
    case PageId::Community: return community_.modalOpen();
    case PageId::About: return about_.modalOpen();
#ifdef BINDLY_FLIPKIT
    case PageId::Mechanics: return mechanics_.modalOpen();
#endif
    default: return false;
  }
}

void MainWindow::DrawFrame(Context& ui) {
  const Rect bounds = ui.bounds();
  ui.FillRect(bounds, theme::kBackground);
  const bool hasModal = capturing_ || controllerEditorOpen_ || onboardingOpen_;
  const bool pageModal = PageModalOpen();
  if (hasModal || pageModal) ui.BeginInert();
  if (ui.ConsumeKey('F', Mod::Ctrl)) {
    NavigateTo(PageId::Settings);
    settings_.FocusSearch(ui);
  }
  if (ui.ConsumeKey(VK_F1)) {
    NavigateTo(PageId::Settings);
    settings_.OpenTroubleshooting(ui);
  }
  for (size_t i = 0; i < std::size(kNav); ++i) {
    if (ui.ConsumeKey(static_cast<uint32_t>('1' + i), Mod::Ctrl)) NavigateTo(kNav[i].page);
  }
  Rect content = bounds;
  DrawHeader(ui, content.CutTop(theme::kCaptionHeight));
  const Rect footer = content.CutBottom(theme::kFooterHeight);
  DrawSidebar(ui, content.CutLeft(window_layout::RailWidth(bounds.w)));
  DrawFooter(ui, footer);
  if (pageModal && !hasModal) ui.EndInert();
  auto ctx = app_.pageContext();
  // Pages and their sub-views rise into place; the key changes with what is on screen.
  const uint64_t view = page_ == PageId::QuickChats ? quickChats_.view() :
                        page_ == PageId::Community ? community_.view() :
                        page_ == PageId::Account ? account_.view() : 0;
  ui.PushClip(content);
  const size_t fx = ui.Enter(Id2("page.view", static_cast<uint64_t>(page_) << 40 | view), 0, 5);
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
#ifdef BINDLY_FLIPKIT
    case PageId::Mechanics: mechanics_.Draw(ui, content, ctx, app_.mechanics()); break;
#endif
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
  const float rail = window_layout::RailWidth(r.w);
  ui.FillRect(r.withW(rail), theme::kSidebar);
  ui.VLine(r.x + rail - 0.5f, r.y, r.bottom());
  if (logo_) {
    const float ratio = rail < 100 ? 0.58f : .88f;
    const float x = r.x + (rail - kLogoWidth * ratio) * .5f;
    const float y = r.y + r.h * (1 - ratio) * .5f;
    if (app_.config().settings().surfaceTheme == 3)
      ui.FillRound({x - 3, y, kLogoWidth * ratio + 6, r.h * ratio}, 9, Rgb(0x17191D));
    D2D1_MATRIX_3X2_F previous;
    logoContext_->GetTransform(&previous);
    logoContext_->SetTransform(D2D1::Matrix3x2F::Scale(ratio, ratio) * D2D1::Matrix3x2F::Translation(x,y));
    logoContext_->DrawSvgDocument(logo_.get());
    logoContext_->SetTransform(previous);
  } else ui.Text(r.withW(rail), L"Bindly", Style(FontRole::Heading, theme::kText, Align::Center));
  const PageInfo& info = kPages[static_cast<size_t>(page_)];
  const float textX = r.x + rail + theme::kPagePadding;
  const PageId link = HeaderLink(page_);
  const Rect action = HeaderAction(r);
  const float titleEnd = link == page_ ? r.right() - 3 * kChromeButtonW : action.x;
  const float textW = std::max(0.0f, titleEnd - theme::kPagePadding - textX);
  if (link != page_ && ui.Button(Hash("header.link"), action, kPages[static_cast<size_t>(link)].title,
      {.variant = ButtonVariant::Outline, .icon = link == PageId::Profiles ? icon::kPeople :
        link == PageId::About ? icon::kInfo : icon::kLeft})) NavigateTo(link);
  const size_t fx = ui.Enter(Id2("page.title", static_cast<uint64_t>(page_)), -5, 0);
  ui.Text({textX, r.y + 7, textW, 28}, info.title, Style(FontRole::Title));
  ui.Text({textX, r.y + 35, textW, 19}, info.subtitle, Style(FontRole::Small, theme::kTextDim));
  ui.EndFx(fx);

  // A first launch can be interrupted and resumed with the window controls.
  const bool setup = onboardingOpen_ && !capturing_ && !controllerEditorOpen_;
  if (setup) ui.EndInert();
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
                        !capturing_ && !controllerEditorOpen_ && !PageModalOpen();
  if (closeHot) ui.FillRect(close, Rgb(0xC42B1C));
  if (ui.IconButton(Hash("caption.close"), close, icon::kClose, chrome))
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
  if (setup) ui.BeginInert();
}

void MainWindow::DrawSidebar(Context& ui, const Rect& r) {
  ui.FillRect(r, theme::kSidebar);
  ui.VLine(r.right() - 0.5f, r.y, r.bottom());
  Rect list = r.inset(10, 14);
  const bool compact = r.w < 100;
  ui.NavHighlight();
  auto nav = [&](PageId page, const wchar_t* glyph, Rect row) {
    if (ui.NavItem(Id2("sidebar.page", static_cast<uint64_t>(page)), row, glyph,
                   kPages[static_cast<size_t>(page)].title, ParentPage(page_) == page))
      NavigateTo(page);
  };
  for (const auto& item : kNav) {
    if (item.page == PageId::Settings) break;
    nav(item.page, item.glyph, list.CutTop(42));
    list.CutTop(4);
  }
  if (!compact)
    ui.Text(list.CutBottom(24).inset(10,0), L"Bindly " BINDLY_VERSION_STRING, Style(FontRole::Small, theme::kTextMuted));
  Rect help = list.CutBottom(40);
  if (ui.Button(Hash("sidebar.help"), help, compact ? L"" : L"Fix a problem",
      {.variant=ButtonVariant::Ghost, .icon=icon::kInfo, .align=compact ? Align::Center : Align::Left,
       .tooltip=L"Troubleshooting and support (F1)"})) {
    NavigateTo(PageId::Settings);
    settings_.OpenTroubleshooting(ui);
  }
  if (app_.auth().configured()) nav(PageId::Account, icon::kPerson, list.CutBottom(42));
  nav(PageId::Settings, icon::kSettings, list.CutBottom(42));
  list.CutBottom(10);
  ui.HLine(list.x + 5, list.right() - 5, list.bottom());
  const auto update = app_.updateChecker().GetInfo();
  if (update.status == net::UpdateStatus::UpdateAvailable || update.status == net::UpdateStatus::Downloading ||
      update.status == net::UpdateStatus::Ready) {
    const auto label = update.status == net::UpdateStatus::UpdateAvailable ? L"Update available" :
        update.status == net::UpdateStatus::Ready ? L"Restarting…" : L"Downloading…";
    if (ui.Button(Hash("sidebar.update"), list.CutBottom(54).centeredV(36), compact ? L"" : label,
          {.variant=ButtonVariant::Outline, .icon=icon::kRefresh, .tooltip=label})) {
      NavigateTo(PageId::Settings);
      settings_.OpenUpdates(ui);
    }
  }
}

void MainWindow::DrawFooter(Context& ui, const Rect& r) {
  ui.FillRect(r, theme::kCaption);
  ui.HLine(r.x, r.right(), r.y + 0.5f);
  Rect bar = r.inset(18, 8);

  // Right: master switch, then the active profile. Both are things you change mid-session.
  Rect toggle = bar.CutRight(44);
  bool enabled = app_.config().settings().quickChatEnabled;
  if (ui.Toggle(Hash("footer.master"), toggle, &enabled)) app_.SetMasterEnabled(enabled);
  bar.CutRight(8);
  ui.Text(bar.CutRight(84), L"Quick chat", Style(FontRole::BodyStrong, theme::kText, Align::Right));
  bar.CutRight(18);
  auto& config = app_.config().config();
  if (!config.profiles.empty()) {
    if (profileRevision_ != app_.config().revision()) {
      profileNames_.clear();
      profileOrder_.clear();
      for (bool favorite : {true, false}) {
        for (size_t i = 0; i < config.profiles.size(); ++i) {
          const auto& p = config.profiles[i];
          if (config.favoriteProfileIds.contains(p.id) != favorite) continue;
          profileOrder_.push_back(i);
          profileNames_.push_back(favorite ? L"★  " + p.name : p.name);
        }
      }
      profileRevision_ = app_.config().revision();
    }
    int active = 0;
    for (size_t i = 0; i < profileOrder_.size(); ++i)
      if (config.profiles[profileOrder_[i]].id == config.activeProfileId) active = static_cast<int>(i);
    Rect drop = bar.CutRight(184);
    if (ui.Dropdown(Hash("footer.profile"), drop, &active, profileNames_)) {
      app_.chat().CancelCurrent(false);
      app_.config().SetActiveProfile(config.profiles[profileOrder_[active]].id);
      ConfigChanged(true);
    }
    bar.CutRight(8);
    ui.Text(bar.CutRight(48), L"Profile", Style(FontRole::Small, theme::kTextDim, Align::Right));
    bar.CutRight(12);
  }

  if (app_.chat().testMode() && page_ != PageId::TestMode && page_ != PageId::Dashboard) {
    if (ui.Button(Hash("footer.exitPractice"), bar.CutRight(128), L"Exit practice", {.variant=ButtonVariant::Outline})) {
      app_.CloseRadialMenu();
      app_.chat().SetTestMode(false);
      ConfigChanged(true);
    }
    bar.CutRight(16);
  } else {
    const bool dirty = app_.config().dirty();
    const bool failed = dirty && !app_.config().lastError().empty();
    ui.Text(bar.CutRight(122), failed ? L"Not saved" : dirty ? L"Saving…" : L"Changes saved",
            Style(FontRole::Small, failed ? theme::kDanger : theme::kTextMuted, Align::Right));
    bar.CutRight(12);
  }
  // Left: one status line, coloured by what it means for sending.
  std::wstring status;
  D2D1_COLOR_F color = theme::kTextMuted;
  bool idle = false;
  if (app_.chat().testMode()) { status = L"Practice is on. Nothing goes to the game."; color = theme::kWarning; }
  else if (!app_.bindingIssue().empty()) {
    if (ui.Button(Hash("footer.fix"), bar.CutLeft(216), L"Check your shortcuts",
                  {.variant=ButtonVariant::Ghost, .icon=icon::kWarning, .align=Align::Left,
                   .tooltip=app_.bindingIssue().c_str()})) OpenControls();
    return;
  }
  else if (!enabled) { status = L"Quick chat is off"; idle = true; }
  else if (lastGameStatus_.running && bindingsSuspended()) status = L"Shortcuts paused while you edit";
  else if (lastGameStatus_.foreground) { status = L"Ready to send in Rocket League"; color = theme::kSuccess; }
  else if (lastGameStatus_.running) { status = L"Switch to Rocket League to send"; color = theme::kWarning; }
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
  const float width = std::clamp(std::ceil(ui.Measure(toastText_, FontRole::Body).width) + 58.0f,
                                 172.0f, std::min(420.0f, body.w - 32));
  const float textH = ui.Measure(toastText_, FontRole::Body, width - 54, true).height;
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
  if (checkingSend()) {
    DrawSendCheck(ui, bounds);
    return;
  }
  auto& config = app_.config();
  const auto& settings = config.settings();
  const auto* profile = config.activeProfile();
  auto& draft = onboarding_;
  const auto diag = draft.step == 0 ? ControllerDiagnostics{} : app_.hotkeys().GamepadDiagnostics();
  static const SetupDraft defaults(Settings{});

  auto checkpoint = [this] {
    if (!app_.config().SaveSetupProgress(onboarding_))
      Toast(L"Could not save setup progress. You can still finish setup.", ToastKind::Warning);
  };
  auto go = [&](int step) {
    draft.step = step;
    onboardingPractice_ = {};
    onboardingIssue_.clear();
    ui.ClearFocus();
    checkpoint();
    ui.RequestRepaint();
  };
  auto close = [&](bool apply, bool edit) {
    if (!config.FinishSetup(apply ? &draft : nullptr)) {
      Toast(config.lastError(), ToastKind::Error);
      return;
    }
    onboardingOpen_ = false;
    onboardingPractice_ = {};
    app_.hotkeys().ClearRadialOwner();
    ui.ClearFocus();
    input_ = {};
    app_.RebindHotkeys();
    if (apply) {
      overlay_.Sync();
      NavigateTo(edit ? PageId::QuickChats : PageId::Dashboard);
    }
    if (!config.lastError().empty()) Toast(config.lastError(), ToastKind::Warning);
    ui.RequestRepaint();
  };

  // Detect on connection, not every frame: the player can correct the labels
  // for a third-party pad without auto-detection immediately changing them back.
  if (draft.step == 1 && diag.instanceId != onboardingDevice_) {
    onboardingDevice_ = diag.instanceId;
    if (diag.present) {
      const auto named = [&](const wchar_t* text) { return StrStrIW(diag.name.c_str(), text) != nullptr; };
      if (diag.playStation || named(L"DualSense") || named(L"DualShock") || named(L"PlayStation") ||
          named(L"PS4") || named(L"PS5") || named(L"PS3") || named(L"Sony") ||
          _wcsicmp(diag.name.c_str(), L"Wireless Controller") == 0)
        draft.style = 1;
      else if (named(L"Xbox") || named(L"XInput")) draft.style = 0;
      checkpoint();
    }
  }
  // GameCube pads and arcade sticks have no stick click to hold.
  if (diag.present && draft.open.isGamepad() && (draft.open.gamepadButtons & ~diag.available)) {
    if (const uint32_t button = DefaultWheelButton(diag.available)) {
      draft.open = {InputDevice::Gamepad, 0, 0, button};
      onboardingFallback_ = button;
      onboardingIssue_.clear();
      checkpoint();
    }
  }
  const auto& open = draft.open;
  const bool replaced = onboardingFallback_ && open.isGamepad() && open.gamepadButtons == onboardingFallback_;
  const auto label = open == defaults.open ? std::wstring(draft.style ? L"the left stick button (L3)" : L"the left stick button (LS)")
                   : open.isGamepad() ? GamepadButtonDisplay(open.gamepadButtons, draft.style)
                                      : HotkeyDisplay(open);
  auto conflict = [&]() -> std::wstring {
    if (!open.valid()) return L"Choose a button to open the wheel.";
    if (auto error = ValidateHotkey(open); !error.empty()) return error;
    if (open == settings.cancelHotkey) return L"That button cancels a message. Choose another button.";
    if (open == settings.nextProfileHotkey || open == settings.prevProfileHotkey)
      return L"That button switches profiles. Choose another button.";
    if (settings.mappingsEnabled) {
      for (size_t i = 0; i < settings.buttonMap.size(); ++i) {
        const auto vk = settings.buttonMap[i].vk;
        if (vk && (open.isGamepad() ? open.gamepadButtons == kMappingButtons[i] : open == Hotkey{vk}))
          return L"That button already has a mapping. Choose another or change it in Controller.";
      }
    }
    const auto issue = ValidateRadialControls({open.isGamepad(), open.gamepadButtons,
        ResolveRadialNextButtons(settings, profile), ResolveRadialPrevButtons(settings, profile),
        settings.radialConfirmButtons, profile && profile->wheels.size() > 1});
    if (issue == RadialControlIssue::NextIsActivation || issue == RadialControlIssue::PrevIsActivation)
      return L"That button switches wheels. Choose another button to open the wheel.";
    if (issue == RadialControlIssue::ConfirmIsActivation)
      return L"That button confirms a message. Choose another button to open the wheel.";
    if (issue != RadialControlIssue::None) return RadialControlIssueText(issue);
    for (size_t i = 0; i < draft.chat.size(); ++i) {
      const auto& key = draft.chat[i];
      if (!key.valid() || key.isGamepad() || IsMouseVk(key.vk) || !ValidateHotkey(key).empty())
        return L"Choose a keyboard key for each chat channel.";
      if (key == open || key == settings.cancelHotkey || key == settings.nextProfileHotkey ||
          key == settings.prevProfileHotkey)
        return L"A chat key also controls Bindly. Change the key or choose a different wheel button.";
      for (size_t j = 0; j < i; ++j)
        if (draft.chat[j] == key) return L"Use a different key for each chat channel.";
    }
    return {};
  };
  const auto warning = draft.step >= 2 ? conflict() : std::wstring{};
  if (draft.step > 2 && !warning.empty()) go(2);

  // Check a newly chosen keyboard shortcut only on Continue or Finish. Don't
  // disturb the user's live registrations while they're editing the draft.
  auto available = [&] {
    if (open.isGamepad() || IsMouseVk(open.vk)) return true;
    for (const auto& active : app_.hotkeys().status())
      if (active.registered && active.key == open) return true;
    constexpr int probe = 0xBF01;
    if (RegisterHotKey(hwnd_, probe, open.mods | MOD_NOREPEAT, open.vk)) {
      UnregisterHotKey(hwnd_, probe);
      return true;
    }
    go(2);
    onboardingIssue_ = L"Windows or another app already uses that key. Choose a different one.";
    return false;
  };

  Rect inner = ui.Modal(bounds, 792, 566);
  Rect top = inner.CutTop(38);
  ui.Text(top.CutLeft(106), L"Step " + std::to_wstring(draft.step + 1) + L" of " + std::to_wstring(kSendCheckStep + 1),
          {FontRole::BodyStrong, theme::kTextDim});
  ui.ProgressBar(top.CutLeft(138).centeredV(5), float(draft.step + 1) / (kSendCheckStep + 1), theme::kAccent);
  const bool skip = ui.Button(Hash("setup.skip"), top.CutRight(126), config.settings().firstRun
      ? L"Skip setup" : L"Cancel", {.variant = ButtonVariant::Ghost,
          .tooltip = L"Close without applying changes. You can run setup again from Home."});
  if (skip || ui.ConsumeKey(VK_ESCAPE)) {
    if (!skip && onboardingPractice_.holding()) onboardingPractice_ = {};
    else close(false, false);
    return;
  }

  Rect footer = inner.CutBottom(42);
  inner.CutBottom(16);
  ui.HLine(footer.x, footer.right(), footer.y - 14);
  Rect next = footer.CutRight(196);
  footer.CutRight(10);
  const auto stepId = static_cast<uint64_t>(draft.step);
  ui.Enter(Id2("setup.step", stepId), 8, 0);
  const wchar_t* titles[] = {L"Welcome to Bindly", L"Connect your controller", L"Choose your wheel button",
                             L"Try your wheel", L"Review your controls"};
  ui.Text(inner.CutTop(54), titles[draft.step], {FontRole::Large});
  inner.CutTop(4);
  const float height = std::max(330.0f, inner.h);
  const float scroll = ui.BeginScroll(Id2("setup.scroll", stepId), inner, height);
  Rect body{inner.x, inner.y - scroll, inner.w - (height > inner.h ? 12.0f : 0.0f), height};
  Rect picture = body.CutLeft(body.w * 0.49f);
  body.CutLeft(22);
  const TextStyle copy{FontRole::Body, theme::kTextDim, Align::Left, true, true};
  auto controller = [&](Rect area, uint32_t* selection = nullptr) {
    ui.Controller(area, draft.style, settings.controllerSkins[draft.style], textures_.Get(draft.style),
                  diag, selection);
  };
  auto drawWheel = [&](int selected) {
    const auto index = profile && !profile->wheels.empty()
        ? std::clamp(ResolveRadialStartWheel(settings, profile), 0, int(profile->wheels.size()) - 1) : -1;
    const auto* wheel = index < 0 ? nullptr : &profile->wheels[static_cast<size_t>(index)];
    if (!wheel || std::none_of(wheel->slots.begin(), wheel->slots.end(),
                              [](const auto& slot) { return slot.enabled && slot.hasMessage(); })) {
      // Empty custom profiles can still practice without inserting sample slots.
      static const auto sample = [] {
        auto stock = MakeDefaultConfig();
        return std::move(stock.profiles.front().wheels.front());
      }();
      wheel = &sample;
    }
    ui.BeginInert();
    TestPage::DrawWheel(ui, picture, *wheel, Id2("setup.wheel", stepId), selected);
    ui.EndInert();
    return wheel;
  };

  const wchar_t* nextLabel = L"Continue";
  bool success = false;
  if (draft.step == 0) {
    drawWheel(0);
    Rect intro = body.centeredV(200);
    ui.Text(intro.CutTop(64), L"Quick chat without typing", {FontRole::Title, theme::kText, Align::Left, true, true});
    ui.Text(intro.CutTop(74), L"Hold a button, point at a message and release to send it in Rocket League.", copy);
    ui.Text(intro.CutTop(58), L"Pick your button and try it here first. You don't need an account or a running game.", copy);
    if (UsageAnalytics::Get().Enabled())
      ui.Text(body.CutBottom(54),
              L"Usage reports are on. Turn them off in Settings → Privacy.",
              {FontRole::Small, theme::kTextDim, Align::Left, true, true});
    nextLabel = L"Get started";
  } else if (draft.step == 1) {
    controller(picture.inset(2));
    Rect info = body.centeredV(246);
    Rect status = info.CutTop(32);
    ui.StatusDot(status.x + 5, status.cy(), diag.present ? theme::kSuccess : theme::kWarning);
    status.CutLeft(19);
    ui.Text(status, diag.present ? L"Controller connected" : L"No controller detected", {FontRole::Heading});
    ui.Text(info.CutTop(62), diag.present ? diag.name : L"Plug it in or pair it with Windows over Bluetooth.", copy);
    ui.Text(info.CutTop(62), replaced ? L"This controller doesn't have the usual wheel button, so Bindly picked " + label + L"."
                           : diag.present ? std::wstring(L"Press a button or move a stick to see it light up.")
                                          : L"You can connect it later and use your mouse to practice now.", copy);
    ui.Text(info.CutTop(38), L"Button labels", {FontRole::BodyStrong});
    static const std::vector<std::wstring> styles{L"Xbox", L"PlayStation"};
    if (ui.Segmented(Hash("setup.style"), info.CutTop(40), &draft.style, styles)) checkpoint();
    if (!diag.present) nextLabel = L"Continue without one";
  } else if (draft.step == 2) {
    auto changeKey = [this, checkpoint](Hotkey& target, bool chatKey) {
      BeginBindCapture([this, checkpoint, &target, chatKey](bool ok, Hotkey key) {
        if (!ok || !onboardingOpen_) return;
        onboardingIssue_ = ValidateHotkey(key);
        if (chatKey && (key.isGamepad() || IsMouseVk(key.vk)))
          onboardingIssue_ = L"Press the keyboard key that opens this chat channel.";
        if (!onboardingIssue_.empty()) return;
        target = key;
        checkpoint();
      });
    };
    Rect art = picture;
    ui.Text(art.CutBottom(60), diag.present
              ? L"Click a button in the picture or choose Record and press the button you want."
              : L"No controller? Choose Record and press a keyboard key or a side button on your mouse.",
            {FontRole::Body, theme::kTextDim, Align::Center, true, true});
    uint32_t selected = open.gamepadButtons;
    controller(art.inset(4), &selected);
    if (selected != open.gamepadButtons) {
      draft.open = {InputDevice::Gamepad, 0, 0, selected ^ open.gamepadButtons};
      onboardingIssue_.clear();
      checkpoint();
    }

    Rect choices = body.centeredV(330);
    ui.Text(choices.CutTop(54), (open.isGamepad() ? L"Hold " : L"Press ") + label,
            {FontRole::Heading, theme::kText, Align::Left, true, true});
    Rect actions = choices.CutTop(40);
    if (ui.Button(Hash("setup.capture"), actions.CutLeft(128), L"Record", {.icon = icon::kGame}))
      changeKey(draft.open, false);
    actions.CutLeft(8);
    if (ui.Button(Hash("setup.default"), actions, L"Use left stick button",
                  {.variant = ButtonVariant::Outline, .enabled = !diag.present || (diag.available & Pad::LeftThumb) != 0})) {
      draft.open = defaults.open;
      onboardingIssue_.clear();
      checkpoint();
    }
    choices.CutTop(8);
    if (ui.Checkbox(Hash("setup.chat"), choices.CutTop(42), &onboardingChatKeys_, L"I've changed my chat keys")) {
      if (!onboardingChatKeys_) draft.chat = defaults.chat;
      onboardingIssue_.clear();
      checkpoint();
    }
    if (onboardingChatKeys_) {
      for (size_t i = 0; i < draft.chat.size(); ++i) {
        Rect row = choices.CutTop(44);
        ui.Text(row.CutLeft(108), ChannelDisplayName(static_cast<ChatChannel>(i)), {FontRole::BodyStrong});
        if (ui.Button(Id2("setup.key", i), row.centeredV(38), HotkeyDisplay(draft.chat[i]),
                      {.icon = icon::kKeyboard, .tooltip = L"Record the key you use in Rocket League."}))
          changeKey(draft.chat[i], true);
      }
    } else {
      ui.Text(choices.CutTop(54), L"Rocket League defaults: T for all chat, Y for team and U for party.", copy);
    }
    ui.Text(choices, !onboardingIssue_.empty() ? onboardingIssue_ : warning,
            {FontRole::Body, theme::kWarning, Align::Left, true, true});
    nextLabel = L"Try my wheel";
  } else if (draft.step == 3) {
    auto& practice = onboardingPractice_;
    const auto tuning = ResolveRadialTuning(settings, profile);
    if (GetForegroundWindow() == hwnd_)
      practice.Update(ui, picture, inner, diag, open, tuning, Modifiers());
    else practice = {};
    const int selected = practice.selection();
    const auto* wheel = drawWheel(selected);
    const auto* slot = selected >= 0 && size_t(selected) < wheel->slots.size() ? &wheel->slots[size_t(selected)] : nullptr;
    const bool usable = slot && slot->enabled && slot->hasMessage();
    success = practice.released && usable;
    Rect tips = body.centeredV(296);
    if (open.isGamepad() && !diag.present) {
      ui.Text(tips.CutTop(54), L"Try it with your mouse", {FontRole::Heading});
      ui.Text(tips.CutTop(68), L"Drag from the middle of the wheel to a message and let go.", copy);
      ui.Text(tips.CutTop(62), L"When you connect your controller, hold " + label + L" to open the wheel.", copy);
    } else {
      ui.Text(tips.CutTop(54), L"Hold " + label, {FontRole::Heading, theme::kText, Align::Left, true, true});
      ui.Text(tips.CutTop(68), open.isGamepad()
          ? (tuning.stick == RadialStick::Left ? L"Aim with the left stick, then release the button while pointing."
                                               : L"Aim with the right stick, then release the button while pointing.")
          : L"Point at a message with your mouse. Click to confirm, just like in the game.", copy);
      ui.Text(tips.CutTop(62), L"Mouse only? Drag from the middle of the wheel to a message and let go.", copy);
    }
    ui.HLine(tips.x, tips.right(), tips.y + 6);
    tips.CutTop(16);
    ui.Text(tips.CutTop(48), usable ? (slot->primaryMessage().empty() ? slot->name : slot->primaryMessage())
        : practice.released ? L"No message selected. Try again." : practice.holding() ? L"Point at a message" : L"Practice only",
        {FontRole::Heading, success ? theme::kSuccess : theme::kText, Align::Left, true, true});
    ui.Text(tips, success ? L"That worked! Nothing was sent to the game." : L"Bindly won't type in the game during setup.", copy);
    if (!success) nextLabel = L"Skip practice";
  } else {
    const auto* wheel = drawWheel(kRadialNoSector);
    Rect summary = body.centeredV(306);
    ui.Text(summary.CutTop(32), profile ? profile->name : L"My wheels", {FontRole::Heading});
    const bool sample = !profile || std::none_of(profile->wheels.begin(), profile->wheels.end(),
                                                [wheel](const auto& page) { return &page == wheel; });
    ui.Text(summary.CutTop(58), sample ? L"The sample is for practice. Add messages to your wheel in My wheels."
                                      : L"Opening wheel: " + wheel->name, copy);
    ui.Text(summary.CutTop(72), open.isGamepad()
        ? L"Hold " + label + (ResolveRadialTuning(settings, profile).stick == RadialStick::Left
            ? L", aim with the left stick and release." : L", aim with the right stick and release.")
        : L"Press " + label + L", point at a message and click to send it.",
        {FontRole::BodyStrong, theme::kText, Align::Left, true, true});
    ui.Text(summary.CutTop(54), L"All: " + HotkeyDisplay(draft.chat[0]) + L"     Team: " + HotkeyDisplay(draft.chat[1]) +
            L"     Party: " + HotkeyDisplay(draft.chat[2]), copy);
    ui.Text(summary.CutTop(48), L"Keep Bindly running while you play. You can minimize the window.", copy);
    if (!settings.quickChatEnabled || !settings.enableRadialMenu)
      ui.Text(summary, L"Quick chat is off. Turn it on before playing.", {FontRole::Body, theme::kWarning, Align::Left, true, true});
    else if (open.isGamepad() && !diag.present)
      ui.Text(summary, L"Connect your controller before playing, or go back and record a keyboard shortcut.",
              {FontRole::Body, theme::kWarning, Align::Left, true, true});
  }
  ui.EndScroll();

  const bool idle = !onboardingPractice_.holding();
  if (draft.step > 0 && ui.Button(Hash("setup.back"), footer.CutLeft(104), L"Back", {.enabled = idle})) {
    go(draft.step - 1);
    return;
  }
  if (draft.step == 4 && ui.Button(Hash("setup.edit"), footer.CutRight(182), L"Edit my messages",
                                  {.variant = ButtonVariant::Outline})) {
    if (available()) close(true, true);
    return;
  }
  const auto variant = draft.step == 3 && !success ? ButtonVariant::Outline : ButtonVariant::Primary;
  if (ui.Button(Id2("setup.next", stepId), next, nextLabel,
                {.variant = variant, .enabled = idle && warning.empty()})) {
    if (draft.step == 4) {
      if (!available()) return;
      // Save first: the check sends with the real controls, and quitting during it loses nothing.
      if (!config.FinishSetup(&draft)) {
        Toast(config.lastError(), ToastKind::Error);
        return;
      }
      if (!config.lastError().empty()) Toast(config.lastError(), ToastKind::Warning);
      overlay_.Sync();
      app_.hotkeys().ClearRadialOwner();
      ui.ClearFocus();
      StartSendCheck();
      ui.RequestRepaint();
    } else if (draft.step != 2 || available()) go(draft.step + 1);
  }
}

void MainWindow::DrawSendCheck(Context& ui, const Rect& bounds) {
  auto& settings = app_.config().settings();
  const auto report = app_.chat().LastSend();
  const bool attempted = report.id > sendCheckFrom_;
  // A new attempt from the game counts as the retry, without another click here.
  if (sendCheck_ == SendCheck::Fixing && attempted) sendCheck_ = SendCheck::Waiting;
  const bool passed = sendCheck_ == SendCheck::Passed;
  const auto key = settings.radialHotkey.isGamepad()
      ? GamepadButtonDisplay(settings.radialHotkey.gamepadButtons, settings.controllerNamingStyle)
      : HotkeyDisplay(settings.radialHotkey);

  Rect inner = ui.Modal(bounds, 792, 566);
  Rect top = inner.CutTop(38);
  if (sendCheckOnly_) {
    ui.Text(top, L"Send check", {FontRole::BodyStrong, theme::kTextDim});
  } else {
    ui.Text(top.CutLeft(106), L"Step " + std::to_wstring(kSendCheckStep + 1) + L" of " + std::to_wstring(kSendCheckStep + 1),
            {FontRole::BodyStrong, theme::kTextDim});
    ui.ProgressBar(top.CutLeft(138).centeredV(5), 1, theme::kAccent);
  }
  Rect footer = inner.CutBottom(42);
  inner.CutBottom(16);
  ui.HLine(footer.x, footer.right(), footer.y - 14);
  if (ui.Button(Hash("check.finish"), footer.CutRight(196), passed ? L"Finish" : L"Check later",
                {.variant = passed ? ButtonVariant::Primary : ButtonVariant::Outline}) || ui.ConsumeKey(VK_ESCAPE)) {
    onboardingOpen_ = false;
    app_.CloseRadialMenu();
    app_.hotkeys().ClearRadialOwner();
    ui.ClearFocus();
    input_ = {};
    app_.RebindHotkeys();
    if (!sendCheckOnly_) NavigateTo(PageId::Dashboard);
    ui.RequestRepaint();
    return;
  }
  if (!sendCheckOnly_ && ui.Button(Hash("check.back"), footer.CutLeft(104), L"Back")) {
    app_.CloseRadialMenu();
    onboarding_ = SetupDraft(settings);  // a chat key may have been fixed here
    onboarding_.step = kSendCheckStep - 1;
    onboardingChatKeys_ = onboarding_.chat != SetupDraft(Settings{}).chat;
    app_.RebindHotkeys();
    ui.ClearFocus();
    ui.RequestRepaint();
    return;
  }

  ui.Enter(Id2("check.state", static_cast<uint64_t>(sendCheck_) << 1 | uint64_t{attempted}), 8, 0);
  auto title = [&](std::wstring_view text) { ui.Text(inner.CutTop(54), text, {FontRole::Large}); };
  auto paragraph = [&](std::wstring_view text, const D2D1_COLOR_F& color = theme::kTextDim) {
    const float height = ui.Measure(text, FontRole::Body, inner.w, true).height;
    ui.Text(inner.CutTop(height + 8), text, {FontRole::Body, color, Align::Left, false, true, false});
  };

  if (passed) {
    title(L"You're ready");
    paragraph(L"Your chats reach Rocket League. Keep Bindly running while you play.");
    inner.CutTop(12);
    paragraph(settings.radialHotkey.isGamepad()
        ? L"Hold " + key + L", point at a message and let go. Center the stick before letting go to cancel."
        : L"Press " + key + L", point at a message and click to send it.", theme::kText);
    if (settings.favoritesWheel)
      paragraph(L"After you send three different lines, a Favorites wheel fills up with the ones you use most.", theme::kText);
  } else if (sendCheck_ == SendCheck::Fixing) {
    title(L"What happened in the game?");
    paragraph(report.unicode ? L"Your keyboard layout has no key for part of that message, and Rocket League can ignore those characters. "
                               L"Try a line with plain letters first."
                             : L"Fix the one that matches, then try again.");
    inner.CutTop(8);

    Rect opened = inner.CutTop(122);
    ui.Panel(opened);
    Rect line = opened.inset(16, 10);
    ui.Text(line.CutTop(26), L"The chat box never opened", {FontRole::BodyStrong});
    Hotkey& chatKey = report.channel == ChatChannel::Team ? settings.teamChatKey
                    : report.channel == ChatChannel::Party ? settings.partyChatKey : settings.allChatKey;
    auto ctx = app_.pageContext();
    DrawHotkeyControl(ui, ui.FieldRow(line.CutTop(48), std::wstring(ChannelDisplayName(report.channel)) + L" key",
                                      L"Must match the key in Rocket League's settings.", 260, false),
                      ctx, Hash("check.chatkey"), chatKey);
    ui.Text(line, L"If Rocket League runs as administrator, start it normally.", {FontRole::Small, theme::kTextDim});
    inner.CutTop(10);

    Rect missing = inner.CutTop(78);
    ui.Panel(missing);
    line = missing.inset(16, 10);
    const Rect slower = line.CutRight(150).centeredV(38);
    ui.Text(line.CutTop(26), L"It opened, but text was missing", {FontRole::BodyStrong});
    if (ui.Button(Hash("check.slower"), slower, L"Type slower")) {
      settings.timingPreset = TimingPreset::Custom;
      settings.charDelayMs = std::max(settings.charDelayMs, std::min(std::max(settings.charDelayMs + 20, 45), 120));
      settings.chatOpenDelayMs = std::max(settings.chatOpenDelayMs, std::min(settings.chatOpenDelayMs + 150, 900));
      settings.sendDelayMs = std::max(settings.sendDelayMs, std::min(std::max(settings.sendDelayMs + 40, 100), 300));
      ConfigChanged(false);
    }
    ui.Text(line, L"Now waits " + std::to_wstring(settings.chatOpenDelayMs) + L" ms for the chat box, then " +
            std::to_wstring(settings.charDelayMs) + L" ms per letter.", {FontRole::Small, theme::kTextDim});
    inner.CutTop(14);
    if (ui.Button(Hash("check.retry"), inner.CutTop(40).withW(150), L"Try again", {.variant = ButtonVariant::Primary}))
      sendCheck_ = SendCheck::Waiting;
  } else if (attempted && report.sent) {
    title(L"Did it show up in the game chat?");
    paragraph(std::wstring(L"Bindly typed this in ") + ChannelDisplayName(report.channel) + L". Only you can see if it arrived.");
    inner.CutTop(10);
    Rect quote = inner.CutTop(72);
    ui.Panel(quote);
    ui.Text(quote.inset(16, 8), report.message, {FontRole::Heading, theme::kText, Align::Center});
    inner.CutTop(16);
    Rect answers = inner.CutTop(40);
    if (ui.Button(Hash("check.yes"), answers.CutLeft(170), L"Yes, it worked", {.variant = ButtonVariant::Primary}))
      sendCheck_ = SendCheck::Passed;
    answers.CutLeft(10);
    if (ui.Button(Hash("check.no"), answers.CutLeft(170), L"No, it didn't")) {
      sendCheck_ = SendCheck::Fixing;
      sendCheckFrom_ = report.id;
    }
  } else {
    title(L"Send one real chat");
    paragraph(sendCheckOnly_ ? L"This is the only way to know it works on your PC."
                             : L"Your controls are saved. This is the only way to know they work on your PC.");
    inner.CutTop(12);
    const std::wstring lines[] = {
        L"Join any match in Rocket League. A private match is fine.",
        settings.radialHotkey.isGamepad() ? L"Hold " + key + L", point at a message and let go."
                                          : L"Press " + key + L", point at a message and click it.",
        L"Come back here."};
    for (size_t i = 0; i < std::size(lines); ++i) {
      Rect line = inner.CutTop(40);
      ui.FillCircle(line.x + 13, line.cy(), 13, theme::kAccentFill);
      ui.Text(line.withW(26), std::to_wstring(i + 1), {FontRole::SmallStrong, theme::kText, Align::Center});
      ui.Text(line.insetLTRB(40, 0, 0, 0), lines[i], {FontRole::Body});
    }
    inner.CutTop(16);
    Rect state = inner.CutTop(40);
    const bool off = !settings.quickChatEnabled || !settings.enableRadialMenu;
    const bool running = lastGameStatus_.running;
    ui.StatusDot(state.x + 13, state.cy(), off || attempted ? theme::kWarning : running ? theme::kSuccess : theme::kTextMuted);
    state.CutLeft(40);
    if (off && ui.Button(Hash("check.enable"), state.CutRight(120), L"Turn on", {.variant = ButtonVariant::Primary})) {
      settings.quickChatEnabled = settings.enableRadialMenu = true;
      sendCheckFrom_ = report.id;
      ConfigChanged(true);
    }
    ui.Text(state, off ? std::wstring(L"Quick chat is off, so nothing can be sent.")
                 : attempted ? L"Not sent: " + report.reason
                 : std::wstring(running ? L"Rocket League is running. Waiting for your chat…" : L"Waiting for Rocket League to start…"),
            {FontRole::Body, off || attempted ? theme::kWarning : theme::kTextDim});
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
  const bool inAction = HeaderLink(page_) != page_ &&
      HeaderAction({0, 0, client.right / scale, theme::kCaptionHeight}).contains(point.x / scale, point.y / scale);
  if (!capturing_ && !inAction && point.y < theme::kCaptionHeight * scale && !inButtons)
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
        onboardingPractice_ = {};
        app_.hotkeys().CancelCapture(); ui_.ClearFocus(); input_ = {};
      } else app_.chat().CancelCurrent(false);
      app_.RebindHotkeys(); UpdateTimers(); RequestRepaint(); return 0;
    case WM_KILLFOCUS:
      onboardingPractice_ = {};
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
      if (wParam == App::kAutoQueueTimer) {
        app_.TickAutoQueue();
        return 0;
      }
      if (wParam == kAnimTimer && textures_.busy()) {
        std::wstring error;
        if (textures_.Poll(error)) {
          auto ctx = app_.pageContext();
          community_.SkinSaved(ctx, error.empty());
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
        app_.OfferDirectChat();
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
