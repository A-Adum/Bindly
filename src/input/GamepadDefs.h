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
