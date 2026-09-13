#include "ui/MainWindow.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include "app/App.h"
#include "app/Messages.h"
#include "core/Logger.h"
#include "core/PathUtil.h"
#include "resource.h"
namespace chatter::ui {
namespace {
UINT QueryDpiForWindow(HWND hwnd) {
  using Fn = UINT(WINAPI*)(HWND);
  static auto pFn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
  if (pFn && hwnd) return pFn(hwnd);
  using SysFn = UINT(WINAPI*)();
  static auto pSysFn = reinterpret_cast<SysFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"));
  if (pSysFn) return pSysFn();
  HDC dc = GetDC(nullptr);
  UINT d = dc ? static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX)) : 96;
  if (dc) ReleaseDC(nullptr, dc);
  return d ? d : 96;
}

int QueryMetricForDpi(int metric, UINT dpi) {
  using Fn = int(WINAPI*)(int, UINT);
  static auto pFn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetSystemMetricsForDpi"));
  if (pFn) return pFn(metric, dpi);
  return MulDiv(GetSystemMetrics(metric), dpi, 96);
}
constexpr UINT_PTR kCaretTimer = 1;
constexpr UINT_PTR kAnimTimer = 2;
constexpr UINT_PTR kStatusTimer = 3;
constexpr UINT_PTR kSaveTimer = 4;
constexpr UINT kActivateMessage = WM_APP + 0x103;
constexpr UINT kTrayOpen = 2001;
constexpr UINT kTrayEnable = 2002;
constexpr UINT kTrayExit = 2003;
constexpr UINT kProfileFirst = 3000;
constexpr float kStatusHeight = 28.0f;
constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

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
std::wstring StartupCommand() { return L"\"" + ExecutablePath() + L"\" --startup"; }
}

MainWindow::MainWindow(App& app) : app_(app) {}
MainWindow::~MainWindow() { Destroy(); }

bool MainWindow::Create(HINSTANCE instance, bool startMinimized) {
  instance_ = instance;
  taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
  iconLarge_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
  iconSmall_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_TRAYICON), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
  WNDCLASSEXW wc{sizeof(wc)};
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = WndProcThunk;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512) /* IDC_ARROW */);
  wc.hIcon = iconLarge_;
  wc.hIconSm = iconSmall_;
  wc.lpszClassName = App::kWindowClass;
  if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
  dpi_ = QueryDpiForWindow(nullptr);
  const DWORD style = WS_OVERLAPPEDWINDOW;
  hwnd_ = CreateWindowExW(WS_EX_APPWINDOW, App::kWindowClass, App::kAppName, style,
                          CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(1180, dpi_, 96), MulDiv(800, dpi_, 96),
                          nullptr, nullptr, instance, this);
  if (!hwnd_) return false;
  dpi_ = QueryDpiForWindow(hwnd_);
  ApplyDarkFrame();
  if (!renderer_.Initialize(hwnd_)) {
    MessageBoxW(hwnd_, renderer_.lastError().c_str(), L"Chatter — renderer unavailable", MB_ICONERROR);
    Destroy();
    return false;
  }
  renderer_.SetDpi(static_cast<float>(dpi_));
  const bool trayCreated = tray_.Create(hwnd_, iconSmall_, WM_CHATTER_TRAY, L"Chatter");
  if (!trayCreated) LogWarn(L"ui", L"Notification icon unavailable; window will remain accessible.");
  RefreshTrayTooltip();
  if (!startMinimized || !trayCreated) ShowAndFocus();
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
  if (closing_ || modalDialog_ || capturing_) return true;
  HWND foreground = GetForegroundWindow();
  const bool focused = foreground && (foreground == hwnd_ || GetAncestor(foreground, GA_ROOTOWNER) == hwnd_);
  return focused && !app_.chat().testMode();
}
void MainWindow::ShowAndFocus() {
  if (!hwnd_ || closing_) return;
  ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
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
  if (!visible() && (kind == ToastKind::Error || kind == ToastKind::Warning))
    tray_.ShowBalloon(App::kAppName, toastText_, true);
  UpdateTimers();
  RequestRepaint();
}
void MainWindow::RequestRepaint() { if (visible() && !closing_) InvalidateRect(hwnd_, nullptr, FALSE); }
void MainWindow::ConfigChanged(bool) {
  app_.chat().CancelCurrent(false);
  auto& settings = app_.config().settings();
  settings.requireForeground = true;
  settings.processName = L"RocketLeague.exe";
  app_.game().SetProcessName(settings.processName);
  app_.game().SetRescanInterval(settings.detectIntervalMs);
  Logger::Get().SetFileEnabled(settings.logToFile);
  Logger::Get().SetMinLevel(static_cast<LogLevel>(std::clamp(settings.logLevel, 0, 4)));
  app_.config().MarkDirty();
  if (!SetTimer(hwnd_, kSaveTimer, ConfigManager::kAutoSaveDelayMs + 30, nullptr)) {
    if (!app_.config().SaveNow()) Toast(app_.config().lastError(), ToastKind::Error);
  }
  app_.RebindHotkeys();
  UpdateTimers();
  RequestRepaint();
}

