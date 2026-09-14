// Chatter - Explicit per-controller input state machine and chord resolver.
#pragma once

#include <chrono>
#include <cstdint>

#include "input/GamepadDefs.h"
#include "input/GamepadMatcher.h"

namespace chatter {

enum class GamepadInputState {
  Idle,          // No buttons pressed
  ChordBuilding, // 1+ buttons pressed; waiting for potential superset or timeout
  Resolved,      // Action resolved and fired; waiting for chord release
  Held,          // Buttons held that don't match any binding or follow resolution
};

const wchar_t* GamepadInputStateName(GamepadInputState state);

struct GamepadResolutionEvent {
  bool fired = false;
  GamepadBind binding{};
  bool timedOut = false;
  // False when the chord had already been fully released at the moment it resolved
  // (a tap shorter than the resolution window). Hold-style actions such as the radial
  // menu must ignore those: there is nothing left to hold the overlay open.
  bool heldAtFire = true;
};

class GamepadStateMachine {
 public:
  explicit GamepadStateMachine(uint32_t chordWindowMs = kDefaultChordResolutionMs);

  void Reset();

  // Feeds current physical button bitmask (including hysteresis triggers).
  // now: steady_clock timestamp
  // matcher: configured bindings matcher
  // Returns event indicating if a binding was resolved on this tick.
  GamepadResolutionEvent Update(uint32_t currentButtons,
                                std::chrono::steady_clock::time_point now,
                                const GamepadMatcher& matcher);

  GamepadInputState state() const { return state_; }
  bool isIdle() const { return state_ == GamepadInputState::Idle; }
  uint32_t pendingChord() const { return pendingChord_; }
  uint32_t peakChord() const { return peakChord_; }
  uint32_t resolvedChord() const { return resolvedChord_; }
  const GamepadBind& resolvedBind() const { return resolvedBind_; }

  void SetChordWindowMs(uint32_t ms) { chordWindowMs_ = ms; }
  uint32_t chordWindowMs() const { return chordWindowMs_; }
  std::chrono::steady_clock::time_point chordStartTime() const { return chordStartTime_; }

 private:
  GamepadInputState state_ = GamepadInputState::Idle;
  uint32_t chordWindowMs_ = kDefaultChordResolutionMs;
  std::chrono::steady_clock::time_point chordStartTime_{};

  uint32_t pendingChord_ = 0;
  uint32_t peakChord_ = 0;
  uint32_t resolvedChord_ = 0;
  GamepadBind resolvedBind_{};
};

}  // namespace chatter
