// Chatter - Universal SDL2 GameController integration with robust chord resolution.
//
// Features:
// - Universal gamepad support: PS5 DualSense, PS4 DualShock, Xbox Series/One/360, Switch Pro, 8BitDo, PC gamepads
// - Explicit input state machine (Idle -> ChordBuilding -> Resolved -> Held)
// - Ambiguity-aware chord resolution window (e.g. 50ms) to prevent subset fires when superset chords are intended
// - Strict per-controller state isolation using SDL_JoystickID (no button mixing across devices)
// - Active controller tracking (Auto-detect active or lock to specific device)
// - Single-controller lock for binding capture with live chord preview
// - Analog trigger hysteresis (LT/RT) to eliminate resting noise and boundary fluttering
// - Controller-locked radial menu ownership with clean disconnect cancellation
// - Robust hotplug and reconnect handling
#pragma once

#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "app/Messages.h"
#include "config/Model.h"
#include "input/ButtonMapping.h"
#include "input/GamepadDefs.h"
#include "input/GamepadMatcher.h"
#include "input/GamepadState.h"

// Forward declare SDL type
struct _SDL_GameController;
typedef struct _SDL_GameController SDL_GameController;
typedef int32_t SDL_JoystickID;

namespace chatter {

struct GamepadDevice {
  SDL_JoystickID        instanceId = kNoDevice;
  std::wstring          name;
  SDL_GameController*   controller = nullptr;
  TriggerHysteresis     triggers;
  uint32_t              currentButtons = 0;
  uint32_t              prevButtons = 0;
  GamepadStickState     stickState{};
  int16_t               rawLt = 0;
  int16_t               rawRt = 0;
  uint32_t              available = 0;
  bool                  playStation = false;
  bool                  rumbleSupported = false;
  GamepadStateMachine   stateMachine;

  bool IsIdle() const {
    return currentButtons == 0 && stateMachine.isIdle() &&
           std::abs(stickState.leftX) < 0.15f && std::abs(stickState.leftY) < 0.15f &&
           std::abs(stickState.rightX) < 0.15f && std::abs(stickState.rightY) < 0.15f;
  }
};

class GamepadManager {
 public:
  GamepadManager();
  ~GamepadManager();

  bool Initialize(HWND targetWindow);
  void Shutdown();

  void SetBindings(std::vector<GamepadBind> binds);
  void ClearBindings();
  void SetMappingMask(uint32_t mask);

  // Capture mode for "Set Bind" dialog
  void BeginCapture();
  void CancelCapture();
  bool capturing() const { return capturing_.load(std::memory_order_relaxed); }
  uint32_t GetCaptureLiveChord() const;
  std::wstring GetCaptureControllerName() const;

  // Connected controllers and active device selection
  int ConnectedCount() const;
  std::wstring FirstControllerName() const;
  std::vector<ControllerDeviceInfo> ConnectedControllers() const;

  void SetPreferredController(const std::wstring& nameOrAuto);
  std::wstring GetPreferredController() const;
  std::wstring GetActiveControllerName() const;

  bool IsAvailable() const { return initialized_; }

  // Stick & button queries (routed to radial owner if radial is active, else active controller)
  GamepadStickState GetStickState() const;
  uint32_t          GetCurrentButtons() const;

  // Radial menu controller ownership. Ownership only routes sticks/buttons; the overlay's
  // own lifecycle never depends on it (see ui/RadialInput.h).
  void ClearRadialOwner();

  // Live values for the calibration screen: the radial owner when one exists, otherwise
  // the active controller. Cheap enough to call once per repaint, never per frame of a
  // game. `all` lists every connected device.
  ControllerDiagnostics Diagnostics() const;
  std::vector<ControllerDiagnostics> AllDiagnostics() const;

  // Optional haptics. Off by default; a request is dropped silently when disabled, when
  // no device owns the interaction, or when the pad has no rumble motors.
  void SetRumble(bool enabled, int strengthPercent);
  void RequestRumble(RumbleEvent event);

  // Timing configuration
  void SetChordResolutionMs(uint32_t ms);
  uint32_t GetChordResolutionMs() const { return chordResolutionMs_.load(std::memory_order_relaxed); }

 private:
  void PollingThread();
  void HandleControllerAdded(int deviceIndex);
  void HandleControllerRemoved(SDL_JoystickID instanceId);
  uint32_t PollDeviceButtons(GamepadDevice& dev);
  void UpdateDeviceSticks(GamepadDevice& dev);
  void DrainRumble();

  HWND                                targetWindow_ = nullptr;
  mutable std::mutex                  mutex_;
  std::thread                         thread_;
  std::atomic<bool>                   running_{false};
  std::atomic<bool>                   capturing_{false};
  std::atomic<int>                    connectedCount_{0};
  std::atomic<uint32_t>               currentButtons_{0};
  std::atomic<uint32_t>               chordResolutionMs_{kDefaultChordResolutionMs};
  bool                                initialized_ = false;

  // Configured binding matcher
  GamepadMatcher                      matcher_;
  MappingSource                       mappingSource_;
  uint32_t                            mappingMask_ = 0;
  HWND                                mappingFocus_ = nullptr;

  // Active controller settings
  std::wstring                        preferredController_ = L"auto";
  SDL_JoystickID                      activeControllerId_ = kNoDevice;
  std::wstring                        activeControllerName_;

  // Radial menu owner
  SDL_JoystickID                      radialOwnerId_ = kNoDevice;

  // Connected devices: instanceId -> GamepadDevice
  std::unordered_map<SDL_JoystickID, std::unique_ptr<GamepadDevice>> devices_;

  // Cached fallback stick state
  GamepadStickState                   stickState_{};
  std::wstring                        controllerName_;

  // Capture state
  SDL_JoystickID                      captureLockedControllerId_ = kNoDevice;
  std::wstring                        captureControllerName_;
  uint32_t                            captureHeld_ = 0;
  uint32_t                            capturePeak_ = 0;
  std::chrono::steady_clock::time_point captureStartTime_{};

  // Haptics
  std::atomic<bool>        rumbleEnabled_{false};
  std::atomic<int>         rumbleStrength_{45};
  // Written by the UI thread, drained by the polling thread, so every SDL rumble call
  // stays on the thread that owns the controller handles.
  std::atomic<RumbleEvent> pendingRumble_{RumbleEvent::None};
  uint64_t                 lastRumbleMs_ = 0;
};

}  // namespace chatter
