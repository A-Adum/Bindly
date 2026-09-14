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
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/Messages.h"
#include "config/Model.h"

namespace chatter {

struct GamepadStickState {
  float    rightX = 0.0f; // -1.0 to 1.0
  float    rightY = 0.0f; // -1.0 to 1.0
  float    leftX = 0.0f;
  float    leftY = 0.0f;
  uint32_t buttons = 0;
  bool     active = false;
};

struct GamepadBind {
  uint32_t   buttons = 0;  // Pad::* bitmask
  uint64_t   token = 0;    // slot id or 0
  HotkeyKind kind = HotkeyKind::QuickChat;
};

class GamepadManager {
 public:
  GamepadManager();
  ~GamepadManager();

  bool Initialize(HWND targetWindow);
  void Shutdown();

  void SetBindings(std::vector<GamepadBind> binds);
  void ClearBindings();

  // Capture mode for "Set Bind" dialog
  void BeginCapture();
  void CancelCapture();
  bool capturing() const { return capturing_.load(std::memory_order_relaxed); }

  int               ConnectedCount() const;
  std::wstring      FirstControllerName() const;
  bool              IsAvailable() const { return initialized_; }
  GamepadStickState GetStickState() const;
  uint32_t          GetCurrentButtons() const;

 private:
  void PollingThread();
  uint32_t ReadController(void* controllerPtr);

  HWND                       targetWindow_ = nullptr;
  mutable std::mutex         mutex_;
  std::vector<GamepadBind>   binds_;
  std::thread                thread_;
  std::atomic<bool>          running_{false};
  std::atomic<bool>          capturing_{false};
  std::atomic<int>           connectedCount_{0};
  std::atomic<uint32_t>      currentButtons_{0};
  GamepadStickState          stickState_{};
  std::wstring               controllerName_;
  bool                       initialized_ = false;

  // Capture state (accessed on polling thread during capture)
  uint32_t captureHeld_ = 0;
  uint32_t capturePeak_ = 0;
  uint64_t captureStartMs_ = 0;
};

}  // namespace chatter