void MainWindow::BeginBindCapture(std::function<void(bool, Hotkey)> done) {
  app_.hotkeys().CancelCapture();
  app_.chat().CancelCurrent(false);
  ui_.ClearFocus();
  input_ = {};
  capturing_ = true;
  app_.hotkeys().BeginCapture([this, done = std::move(done)](bool captured, Hotkey key) mutable {
    capturing_ = false;
    input_ = {};
    if (closing_) return;
    if (done) done(captured, key);
    app_.RebindHotkeys();
    RequestRepaint();
  });
  RequestRepaint();
}

bool MainWindow::PickFile(bool save, const wchar_t* title, const std::wstring& suggestedName,
                          std::wstring* out) {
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
    const COMDLG_FILTERSPEC filters[] = {{L"Chatter profile (*.json)", L"*.json"}};
    dialog->SetFileTypes(1, filters);
    dialog->SetDefaultExtension(L"json");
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
      result = RegSetValueExW(key, App::kAppName, 0, REG_SZ,
                              reinterpret_cast<const BYTE*>(command.c_str()),
                              static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
      result = RegDeleteValueW(key, App::kAppName);
      if (result == ERROR_FILE_NOT_FOUND) result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
  }
  app_.config().settings().startWithWindows = startWithWindowsActive();
  if (result != ERROR_SUCCESS) Toast(L"Windows startup setting could not be changed for this user.", ToastKind::Error);
  ConfigChanged(false);
}
bool MainWindow::startWithWindowsActive() const {
  DWORD type = 0, bytes = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, App::kAppName, RRF_RT_REG_SZ, &type, nullptr, &bytes) != ERROR_SUCCESS)
    return false;
  if (bytes < sizeof(wchar_t) || bytes > 65536) return false;
  std::wstring value(bytes / sizeof(wchar_t), L'\0');
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, App::kAppName, RRF_RT_REG_SZ, &type, value.data(), &bytes) != ERROR_SUCCESS)
    return false;
  value.resize(wcsnlen(value.c_str(), value.size()));
  return value == StartupCommand();
}

void MainWindow::RefreshTrayTooltip() {
  std::wstring tip = L"Chatter — ";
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
        tray_.ShowBalloon(App::kAppName, L"Quick chat sent.");
      break;
    case ChatterEvent::MessageAborted: Toast(L"Message cancelled. Pending messages cleared.", ToastKind::Warning); break;
    case ChatterEvent::MessageFailed: Toast(L"Message could not be sent. Check the diagnostics log.", ToastKind::Error); break;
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
  update(kAnimTimer, shown && (app_.chat().NeedsAnimation() || GetTickCount64() < toastUntilMs_), animTimerOn_, 33);
  update(kStatusTimer, shown, statusTimerOn_, 1000);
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
  const Rect bounds = ui.bounds();
  ui.FillRect(bounds, theme::kBackground);
  const Rect caption{0, 0, bounds.w, theme::kCaptionHeight};
  ui.FillRect(caption, theme::kCaption);
  ui.Text({18, 0, 180, caption.h}, L"CHATTER", Style(FontRole::BodyStrong));
  ui.Text({theme::kSidebarWidth + 22, 0, bounds.w - theme::kSidebarWidth - 190, caption.h},
          L"ROCKET LEAGUE  /  QUICK CHAT", Style(FontRole::Caption, theme::kTextMuted));
  if (capturing_) ui.BeginInert();
  ButtonOpts chrome; chrome.variant = ButtonVariant::Ghost; chrome.radius = 0;
  if (ui.IconButton(Hash("caption.min"), {bounds.w - 138, 0, 46, caption.h}, icon::kMinimize, chrome))
    PostMessageW(hwnd_, WM_SYSCOMMAND, SC_MINIMIZE, 0);
  if (ui.IconButton(Hash("caption.max"), {bounds.w - 92, 0, 46, caption.h},
                    IsZoomed(hwnd_) ? icon::kRestore : icon::kMaximize, chrome))
    PostMessageW(hwnd_, WM_SYSCOMMAND, IsZoomed(hwnd_) ? SC_RESTORE : SC_MAXIMIZE, 0);
  if (ui.IconButton(Hash("caption.close"), {bounds.w - 46, 0, 46, caption.h}, icon::kClose, chrome))
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
  Rect content{0, caption.h, bounds.w, bounds.h - caption.h - kStatusHeight};
  const Rect sidebar = content.CutLeft(theme::kSidebarWidth);
  DrawSidebar(ui, sidebar);
  auto ctx = app_.pageContext();
  ui.PushClip(content);
  switch (page_) {
    case PageId::Dashboard: dashboard_.Draw(ui, content, ctx); break;
    case PageId::QuickChats: quickChats_.Draw(ui, content, ctx); break;
    case PageId::Profiles: profiles_.Draw(ui, content, ctx); break;
    case PageId::Settings: settings_.Draw(ui, content, ctx); break;
    case PageId::TestMode: test_.Draw(ui, content, ctx); break;
    case PageId::About: about_.Draw(ui, content, ctx); break;
    default: break;
  }
  ui.PopClip();
  DrawStatusStrip(ui, {0, bounds.h - kStatusHeight, bounds.w, kStatusHeight});
  DrawToast(ui, content);
  if (capturing_) {
    ui.EndInert();
    ui.Defer([this, bounds] {
      if (!capturing_) return;
      ui_.DimBackground();
      Rect card{bounds.cx() - 250, bounds.cy() - 100, 500, 200};
      ui_.FillRound(card, theme::kRadiusCard, theme::kSurface);
      ui_.StrokeRound(card, theme::kRadiusCard, theme::kBorderStrong);
      ui_.Text({card.x + 24, card.y + 22, card.w - 48, 32}, L"Press a new hotkey", Style(FontRole::Title));
      ui_.Text({card.x + 24, card.y + 65, card.w - 48, 45},
               L"Keyboard or mouse buttons 3–5, with optional modifiers.\nEscape cancels. Capture expires after 8 seconds.",
               TextStyle{FontRole::Body, theme::kTextDim, Align::Left, true, true});
      if (ui_.Button(Hash("capture.cancel"), {card.right() - 124, card.bottom() - 55, 100, 32}, L"Cancel"))
        app_.hotkeys().CancelCapture();
    });
  }
}

