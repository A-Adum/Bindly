// Chatter - Centralized gamepad definitions, thresholds, and data structures.
#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <bit>

#include "config/Model.h"

namespace chatter {

// Chord resolution timing
constexpr uint32_t kDefaultChordResolutionMs = 50;  // 50 ms window for ambiguous chord prefix resolution

// SDL GameController trigger axis is in [0, 32767].
// Analog trigger hysteresis thresholds:
// Separate press and release thresholds prevent repeated noise/fluttering at activation boundary.
constexpr int16_t kTriggerPressThreshold = 19660;    // ~60% of 32767
constexpr int16_t kTriggerReleaseThreshold = 13107;  // ~40% of 32767
constexpr float kTriggerPressThresholdNormalized = 0.60f;
constexpr float kTriggerReleaseThresholdNormalized = 0.40f;

// Capture timeout
constexpr uint64_t kGamepadCaptureTimeoutMs = 8000;

// Controller identity. SDL hands instance id 0 to the first joystick opened in a process,
// so 0 is a *valid* device and must never double as "nothing selected": only kNoDevice
// may mean that. Using 0 as the sentinel made every radial interaction on the first
// controller look unowned.
using GamepadDeviceId = int32_t;
constexpr GamepadDeviceId kNoDevice = -1;
constexpr bool HasDevice(GamepadDeviceId id) { return id != kNoDevice; }

// Helper: count number of active buttons in a Pad::* bitmask
inline int CountPadBits(uint32_t buttons) {
  return std::popcount(buttons);
}

// Helper: check if 'sub' is a subset of 'super'
constexpr bool IsPadSubset(uint32_t sub, uint32_t super) {
  return (sub & super) == sub;
}

// Helper: check if 'sub' is a strict subset of 'super' (sub is contained in super and has fewer bits)
inline bool IsPadStrictSubset(uint32_t sub, uint32_t super) {
  return (sub & super) == sub && CountPadBits(super) > CountPadBits(sub);
}

// Analog trigger hysteresis state tracker
struct TriggerHysteresis {
  bool ltPressed = false;
  bool rtPressed = false;

  void Reset() {
    ltPressed = false;
    rtPressed = false;
  }

  // Updates trigger states using hysteresis.
  // rawLt and rawRt are in [0, 32767].
  // Returns bitmask containing Pad::LT and/or Pad::RT.
  uint32_t Update(int16_t rawLt, int16_t rawRt) {
    if (rawLt >= kTriggerPressThreshold) {
      ltPressed = true;
    } else if (rawLt <= kTriggerReleaseThreshold) {
      ltPressed = false;
    }

    if (rawRt >= kTriggerPressThreshold) {
      rtPressed = true;
    } else if (rawRt <= kTriggerReleaseThreshold) {
      rtPressed = false;
    }

    uint32_t mask = 0;
    if (ltPressed) mask |= Pad::LT;
    if (rtPressed) mask |= Pad::RT;
    return mask;
  }
};

// Analog stick and button snapshot for a controller
struct GamepadStickState {
  float    rightX = 0.0f; // -1.0 to 1.0
  float    rightY = 0.0f; // -1.0 to 1.0
  float    leftX = 0.0f;  // -1.0 to 1.0
  float    leftY = 0.0f;  // -1.0 to 1.0
  uint32_t buttons = 0;   // Pad::* bitmask
  bool     active = false;
};

// Live per-device snapshot for the calibration screen. Copied under the manager's mutex
// on demand; nothing here is on the polling hot path.
struct ControllerDiagnostics {
  bool            present = false;
  GamepadDeviceId instanceId = kNoDevice;
  std::wstring    name;
  float           leftX = 0.0f, leftY = 0.0f;
  float           rightX = 0.0f, rightY = 0.0f;
  int16_t         rawLt = 0, rawRt = 0;
  uint32_t        buttons = 0;
  uint32_t        available = 0;  // Pad::* buttons this controller has at all
  bool            playStation = false;
  bool            rumbleSupported = false;
  bool            isRadialOwner = false;
};

// The wheel button for a controller that lacks the configured one. The left stick click is
// first because the wheel needs that stick anyway and Rocket League only uses it for items.
// GameCube pads and arcade sticks have no stick click. Returns 0 when none of these exist.
constexpr uint32_t DefaultWheelButton(uint32_t available) {
  for (const uint32_t button : {uint32_t{Pad::LeftThumb}, uint32_t{Pad::Back}, uint32_t{Pad::RightThumb}})
    if (available & button) return button;
  return 0;
}

// Optional haptic feedback. Requests are queued for the polling thread, so every SDL
// call still happens on the one thread that owns the controller handles.
enum class RumbleEvent {
  None = 0,
  SectorChange,  // shortest tick: fires often, must stay barely perceptible
  WheelChange,   // slightly longer, so a page flip is distinguishable from a sector move
  Confirm,       // pulse once a message has actually entered the send queue
};

// Minimum spacing between haptic events. Without it a stick hovering on a boundary would
// rumble every poll, which is both unpleasant and a real battery drain.
constexpr uint64_t kRumbleMinIntervalMs = 45;

struct RumbleShape {
  uint16_t lowFrequency = 0;
  uint16_t highFrequency = 0;
  uint32_t durationMs = 0;
};

// `strengthPercent` is the user's configured intensity (5..100).
constexpr RumbleShape MakeRumbleShape(RumbleEvent event, int strengthPercent) {
  const int pct = strengthPercent < 5 ? 5 : (strengthPercent > 100 ? 100 : strengthPercent);
  const auto scale = [pct](int base) {
    return static_cast<uint16_t>(static_cast<int64_t>(base) * pct / 100);
  };
  switch (event) {
    case RumbleEvent::SectorChange: return {scale(7000), scale(2500), 22};
    case RumbleEvent::WheelChange:  return {scale(14000), scale(6000), 45};
    case RumbleEvent::Confirm:      return {scale(20000), scale(14000), 80};
    case RumbleEvent::None:         break;
  }
  return {};
}

// Configured gamepad binding. Chords are commutative bitmasks: order never matters.
struct GamepadBind {
  uint32_t   buttons = 0;  // Pad::* bitmask
  HotkeyKind kind = HotkeyKind::Cancel;

  bool operator==(const GamepadBind& o) const = default;
};

// Discovered controller info
struct ControllerDeviceInfo {
  uint32_t     instanceId = 0;
  std::wstring name;
  bool         active = false;
};

}  // namespace chatter
