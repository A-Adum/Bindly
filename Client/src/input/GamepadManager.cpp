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
#include "input/KeyNames.h"

#include <algorithm>
#include <chrono>

namespace chatter {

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
    LogWarn(L"gamepad", L"SDL_Init failed: %hs", SDL_GetError());
    return false;
  }

  initialized_ = true;
  running_ = true;
  thread_ = std::thread(&GamepadManager::PollingThread, this);
  LogInfo(L"gamepad", L"Controller support initialized (SDL2 GameController / HIDAPI)");
  return true;
}

void GamepadManager::Shutdown() {
  running_ = false;
  if (thread_.joinable()) {
    thread_.join();
  }

  {
    std::lock_guard lock(mutex_);
    for (auto& [id, dev] : devices_) {
      if (dev && dev->controller) {
        SDL_GameControllerClose(dev->controller);
        dev->controller = nullptr;
      }
    }
    devices_.clear();
    matcher_.Clear();
    capturing_ = false;
    activeControllerId_ = kNoDevice;
    activeControllerName_.clear();
    radialOwnerId_ = kNoDevice;
    captureLockedControllerId_ = kNoDevice;
    captureHeld_ = 0;
    capturePeak_ = 0;
  }

  if (initialized_) {
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
    SDL_Quit();
    initialized_ = false;
  }

  connectedCount_.store(0);
  currentButtons_.store(0);
}

void GamepadManager::SetBindings(std::vector<GamepadBind> binds) {
  std::lock_guard lock(mutex_);
  matcher_.SetBindings(std::move(binds));

  auto conflicts = matcher_.FindConflicts();
  if (!conflicts.empty()) {
    LogWarn(L"gamepad", L"Configured bindings contain %zu duplicate/conflicting chord(s)", conflicts.size());
  }
}

void GamepadManager::ClearBindings() {
  std::lock_guard lock(mutex_);
  matcher_.Clear();
}

void GamepadManager::SetMappingMask(uint32_t mask) {
  std::lock_guard lock(mutex_);
  mappingMask_ = mask;
  mappingSource_ = {};
  mappingFocus_ = nullptr;
}

void GamepadManager::SetChordResolutionMs(uint32_t ms) {
  chordResolutionMs_.store(ms, std::memory_order_relaxed);
  std::lock_guard lock(mutex_);
  for (auto& [id, dev] : devices_) {
    if (dev) {
      dev->stateMachine.SetChordWindowMs(ms);
    }
  }
}

void GamepadManager::BeginCapture() {
  std::lock_guard lock(mutex_);
  captureLockedControllerId_ = kNoDevice;
  captureControllerName_.clear();
  captureHeld_ = 0;
  capturePeak_ = 0;
  captureStartTime_ = std::chrono::steady_clock::now();
  capturing_.store(true, std::memory_order_release);
  LogInfo(L"gamepad", L"Binding capture started; waiting for controller input");
}

void GamepadManager::CancelCapture() {
  std::lock_guard lock(mutex_);
  if (!capturing_.load(std::memory_order_relaxed)) return;
  capturing_.store(false, std::memory_order_release);
  captureLockedControllerId_ = kNoDevice;
  captureControllerName_.clear();
  captureHeld_ = 0;
  capturePeak_ = 0;
  LogInfo(L"gamepad", L"Binding capture cancelled");
}

uint32_t GamepadManager::GetCaptureLiveChord() const {
  std::lock_guard lock(mutex_);
  if (!capturing_.load(std::memory_order_relaxed)) return 0;
  return captureHeld_ != 0 ? captureHeld_ : capturePeak_;
}

std::wstring GamepadManager::GetCaptureControllerName() const {
  std::lock_guard lock(mutex_);
  return captureControllerName_;
}

int GamepadManager::ConnectedCount() const {
  return connectedCount_.load(std::memory_order_relaxed);
}

std::wstring GamepadManager::FirstControllerName() const {
  std::lock_guard lock(mutex_);
  if (!activeControllerName_.empty()) return activeControllerName_;
  return controllerName_;
}

std::vector<ControllerDeviceInfo> GamepadManager::ConnectedControllers() const {
  std::lock_guard lock(mutex_);
  std::vector<ControllerDeviceInfo> result;
  for (const auto& [id, dev] : devices_) {
    if (dev) {
      result.push_back({static_cast<uint32_t>(id), dev->name, (id == activeControllerId_)});
    }
  }
  return result;
}

