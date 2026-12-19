// Chatter - global hotkeys.
//
// Keyboard binds go through RegisterHotKey with MOD_NOREPEAT, so the OS itself filters
// key-repeat and no keyboard hook is needed in normal operation. Mouse side buttons
// cannot be registered that way, so a WH_MOUSE_LL hook is installed *only* while at
// least one mouse bind exists; it never swallows the event and never inspects anything
// other than the three extra mouse buttons.
//
// A temporary low-level keyboard hook exists solely for the "Set Bind" capture control,
// is installed on user request, is removed as soon as one combination is captured (or
// after kCaptureTimeoutMs), and never writes captured input to the log.
//
// Threading: Initialize() must be called on the UI thread; triggers are delivered on
// that same thread.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "config/Model.h"
#include "input/GamepadManager.h"
namespace chatter {


struct HotkeyRequest {
  HotkeyKind kind = HotkeyKind::Cancel;
  Hotkey     key;
};

struct HotkeyStatus {
  HotkeyKind   kind = HotkeyKind::Cancel;
  Hotkey       key;
  bool         registered = false;
  std::wstring error;  // e.g. "Already used by another application"
};

class HotkeyManager {
 public:
  using TriggerFn = std::function<void(HotkeyKind kind)>;
  using CaptureFn = std::function<void(bool captured, Hotkey key)>;

  ~HotkeyManager();

  bool Initialize(HINSTANCE instance, TriggerFn onTrigger);
  void Shutdown();

  // Replaces registrations. Every duplicate combination is refused, not first-wins.
  void SetBindings(std::vector<HotkeyRequest> requests);
  void UnregisterAll();
  void SetButtonMappings(const ButtonMap& map, std::function<HWND()> target);
  void ReleaseMappings();

  const std::vector<HotkeyStatus>& status() const { return status_; }
  int                              failureCount() const;
  int                              ConnectedGamepadCount() const { return gamepad_.ConnectedCount(); }
  std::wstring                     ConnectedGamepadName() const { return gamepad_.FirstControllerName(); }
  std::vector<ControllerDeviceInfo> ConnectedControllers() const { return gamepad_.ConnectedControllers(); }
  void                             SetPreferredController(const std::wstring& name) { gamepad_.SetPreferredController(name); }
  std::wstring                     GetPreferredController() const { return gamepad_.GetPreferredController(); }
  std::wstring                     GetActiveControllerName() const { return gamepad_.GetActiveControllerName(); }
  bool                             IsGamepadAvailable() const { return gamepad_.IsAvailable(); }
  GamepadStickState                GamepadStick() const { return gamepad_.GetStickState(); }
  uint32_t                         GamepadButtons() const { return gamepad_.GetCurrentButtons(); }
  void                             ClearRadialOwner() { gamepad_.ClearRadialOwner(); }
  ControllerDiagnostics            GamepadDiagnostics() const { return gamepad_.Diagnostics(); }
  std::vector<ControllerDiagnostics> AllGamepadDiagnostics() const { return gamepad_.AllDiagnostics(); }
  void                             SetGamepadRumble(bool enabled, int strengthPercent) { gamepad_.SetRumble(enabled, strengthPercent); }
  void                             RumbleGamepad(RumbleEvent event) { gamepad_.RequestRumble(event); }
  uint32_t                         GetCaptureLiveChord() const { return gamepad_.GetCaptureLiveChord(); }
  std::wstring                     GetCaptureControllerName() const { return gamepad_.GetCaptureControllerName(); }
  void                             SetGamepadChordResolutionMs(uint32_t ms) { gamepad_.SetChordResolutionMs(ms); }
  // Bind capture. While capturing, all registered hotkeys are suspended so the user can
  // assign a key that is already bound.
  void BeginCapture(CaptureFn callback);
  void CancelCapture();
  bool capturing() const { return capturing_; }

  static constexpr int kCaptureTimeoutMs = 8000;

 private:
  static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK MouseHookThunk(int, WPARAM, LPARAM);
  static LRESULT CALLBACK CaptureKeyboardThunk(int, WPARAM, LPARAM);

  LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);
  void    OnHotkey(int id);
  void    OnMouseButton(uint32_t vk, bool down);
  void    OnCapture(uint32_t vk, uint32_t mods);
  void    FinishCapture(bool captured, Hotkey key);
  void    RefreshMouseHook();
  void    UpdateMappings(uint32_t buttons, HWND foreground);
  void    MappingThreadMain();
  void    StopMappingThread();
  void    ApplyBindings();

  HINSTANCE                 instance_ = nullptr;
  HWND                      window_ = nullptr;   // HWND_MESSAGE child, owns WM_HOTKEY
  TriggerFn                 onTrigger_;
  CaptureFn                 onCapture_;
  std::vector<HotkeyRequest> requests_;
  std::vector<HotkeyStatus>  status_;
  HHOOK                     mouseHook_ = nullptr;
  HHOOK                     captureKeyHook_ = nullptr;
  HHOOK                     captureMouseHook_ = nullptr;
  bool                      capturing_ = false;
  bool                      suspended_ = false;
  uint64_t                  lastMouseTriggerMs_ = 0;
  std::vector<int> registeredIds_;
  int nextId_ = 1;
  Hotkey capturedKey_{};
  HWND captureOwner_ = nullptr;
  uint32_t mouseDown_ = 0;
  GamepadManager gamepad_;
  // Mapping output runs on its own thread with a high-resolution timer, so a 1 ms tap or a
  // turbo cadence is not stretched by UI rendering. The UI thread only queues button states.
  struct MappingCommand {
    uint32_t buttons = 0;
    bool     allowed = false;
    HWND     foreground = nullptr;
    HKL      layout = nullptr;
  };
  ButtonMap buttonMap_{};                // guarded by mappingMutex_
  std::vector<Hotkey> reservedKeys_;     // guarded by mappingMutex_
  std::vector<MappingCommand> mappingQueue_;  // guarded by mappingMutex_
  std::mutex mappingMutex_;
  std::thread mappingThread_;
  HANDLE mappingWake_ = nullptr;
  bool mappingStop_ = false;             // guarded by mappingMutex_
  std::atomic<bool> mappingHolding_{false};
  uint32_t mappingButtons_ = 0;          // UI thread: last buttons queued
  HKL mappingLayout_ = nullptr;          // UI thread: layout captured at first press
  std::function<HWND()> mappingTarget_;
};

}  // namespace chatter
