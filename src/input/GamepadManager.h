// Chatter - XInput gamepad integration.
//
// Reads controllers in background using standard Windows XInput without hooks or injection.
// Supports single buttons and chords (e.g. Back + D-Pad Up, LB + A, LT + RT + Y).
// Polls at 100 Hz when at least one controller is connected, and drops to 1 Hz when no
// controllers are detected, ensuring virtually zero CPU usage when idle.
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

  int  ConnectedCount() const;
  bool IsAvailable() const { return pGetState_ != nullptr; }

 private:
  void PollingThread();
  uint32_t ReadControllerState(DWORD userIndex, bool& connected);
  void ProcessInput(uint32_t currentButtons, uint32_t prevButtons, uint32_t& activeTrigger);

  HMODULE   xinputDll_ = nullptr;
  void*     pGetState_ = nullptr; // XInputGetState function pointer
  TriggerFn onTrigger_;
  CaptureFn onCapture_;

  mutable std::mutex         mutex_;
  std::vector<GamepadBind>   binds_;
  std::thread                thread_;
  std::atomic<bool>          running_{false};
  std::atomic<bool>          capturing_{false};
  std::atomic<int>           connectedCount_{0};

  // Capture state
  uint32_t captureHeld_ = 0;
  uint32_t capturePeak_ = 0;
  uint64_t captureStartMs_ = 0;
};

}  // namespace chatter
