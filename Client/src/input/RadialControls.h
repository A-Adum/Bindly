// Chatter - radial control set validation.
//
// Wheel navigation and confirmation used to be hardcoded (RB/RT next, LB/LT previous).
// Making them configurable creates a new failure mode: a nav button that is part of the
// activation chord can never be "newly pressed" during the interaction, because it is
// already held, so the wheel would silently refuse to flip. Rather than let the user
// build that configuration and wonder why, every overlap is named and surfaced.
//
// Navigation is a *set* of buttons, not a chord: any listed button acts on its own.
#pragma once

#include <cstdint>

namespace chatter {

struct RadialControlSet {
  bool     activationIsGamepad = false;
  uint32_t activation = 0;  // the radial hold chord, when it is a gamepad chord
  uint32_t nextWheel = 0;
  uint32_t prevWheel = 0;
  uint32_t confirm = 0;
  bool     multiplePages = false;  // only then is an empty nav set a real problem
};

enum class RadialControlIssue {
  None,
  NextPrevOverlap,      // the same button would flip both ways
  NextIsActivation,     // held for the whole interaction, so it can never fire
  PrevIsActivation,
  ConfirmOverlapsNav,   // confirming would also flip the wheel
  ConfirmIsActivation,  // releasing the chord is already the confirmation
  NavUnavailable,       // several wheels exist but neither direction is bound
};

// First issue found, in the order above. Deterministic so the UI message is stable.
constexpr RadialControlIssue ValidateRadialControls(const RadialControlSet& c) {
  if (c.nextWheel != 0 && (c.nextWheel & c.prevWheel) != 0)
    return RadialControlIssue::NextPrevOverlap;
  if (c.activationIsGamepad && c.activation != 0) {
    if ((c.nextWheel & c.activation) != 0) return RadialControlIssue::NextIsActivation;
    if ((c.prevWheel & c.activation) != 0) return RadialControlIssue::PrevIsActivation;
    if (c.confirm != 0 && (c.confirm & c.activation) != 0)
      return RadialControlIssue::ConfirmIsActivation;
  }
  if (c.confirm != 0 && (c.confirm & (c.nextWheel | c.prevWheel)) != 0)
    return RadialControlIssue::ConfirmOverlapsNav;
  if (c.multiplePages && c.nextWheel == 0 && c.prevWheel == 0)
    return RadialControlIssue::NavUnavailable;
  return RadialControlIssue::None;
}

const wchar_t* RadialControlIssueText(RadialControlIssue issue);

}  // namespace chatter
