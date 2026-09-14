#define SDL_MAIN_HANDLED
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <SDL.h>

#include "input/GamepadManager.h"
#include "core/Logger.h"
#include "core/StringUtil.h"

#include <algorithm>
#include <chrono>

namespace chatter {

namespace {

int CountBits(uint32_t v) {
  int c = 0;
  while (v) {
    c += (v & 1);
    v >>= 1;
  }
  return c;
}

}  // namespace

GamepadManager::GamepadManager() = default;

GamepadManager::~GamepadManager() {
  Shutdown();
}

bool GamepadManager::Initialize(HWND targetWindow) {
  Shutdown();
  targetWindow_ = targetWindow;

  SDL_SetMainReady();
  // Enable background controller polling when not focused
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  // Enable native HIDAPI drivers for PS4, PS5 (DualSense), Switch Pro, Xbox
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH, "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "1");

  if (SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
    LogWarn(L"input", L"SDL_Init failed: %hs", SDL_GetError());
    return false;
  }

  initialized_ = true;
  running_ = true;
  thread_ = std::thread(&GamepadManager::PollingThread, this);
  LogInfo(L"input", L"Controller support initialized (SDL2 GameController / HIDAPI)");
  return true;
}

void GamepadManager::Shutdown() {
  running_ = false;
  if (thread_.joinable()) {
    thread_.join();
  }
  if (initialized_) {
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
    SDL_Quit();
    initialized_ = false;
  }
  binds_.clear();
  capturing_ = false;
  connectedCount_.store(0);
  currentButtons_.store(0);
}

void GamepadManager::SetBindings(std::vector<GamepadBind> binds) {
  std::lock_guard lock(mutex_);
  binds_ = std::move(binds);
}

void GamepadManager::ClearBindings() {
  std::lock_guard lock(mutex_);
  binds_.clear();
}

void GamepadManager::BeginCapture() {
  std::lock_guard lock(mutex_);
  captureHeld_ = 0;
  capturePeak_ = 0;
  captureStartMs_ = GetTickCount64();
  capturing_ = true;
}

void GamepadManager::CancelCapture() {
  std::lock_guard lock(mutex_);
  if (!capturing_) return;
  capturing_ = false;
  captureHeld_ = 0;
  capturePeak_ = 0;
}

GamepadStickState GamepadManager::GetStickState() const {
  std::lock_guard lock(mutex_);
  return stickState_;
}

uint32_t GamepadManager::GetCurrentButtons() const {
  return currentButtons_.load(std::memory_order_relaxed);
}

int GamepadManager::ConnectedCount() const {
  return connectedCount_.load(std::memory_order_relaxed);
}

std::wstring GamepadManager::FirstControllerName() const {
  std::lock_guard lock(mutex_);
  return controllerName_;
}

uint32_t GamepadManager::ReadController(void* controllerPtr) {
  if (!controllerPtr) return 0;
  auto* gc = static_cast<SDL_GameController*>(controllerPtr);
  uint32_t mask = 0;

  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A)) mask |= Pad::A;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B)) mask |= Pad::B;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_X)) mask |= Pad::X;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y)) mask |= Pad::Y;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK)) mask |= Pad::Back;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START)) mask |= Pad::Start;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_LEFTSTICK)) mask |= Pad::LeftThumb;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) mask |= Pad::RightThumb;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) mask |= Pad::LB;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) mask |= Pad::RB;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP)) mask |= Pad::DPadUp;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) mask |= Pad::DPadDown;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) mask |= Pad::DPadLeft;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) mask |= Pad::DPadRight;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_TOUCHPAD)) mask |= Pad::Touchpad;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_GUIDE)) mask |= Pad::Guide;
  if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_MISC1)) mask |= Pad::Misc1;

  // Analog triggers (threshold > 8000 on 0..32767 range)
  if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000) mask |= Pad::LT;
  if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000) mask |= Pad::RT;

  return mask;
}

