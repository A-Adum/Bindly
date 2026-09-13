#include "input/GamepadManager.h"
#include "core/Logger.h"
#include <xinput.h>
#include <algorithm>
#include <chrono>

namespace chatter {

namespace {

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

int CountBits(uint32_t v) {
  int c = 0;
  while (v) {
    c += (v & 1);
    v >>= 1;
  }
  return c;
}

uint32_t TranslateXInput(const XINPUT_GAMEPAD& pad) {
  uint32_t mask = 0;
  if (pad.wButtons & XINPUT_GAMEPAD_DPAD_UP) mask |= Pad::DPadUp;
  if (pad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) mask |= Pad::DPadDown;
  if (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) mask |= Pad::DPadLeft;
  if (pad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) mask |= Pad::DPadRight;
  if (pad.wButtons & XINPUT_GAMEPAD_START) mask |= Pad::Start;
  if (pad.wButtons & XINPUT_GAMEPAD_BACK) mask |= Pad::Back;
  if (pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) mask |= Pad::LeftThumb;
  if (pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) mask |= Pad::RightThumb;
  if (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) mask |= Pad::LB;
  if (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) mask |= Pad::RB;
  if (pad.wButtons & XINPUT_GAMEPAD_A) mask |= Pad::A;
  if (pad.wButtons & XINPUT_GAMEPAD_B) mask |= Pad::B;
  if (pad.wButtons & XINPUT_GAMEPAD_X) mask |= Pad::X;
  if (pad.wButtons & XINPUT_GAMEPAD_Y) mask |= Pad::Y;

  // Analog triggers with standard XInput threshold
  if (pad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) mask |= Pad::LT;
  if (pad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) mask |= Pad::RT;

  return mask;
}

}  // namespace

GamepadManager::GamepadManager() = default;

GamepadManager::~GamepadManager() {
  Shutdown();
}

bool GamepadManager::Initialize(TriggerFn onTrigger) {
  Shutdown();
  onTrigger_ = std::move(onTrigger);

  // Try loading XInput from system
  xinputDll_ = LoadLibraryW(L"xinput1_4.dll");
  if (!xinputDll_) xinputDll_ = LoadLibraryW(L"xinput1_3.dll");
  if (!xinputDll_) xinputDll_ = LoadLibraryW(L"xinput9_1_0.dll");

  if (!xinputDll_) {
    LogWarn(L"input", L"XInput DLL not found; controller support unavailable.");
    return false;
  }

  pGetState_ = reinterpret_cast<void*>(GetProcAddress(xinputDll_, "XInputGetState"));
  if (!pGetState_) {
    LogWarn(L"input", L"XInputGetState entrypoint missing.");
    FreeLibrary(xinputDll_);
    xinputDll_ = nullptr;
    return false;
  }

  running_ = true;
  thread_ = std::thread(&GamepadManager::PollingThread, this);
  LogInfo(L"input", L"Controller support initialized (XInput)");
  return true;
}

void GamepadManager::Shutdown() {
  running_ = false;
  if (thread_.joinable()) {
    thread_.join();
  }
  if (xinputDll_) {
    FreeLibrary(xinputDll_);
    xinputDll_ = nullptr;
  }
  pGetState_ = nullptr;
  binds_.clear();
  onCapture_ = nullptr;
  capturing_ = false;
}

void GamepadManager::SetBindings(std::vector<GamepadBind> binds) {
  std::lock_guard lock(mutex_);
  binds_ = std::move(binds);
}

void GamepadManager::ClearBindings() {
  std::lock_guard lock(mutex_);
  binds_.clear();
}

void GamepadManager::BeginCapture(CaptureFn onCapture) {
  std::lock_guard lock(mutex_);
  onCapture_ = std::move(onCapture);
  captureHeld_ = 0;
  capturePeak_ = 0;
  captureStartMs_ = GetTickCount64();
  capturing_ = true;
}

void GamepadManager::CancelCapture() {
  std::lock_guard lock(mutex_);
  if (!capturing_) return;
  capturing_ = false;
  auto cb = std::move(onCapture_);
  onCapture_ = nullptr;
  if (cb) cb(false, {});
}

int GamepadManager::ConnectedCount() const {
  return connectedCount_.load(std::memory_order_relaxed);
}

uint32_t GamepadManager::ReadControllerState(DWORD userIndex, bool& connected) {
  if (!pGetState_) {
    connected = false;
    return 0;
  }
  auto fn = reinterpret_cast<XInputGetStateFn>(pGetState_);
  XINPUT_STATE state{};
  DWORD res = fn(userIndex, &state);
  if (res == ERROR_SUCCESS) {
    connected = true;
    return TranslateXInput(state.Gamepad);
  }
  connected = false;
  return 0;
}

void GamepadManager::PollingThread() {
  uint32_t prevButtons[4] = {0, 0, 0, 0};
  uint32_t activeTrigger[4] = {0, 0, 0, 0};

  while (running_) {
    int connectedNow = 0;
    uint32_t combinedCurrent = 0;

    for (DWORD i = 0; i < 4; ++i) {
      bool connected = false;
      uint32_t cur = ReadControllerState(i, connected);
      if (connected) {
        ++connectedNow;
        combinedCurrent |= cur;

        // Process button changes per controller
        if (capturing_) {
          // Handled below via combinedCurrent
        } else {
          // Match binds against this controller
          if (cur != prevButtons[i]) {
            uint32_t newlyPressed = cur & ~prevButtons[i];
            if (newlyPressed != 0) {
              std::lock_guard lock(mutex_);
              // Find best matching chord (most buttons)
              const GamepadBind* best = nullptr;
              int bestCount = 0;
              for (const auto& b : binds_) {
                if ((cur & b.buttons) == b.buttons) {
                  int count = CountBits(b.buttons);
                  if (count > bestCount) {
                    best = &b;
                    bestCount = count;
                  }
                }
              }
              if (best && (activeTrigger[i] != best->buttons)) {
                activeTrigger[i] = best->buttons;
                if (onTrigger_) {
                  onTrigger_(best->isCancel, best->token);
                }
              }
            }
          }
          // Release active trigger if chord is no longer held
          if (activeTrigger[i] && ((cur & activeTrigger[i]) != activeTrigger[i])) {
            activeTrigger[i] = 0;
          }
        }
        prevButtons[i] = cur;
      } else {
        prevButtons[i] = 0;
        activeTrigger[i] = 0;
      }
    }

    connectedCount_.store(connectedNow, std::memory_order_relaxed);

    // Handle chord capture
    if (capturing_) {
      std::lock_guard lock(mutex_);
      if (capturing_ && onCapture_) {
        uint64_t now = GetTickCount64();
        if (combinedCurrent != 0) {
          captureHeld_ = combinedCurrent;
          capturePeak_ |= combinedCurrent;
        } else if (capturePeak_ != 0) {
          // All buttons were released after pressing some -> capture complete!
          uint32_t capturedChord = capturePeak_;
          capturing_ = false;
          auto cb = std::move(onCapture_);
          onCapture_ = nullptr;
          if (cb) {
            Hotkey hk;
            hk.device = InputDevice::Gamepad;
            hk.gamepadButtons = capturedChord;
            cb(true, hk);
          }
        } else if (now - captureStartMs_ > 8000) {
          // Timeout
          capturing_ = false;
          auto cb = std::move(onCapture_);
          onCapture_ = nullptr;
          if (cb) cb(false, {});
        }
      }
    }

    // Adaptive sleep: 10 ms (100 Hz) when active, 1000 ms when no gamepads connected
    if (connectedNow > 0 || capturing_) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
  }
}

}  // namespace chatter
