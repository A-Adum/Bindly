// Chatter - timing and easing shared by the main window and the radial overlay.
//
// Motion is presentation only: input is always handled against the final state, and a
// quick chat is triggered before its exit animation starts.
#pragma once

#include <windows.h>
#include <d2d1.h>

#include <algorithm>

namespace chatter::ui {

// Milliseconds from the performance counter. GetTickCount64 steps by up to 16 ms, which
// is a whole frame and shows up as judder.
inline double NowMs() {
  static const double perMs = [] {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(frequency.QuadPart) / 1000.0;
  }();
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  return static_cast<double>(now.QuadPart) / perMs;
}

inline bool reduceMotion = false;

// Respect either the app or the Windows accessibility preference.
inline bool MotionEnabled() {
  if (reduceMotion) return false;
  BOOL enabled = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
  return enabled != FALSE;
}

constexpr float Clamp01(float t) { return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t; }
constexpr float Smooth(float t) { t = Clamp01(t); return t * t * (3.0f - 2.0f * t); }
constexpr float EaseOut(float t) { t = 1.0f - Clamp01(t); return 1.0f - t * t * t; }
// Progress of something that started at `start` and lasts `duration` ms.
constexpr float Progress(double now, double start, double duration) {
  return Clamp01(static_cast<float>((now - start) / duration));
}
constexpr float Lerp(float a, float b, float t) { return a + (b - a) * t; }
constexpr float Approach(float value, float target, float step) {
  return value < target ? std::min(target, value + step) : std::max(target, value - step);
}

inline D2D1_COLOR_F Mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
  // A fully transparent end contributes no hue, or fading a wash in would pass through grey.
  if (a.a <= 0) { a.r = b.r; a.g = b.g; a.b = b.b; }
  if (b.a <= 0) { b.r = a.r; b.g = a.g; b.b = a.b; }
  return {Lerp(a.r, b.r, t), Lerp(a.g, b.g, t), Lerp(a.b, b.b, t), Lerp(a.a, b.a, t)};
}

}  // namespace chatter::ui