void GamepadManager::SetPreferredController(const std::wstring& nameOrAuto) {
  std::lock_guard lock(mutex_);
  preferredController_ = nameOrAuto.empty() ? L"auto" : nameOrAuto;
  LogInfo(L"gamepad", L"Preferred controller set to: %s", preferredController_.c_str());

  if (preferredController_ != L"auto") {
    for (const auto& [id, dev] : devices_) {
      if (dev && dev->name == preferredController_) {
        activeControllerId_ = id;
        activeControllerName_ = dev->name;
        LogInfo(L"gamepad", L"Active controller locked to: [%d] %s", id, dev->name.c_str());
        break;
      }
    }
  }
}

std::wstring GamepadManager::GetPreferredController() const {
  std::lock_guard lock(mutex_);
  return preferredController_;
}

std::wstring GamepadManager::GetActiveControllerName() const {
  std::lock_guard lock(mutex_);
  return activeControllerName_;
}

void GamepadManager::ClearRadialOwner() {
  std::lock_guard lock(mutex_);
  if (HasDevice(radialOwnerId_)) {
    LogDebug(L"gamepad", L"Radial owner cleared (was [%d])", radialOwnerId_);
    radialOwnerId_ = kNoDevice;
  }
}

namespace {
ControllerDiagnostics Describe(const GamepadDevice& dev, bool isOwner) {
  ControllerDiagnostics d;
  d.present = true;
  d.instanceId = dev.instanceId;
  d.name = dev.name;
  d.detectedModel = dev.detectedModel;
  d.leftX = dev.stickState.leftX;
  d.leftY = dev.stickState.leftY;
  d.rightX = dev.stickState.rightX;
  d.rightY = dev.stickState.rightY;
  d.rawLt = dev.rawLt;
  d.rawRt = dev.rawRt;
  d.buttons = dev.currentButtons;
  d.rumbleSupported = dev.rumbleSupported;
  d.isRadialOwner = isOwner;
  return d;
}
}  // namespace

ControllerDiagnostics GamepadManager::Diagnostics() const {
  std::lock_guard lock(mutex_);
  // Same routing as GetStickState: the calibration readout must describe the device the
  // radial would actually listen to, otherwise it is measuring the wrong pad.
  for (auto id : {radialOwnerId_, activeControllerId_}) {
    if (!HasDevice(id)) continue;
    auto it = devices_.find(id);
    if (it != devices_.end() && it->second) return Describe(*it->second, id == radialOwnerId_);
  }
  if (!devices_.empty()) return Describe(*devices_.begin()->second, false);
  return {};
}

std::vector<ControllerDiagnostics> GamepadManager::AllDiagnostics() const {
  std::lock_guard lock(mutex_);
  std::vector<ControllerDiagnostics> out;
  out.reserve(devices_.size());
  for (const auto& [id, dev] : devices_)
    if (dev) out.push_back(Describe(*dev, id == radialOwnerId_));
  return out;
}

void GamepadManager::SetRumble(bool enabled, int strengthPercent) {
  rumbleEnabled_.store(enabled, std::memory_order_relaxed);
  rumbleStrength_.store(strengthPercent, std::memory_order_relaxed);
  if (!enabled) pendingRumble_.store(RumbleEvent::None, std::memory_order_relaxed);
}

void GamepadManager::RequestRumble(RumbleEvent event) {
  if (!rumbleEnabled_.load(std::memory_order_relaxed)) return;
  if (event == RumbleEvent::None) return;
  // Last request wins: a confirm pulse must never be starved by a queued sector tick.
  pendingRumble_.store(event, std::memory_order_relaxed);
}