void MainWindow::DrawSidebar(Context& ui, const Rect& r) {
  ui.FillRect(r, theme::kSidebar);
  ui.Line(r.right(), r.y, r.right(), r.bottom(), theme::kBorder);
  ui.SectionLabel({r.x + 18, r.y + 14, r.w - 36, 24}, L"WORKSPACE");
  constexpr const wchar_t* names[] = {L"Dashboard", L"Quick Chats", L"Profiles", L"Settings", L"Test Mode", L"About & Logs"};
  const wchar_t* glyphs[] = {icon::kHome, icon::kChat, icon::kPeople, icon::kSettings, icon::kBeaker, icon::kInfo};
  float y = r.y + 48;
  for (int i = 0; i < static_cast<int>(PageId::Count); ++i, y += 44) {
    const auto page = static_cast<PageId>(i);
    if (ui.NavItem(Id2("sidebar.page", i), {r.x + 10, y, r.w - 20, 38}, glyphs[i], names[i], page == page_))
      NavigateTo(page);
  }
  ui.Line(r.x + 18, r.bottom() - 126, r.right() - 18, r.bottom() - 126, theme::kBorder);
  ui.Text({r.x + 18, r.bottom() - 116, r.w - 36, 25}, L"QUICK CHAT", Style(FontRole::Caption, theme::kTextMuted));
  bool enabled = app_.config().settings().quickChatEnabled;
  ui.Text({r.x + 18, r.bottom() - 83, 116, 28}, enabled ? L"Enabled" : L"Disabled", Style(FontRole::BodyStrong));
  if (ui.Toggle(Hash("sidebar.master"), {r.right() - 66, r.bottom() - 81, 46, 25}, &enabled))
    app_.SetMasterEnabled(enabled);
  ui.Text({r.x + 18, r.bottom() - 42, r.w - 36, 24}, L"v" + std::wstring(App::kVersion), Style(FontRole::Small, theme::kTextMuted));
}

