// Chatter - pure radial-overlay lifecycle decision.
//
// The overlay is opened from a message posted by the controller polling thread, so its
// first frames can run before the activation chord or its owning device is observable.
// Closing on "not held" in that window flashes the wheel open and shut, which is why the
// release check must be *armed* by a real hold first. Kept free of Win32 and SDL so the
// rules are unit-testable without a physical controller.
#pragma once

#include <cstdint>

namespace chatter::ui {

// Arming grace: how long the overlay tolerates not yet seeing its chord held.
constexpr uint64_t kRadialChordArmGraceMs = 250;

enum class RadialDecision {
  Keep,    // stay open
  Send,    // chord released after a real hold: commit the highlighted segment
  Cancel,  // close without sending
};

struct RadialInputSnapshot {
  bool     previewMode = false;
  bool     chordIsGamepad = false;
  bool     chordHeld = false;
  bool     sawChordHeld = false;
  uint64_t elapsedMs = 0;
  uint64_t graceMs = kRadialChordArmGraceMs;
};

// Never mutates state; the caller latches `sawChordHeld` when `chordHeld` is true.
constexpr RadialDecision DecideRadial(const RadialInputSnapshot& s) {
  // Preview runs on its own timer, and a keyboard/mouse activation has no chord to hold.
  if (s.previewMode || !s.chordIsGamepad) return RadialDecision::Keep;

  // Holding the chord always keeps the wheel open, even if the owning device is not yet
  // resolvable: the input is demonstrably arriving.
  if (s.chordHeld) return RadialDecision::Keep;

  // Released after a genuine hold -> the user is choosing a segment. This is decided from
  // the chord alone, never from ownership bookkeeping: ownership is published on the
  // polling thread and can legitimately read as absent on the very tick the user lets go,
  // and discarding the selection there is the difference between sending and doing
  // nothing. A device that vanishes mid-hold lands here too, which commits the segment
  // the user had already highlighted.
  if (s.sawChordHeld) return RadialDecision::Send;

  // Not yet armed. Wait out the grace before assuming this was a tap or a dead device.
  if (s.elapsedMs <= s.graceMs) return RadialDecision::Keep;

  // Grace expired without ever seeing the chord.
  return RadialDecision::Cancel;
}

}  // namespace chatter::ui
