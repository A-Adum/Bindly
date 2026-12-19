#include "input/HotkeyManager.h"
#include "input/KeyNames.h"
#include "input/InputSender.h"
#include "core/Logger.h"
#include "core/StringUtil.h"
#include <algorithm>
namespace chatter {
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
namespace {
HotkeyManager* instance = nullptr; // one message-loop owner, never accessed by workers
constexpr UINT kCaptureDone = WM_APP + 11;
constexpr UINT kMouseTrigger = WM_APP + 12;
constexpr UINT_PTR kCaptureTimer = 1;
// While any mapped key is down, re-check focus this often even without timed edges, so a
// toggled key never stays held in another window.
constexpr uint64_t kMappingFocusCheckUs = 50'000;
// The async key state can lag our own injected key-up; never mistake that for the user.
constexpr uint64_t kOwnReleaseGraceUs = 100'000;
uint64_t NowMicros() {
  static const int64_t frequency = [] {
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart;
  }();
  LARGE_INTEGER t; QueryPerformanceCounter(&t);
  return static_cast<uint64_t>(t.QuadPart / frequency * 1'000'000 +
                               t.QuadPart % frequency * 1'000'000 / frequency);
}
uint32_t Modifiers() {
  uint32_t m = 0;
  if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= Mod::Ctrl;
  if (GetAsyncKeyState(VK_MENU) & 0x8000) m |= Mod::Alt;
  if (GetAsyncKeyState(VK_SHIFT) & 0x8000) m |= Mod::Shift;
  if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) m |= Mod::Win;
  return m;
}
}
HotkeyManager::~HotkeyManager() { Shutdown(); }
bool HotkeyManager::Initialize(HINSTANCE inst, TriggerFn callback) {
  if (window_) return true;
  if (instance) return false;
  instance_ = inst; onTrigger_ = std::move(callback);
  WNDCLASSW wc{}; wc.lpfnWndProc = WndProcThunk; wc.hInstance = inst;
  wc.lpszClassName = L"Chatter.Hotkeys";
  if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
  window_ = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
                           HWND_MESSAGE, nullptr, inst, this);
  if (!window_) return false;
  instance = this;
  mappingWake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (mappingWake_) {
    mappingStop_ = false;
    mappingThread_ = std::thread(&HotkeyManager::MappingThreadMain, this);
  }
  gamepad_.Initialize(window_);
  return true;
}
void HotkeyManager::Shutdown() {
  ReleaseMappings();
  StopMappingThread();
  gamepad_.Shutdown();
  onCapture_ = {};
  if (capturing_) FinishCapture(false, {});
  UnregisterAll(); requests_.clear();
  if (mouseHook_) { UnhookWindowsHookEx(mouseHook_); mouseHook_ = nullptr; }
  if (window_) { DestroyWindow(window_); window_ = nullptr; }
  if (instance == this) instance = nullptr;
  onTrigger_ = {};
}
void HotkeyManager::UnregisterAll() {
  gamepad_.SetMappingMask(0);
  mappingTarget_ = {};
  UpdateMappings(0, nullptr);
  if (window_) {
    MSG msg;
    while (PeekMessageW(&msg, window_, WM_CHATTER_MAPPING, WM_CHATTER_MAPPING, PM_REMOVE)) {}
  }
  for (int id : registeredIds_) if (id) UnregisterHotKey(window_, id);
  registeredIds_.clear(); status_.clear();
  if (mouseHook_) { UnhookWindowsHookEx(mouseHook_); mouseHook_ = nullptr; }
  gamepad_.ClearBindings();
  // Stale posted WM_HOTKEY must never resolve to a rebound action.
  if (window_) { MSG m; while (PeekMessageW(&m, window_, WM_HOTKEY, WM_HOTKEY, PM_REMOVE)) {} }
}
void HotkeyManager::SetBindings(std::vector<HotkeyRequest> requests) {
  UnregisterAll(); requests_ = std::move(requests);
  if (!capturing_) ApplyBindings();
}
void HotkeyManager::ApplyBindings() {
  if (!window_ || capturing_) return;
  status_.clear(); registeredIds_.clear();
  std::vector<GamepadBind> gpBinds;
  for (const auto& req : requests_) {
    HotkeyStatus s{req.kind, req.key, false, ValidateHotkey(req.key)};
    if (std::count_if(requests_.begin(), requests_.end(), [&](const auto& b) {
          return b.key == req.key;
        }) > 1) s.error = L"Duplicate binding; resolve every conflict";

    if (req.key.isGamepad()) {
      if (s.error.empty()) {
        s.registered = true;
        gpBinds.push_back({req.key.gamepadButtons, req.kind});
      }
      status_.push_back(std::move(s));
      registeredIds_.push_back(0);
      continue;
    }

    int id = 0;
    if (s.error.empty()) {
      if (IsMouseVk(req.key.vk)) s.registered = true;
      else {
        if (nextId_ >= 0xBFFF) nextId_ = 1;
        id = nextId_++;
        s.registered = RegisterHotKey(window_, id, req.key.mods | MOD_NOREPEAT, req.key.vk) != 0;
        if (!s.registered) {
          s.error = Fmt(L"Unavailable: Windows or another app owns this bind (error %lu)", GetLastError());
          id = 0;
        }
      }
    }
    status_.push_back(std::move(s)); registeredIds_.push_back(id);
  }
  gamepad_.SetBindings(std::move(gpBinds));
  RefreshMouseHook();
}
void HotkeyManager::SetButtonMappings(const ButtonMap& map, std::function<HWND()> target) {
  if (!window_ || capturing_) return;
  {
    std::lock_guard lock(mappingMutex_);
    buttonMap_ = map;
    // Never turn an output into a registered Chatter action.
    reservedKeys_.clear();
    for (const auto& s : status_) if (s.registered && !s.key.isGamepad()) reservedKeys_.push_back(s.key);
  }
  mappingTarget_ = std::move(target);
  uint32_t mask = 0;
  for (size_t i = 0; i < map.size(); ++i) {
    if (!map[i].vk) continue;
    // Single-button controls take priority; multi-button prefixes go through
    // the same resolver as the wheel and profile controls.
    const Hotkey source{InputDevice::Gamepad, 0, 0, kMappingButtons[i]};
    if (std::none_of(status_.begin(), status_.end(), [&](const auto& s) {
      return s.registered && s.key == source;
    })) mask |= kMappingButtons[i];
  }
  gamepad_.SetMappingMask(mask);
}

