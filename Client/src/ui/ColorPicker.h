#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "ui/Ui.h"

namespace chatter::ui {

// The hue runs down the strip in six equal intervals. Keep the last red stop separate
// from the first, so the handle stays under the pointer at either end of the strip.
inline bool DrawColorPicker(Context& ui, Id id, Rect area, uint32_t& rgb) {
  if (!ui.rt_ || area.w <= 60 || area.h <= 16) return false;
  Rect stripHit = area.CutRight(40);
  const Rect strip = stripHit.inset(9, 8);
  const Rect sv = area.inset(8);
  const Id planeId = Id2("color.sv", id), hueId = Id2("color.hue", id);
  auto drag = [&](Id key, const Rect& hit) {
    const bool dragging = ui.Pressed(key) && (ui.input().leftDown || ui.input().leftReleased);
    const bool pressed = ui.input().leftPressed && ui.Hovered(hit);
    ui.Clicked(key, hit, true);
    return ui.interactive() && (pressed || dragging);
  };

  // Black has no measurable saturation, and grays have no measurable hue. Preserve
  // those handles, and sub-byte precision during a drag, until the caller changes RGB.
  bool advance;
  float& last = ui.Track(Id2("color.last", id), -1, &advance).value;
  float& hue = ui.Track(Id2("color.h", id), 0, &advance).value;
  float& sat = ui.Track(Id2("color.s", id), 0, &advance).value;
  float& val = ui.Track(Id2("color.v", id), 0, &advance).value;
  if (last != static_cast<float>(rgb)) {
    const auto c = Rgb(rgb);
    val = std::max({c.r, c.g, c.b});
    const float span = val - std::min({c.r, c.g, c.b});
    if (val > 0) sat = span / val;
    if (span > 0) {
      hue = val == c.r ? (c.g - c.b) / span : val == c.g ? 2 + (c.b - c.r) / span : 4 + (c.r - c.g) / span;
      if (hue < 0) hue += 6;
    }
    last = static_cast<float>(rgb);
  }
  const auto& pointer = ui.input();
  const bool movingSV = drag(planeId, area);
  const bool movingHue = drag(hueId, stripHit);
  if (movingSV) {
    sat = std::clamp((pointer.mouseX - sv.x) / sv.w, 0.0f, 1.0f);
    val = std::clamp((sv.bottom() - pointer.mouseY) / sv.h, 0.0f, 1.0f);
  }
  if (movingHue) hue = std::clamp((pointer.mouseY - strip.y) * 6 / strip.h, 0.0f, 6.0f);
  bool adjusted = movingSV || movingHue;
  if (ui.HasFocus(planeId) || ui.HasFocus(hueId)) {
    const int horizontal = ui.ConsumeKey(VK_RIGHT) - ui.ConsumeKey(VK_LEFT);
    const int vertical = ui.ConsumeKey(VK_DOWN) - ui.ConsumeKey(VK_UP);
    if (ui.HasFocus(planeId)) {
      sat = std::clamp(sat + horizontal * 0.01f, 0.0f, 1.0f);
      val = std::clamp(val - vertical * 0.01f, 0.0f, 1.0f);
    } else {
      hue = std::clamp(hue + (vertical + horizontal) / 60.0f, 0.0f, 6.0f);
    }
    adjusted |= horizontal != 0 || vertical != 0;
  }
  auto spectrum = [hue](float offset) {
    return std::clamp(std::abs(std::fmod(hue + offset, 6.0f) - 3) - 1, 0.0f, 1.0f);
  };
  const auto tint = D2D1::ColorF(spectrum(0), spectrum(4), spectrum(2));
  const uint32_t previous = rgb;
  if (adjusted) {
    auto channel = [&](float c) { return static_cast<uint32_t>(std::lround(255 * val * (1 - sat * (1 - c)))); };
    rgb = (channel(tint.r) << 16) | (channel(tint.g) << 8) | channel(tint.b);
    last = static_cast<float>(rgb);
  }

  // White over a pure hue, then black over that result, is the HSV plane in sRGB.
  auto gradient = [&](ComPtr<ID2D1LinearGradientBrush>& brush, const Rect& rect, bool vertical,
                      std::initializer_list<D2D1_GRADIENT_STOP> colors) {
    if (!brush) {
      ComPtr<ID2D1GradientStopCollection> stops;
      if (FAILED(ui.rt_->CreateGradientStopCollection(colors.begin(), static_cast<UINT32>(colors.size()),
          D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, stops.put())) ||
          FAILED(ui.rt_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}),
              stops.get(), brush.put()))) return;
    }
    brush->SetStartPoint({rect.x, rect.y});
    brush->SetEndPoint(vertical ? D2D1::Point2F(rect.x, rect.bottom()) : D2D1::Point2F(rect.right(), rect.y));
    ui.rt_->FillRoundedRectangle(D2D1::RoundedRect(rect.d2d(), theme::kRadiusControl, theme::kRadiusControl), brush.get());
  };
  ui.FillRound(sv, theme::kRadiusControl, tint);
  gradient(ui.pickerWhite_, sv, false, {{0, Rgb(0xFFFFFF)}, {1, Rgb(0xFFFFFF, 0)}});
  gradient(ui.pickerBlack_, sv, true, {{0, Rgb(0, 0)}, {1, Rgb(0)}});
  gradient(ui.pickerHue_, strip, true, {{0, Rgb(0xFF0000)}, {1 / 6.0f, Rgb(0xFFFF00)},
      {2 / 6.0f, Rgb(0x00FF00)}, {0.5f, Rgb(0x00FFFF)}, {4 / 6.0f, Rgb(0x0000FF)},
      {5 / 6.0f, Rgb(0xFF00FF)}, {1, Rgb(0xFF0000)}});
  if (ui.HasFocus(planeId)) ui.StrokeRound(sv.inset(-2), theme::kRadiusControl + 2, theme::kAccentText);
  if (ui.HasFocus(hueId)) ui.StrokeRound(strip.inset(-2), theme::kRadiusControl + 2, theme::kAccentText);
  const float x = sv.x + sat * sv.w, y = sv.bottom() - val * sv.h;
  ui.FillCircle(x, y, 8, Rgb(0, 0.8f));
  ui.FillCircle(x, y, 7, Rgb(0xFFFFFF));
  ui.FillCircle(x, y, 5, Rgb(rgb));
  Rect thumb{strip.x - 4, strip.y + strip.h * hue / 6 - 4, strip.w + 8, 8};
  ui.StrokeRound(thumb, 3, Rgb(0, 0.75f), 4);
  ui.StrokeRound(thumb, 3, Rgb(0xFFFFFF), 2);
  return previous != rgb;
}

}  // namespace chatter::ui
