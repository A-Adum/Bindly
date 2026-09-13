// Chatter - SDL2 GameController integration.
//
// Uses SDL2 with native HIDAPI and DirectInput/RawInput drivers for universal gamepad support:
// DualSense (PS5), DualShock 4 (PS4), Xbox Series X/S, Xbox One, Xbox 360, Switch Pro,
// 8BitDo, and all standard PC controllers.
//
// Reads controllers in background using SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS.
// Supports single buttons and chords (e.g. Back + D-Pad Up, LB + A, LT + RT + Y).
#pragma once

#include <windows.h>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "config/Model.h"

namespace chatter {

struct GamepadBind {
  uint32_t   buttons = 0;  // Pad::* bitmask
  uint64_t   token = 0;    // slot id or cancel
  bool       isCancel = false;
};

class GamepadManager {
 public:
  using TriggerFn = std::function<void(bool isCancel, uint64_t token)>;
  using CaptureFn = std::function<void(bool captured, Hotkey key)>;

  GamepadManager();
  ~GamepadManager();

  bool Initialize(TriggerFn onTrigger);
  void Shutdown();

  void SetBindings(std::vector<GamepadBind> binds);
  void ClearBindings();

  // Capture mode for "Set Bind" dialog
  void BeginCapture(CaptureFn onCapture);
  void CancelCapture();
  bool capturing() const { return capturing_; }

  int          ConnectedCount() const;
  std::wstring FirstControllerName() const;
  bool         IsAvailable() const { return initialized_; }

 private:
  void PollingThread();
  uint32_t ReadController(void* controllerPtr);

  TriggerFn onTrigger_;
  CaptureFn onCapture_;

  mutable std::mutex         mutex_;
  std::vector<GamepadBind>   binds_;
  std::thread                thread_;
  std::atomic<bool>          running_{false};
  std::atomic<bool>          capturing_{false};
  std::atomic<int>           connectedCount_{0};
  std::wstring               controllerName_;
  bool                       initialized_ = false;

  // Capture state
  uint32_t captureHeld_ = 0;
  uint32_t capturePeak_ = 0;
  uint64_t captureStartMs_ = 0;
};

}  // namespace chatter
