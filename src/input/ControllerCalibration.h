// Chatter - radial deadzone calibration.
//
// Worn sticks rest off-centre by wildly different amounts, so one shipped deadzone is
// either too tight for an old pad or needlessly large for a new one. This watches a short
// two-phase workflow - hands off, then rotate - and derives a deadzone from what the pad
// actually does.
//
// It never writes settings: `Result()` is a recommendation the UI has to offer and the
// user has to accept. Pure and clock-injected so the whole workflow is testable.
#pragma once

#include <cstdint>

#include "config/Model.h"

namespace chatter {

enum class CalibrationPhase {
  Idle,
  Resting,   // "hands off the stick" - measures the noise floor
  Rotating,  // "roll the stick around its edge" - measures reachable travel
  Done,
};

struct DeadzoneRecommendation {
  bool  valid = false;
  int   enterDeadzone = 8000;  // raw SDL axis units, feeds RadialTuning
  int   exitDeadzone = 5200;
  float restNoise = 0.0f;      // largest magnitude seen while the stick was released
  float peak = 0.0f;           // largest magnitude seen while rotating
  bool  noisyStick = false;    // rest noise high enough to be worth telling the user
};

class DeadzoneCalibrator {
 public:
  static constexpr uint64_t kRestMs = 1200;
  static constexpr uint64_t kRotateMs = 3000;

  void Begin(uint64_t nowMs);
  void Cancel();

  // Feed one stick magnitude (0..~1.41) per poll. Returns true while still sampling.
  bool Sample(float magnitude, uint64_t nowMs);

  CalibrationPhase phase() const { return phase_; }
  bool             running() const { return phase_ == CalibrationPhase::Resting || phase_ == CalibrationPhase::Rotating; }
  bool             complete() const { return phase_ == CalibrationPhase::Done; }
  // 0..1 across the whole workflow, for a progress bar.
  float            progress() const;
  // Seconds left in the current phase, rounded up.
  int              phaseSecondsLeft() const;

  DeadzoneRecommendation Result() const { return result_; }

 private:
  void Finish();

  CalibrationPhase       phase_ = CalibrationPhase::Idle;
  uint64_t               phaseStartMs_ = 0;
  uint64_t               nowMs_ = 0;
  float                  restMax_ = 0.0f;
  float                  rotateMax_ = 0.0f;
  int                    rotateSamples_ = 0;
  DeadzoneRecommendation result_{};
};

// The recommendation rule, exposed separately so it can be tested without driving the
// state machine. `restNoise` and `peak` are normalized magnitudes.
DeadzoneRecommendation RecommendDeadzone(float restNoise, float peak);

}  // namespace chatter
