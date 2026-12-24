#pragma once

#include "ui/ColorPicker.h"
#include "ui/Host.h"
#include "ui/WheelAppearance.h"

namespace chatter::ui {

struct AccentDraft {
  bool open = false;
  uint32_t rgb = 0;
};
inline AccentDraft accentDraft;
inline bool AccentPickerOpen() { return accentDraft.open; }

inline void DrawAccentDialog(Context& ui, PageContext& ctx) {
  if (!accentDraft.open) return;
  Rect area = ui.Modal(ui.bounds(), 422, 408, L"Choose an accent", L"Use this color for selections and buttons.");
  Rect actions = area.CutBottom(36);
  area.CutBottom(18);
  DrawColorPicker(ui, Hash("app.accent.picker"), area, accentDraft.rgb);
  ui.FillRound(actions.CutLeft(42), 6, Rgb(accentDraft.rgb));
  if (ui.Button(Hash("app.accent.apply"), actions.CutRight(120), L"Use color", {.variant=ButtonVariant::Primary})) {
    ctx.config.settings().customAccent = static_cast<int>(accentDraft.rgb);
    ctx.host.AppearanceChanged();
    accentDraft.open = false;
  }
  actions.CutRight(10);
  if (ui.Button(Hash("app.accent.cancel"), actions.CutRight(96), L"Cancel") || ui.ConsumeKey(VK_ESCAPE))
    accentDraft.open = false;
  if (!accentDraft.open) ui.ClearFocus();
}

inline void ResetAppearanceOptions(PageContext& ctx) {
  auto& s = ctx.config.settings();
  s.appTheme = AppTheme::Crimson;
  s.surfaceTheme = 0;
  s.customAccent = -1;
  s.reduceMotion = false;
  ResetWheelAppearance(s);
  ctx.host.AppearanceChanged();
}

inline void DrawAppearanceOptions(Context& ui, Rect area, PageContext& ctx) {
  auto& s = ctx.config.settings();
  static const std::vector<std::wstring> names{L"Bindly dark", L"Midnight", L"Graphite", L"Light"};
  Rect themes = ui.FieldRow(area.CutTop(50), L"App theme", L"Choose the background for Bindly.", 424);
  bool changed = ui.Segmented(Hash("app.surface"), themes, &s.surfaceTheme, names);
  const bool custom = s.customAccent >= 0;
  Rect colors = ui.FieldRow(area.CutTop(52), L"Accent color", custom ? L"Custom" : theme::PaletteName(s.appTheme), 354);
  for (int i = 0; i < kAppThemeCount; ++i) {
    const AppTheme choice = static_cast<AppTheme>(i);
    const Rect cell = colors.CutLeft(36);
    if (ui.Button(Id2("app.swatch",i), cell, L"", {.variant=ButtonVariant::Ghost, .tooltip=theme::PaletteName(choice)})) {
      s.appTheme = choice;
      s.customAccent = -1;
      changed = true;
    }
    if (!custom && s.appTheme == choice) ui.FillCircle(cell.cx(), cell.cy(), 14, theme::kText);
    ui.FillCircle(cell.cx(), cell.cy(), 12, theme::kBackground);
    ui.FillCircle(cell.cx(), cell.cy(), 10, Rgb(theme::AccentColor(choice)));
  }
  colors.CutLeft(10);
  if (ui.Button(Hash("app.custom"), colors, L"Custom…", {.active=custom, .icon=icon::kPalette})) {
    accentDraft = {true, custom ? static_cast<uint32_t>(s.customAccent) : theme::AccentColor(s.appTheme)};
    ui.ClearFocus();
  }
  const Rect motion = ui.FieldRow(area.CutTop(50), L"Reduce motion", L"Skip transitions. Bindly also follows Windows animation settings.", 46);
  changed |= ui.Toggle(Hash("app.motion"), motion, &s.reduceMotion);
  if (changed) ctx.host.AppearanceChanged();
  area.CutTop(8);
  DrawWheelAppearance(ui, area, ctx);
}

}  // namespace chatter::ui