void HotkeyManager::ReleaseMappings() {
  UpdateMappings(mappingButtons_, nullptr);
}

void HotkeyManager::UpdateMappings(uint32_t buttons, HWND foreground) {
  const bool allowed = foreground && mappingTarget_ && !capturing_ &&
                       foreground == mappingTarget_() && foreground == GetForegroundWindow();
  if (allowed && !mappingHolding_)
    mappingLayout_ = GetKeyboardLayout(GetWindowThreadProcessId(foreground, nullptr));
  mappingButtons_ = buttons;
  if (!mappingWake_) return;
  {
    std::lock_guard lock(mappingMutex_);
    // Every state is queued, not just the latest, so a tap shorter than a wake-up is kept.
    mappingQueue_.push_back({buttons, allowed, foreground, mappingLayout_});
  }
  SetEvent(mappingWake_);
}

void HotkeyManager::StopMappingThread() {
  if (!mappingThread_.joinable()) return;
  {
    std::lock_guard lock(mappingMutex_);
    mappingStop_ = true;
  }
  SetEvent(mappingWake_);
  mappingThread_.join();
  CloseHandle(mappingWake_);
  mappingWake_ = nullptr;
}

void HotkeyManager::MappingThreadMain() {
  HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS);
  if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);  // pre-1803 Windows
  MappingOutputs outputs;
  ButtonMap map{};
  std::vector<Hotkey> reserved;
  std::vector<MappingCommand> batch;
  MappingCommand state;
  std::array<uint64_t, 256> ownReleaseAt{};
  uint64_t deadline = MappingOutputs::kNoDeadline;
  auto emit = [&](uint32_t vk, bool down) {
    const uint64_t now = NowMicros();
    if (down) {
      if ((GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) && now - ownReleaseAt[vk & 0xFF] > kOwnReleaseGraceUs)
        return false;
      const Hotkey key{vk, Modifiers()};
      if (std::find(reserved.begin(), reserved.end(), key) != reserved.end()) return false;
      if (GetForegroundWindow() != state.foreground) return false;
    }
    INPUT event = MappingInput(vk, down, state.layout);
    if (SendInput(1, &event, sizeof(INPUT)) != 1) return false;
    if (!down) ownReleaseAt[vk & 0xFF] = now;
    return true;
  };
  for (bool stop = false; !stop;) {
    HANDLE handles[] = {mappingWake_, timer};
    DWORD waitCount = 1;
    if (deadline != MappingOutputs::kNoDeadline && timer) {
      const uint64_t now = NowMicros();
      // Relative due time in 100 ns units; a deadline already passed fires immediately.
      LARGE_INTEGER due;
      due.QuadPart = -static_cast<LONGLONG>(deadline > now ? (deadline - now) * 10 : 1);
      if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) waitCount = 2;
    }
    WaitForMultipleObjects(waitCount, handles, FALSE, INFINITE);
    {
      std::lock_guard lock(mappingMutex_);
      batch.swap(mappingQueue_);
      map = buttonMap_;
      reserved = reservedKeys_;
      stop = mappingStop_;
    }
    for (const auto& command : batch) {
      state = command;
      deadline = outputs.Update(map, state.buttons, state.allowed, NowMicros(), emit);
    }
    batch.clear();
    // Timed edge or focus check. Losing focus releases everything, like a release command.
    if (state.allowed && GetForegroundWindow() != state.foreground) state.allowed = false;
    deadline = outputs.Update(map, state.buttons, state.allowed, NowMicros(), emit);
    if (outputs.holding()) deadline = std::min(deadline, NowMicros() + kMappingFocusCheckUs);
    mappingHolding_ = outputs.holding();
  }
  if (timer) CloseHandle(timer);
}