void GamepadManager::DrainRumble() {
  const auto event = pendingRumble_.exchange(RumbleEvent::None, std::memory_order_relaxed);
  if (event == RumbleEvent::None) return;
  if (!rumbleEnabled_.load(std::memory_order_relaxed)) return;

  const uint64_t now = GetTickCount64();
  // Sector ticks arrive as fast as the stick can cross boundaries; rate limiting is what
  // keeps this "subtle feedback" rather than a continuous buzz.
  if (event == RumbleEvent::SectorChange && now - lastRumbleMs_ < kRumbleMinIntervalMs) return;

  const auto shape = MakeRumbleShape(event, rumbleStrength_.load(std::memory_order_relaxed));
  if (shape.durationMs == 0) return;

  std::lock_guard lock(mutex_);
  GamepadDevice* target = nullptr;
  for (auto id : {radialOwnerId_, activeControllerId_}) {
    if (!HasDevice(id)) continue;
    auto it = devices_.find(id);
    if (it != devices_.end() && it->second) { target = it->second.get(); break; }
  }
  // No owner, no motors, or a pad SDL refuses to rumble: do nothing. Haptics are never
  // allowed to become a prerequisite for input working.
  if (!target || !target->controller || !target->rumbleSupported) return;
  SDL_GameControllerRumble(target->controller, shape.lowFrequency, shape.highFrequency,
                           shape.durationMs);
  lastRumbleMs_ = now;
}

GamepadStickState GamepadManager::GetStickState() const {
  std::lock_guard lock(mutex_);
  // 1. If radial menu owner is set and active, route stick from radial owner
  if (HasDevice(radialOwnerId_)) {
    auto it = devices_.find(radialOwnerId_);
    if (it != devices_.end() && it->second) {
      return it->second->stickState;
    }
  }
  // 2. Route from active controller
  if (HasDevice(activeControllerId_)) {
    auto it = devices_.find(activeControllerId_);
    if (it != devices_.end() && it->second) {
      return it->second->stickState;
    }
  }
  // 3. Fallback to first device
  if (!devices_.empty()) {
    return devices_.begin()->second->stickState;
  }
  return {};
}

uint32_t GamepadManager::GetCurrentButtons() const {
  std::lock_guard lock(mutex_);
  if (HasDevice(radialOwnerId_)) {
    auto it = devices_.find(radialOwnerId_);
    if (it != devices_.end() && it->second) {
      return it->second->currentButtons;
    }
  }
  if (HasDevice(activeControllerId_)) {
    auto it = devices_.find(activeControllerId_);
    if (it != devices_.end() && it->second) {
      return it->second->currentButtons;
    }
  }
  return currentButtons_.load(std::memory_order_relaxed);
}

void GamepadManager::HandleControllerAdded(int deviceIndex) {
  if (!SDL_IsGameController(deviceIndex)) return;

  SDL_GameController* gc = SDL_GameControllerOpen(deviceIndex);
  if (!gc) {
    LogWarn(L"gamepad", L"Failed to open controller at index %d: %hs", deviceIndex, SDL_GetError());
    return;
  }

  SDL_Joystick* joy = SDL_GameControllerGetJoystick(gc);
  if (!joy) {
    SDL_GameControllerClose(gc);
    return;
  }

  SDL_JoystickID instanceId = SDL_JoystickInstanceID(joy);
  const char* rawName = SDL_GameControllerName(gc);
  std::wstring name = rawName ? Utf8ToWide(rawName) : L"Game Controller";

  // If this instance ID already exists for some reason, clean it up first
  auto existing = devices_.find(instanceId);
  if (existing != devices_.end()) {
    if (existing->second->controller) {
      SDL_GameControllerClose(existing->second->controller);
    }
    devices_.erase(existing);
  }

  auto dev = std::make_unique<GamepadDevice>();
  dev->instanceId = instanceId;
  dev->name = name;
  dev->controller = gc;
  // The two Sony generations can both report "Wireless Controller".
  switch (SDL_GameControllerGetType(gc)) {
    case SDL_CONTROLLER_TYPE_PS4: dev->detectedModel = kDualShock4; break;
    case SDL_CONTROLLER_TYPE_PS5: dev->detectedModel = kDualSense; break;
    case SDL_CONTROLLER_TYPE_XBOX360:
    case SDL_CONTROLLER_TYPE_XBOXONE: dev->detectedModel = kXbox; break;
    default: break;
  }
  dev->stateMachine.SetChordWindowMs(chordResolutionMs_.load(std::memory_order_relaxed));
  // Probed once at connect: SDL reports this per device, and a pad without motors must
  // simply never be asked to rumble rather than failing on every request.
  dev->rumbleSupported = SDL_GameControllerHasRumble(gc) == SDL_TRUE;

  devices_[instanceId] = std::move(dev);
  LogInfo(L"gamepad", L"Controller connected: [%d] %s", instanceId, name.c_str());

  if (!HasDevice(activeControllerId_)) {
    activeControllerId_ = instanceId;
    activeControllerName_ = name;
    LogInfo(L"gamepad", L"Controller [%d] %s selected as active", instanceId, name.c_str());
  } else if (preferredController_ != L"auto" && name == preferredController_) {
    activeControllerId_ = instanceId;
    activeControllerName_ = name;
    LogInfo(L"gamepad", L"Preferred controller [%d] %s reconnected and activated", instanceId, name.c_str());
  }
}