void MainWindow::DrawStatusStrip(Context& ui, const Rect& r) {
  ui.FillRect(r, theme::kCaption);
  ui.Line(r.x, r.y, r.right(), r.y, theme::kBorder);
  if (!app_.bindingIssue().empty()) {
    ui.Text(r.inset(14, 0), app_.bindingIssue(), Style(FontRole::SmallStrong, theme::kDanger));
    return;
  }
  std::wstring status;
  D2D1_COLOR_F color = theme::kTextDim;
  if (!ui.hoverTooltip().empty()) status = ui.hoverTooltip();
  else if (app_.chat().testMode()) { status = L"TEST MODE — internal buffer only; no game input"; color = theme::kWarning; }
  else if (!app_.config().settings().quickChatEnabled) status = L"Quick chat disabled";
  else if (bindingsSuspended()) status = L"Editing — quick-chat hotkeys suspended while Chatter is focused";
  else if (lastGameStatus_.foreground) { status = L"Rocket League ready — foreground protection ON"; color = theme::kSuccess; }
  else status = lastGameStatus_.running ? L"Rocket League detected — focus the game to send" : L"Waiting for Rocket League";
  ui.Text({r.x + 14, r.y, r.w - 270, r.h}, status, Style(FontRole::Small, color));
  if (const auto* profile = app_.config().activeProfile())
    ui.Text({r.right() - 240, r.y, 224, r.h}, profile->name, Style(FontRole::Small, theme::kTextDim, Align::Right));
}

void MainWindow::DrawToast(Context& ui, const Rect& body) {
  if (toastText_.empty() || GetTickCount64() >= toastUntilMs_) return;
  D2D1_COLOR_F accent = theme::kAccent;
  if (toastKind_ == ToastKind::Warning) accent = theme::kWarning;
  else if (toastKind_ == ToastKind::Error) accent = theme::kDanger;
  else if (toastKind_ == ToastKind::Success) accent = theme::kSuccess;
  const float width = std::min(600.0f, body.w - 36);
  Rect box{body.right() - width - 18, body.bottom() - 100, width, 82};
  ui.FillRound(box, theme::kRadiusCard, theme::kSurface);
  ui.StrokeRound(box, theme::kRadiusCard, accent);
  ui.Text(box.inset(16, 10), toastText_, TextStyle{FontRole::Body, theme::kText, Align::Left, true, true});
}

void MainWindow::ShowTrayMenu() {
  app_.hotkeys().CancelCapture();
  HMENU menu = CreatePopupMenu();
  HMENU profiles = CreatePopupMenu();
  if (!menu || !profiles) { if (menu) DestroyMenu(menu); if (profiles) DestroyMenu(profiles); return; }
  AppendMenuW(menu, MF_STRING, kTrayOpen, L"Open Chatter");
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
  AppendMenuW(menu, MF_STRING, kTrayExit, L"Exit Chatter");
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
  const float scale = static_cast<float>(dpi_) / 96.0f;
  if (!capturing_ && point.y < theme::kCaptionHeight * scale && point.x < client.right - 138 * scale)
    return HTCAPTION;
  return HTCLIENT;
}

void MainWindow::OnMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
  POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
  if (msg == WM_MOUSEWHEEL) ScreenToClient(hwnd_, &pt);
  const float scale = static_cast<float>(dpi_) / 96.0f;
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
    case WM_NCCALCSIZE: if (wParam) return 0; break;
    case WM_NCHITTEST: return HitTestFrame(POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
    case WM_GETMINMAXINFO: {
      auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
      info->ptMinTrackSize.x = MulDiv(kMinWidth, dpi_, 96);
      info->ptMinTrackSize.y = MulDiv(kMinHeight, dpi_, 96);
      MONITORINFO monitor{sizeof(monitor)};
      if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        info->ptMaxPosition.x = monitor.rcWork.left - monitor.rcMonitor.left;
        info->ptMaxPosition.y = monitor.rcWork.top - monitor.rcMonitor.top;
        info->ptMaxSize.x = monitor.rcWork.right - monitor.rcWork.left;
        info->ptMaxSize.y = monitor.rcWork.bottom - monitor.rcWork.top;
      }
      return 0;
    }
    case WM_DPICHANGED: {
      dpi_ = HIWORD(wParam);
      renderer_.SetDpi(static_cast<float>(dpi_));
      const auto* suggested = reinterpret_cast<const RECT*>(lParam);
      SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                    suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
      RequestRepaint(); return 0;
    }
    case WM_SIZE:
      if (wParam != SIZE_MINIMIZED && renderer_.valid()) renderer_.Resize(LOWORD(lParam), HIWORD(lParam));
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
      if (wParam == kSaveTimer) {
        KillTimer(hwnd, kSaveTimer);
        if (app_.config().dirty() && !app_.config().SaveNow()) Toast(app_.config().lastError(), ToastKind::Error);
      } else if (wParam == kStatusTimer && visible()) {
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
    case kActivateMessage: ShowAndFocus(); return 0;
    case WM_SYSCOMMAND:
      if ((wParam & 0xFFF0) == SC_MINIMIZE && app_.config().settings().minimizeToTray) { HideToTray(); return 0; }
      break;
    case WM_CLOSE:
      if (app_.config().settings().minimizeToTray && tray_.created()) HideToTray();
      else app_.RequestQuit();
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