void HotkeyManager::RefreshMouseHook() {
  bool needed = std::any_of(status_.begin(), status_.end(), [](const auto& s) {
    return s.registered && IsMouseVk(s.key.vk);
  });
  if (needed && !mouseHook_) mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, MouseHookThunk, instance_, 0);
  if (needed && !mouseHook_) for (auto& s : status_) if (IsMouseVk(s.key.vk)) {
    s.registered = false; s.error = L"Windows refused side-button registration";
  }
}
int HotkeyManager::failureCount() const {
  return static_cast<int>(std::count_if(status_.begin(), status_.end(), [](const auto& s) {
    return !s.registered;
  }));
}
void HotkeyManager::BeginCapture(CaptureFn fn) {
  if (capturing_ || !window_) { if (fn) fn(false, {}); return; }
  UnregisterAll(); capturing_ = true; capturedKey_ = {}; onCapture_ = std::move(fn);
  captureOwner_ = GetForegroundWindow();
  captureKeyHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, CaptureKeyboardThunk, instance_, 0);
  captureMouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, MouseHookThunk, instance_, 0);
  if (!captureKeyHook_ || !captureMouseHook_) { FinishCapture(false, {}); return; }
  gamepad_.BeginCapture();
  SetTimer(window_, kCaptureTimer, kCaptureTimeoutMs, nullptr);
}
void HotkeyManager::CancelCapture() { if (capturing_) FinishCapture(false, {}); }
void HotkeyManager::FinishCapture(bool ok, Hotkey key) {
  if (!capturing_) return;
  capturing_ = false; KillTimer(window_, kCaptureTimer);
  if (captureKeyHook_) UnhookWindowsHookEx(captureKeyHook_);
  if (captureMouseHook_) UnhookWindowsHookEx(captureMouseHook_);
  gamepad_.CancelCapture();
  captureKeyHook_ = captureMouseHook_ = nullptr;
  auto fn = std::move(onCapture_); onCapture_ = {};
  ApplyBindings();
  if (fn) fn(ok, key);
}
void HotkeyManager::OnCapture(uint32_t vk, uint32_t mods) {
  if (!capturing_ || capturedKey_.valid()) return;
  if (vk == VK_ESCAPE) { PostMessageW(window_, kCaptureDone, 0, 0); return; }
  auto key = NormalizeCapturedHotkey(vk, mods);
  if (key.valid()) capturedKey_ = key;
}
LRESULT CALLBACK HotkeyManager::CaptureKeyboardThunk(int code, WPARAM wp, LPARAM lp) {
  auto self = instance;
  if (code < 0 || !self || !self->capturing_) return CallNextHookEx(nullptr, code, wp, lp);
  auto& k = *reinterpret_cast<KBDLLHOOKSTRUCT*>(lp);
  if (k.flags & LLKHF_INJECTED) return CallNextHookEx(nullptr, code, wp, lp);
  if (GetForegroundWindow() != self->captureOwner_) {
    PostMessageW(self->window_, kCaptureDone, 0, 0);
    return CallNextHookEx(nullptr, code, wp, lp);
  }
  bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
  if (IsModifierVk(k.vkCode)) return CallNextHookEx(nullptr, code, wp, lp);
  if (down) self->OnCapture(k.vkCode, Modifiers());
  if (self->capturedKey_.vk == k.vkCode) {
    if (!down) PostMessageW(self->window_, kCaptureDone, 1, 0);
    return 1; // only the deliberately selected non-modifier key is swallowed
  }
  return CallNextHookEx(nullptr, code, wp, lp);
}
LRESULT CALLBACK HotkeyManager::MouseHookThunk(int code, WPARAM wp, LPARAM lp) {
  auto self = instance;
  if (code < 0 || !self) return CallNextHookEx(nullptr, code, wp, lp);
  auto& m = *reinterpret_cast<MSLLHOOKSTRUCT*>(lp);
  if (m.flags & LLMHF_INJECTED) return CallNextHookEx(nullptr, code, wp, lp);
  uint32_t vk = 0; bool down = false;
  if (wp == WM_MBUTTONDOWN || wp == WM_MBUTTONUP) { vk = VK_MBUTTON; down = wp == WM_MBUTTONDOWN; }
  if (wp == WM_XBUTTONDOWN || wp == WM_XBUTTONUP) {
    vk = HIWORD(m.mouseData) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
    down = wp == WM_XBUTTONDOWN;
  }
  if (vk) self->OnMouseButton(vk, down);
  return CallNextHookEx(nullptr, code, wp, lp); // never interfere with game's mouse input
}
void HotkeyManager::OnMouseButton(uint32_t vk, bool down) {
  if (capturing_) {
    if (GetForegroundWindow() != captureOwner_) { PostMessageW(window_, kCaptureDone, 0, 0); return; }
    if (down) OnCapture(vk, Modifiers());
    else if (capturedKey_.vk == vk) PostMessageW(window_, kCaptureDone, 1, 0);
    return;
  }
  uint32_t bit = 1u << vk;
  if (!down) { mouseDown_ &= ~bit; return; }
  if (mouseDown_ & bit) return;
  mouseDown_ |= bit;
  for (size_t i = 0; i < status_.size(); ++i) {
    const auto& s = status_[i];
    if (s.registered && s.key == Hotkey{vk, Modifiers()}) {
      PostMessageW(window_, kMouseTrigger, static_cast<WPARAM>(i), nextId_); break;
    }
  }
}
void HotkeyManager::OnHotkey(int id) {
  if (capturing_) return;
  for (size_t i = 0; i < registeredIds_.size(); ++i) if (registeredIds_[i] == id) {
    auto s = status_[i];
    if (s.registered && onTrigger_) onTrigger_(s.kind);
    return;
  }
}
LRESULT CALLBACK HotkeyManager::WndProcThunk(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
  auto self = reinterpret_cast<HotkeyManager*>(GetWindowLongPtrW(w, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    self = static_cast<HotkeyManager*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  return self ? self->WndProc(w, msg, wp, lp) : DefWindowProcW(w, msg, wp, lp);
}
LRESULT HotkeyManager::WndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_CHATTER_MAPPING) {
    UpdateMappings(static_cast<uint32_t>(wp), reinterpret_cast<HWND>(lp));
    return 0;
  }
  if (msg == WM_HOTKEY) { OnHotkey(static_cast<int>(wp)); return 0; }
  if (msg == WM_TIMER && wp == kCaptureTimer) { CancelCapture(); return 0; }
  if (msg == kCaptureDone) { FinishCapture(wp != 0 && capturedKey_.valid(), capturedKey_); return 0; }
  if (msg == WM_CHATTER_GAMEPAD_TRIGGER) {
    if (!capturing_ && onTrigger_) onTrigger_(static_cast<HotkeyKind>(wp));
    return 0;
  }
  if (msg == WM_CHATTER_GAMEPAD_CAPTURE) {
    bool ok = (wp != 0);
    uint32_t chord = static_cast<uint32_t>(lp);
    Hotkey key;
    if (ok && chord != 0) {
      key.device = InputDevice::Gamepad;
      key.gamepadButtons = chord;
    }
    FinishCapture(ok && key.valid(), key);
    return 0;
  }
  if (msg == kMouseTrigger) {
    if (!capturing_ && lp == nextId_ && wp < status_.size()) {
      auto s = status_[wp]; if (s.registered && onTrigger_) onTrigger_(s.kind);
    }
    return 0;
  }
  return DefWindowProcW(w, msg, wp, lp);
}
}