void GamepadManager::PollingThread() {
  SDL_GameController* controllers[4] = {nullptr, nullptr, nullptr, nullptr};
  uint32_t prevButtons[4] = {0, 0, 0, 0};
  uint32_t activeTrigger[4] = {0, 0, 0, 0};

  while (running_) {
    SDL_GameControllerUpdate();

    int numJoysticks = SDL_NumJoysticks();
    int connectedNow = 0;
    std::wstring firstName;
    uint32_t combinedCurrent = 0;

    for (int i = 0; i < 4; ++i) {
      if (i < numJoysticks) {
        if (!controllers[i] && SDL_IsGameController(i)) {
          controllers[i] = SDL_GameControllerOpen(i);
          if (controllers[i]) {
            const char* name = SDL_GameControllerName(controllers[i]);
            LogInfo(L"input", L"Controller %d connected: %hs", i, name ? name : "Unknown");
          }
        }
      } else {
        if (controllers[i]) {
          SDL_GameControllerClose(controllers[i]);
          controllers[i] = nullptr;
        }
      }

      if (controllers[i]) {
        if (!SDL_GameControllerGetAttached(controllers[i])) {
          SDL_GameControllerClose(controllers[i]);
          controllers[i] = nullptr;
          prevButtons[i] = 0;
          activeTrigger[i] = 0;
          continue;
        }

        ++connectedNow;
        if (firstName.empty()) {
          const char* name = SDL_GameControllerName(controllers[i]);
          if (name) firstName = Utf8ToWide(name);
        }

        uint32_t cur = ReadController(controllers[i]);
        combinedCurrent |= cur;

        if (!capturing_) {
          if (cur != prevButtons[i]) {
            uint32_t newlyPressed = cur & ~prevButtons[i];
            if (newlyPressed != 0) {
              std::lock_guard lock(mutex_);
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
                if (targetWindow_) {
                  PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_TRIGGER,
                               static_cast<WPARAM>(best->kind),
                               static_cast<LPARAM>(best->token));
                }
              }
            }
          }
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
    currentButtons_.store(combinedCurrent, std::memory_order_relaxed);
    {
      std::lock_guard lock(mutex_);
      controllerName_ = firstName;
      if (controllers[0]) {
        stickState_.leftX = SDL_GameControllerGetAxis(controllers[0], SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
        stickState_.leftY = SDL_GameControllerGetAxis(controllers[0], SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
        stickState_.rightX = SDL_GameControllerGetAxis(controllers[0], SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
        stickState_.rightY = SDL_GameControllerGetAxis(controllers[0], SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
        stickState_.buttons = combinedCurrent;
        stickState_.active = true;
      } else {
        stickState_ = {};
      }
    }
    // Handle chord capture
    if (capturing_) {
      std::lock_guard lock(mutex_);
      if (capturing_) {
        uint64_t now = GetTickCount64();
        if (combinedCurrent != 0) {
          captureHeld_ = combinedCurrent;
          capturePeak_ |= combinedCurrent;
        } else if (capturePeak_ != 0) {
          uint32_t capturedChord = capturePeak_;
          capturing_ = false;
          capturePeak_ = 0;
          captureHeld_ = 0;
          if (targetWindow_) {
            PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_CAPTURE, 1, static_cast<LPARAM>(capturedChord));
          }
        } else if (now - captureStartMs_ > 8000) {
          capturing_ = false;
          capturePeak_ = 0;
          captureHeld_ = 0;
          if (targetWindow_) {
            PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_CAPTURE, 0, 0);
          }
        }
      }
    }
    // Adaptive sleep: 10 ms (100 Hz) when active, 1000 ms when idle
    if (connectedNow > 0 || capturing_) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
  }

  // Cleanup open controllers on shutdown
  for (int i = 0; i < 4; ++i) {
    if (controllers[i]) {
      SDL_GameControllerClose(controllers[i]);
      controllers[i] = nullptr;
    }
  }
}

}  // namespace chatter
