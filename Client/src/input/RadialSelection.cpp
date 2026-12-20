#include "input/RadialSelection.h"

#include <algorithm>
#include <cmath>

namespace chatter {
namespace {
constexpr float kPi = 3.14159265358979323846f;
}  // namespace

RadialSelectionConfig MakeSelectionConfig(const RadialTuning& tuning) {
  RadialSelectionConfig cfg;
  const int enter = std::clamp(tuning.enterDeadzone, 1000, 30000);
  // A config where exit >= enter would either never arm or never release. Clamp the exit
  // threshold below the enter threshold instead of trusting the stored value.
  const int exit = std::clamp(tuning.exitDeadzone, 500, enter - 250);
  cfg.enterDeadzone = static_cast<float>(enter) / kStickAxisMax;
  cfg.exitDeadzone = static_cast<float>(exit) / kStickAxisMax;
  // Hysteresis wider than a half sector would make the neighbour unreachable except
  // through the snap region; cap it well below that.
  cfg.hysteresisDeg = static_cast<float>(std::clamp(tuning.hysteresisDeg, 0, 20));
  cfg.snapDeg = static_cast<float>(std::clamp(tuning.snapDeg, 0, 22));
  return cfg;
}

float RadialAngleDeg(float x, float y) {
  if (x == 0.0f && y == 0.0f) return 0.0f;
  // atan2(y, x) is counter-clockwise from +X with Y down, so +90 rotates "up" to zero.
  float deg = std::atan2(y, x) * 180.0f / kPi + 90.0f;
  deg = std::fmod(deg, 360.0f);
  if (deg < 0.0f) deg += 360.0f;
  return deg;
}

float RadialAngleDelta(float a, float b) {
  float d = std::fmod(a - b, 360.0f);
  if (d > 180.0f) d -= 360.0f;
  if (d <= -180.0f) d += 360.0f;
  return d;
}

float RadialSectorCenterDeg(int sector) {
  const int count = static_cast<int>(kRadialSectorCount);
  int s = sector % count;
  if (s < 0) s += count;
  return static_cast<float>(s) * kRadialSectorSpanDeg;
}

int RadialSectorForAngle(float angleDeg) {
  float deg = std::fmod(angleDeg, 360.0f);
  if (deg < 0.0f) deg += 360.0f;
  const int count = static_cast<int>(kRadialSectorCount);
  return static_cast<int>((deg + kRadialSectorHalfSpanDeg) / kRadialSectorSpanDeg) % count;
}

int RadialResolveSector(int current, float angleDeg, const RadialSelectionConfig& cfg) {
  const int candidate = RadialSectorForAngle(angleDeg);
  if (current == kRadialNoSector) return candidate;
  if (current < 0 || current >= static_cast<int>(kRadialSectorCount)) return candidate;
  if (candidate == current) return current;

  // Deliberate move: the stick is aimed at the candidate's centre line, so respond now.
  // This is what keeps a fast flick latency-free while hysteresis holds a hovering thumb.
  if (std::fabs(RadialAngleDelta(angleDeg, RadialSectorCenterDeg(candidate))) <= cfg.snapDeg)
    return candidate;

  // Otherwise the stick must travel the full half sector plus the hysteresis margin out
  // of the current sector before the highlight gives it up.
  const float fromCurrent = std::fabs(RadialAngleDelta(angleDeg, RadialSectorCenterDeg(current)));
  if (fromCurrent >= kRadialSectorHalfSpanDeg + cfg.hysteresisDeg) return candidate;
  return current;
}

RadialSample RadialSelector::Update(float x, float y) {
  RadialSample out;
  out.magnitude = std::sqrt(x * x + y * y);
  out.rawAngleDeg = RadialAngleDeg(x, y);

  const float threshold = sector_ == kRadialNoSector ? cfg_.enterDeadzone : cfg_.exitDeadzone;
  out.armed = out.magnitude > threshold;

  const int before = sector_;
  if (out.armed) {
    sector_ = RadialResolveSector(sector_, out.rawAngleDeg, cfg_);
  } else {
    sector_ = kRadialNoSector;
  }
  out.sector = sector_;
  out.changed = sector_ != before;
  out.snappedAngleDeg = sector_ == kRadialNoSector ? out.rawAngleDeg
                                                  : RadialSectorCenterDeg(sector_);
  return out;
}

bool RadialSelector::Set(int sector) {
  const int count = static_cast<int>(kRadialSectorCount);
  const int clamped = (sector >= 0 && sector < count) ? sector : kRadialNoSector;
  if (clamped == sector_) return false;
  sector_ = clamped;
  return true;
}

}  // namespace chatter
