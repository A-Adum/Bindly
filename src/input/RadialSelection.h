// Chatter - pure radial sector selection from an analog stick.
//
// Mapping a raw stick angle straight onto eight 45-degree sectors flickers: a thumb
// resting on a boundary crosses it dozens of times a second, and the highlight (and the
// previewed message) changes with it. Two rules fix that without hiding the problem
// behind a large deadzone:
//
//   * hysteresis - leaving the current sector costs `hysteresisDeg` of extra travel past
//     the boundary, so noise around a boundary cannot flip the selection;
//   * snap assist - `snapDeg` around a sector's centre line overrides hysteresis, so a
//     deliberate flick into another sector still lands immediately, with zero latency.
//
// Selection arming uses separate enter/exit magnitudes for the same reason: a single
// threshold at the edge of the deadzone arms and disarms repeatedly.
//
// Angles are degrees in [0, 360) measured clockwise from "up", matching sector 0 = Up.
// All wrapping goes through RadialAngleDelta, so the 0/360 seam is not a special case.
//
// No Win32, no SDL, no allocation, no clock: one instance per open overlay, sampled
// every frame during gameplay.
#pragma once

#include "config/Model.h"

namespace chatter {

constexpr int   kRadialNoSector = -1;
constexpr float kRadialSectorSpanDeg = 360.0f / static_cast<float>(kRadialSectorCount);
constexpr float kRadialSectorHalfSpanDeg = kRadialSectorSpanDeg * 0.5f;
// SDL reports stick axes in [-32767, 32767]; tuning deadzones are in the same units.
constexpr float kStickAxisMax = 32767.0f;

// Normalized form of RadialTuning, so the hot path never divides by kStickAxisMax.
struct RadialSelectionConfig {
  float enterDeadzone = 8000.0f / kStickAxisMax;
  float exitDeadzone = 5200.0f / kStickAxisMax;
  float hysteresisDeg = 7.0f;
  float snapDeg = 12.0f;
};

// Clamps into usable ranges and guarantees exit <= enter, which a hand-edited config can
// otherwise violate and latch the selection permanently on or off.
RadialSelectionConfig MakeSelectionConfig(const RadialTuning& tuning);

// 0..360, clockwise from up. `x` is right-positive, `y` is down-positive (SDL axes).
float RadialAngleDeg(float x, float y);
// Signed shortest difference a - b in (-180, 180]. The only place wrapping is handled.
float RadialAngleDelta(float a, float b);
float RadialSectorCenterDeg(int sector);
// Nearest sector to an angle, ignoring hysteresis.
int   RadialSectorForAngle(float angleDeg);

// One selection step. `current` may be kRadialNoSector, which resolves without friction
// because there is no previous choice to defend.
int RadialResolveSector(int current, float angleDeg, const RadialSelectionConfig& cfg);

struct RadialSample {
  int   sector = kRadialNoSector;
  float magnitude = 0.0f;        // 0..~1.41 (corners of the square axis range)
  float rawAngleDeg = 0.0f;
  float snappedAngleDeg = 0.0f;  // centre line of `sector`, or rawAngleDeg when unarmed
  bool  armed = false;           // stick is outside the active deadzone
  bool  changed = false;         // sector differs from the previous sample
};

class RadialSelector {
 public:
  void Configure(const RadialSelectionConfig& cfg) { cfg_ = cfg; }
  const RadialSelectionConfig& config() const { return cfg_; }
  void Reset() { sector_ = kRadialNoSector; }

  RadialSample Update(float x, float y);
  // Direct placement for non-stick input (D-pad, mouse) so hysteresis state stays in one
  // place. Returns true when the sector changed.
  bool Set(int sector);

  int  sector() const { return sector_; }

 private:
  RadialSelectionConfig cfg_{};
  int                   sector_ = kRadialNoSector;
};

}  // namespace chatter
