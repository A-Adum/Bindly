#pragma once

#include <windows.h>
#include <algorithm>

namespace chatter::ui::window_layout {
// A compact rail leaves the editor at least 800 DIPs wide. On very small
// work areas, scale the whole canvas and its hit targets together.
inline constexpr int minWidth = 872;
inline constexpr int minHeight = 664;
inline float CanvasDpi(UINT dpi, int width, int height) {
  if (width <= 0 || height <= 0) return static_cast<float>(dpi);
  return std::min({static_cast<float>(dpi), width * 96.0f / minWidth, height * 96.0f / minHeight});
}
inline float RailWidth(float width) {
  return width < 978 ? 68.0f : width < 1110 ? 174.0f : 200.0f;
}
inline RECT MaximizedClient(const RECT& frame, const RECT& work) {
  RECT client{};
  return IntersectRect(&client, &frame, &work) ? client : frame;
}
inline RECT Fit(RECT rect, const RECT& work) {
  const LONG width = std::min(rect.right - rect.left, work.right - work.left);
  const LONG height = std::min(rect.bottom - rect.top, work.bottom - work.top);
  const LONG x = std::clamp(rect.left, work.left, work.right - width);
  const LONG y = std::clamp(rect.top, work.top, work.bottom - height);
  return {x, y, x + width, y + height};
}
inline RECT Restore(const RECT& work, int x, int y, int width, int height, UINT dpi, bool positioned) {
  const int w = MulDiv(std::max(minWidth, width), dpi, 96);
  const int h = MulDiv(std::max(minHeight, height), dpi, 96);
  if (!positioned) {
    x = work.left + (work.right - work.left - w) / 2;
    y = work.top + (work.bottom - work.top - h) / 2;
  }
  return Fit({x, y, x + w, y + h}, work);
}
}