void GamepadManager::HandleControllerRemoved(SDL_JoystickID instanceId) {
  auto it = devices_.find(instanceId);
  if (it == devices_.end()) return;

  std::wstring name = it->second ? it->second->name : L"Unknown";
  LogInfo(L"gamepad", L"Controller disconnected: [%d] %s", instanceId, name.c_str());

  if (radialOwnerId_ == instanceId) {
    LogInfo(L"gamepad", L"Radial menu owner [%d] disconnected", instanceId);
    radialOwnerId_ = kNoDevice;
  }

  if (captureLockedControllerId_ == instanceId) {
    LogInfo(L"gamepad", L"Capture controller [%d] disconnected; cancelling capture", instanceId);
    captureLockedControllerId_ = kNoDevice;
    captureHeld_ = 0;
    capturePeak_ = 0;
    captureControllerName_.clear();
    capturing_.store(false, std::memory_order_release);
    if (targetWindow_) {
      PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_CAPTURE, 0, 0);
    }
  }

  if (activeControllerId_ == instanceId) {
    activeControllerId_ = kNoDevice;
    activeControllerName_.clear();
  }

  if (it->second && it->second->controller) {
    SDL_GameControllerClose(it->second->controller);
    it->second->controller = nullptr;
  }
  devices_.erase(it);

  // If another controller is connected, pick it as active
  if (!HasDevice(activeControllerId_) && !devices_.empty()) {
    activeControllerId_ = devices_.begin()->first;
    activeControllerName_ = devices_.begin()->second->name;
    LogInfo(L"gamepad", L"Active controller fallback to: [%d] %s", activeControllerId_, activeControllerName_.c_str());
  }
}

uint32_t GamepadManager::PollDeviceButtons(GamepadDevice& dev) {
  if (!dev.controller) return 0;
  auto* gc = dev.controller;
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

  // Analog triggers with centralized hysteresis. The raw values are retained for the
  // calibration readout: a resting trigger is exactly the kind of thing a user needs to
  // see rather than guess at.
  dev.rawLt = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
  dev.rawRt = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
  mask |= dev.triggers.Update(dev.rawLt, dev.rawRt);

  return mask;
}

void GamepadManager::UpdateDeviceSticks(GamepadDevice& dev) {
  if (!dev.controller) {
    dev.stickState = {};
    return;
  }
  auto* gc = dev.controller;
  dev.stickState.leftX = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
  dev.stickState.leftY = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
  dev.stickState.rightX = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
  dev.stickState.rightY = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
  dev.stickState.buttons = dev.currentButtons;
  dev.stickState.active = true;
}

