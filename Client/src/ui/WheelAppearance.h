#pragma once

#include <algorithm>

#include "ui/ColorPicker.h"
#include "ui/Host.h"
#include "ui/Ui.h"

namespace chatter::ui {

inline void ResetWheelAppearance(Settings& s) {
  s.radialAppearance = {};
}

inline void DrawWheelAppearance(Context& ui, Rect area, PageContext& ctx) {
  auto& settings = ctx.config.settings();
  auto& style = settings.radialAppearance;
  const Rect heading = area.CutTop(40);
  ui.SectionHeading(heading.withW(176), L"Wheel appearance");
  ui.Text(heading.insetLTRB(178, 0, 176, 0), L"Pick a part, then choose its color.",
          {FontRole::Body, theme::kTextDim});
  if (ui.Button(Hash("wheel.style.preview"), heading.rightAligned(168).centeredV(36),
                L"Preview and move", {.icon = icon::kDrag, .tooltip = L"Drag the wheel to move it. Preview never sends a message."}))
    ctx.host.PreviewRadialMenu();

  area.CutTop(6);
  const Rect parts = area.CutLeft(146);
  area.CutLeft(16);
  const Rect picker = area.CutLeft(std::min(420.f, (area.w - 20) * 0.46f)).withH(212);
  area.CutLeft(20);
  static constexpr struct {
    const wchar_t* name;
    uint32_t RadialAppearance::* color;
  } fields[] = {{L"Highlight", &RadialAppearance::highlight}, {L"Slices", &RadialAppearance::slices},
                {L"Center", &RadialAppearance::center}, {L"Text", &RadialAppearance::text}};
  static size_t selected = 0;
  auto swatch = [&](Rect box, uint32_t color) {
    ui.FillRound(box, 4, Rgb(color));
    ui.StrokeRound(box, 4, WithAlpha(theme::kText, 0.32f));
  };
  for (size_t i = 0; i < std::size(fields); ++i) {
    const Rect row = parts.offset(0, 43.f * i).withH(40);
    if (ui.Button(Id2("wheel.style.part", i), row, fields[i].name,
                  {.variant = ButtonVariant::Ghost, .active = i == selected, .align = Align::Left})) {
      selected = i;
      ui.RequestRepaint();
    }
    swatch({row.right() - 36, row.cy() - 10, 24, 20}, style.*fields[i].color);
  }
  auto& rgb = style.*fields[selected].color;
  const auto original = RadialAppearance{}.*fields[selected].color;
  bool changed = DrawColorPicker(ui, Id2("wheel.style.picker", selected), picker, rgb);
  if (ui.Button(Hash("wheel.style.reset"), parts.offset(0, 172).withH(40), L"Reset color",
                {.enabled = rgb != original})) {
    rgb = original;
    changed = true;
  }

  auto slider = [&](Id id, const wchar_t* label, int& value, int low, int high) {
    auto row = area.CutTop(43);
    ui.Text(row.CutLeft(84), label, {FontRole::BodyStrong, theme::kText});
    if (ui.Slider(id, row.centeredV(40), &value, low, high, L"%")) changed = true;
  };
  slider(Hash("wheel.style.opacity"), L"Opacity", style.opacityPercent, kMinRadialOpacity, 100);
  slider(Hash("wheel.style.size"), L"Text size", style.textPercent, kMinRadialText, kMaxRadialText);
  ui.HLine(area.x, area.right(), area.y);
  static constexpr const wchar_t* names[] = {L"Preset 1", L"Preset 2", L"Preset 3"};
  static_assert(std::size(names) == std::tuple_size_v<decltype(settings.radialPresets)>);
  for (size_t i = 0; i < settings.radialPresets.size(); ++i) {
    auto& saved = settings.radialPresets[i];
    auto row = area.CutTop(42);
    const auto save = row.CutRight(86).centeredV(36);
    row.CutRight(6);
    const auto apply = row.CutRight(74).centeredV(36);
    ui.Text(row.CutLeft(69), names[i], {FontRole::BodyStrong, theme::kText});
    if (saved) {
      for (const auto& field : fields) {
        swatch({row.x, row.cy() - 8, 14, 16}, (*saved).*field.color);
        row.CutLeft(16);
      }
    } else {
      ui.Text(row, L"Empty", {FontRole::Small, theme::kTextDim});
    }
    const bool current = saved && *saved == style;
    if (ui.Button(Id2("wheel.style.apply", i), apply, current ? L"In use" : L"Apply",
                  {.enabled = saved.has_value() && !current, .active = current})) {
      style = *saved;
      changed = true;
    }
    if (ui.Button(Id2("wheel.style.store", i), save, saved ? L"Replace" : L"Save",
                  {.enabled = !current, .tooltip = saved ? L"Replace this preset with the current colors, opacity and text size."
                                                      : L"Save the current colors, opacity and text size."})) {
      saved = style;
      changed = true;
      ctx.host.Toast(std::wstring(names[i]) + L" saved.", ToastKind::Success);
    }
  }
  if (changed) ctx.host.AppearanceChanged();
}

}  // namespace chatter::ui
