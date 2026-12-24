#include "ui/RadialPresentation.h"

#include <algorithm>
#include <cmath>

namespace chatter::ui {
namespace {
double Luminance(uint32_t color) {
  auto linear = [](uint32_t component) {
    const double c = (component & 255) / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linear(color >> 16) + 0.7152 * linear(color >> 8) + 0.0722 * linear(color);
}
}  // namespace

uint32_t BlendRadialColor(uint32_t base, uint32_t tint, int percent) {
  auto channel = [&](int shift) {
    const auto a = (base >> shift) & 255;
    const auto b = (tint >> shift) & 255;
    return ((a * (100 - percent) + b * percent + 50) / 100) << shift;
  };
  return channel(16) | channel(8) | channel(0);
}

uint32_t RadialInk(uint32_t color, uint32_t background) {
  const double surface = Luminance(background) + 0.05;
  auto readable = [surface](uint32_t rgb) {
    const double ink = Luminance(rgb) + 0.05;
    return std::max(ink, surface) >= 4.5 * std::min(ink, surface);
  };
  if (readable(color)) return color;
  const uint32_t target = surface >= 0.225 ? 0 : 0xFFFFFF;
  int lo = 0, hi = 100;
  while (lo + 1 < hi) {
    const int mid = (lo + hi) / 2;
    if (readable(BlendRadialColor(color, target, mid))) hi = mid;
    else lo = mid;
  }
  return BlendRadialColor(color, target, hi);
}

std::wstring FormatCooldown(int remainingMs) {
  if (remainingMs <= 0) return {};
  if (remainingMs >= 10000) {
    // Whole seconds past ten: a tenth of a second is noise at that scale.
    const int seconds = (remainingMs + 999) / 1000;
    return std::to_wstring(seconds) + L"s";
  }
  // Round up, so a sector that is still blocked never advertises "0.0s".
  const int tenths = (remainingMs + 99) / 100;
  return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10) + L"s";
}

}  // namespace chatter::ui