void GamepadManager::PollingThread() {
  // Discover already-connected controllers
  int numJoysticks = SDL_NumJoysticks();
  {
    std::lock_guard lock(mutex_);
    for (int i = 0; i < numJoysticks; ++i) {
      if (SDL_IsGameController(i)) {
        HandleControllerAdded(i);
      }
    }
  }

  while (running_) {
    SDL_GameControllerUpdate();

    // Process hotplug events
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_CONTROLLERDEVICEADDED) {
        std::lock_guard lock(mutex_);
        HandleControllerAdded(event.cdevice.which);
      } else if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
        std::lock_guard lock(mutex_);
        HandleControllerRemoved(event.cdevice.which);
      }
    }

    size_t deviceCount = 0;
    bool isCapturing = false;

    {
      std::lock_guard lock(mutex_);
      deviceCount = devices_.size();
      isCapturing = capturing_.load(std::memory_order_relaxed);
      auto now = std::chrono::steady_clock::now();
      GamepadDeviceId actionDevice = kNoDevice;
      bool autoMode = (preferredController_.empty() || preferredController_ == L"auto");

      for (auto& [id, dev] : devices_) {
        if (!dev) continue;

        dev->prevButtons = dev->currentButtons;
        dev->currentButtons = PollDeviceButtons(*dev);
        UpdateDeviceSticks(*dev);

        bool hasInput = (dev->currentButtons != 0 ||
                         std::abs(dev->stickState.leftX) > 0.20f || std::abs(dev->stickState.leftY) > 0.20f ||
                         std::abs(dev->stickState.rightX) > 0.20f || std::abs(dev->stickState.rightY) > 0.20f);

        // Active controller tracking in Auto mode:
        if (autoMode) {
          if (!HasDevice(activeControllerId_)) {
            if (hasInput) {
              activeControllerId_ = id;
              activeControllerName_ = dev->name;
              LogDebug(L"gamepad", L"Active controller set to: [%d] %s", id, dev->name.c_str());
            }
          } else if (activeControllerId_ != id && hasInput) {
            auto itActive = devices_.find(activeControllerId_);
            if (itActive == devices_.end() || itActive->second->IsIdle()) {
              // Switch active device only when prior controller is completely idle
              activeControllerId_ = id;
              activeControllerName_ = dev->name;
              LogDebug(L"gamepad", L"Active controller switched to: [%d] %s", id, dev->name.c_str());
            }
          }
        }

        // Normal binding resolution (when not in capture mode)
        if (!isCapturing) {
          bool canTrigger = autoMode || (dev->name == preferredController_);
          if (canTrigger) {
            auto res = dev->stateMachine.Update(dev->currentButtons, now, matcher_);
            if (res.fired) {
              actionDevice = id;
              // The radial menu is a hold interaction: it stays open only while its chord is
              // down. A tap shorter than the resolution window resolves after release, so
              // opening the overlay there would flash it open and immediately close it.
              const bool holdAction = (res.binding.kind == HotkeyKind::RadialMenu);
              if (holdAction && !res.heldAtFire) {
                LogDebug(L"gamepad", L"[%d] Ignoring released-chord %s for hold action",
                         id, GamepadButtonStorage(res.binding.buttons).c_str());
                continue;
              }

              if (res.timedOut) {
                LogDebug(L"gamepad", L"[%d] Chord resolution window timed out: firing %s",
                         id, GamepadButtonStorage(res.binding.buttons).c_str());
              } else {
                LogInfo(L"gamepad", L"[%d] Chord resolved: %s",
                        id, GamepadButtonStorage(res.binding.buttons).c_str());
              }

              if (holdAction) {
                radialOwnerId_ = id;
                LogInfo(L"gamepad", L"Radial menu ownership locked to [%d] %s", id, dev->name.c_str());
              }

              if (targetWindow_) {
                PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_TRIGGER,
                             static_cast<WPARAM>(res.binding.kind), 0);
              }
            }

            // Keep ownership pinned for the whole hold. A stale Hide() from a previous
            // interaction can clear it after this one already started, which would make
            // the overlay look unowned and cancel itself mid-hold.
            if (dev->stateMachine.state() == GamepadInputState::Resolved &&
                dev->stateMachine.resolvedBind().kind == HotkeyKind::RadialMenu &&
                radialOwnerId_ != id) {
              radialOwnerId_ = id;
              LogDebug(L"gamepad", L"Radial ownership re-asserted for [%d]", id);
            }
          }
        }
      }

      if (mappingMask_) {
        auto it = devices_.find(activeControllerId_);
        auto* dev = it != devices_.end() ? it->second.get() : nullptr;
        const bool eligible = dev && (autoMode || dev->name == preferredController_);
        const uint32_t buttons = eligible ? dev->currentButtons & mappingMask_ : 0;
        const HWND focus = (buttons || mappingFocus_) ? GetForegroundWindow() : nullptr;
        // Hold a prefix until the existing resolver has had a chance to claim it.
        // Wheel navigation and profile chords must not also produce game input.
        const bool blocked = !eligible || isCapturing || actionDevice == activeControllerId_ ||
            (buttons && !focus) ||
            dev->stateMachine.state() == GamepadInputState::Resolved ||
            (mappingFocus_ && focus != mappingFocus_);
        mappingSource_.Update(eligible ? dev->instanceId : kNoDevice, buttons,
            eligible ? buttons & ~dev->prevButtons : 0,
            eligible && dev->stateMachine.state() == GamepadInputState::ChordBuilding,
            blocked, [&](uint32_t mask) {
              return PostMessageW(targetWindow_, WM_CHATTER_MAPPING, mask,
                                  reinterpret_cast<LPARAM>(mappingFocus_ ? mappingFocus_ : focus)) != 0;
            });
        mappingFocus_ = buttons ? focus : nullptr;
      }

      // Binding capture: locked to first active controller
      if (isCapturing) {
        if (!HasDevice(captureLockedControllerId_)) {
          // Wait for first controller providing non-zero buttons
          for (auto& [id, dev] : devices_) {
            if (dev && dev->currentButtons != 0) {
              captureLockedControllerId_ = id;
              captureControllerName_ = dev->name;
              captureHeld_ = dev->currentButtons;
              capturePeak_ = dev->currentButtons;
              LogInfo(L"gamepad", L"Binding capture locked to [%d] %s", id, dev->name.c_str());
              break;
            }
          }
        } else {
          auto it = devices_.find(captureLockedControllerId_);
          if (it != devices_.end() && it->second) {
            uint32_t btns = it->second->currentButtons;
            captureHeld_ = btns;
            if (btns != 0) {
              capturePeak_ |= btns;
            } else if (capturePeak_ != 0) {
              // Buttons fully released on the locked controller -> capture finished!
              uint32_t capturedChord = capturePeak_;
              capturing_.store(false, std::memory_order_release);
              captureLockedControllerId_ = kNoDevice;
              captureHeld_ = 0;
              capturePeak_ = 0;
              captureControllerName_.clear();
              LogInfo(L"gamepad", L"Captured controller chord: %s", GamepadButtonStorage(capturedChord).c_str());
              if (targetWindow_) {
                PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_CAPTURE, 1, static_cast<LPARAM>(capturedChord));
              }
            }
          } else {
            // Locked device disconnected mid-capture
            LogInfo(L"gamepad", L"Capture controller disconnected mid-capture; cancelling");
            capturing_.store(false, std::memory_order_release);
            captureLockedControllerId_ = kNoDevice;
            captureHeld_ = 0;
            capturePeak_ = 0;
            captureControllerName_.clear();
            if (targetWindow_) {
              PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_CAPTURE, 0, 0);
            }
          }
        }

        // Timeout check for capture (8 seconds)
        if (capturing_.load(std::memory_order_relaxed)) {
          auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - captureStartTime_).count();
          if (elapsed > static_cast<int64_t>(kGamepadCaptureTimeoutMs)) {
            LogInfo(L"gamepad", L"Binding capture timed out after %llu ms", elapsed);
            capturing_.store(false, std::memory_order_release);
            captureLockedControllerId_ = kNoDevice;
            captureHeld_ = 0;
            capturePeak_ = 0;
            captureControllerName_.clear();
            if (targetWindow_) {
              PostMessageW(targetWindow_, WM_CHATTER_GAMEPAD_CAPTURE, 0, 0);
            }
          }
        }
      }

      // Sync summary values
      connectedCount_.store(static_cast<int>(devices_.size()), std::memory_order_relaxed);
      if (!devices_.empty()) {
        auto it = devices_.find(activeControllerId_);
        if (it == devices_.end()) it = devices_.begin();
        currentButtons_.store(it->second->currentButtons, std::memory_order_relaxed);
        controllerName_ = it->second->name;
      } else {
        currentButtons_.store(0, std::memory_order_relaxed);
        controllerName_.clear();
      }
    }

    // Outside the per-poll block above: DrainRumble takes mutex_ itself, and it must not
    // add work to the poll while the lock is held.
    DrainRumble();

    // Adaptive sleep without holding lock:
    // 8 ms (125 Hz) when controllers connected or capturing; 250 ms when idle/no controllers
    if (deviceCount > 0 || isCapturing) {
      std::this_thread::sleep_for(std::chrono::milliseconds(8));
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
  }
}

}  // namespace chatter
