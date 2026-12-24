// Chatter - pure presentation state for one radial sector.
//
// The overlay renders five distinct sector states. Deciding which one applies is a rule,
// not drawing, so it lives here and is unit-tested: a sector that silently refuses to
// send because a cooldown is still running is exactly the confusion this removes.
//
// No Win32, no Direct2D: the renderer only maps a SectorStatus onto colours.
#pragma once

#include <cstdint>
#include <string>

namespace chatter::ui {

uint32_t BlendRadialColor(uint32_t base, uint32_t tint, int percent);
// Preserve the requested color where possible. Adjust only the rendered ink,
// independently for each background, so custom colors cannot hide a label.
uint32_t RadialInk(uint32_t color, uint32_t background);

enum class SectorState {
  Empty,      // no slot occupies this sector
  Disabled,   // slot exists but is switched off or has no sendable message
  Available,  // ready to send
  Cooldown,   // blocked by the per-slot or global cooldown
};

struct SectorInputs {
  bool hasSlot = false;
  bool enabled = false;
  bool hasMessage = false;
  bool selected = false;
  int  slotCooldownRemainingMs = 0;
  int  slotCooldownTotalMs = 0;
  int  globalCooldownRemainingMs = 0;
  int  globalCooldownTotalMs = 0;
};

struct SectorStatus {
  SectorState state = SectorState::Empty;
  // Kept beside `state` rather than folded into it: a selected sector on cooldown must
  // render as both, otherwise the user sees a normal highlight and no send.
  bool  selected = false;
  int   cooldownRemainingMs = 0;
  float cooldownProgress = 0.0f;  // 0 when the cooldown just started, 1 when ready
};

constexpr SectorStatus ComputeSectorStatus(const SectorInputs& in) {
  SectorStatus out;
  out.selected = in.selected;
  if (!in.hasSlot) {
    out.state = SectorState::Empty;
    return out;
  }
  if (!in.enabled || !in.hasMessage) {
    out.state = SectorState::Disabled;
    return out;
  }
  // The global cooldown gates every sector, so whichever wait is longer is the one the
  // user is actually waiting on.
  const int remaining = in.slotCooldownRemainingMs > in.globalCooldownRemainingMs
                            ? in.slotCooldownRemainingMs
                            : in.globalCooldownRemainingMs;
  const int total = in.slotCooldownRemainingMs > in.globalCooldownRemainingMs
                        ? in.slotCooldownTotalMs
                        : in.globalCooldownTotalMs;
  if (remaining > 0) {
    out.state = SectorState::Cooldown;
    out.cooldownRemainingMs = remaining;
    if (total > 0) {
      const float t = 1.0f - static_cast<float>(remaining) / static_cast<float>(total);
      out.cooldownProgress = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    }
    return out;
  }
  out.state = SectorState::Available;
  return out;
}

// "0.8s" / "12s". Rounded up so a sector never reads "0.0s" while still blocked.
std::wstring FormatCooldown(int remainingMs);

}  // namespace chatter::ui
