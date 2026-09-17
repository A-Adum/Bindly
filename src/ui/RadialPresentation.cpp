#include "ui/RadialPresentation.h"

namespace chatter::ui {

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
