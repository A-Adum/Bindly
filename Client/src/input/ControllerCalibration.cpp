#include "input/ControllerCalibration.h"

#include <algorithm>

#include "input/RadialSelection.h"

namespace chatter {
namespace {
// Enough headroom above the observed noise that a released stick cannot arm a selection,
// without eating so much travel that a small deliberate nudge is ignored.
constexpr float kNoiseHeadroom = 2.0f;
constexpr float kNoiseFloorMargin = 0.06f;
// A radial selection should arm well before the stick is at its mechanical limit.
constexpr float kPeakFraction = 0.30f;
constexpr float kMinEnter = 1000.0f / kStickAxisMax;
constexpr float kMaxEnter = 20000.0f / kStickAxisMax;
// Release well below the arming threshold, so hovering near it cannot flutter the
// selection on and off. Matches the trigger hysteresis ratio.
constexpr float kExitRatio = 0.65f;
}  // namespace

DeadzoneRecommendation RecommendDeadzone(float restNoise, float peak) {
  DeadzoneRecommendation out;
  out.restNoise = std::max(0.0f, restNoise);
  out.peak = std::max(0.0f, peak);
  // Without real travel there is nothing to base a threshold on; refusing to guess is
  // better than recommending a number the user would have to undo.
  if (out.peak < 0.35f) return out;

  float enter = std::max(out.restNoise * kNoiseHeadroom + kNoiseFloorMargin,
                         out.peak * kPeakFraction);
  enter = std::clamp(enter, kMinEnter, kMaxEnter);

  out.valid = true;
  out.enterDeadzone = static_cast<int>(enter * kStickAxisMax + 0.5f);
  out.exitDeadzone = static_cast<int>(enter * kExitRatio * kStickAxisMax + 0.5f);
  out.noisyStick = out.restNoise > 0.12f;
  return out;
}

void DeadzoneCalibrator::Begin(uint64_t nowMs) {
  phase_ = CalibrationPhase::Resting;
  phaseStartMs_ = nowMs;
  nowMs_ = nowMs;
  restMax_ = 0.0f;
  rotateMax_ = 0.0f;
  rotateSamples_ = 0;
  result_ = {};
}

void DeadzoneCalibrator::Cancel() {
  phase_ = CalibrationPhase::Idle;
  result_ = {};
}

bool DeadzoneCalibrator::Sample(float magnitude, uint64_t nowMs) {
  if (!running()) return false;
  nowMs_ = nowMs;
  const uint64_t elapsed = nowMs >= phaseStartMs_ ? nowMs - phaseStartMs_ : 0;

  if (phase_ == CalibrationPhase::Resting) {
    restMax_ = std::max(restMax_, magnitude);
    if (elapsed >= kRestMs) {
      phase_ = CalibrationPhase::Rotating;
      phaseStartMs_ = nowMs;
    }
    return true;
  }

  rotateMax_ = std::max(rotateMax_, magnitude);
  ++rotateSamples_;
  if (elapsed >= kRotateMs) {
    Finish();
    return false;
  }
  return true;
}

void DeadzoneCalibrator::Finish() {
  phase_ = CalibrationPhase::Done;
  result_ = RecommendDeadzone(restMax_, rotateMax_);
}

float DeadzoneCalibrator::progress() const {
  if (phase_ == CalibrationPhase::Done) return 1.0f;
  if (!running()) return 0.0f;
  const uint64_t elapsed = nowMs_ >= phaseStartMs_ ? nowMs_ - phaseStartMs_ : 0;
  const float total = static_cast<float>(kRestMs + kRotateMs);
  const float done = phase_ == CalibrationPhase::Resting
                         ? static_cast<float>(std::min(elapsed, kRestMs))
                         : static_cast<float>(kRestMs) +
                               static_cast<float>(std::min(elapsed, kRotateMs));
  return std::clamp(done / total, 0.0f, 1.0f);
}

int DeadzoneCalibrator::phaseSecondsLeft() const {
  if (!running()) return 0;
  const uint64_t span = phase_ == CalibrationPhase::Resting ? kRestMs : kRotateMs;
  const uint64_t elapsed = nowMs_ >= phaseStartMs_ ? nowMs_ - phaseStartMs_ : 0;
  const uint64_t left = elapsed >= span ? 0 : span - elapsed;
  return static_cast<int>((left + 999) / 1000);
}

}  // namespace chatter
