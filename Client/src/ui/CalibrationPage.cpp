#include "ui/Pages.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "config/Serialize.h"
#include "core/StringUtil.h"
#include "input/KeyNames.h"
#include "input/RadialSelection.h"
#include "ui/ControllerTextures.h"
#include "ui/Motion.h"
#include "ui/RadialPresentation.h"

namespace chatter::ui {

namespace {

// Card geometry. Every card height is fixed so the scroll extent can be computed before
// the layout runs, exactly like the other pages.
constexpr float kCardPad = 14.0f;
constexpr float kSectionH = 34.0f;
constexpr float kCardGap = 14.0f;
constexpr float kOverlayCardH = 204.0f;
constexpr float kSkinCardH = 386.0f;
constexpr float kDeviceCardH = 82.0f;
constexpr float kDeviceRowH = 22.0f;
constexpr float kStickCardH = 216.0f;
constexpr float kProcessedCardH = 264.0f;
constexpr float kInputCardH = 124.0f;
constexpr float kEmptyCardH = 116.0f;
constexpr float kCalibIdleH = 134.0f;
constexpr float kCalibRunH = 122.0f;
constexpr float kCalibDoneH = 154.0f;
constexpr float kCalibFailH = 126.0f;
constexpr float kActionsCardH = 114.0f;
constexpr float kKeyColumnW = 170.0f;
constexpr float kKvRowH = 24.0f;

std::wstring Dec2(float v) { return Fmt(L"%.2f", v); }
std::wstring Dec1(float v) { return Fmt(L"%.1f", v); }

bool ParseSkinColor(std::wstring_view text, uint32_t& rgb) {
  if (text.starts_with(L'#')) text.remove_prefix(1);
  if (text.size() != 6) return false;
  rgb = 0;
  for (const auto c : text) {
    rgb <<= 4;
    if (c >= L'0' && c <= L'9') rgb |= c - L'0';
    else if (c >= L'A' && c <= L'F') rgb |= c - L'A' + 10;
    else if (c >= L'a' && c <= L'f') rgb |= c - L'a' + 10;
    else return false;
  }
  return true;
}

}  // namespace

void CalibrationPage::DrawSkins(Context& ui, Rect area, PageContext& ctx) {
  auto& settings = ctx.config.settings();
  const int style = settings.controllerNamingStyle;
  auto& skin = settings.controllerSkins[style];
  const auto& factory = style ? kPlayStationColors : kXboxColors;
  bool changed = false;
  ui.SectionHeading(area.withH(30), L"Controller skins");
  area.CutTop(kSectionH);
  ui.Panel(area);
  area = area.inset(14, 12);

  auto& textures = ctx.host.controllerTextures();
  const auto& image = textures.Get(style);
  Rect files = area.CutTop(34);
  if (ui.Button(Hash("skin.community"), files.CutRight(174), L"Browse community",
                {.variant = ButtonVariant::Outline, .icon = icon::kPeople,
                 .tooltip = L"Preview and install controller skins."}))
    ctx.host.BrowseCommunity(true);
  if (ui.Button(Hash("skin.import"), files.CutLeft(128), L"Import skin",
                {.variant = ButtonVariant::Primary, .enabled = !textures.busy(), .icon = icon::kImport,
                 .tooltip = L"Choose a PNG up to 2048 × 2048 pixels and 4 MiB. Wide images work best."})) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import controller skin", L"", &path, FileKind::SkinPng))
      textures.Import(style, std::move(path));
  }
  files.CutLeft(8);
  if (ui.Button(Hash("skin.remove"), files.CutLeft(108), L"Remove skin",
                {.enabled = !textures.busy() && (image.pixels || image.unreadable),
                 .tooltip = L"Remove this style’s local image. The original download stays untouched."}))
    textures.Remove(style);
  files.CutLeft(12);
  const wchar_t* status = textures.busy() ? L"Loading skin…" : image.unreadable ? L"Unreadable PNG. Import another." :
      image.pixels ? (style ? L"PlayStation skin · Saved locally" : L"Xbox skin · Saved locally") :
                     (style ? L"PlayStation · PNG up to 4 MiB" : L"Xbox · PNG up to 4 MiB");
  ui.Text(files, status, {FontRole::Small, image.unreadable ? theme::kWarning : theme::kTextDim});
  area.CutTop(12);

  Rect tiles = area.CutTop(54);
  constexpr int count = static_cast<int>(std::size(kControllerFinishes)) + 2;
  const float tileW = (tiles.w + 8) / count;
  for (int i = 0; i < count; ++i) {
    const int preset = i == count - 1 ? -1 : i;
    const auto& colors = preset < 0 ? skin.custom : preset == 0 ? factory : kControllerFinishes[i - 1].colors;
    const auto* name = preset < 0 ? L"Custom" : preset == 0 ? L"Factory" : kControllerFinishes[i - 1].name;
    const Rect tile{tiles.x + i * tileW, tiles.y, tileW - 8, tiles.h};
    const bool active = skin.preset == preset;
    if (ui.Card(Id2("skin.preset", i), tile, true, active) && !active) {
      skin.preset = preset;
      changed = true;
    }
    float x = tile.cx() - 21;
    for (auto color : {colors.shell, colors.fade, colors.trim, colors.lights}) {
      ui.FillCircle(x, tile.y + 19, 10, theme::kInput);
      ui.FillCircle(x, tile.y + 19, 9, Rgb(color));
      x += 14;
    }
    ui.Text(tile.insetLTRB(0, 30, 0, 3), name,
            {FontRole::SmallStrong, active ? theme::kText : theme::kTextDim, Align::Center});
  }

  // Copy a preset only on the first edit; browsing presets never discards Custom.
  auto edit = [&]() -> ControllerColors& {
    if (skin.preset != -1) {
      skin.custom = skin.Colors(style);
      skin.preset = -1;
    }
    changed = true;
    return skin.custom;
  };
  static constexpr const wchar_t* names[] = {
      L"Clean", L"Racing", L"Pulse", L"Bolt", L"Circuit", L"Hex", L"Topo", L"Camo", L"Nova", L"Ghost"};
  static_assert(std::size(names) == static_cast<size_t>(ShellDesign::Count));
  static const std::vector<std::wstring> patterns(std::begin(names), std::end(names));
  area.CutTop(10);
  Rect designRow = area.CutTop(30);
  ui.Text(designRow.CutLeft(86), L"Shell design", {FontRole::SmallStrong, theme::kTextDim});
  int design = static_cast<int>(skin.Colors(style).design);
  if (image.pixels) {
    ui.Text(designRow, L"Imported PNG · Remove skin to use a built-in design. Colors still apply to controls and trim.",
            {FontRole::Small, theme::kTextDim});
  } else if (ui.Segmented(Hash("skin.design"), designRow, &design, patterns)) {
    edit().design = static_cast<ShellDesign>(design);
  }

  // Effects belong to the skin slot, not the palette, so they never turn a preset into Custom.
  static constexpr const wchar_t* effectNames[] = {
      L"Off", L"RGB", L"Breathe", L"Sweep", L"Aurora", L"Sparkle", L"Embers", L"Ripple"};
  static_assert(std::size(effectNames) == static_cast<size_t>(SkinEffect::Count));
  static const std::vector<std::wstring> effects(std::begin(effectNames), std::end(effectNames));
  static const std::vector<std::wstring> speeds{L"Slow", L"Normal", L"Fast"};
  static_assert(std::size(kSkinEffectRates) == 3);
  area.CutTop(8);
  Rect effectRow = area.CutTop(30);
  ui.Text(effectRow.CutLeft(86), L"Effect", {FontRole::SmallStrong, theme::kTextDim});
  int effect = static_cast<int>(skin.effect);
  if (ui.Segmented(Hash("skin.effect"), effectRow, &effect, effects)) {
    skin.effect = static_cast<SkinEffect>(effect);
    changed = true;
  }
  area.CutTop(8);
  Rect speedRow = area.CutTop(30);
  ui.Text(speedRow.CutLeft(86), L"Speed", {FontRole::SmallStrong, theme::kTextDim});
  if (ui.Segmented(Hash("skin.speed"), speedRow.CutLeft(204), &skin.effectSpeed, speeds)) changed = true;
  speedRow.CutLeft(12);
  const bool still = skin.effect != SkinEffect::None && !MotionEnabled();
  ui.Text(speedRow, still ? L"Turn on Animation effects in Windows to see this move." :
          skin.effect == SkinEffect::Ripple ? L"Press controller buttons to send out ripples." :
          skin.effect == SkinEffect::Embers || skin.effect == SkinEffect::Rainbow ? L"Works with every design and imported skin." :
          skin.effect == SkinEffect::Aurora ? L"Uses your Lights, Live input and Selected colors." :
          skin.effect == SkinEffect::None ? L"Animates the preview and in-game overlay." : L"Uses your Lights color.",
          {FontRole::Small, still ? theme::kWarning : theme::kTextDim});

  Rect caption = area.CutTop(32);
  bool icons = skin.Colors(style).classicIcons;
  if (ui.Checkbox(Hash("skin.icons"), caption.CutRight(146).centeredV(26), &icons, L"Classic face colors"))
    edit().classicIcons = icons;
  ui.Text(caption, L"Choose a part, then a color. Edits save to Custom for this controller.",
          {FontRole::Small, theme::kTextDim});

  struct Part { const wchar_t* name; uint32_t ControllerColors::* color; };
  const Part parts[] = {
      {L"Shell", &ControllerColors::shell}, {L"Fade", &ControllerColors::fade},
      {style ? L"Inner panel" : L"Grips", &ControllerColors::trim}, {L"Buttons", &ControllerColors::buttons},
      {L"Sticks", &ControllerColors::sticks}, {L"Shoulders", &ControllerColors::shoulders},
      {style ? L"Touchpad" : L"Guide", &ControllerColors::center}, {L"Lights", &ControllerColors::lights},
      {L"Live input", &ControllerColors::live}, {L"Selected", &ControllerColors::selected}};
  Rect grid = area.CutTop(76);
  const float pitch = (grid.w + 6) / 5;
  for (size_t i = 0; i < std::size(parts); ++i) {
    Rect cell{grid.x + (i % 5) * pitch, grid.y + (i / 5) * 39.0f, pitch - 6, 33};
    if (ui.Card(Id2("skin.part", i), cell, true, skinPart_ == i)) {
      skinPart_ = i;
      ui.RequestRepaint();
    }
    ui.FillCircle(cell.x + 17, cell.cy(), 9, theme::kBorderStrong);
    ui.FillCircle(cell.x + 17, cell.cy(), 8, Rgb(skin.Colors(style).*parts[i].color));
    ui.Text(cell.insetLTRB(33, 0, 4, 0), parts[i].name,
            {FontRole::SmallStrong, skinPart_ == i ? theme::kText : theme::kTextDim});
  }

  const auto field = parts[skinPart_].color;
  auto setColor = [&](uint32_t color) {
    if (color != skin.Colors(style).*field) edit().*field = color;
  };
  Rect row = area.CutBottom(32);
  Rect reset = row.CutRight(102);
  row.CutRight(8);
  Rect hex = row.CutRight(110);
  row.CutRight(12);
  constexpr uint32_t swatches[] = {0x07080C, 0x343841, 0x8692A7, 0xFFFFFF, 0xFF3D55, 0xFF863D,
      0xFFDA47, 0xB6FF31, 0x42EBC3, 0x36CAFF, 0x3673FA, 0x845AFF, 0xCB6AFF, 0xFF60B4, 0xFFC2D8};
  const float step = row.w / std::size(swatches);
  for (size_t i = 0; i < std::size(swatches); ++i) {
    const Rect chip = row.CutLeft(step);
    if (ui.Button(Id2("skin.swatch", i), chip, L"", {.variant = ButtonVariant::Ghost})) setColor(swatches[i]);
    ui.FillCircle(chip.cx(), chip.cy(), 10, theme::kBorderStrong);
    ui.FillCircle(chip.cx(), chip.cy(), 9, Rgb(swatches[i]));
    if (skin.Colors(style).*field == swatches[i])
      ui.Ring(chip.cx(), chip.cy(), 12, 1.5f, 0, theme::kText, theme::kText);
  }
  const Id hexId = Hash("skin.hex");
  uint32_t parsed;
  if (!ui.HasFocus(hexId) && (!ParseSkinColor(skinHex_, parsed) || parsed != skin.Colors(style).*field))
    skinHex_ = Fmt(L"#%06X", skin.Colors(style).*field);
  const bool typed = ui.TextBox(hexId, hex, &skinHex_, {.placeholder = L"#RRGGBB", .maxLength = 7,
      .font = FontRole::Mono, .selectAllOnFocus = true, .tooltip = L"Enter six hex digits, for example #42EBC3."});
  if (ui.HasFocus(hexId)) {
    if (!ParseSkinColor(skinHex_, parsed)) ui.StrokeRound(hex.inset(0.5f), theme::kRadiusControl, theme::kWarning);
    else if (typed) setColor(parsed);
  }
  if (ui.Button(Hash("skin.reset"), reset, L"Reset color",
                {.enabled = skin.Colors(style).*field != factory.*field, .tooltip = L"Restore this part’s factory color."}))
    setColor(factory.*field);
  if (changed) ctx.host.AppearanceChanged();
}

void CalibrationPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  auto&          settings = ctx.config.settings();
  const Profile* profile = ctx.config.activeProfile();
  const RadialTuning          tuning = ResolveRadialTuning(settings, profile);
  const RadialSelectionConfig selCfg = MakeSelectionConfig(tuning);

  const ControllerDiagnostics              diag = ctx.hotkeys.GamepadDiagnostics();
  const std::vector<ControllerDiagnostics> all = ctx.hotkeys.AllGamepadDiagnostics();
  const bool                               present = diag.present;

  const bool  useLeft = tuning.stick == RadialStick::Left;
  const float selX = useLeft ? diag.leftX : diag.rightX;
  const float selY = useLeft ? diag.leftY : diag.rightY;

  // A selector constructed per frame deliberately carries no hysteresis state, so the
  // sector shown here is the plain nearest one (identical to RadialSectorForAngle) rather
  // than the sticky sector the overlay would defend. This readout is a diagnostic, not
  // the gameplay path, and a sticky value would make the live angle look wrong.
  RadialSelector selector;
  selector.Configure(selCfg);
  const RadialSample sample = selector.Update(selX, selY);

  // The calibrator is clock-driven and must be fed exactly once per repaint. It never
  // writes configuration; losing the controller mid-run invalidates the measurement.
  if (calibrator_.running()) {
    if (!present) calibrator_.Cancel();
    else calibrator_.Sample(sample.magnitude, GetTickCount64());
  }

  const size_t extraDevices = all.size() > 1 ? all.size() - 1 : 0;
  const float  deviceCardH =
      extraDevices > 0 ? 96.0f + static_cast<float>(extraDevices) * kDeviceRowH : kDeviceCardH;
  // The idle blurb gains a sentence when the active profile overrides the global tuning,
  // which costs one extra wrapped line.
  const bool  tuningOverridden = profile != nullptr && profile->radial.overrideTuning;
  const float idleDescH = tuningOverridden ? 64.0f : 44.0f;
  float       calibCardH = kCalibIdleH + (idleDescH - 44.0f);
  if (calibrator_.running()) calibCardH = kCalibRunH;
  else if (calibrator_.complete()) calibCardH = calibrator_.Result().valid ? kCalibDoneH : kCalibFailH;

  float contentHeight = kSectionH + kOverlayCardH + kCardGap + kSectionH + deviceCardH + kCardGap;
  contentHeight += kSectionH + kSkinCardH + kCardGap;
  if (present) {
    contentHeight += kSectionH + kStickCardH + kCardGap;
    contentHeight += kSectionH + kProcessedCardH + kCardGap;
    contentHeight += kSectionH + kInputCardH + kCardGap;
  } else {
    contentHeight += kEmptyCardH + kCardGap;
  }
  contentHeight += kSectionH + calibCardH + kCardGap;
  contentHeight += kSectionH + kActionsCardH + 24.0f;

  const float offset = ui.BeginScroll(Hash("calibration.scroll"), area, contentHeight);
  float       y = area.y - offset;
  const float w = area.w - 10.0f;

  auto section = [&](std::wstring_view title) {
    ui.SectionHeading({area.x, y, w, 30.0f}, title);
    y += kSectionH;
  };

  section(L"Controller overlay");
  Rect overlay{area.x, y, w, kOverlayCardH};
  y += kOverlayCardH + kCardGap;
  ui.Panel(overlay);
  Rect options = overlay.inset(16, 14);
  Rect preview = options.CutRight(std::min(290.0f, options.w * 0.39f));
  const int style = settings.controllerNamingStyle;
  ui.Controller(preview, style, settings.controllerSkins[style], ctx.host.controllerTextures().Get(style), diag);
  options.CutRight(20);
  Rect enabled = ui.FieldRow(options.CutTop(44), L"Show over Rocket League",
      L"Live inputs, only while the game is focused.", 42);
  if (ui.Toggle(Hash("controller.overlay.enabled"), enabled, &settings.controllerOverlayEnabled))
    ctx.host.AppearanceChanged();
  static const std::vector<std::wstring> styles{L"Xbox", L"PlayStation"};
  if (ui.Segmented(Hash("controller.overlay.style"),
                   ui.FieldRow(options.CutTop(44), L"Controller style", L"", 204),
                   &settings.controllerNamingStyle, styles))
    ctx.host.AppearanceChanged();
  if (ui.Stepper(Hash("controller.overlay.size"),
                 ui.FieldRow(options.CutTop(44), L"Overlay size", L"", 164),
                 &settings.controllerOverlayScale, 50, 200, 5, L" %"))
    ctx.host.AppearanceChanged();
  const bool placing = ctx.host.placingControllerOverlay();
  Rect actions = options.CutBottom(32);
  if (ui.Button(Hash("controller.overlay.place"), actions.CutLeft(154),
                placing ? L"Save position" : L"Position overlay", {.variant = ButtonVariant::Primary}))
    ctx.host.ToggleControllerPlacement();
  actions.CutLeft(12);
  ui.Text(actions, placing ? L"Drag to move. Save when ready." : L"Preview and drag, even out of game.",
          {FontRole::Small, theme::kTextDim});

  Rect skins{area.x, y, w, kSectionH + kSkinCardH};
  if (!skins.intersect(area).empty()) DrawSkins(ui, skins, ctx);
  y += skins.h + kCardGap;

  // ---------------------------------------------------------------- device ----
  section(L"Detected controller");
  Rect deviceCard{area.x, y, w, deviceCardH};
  y += deviceCardH + kCardGap;
  ui.HLine(area.x, area.x + w, deviceCard.bottom());
  Rect di = deviceCard.inset(0, 8);

  Rect deviceHead = di.CutTop(26.0f);
  {
    const wchar_t* badgeText = present ? L"Connected" : L"Standby";
    const float    badgeW = ui.BadgeWidth(badgeText);
    ui.Badge(deviceHead.CutRight(badgeW).centeredV(20.0f), badgeText,
             present ? theme::kSuccessSoft : theme::kBorder,
             present ? theme::kSuccess : theme::kTextDim);
    deviceHead.CutRight(8.0f);
    ui.Text(deviceHead,
            present ? (diag.name.empty() ? std::wstring(L"Unnamed controller") : diag.name)
                    : std::wstring(L"No controller detected"),
            {FontRole::Heading});
  }
  di.CutTop(4.0f);
  {
    std::wstring line;
    if (present) {
      line = L"Active device  ·  instance " + std::to_wstring(diag.instanceId);
      line += diag.rumbleSupported ? L"  ·  rumble supported" : L"  ·  no rumble support";
      if (diag.isRadialOwner) line += L"  ·  owns the open radial";
    } else {
      line = L"Plug in an Xbox or PlayStation controller to see live values.";
    }
    ui.Text(di.CutTop(20.0f), line, {FontRole::Small, theme::kTextDim});
  }
  if (extraDevices > 0) {
    ui.Text(di.CutTop(18.0f), L"Other connected devices", {FontRole::Caption, theme::kTextMuted});
    for (const auto& other : all) {
      if (other.instanceId == diag.instanceId) continue;
      std::wstring row = other.name.empty() ? std::wstring(L"Unnamed controller") : other.name;
      row += L"  ·  instance " + std::to_wstring(other.instanceId);
      if (other.isRadialOwner) row += L"  ·  radial owner";
      ui.Text(di.CutTop(kDeviceRowH), row, {FontRole::Small, theme::kTextDim});
    }
  }

  if (!present) {
    // One honest empty state beats three cards full of zeros.
    Rect emptyCard{area.x, y, w, kEmptyCardH};
    y += kEmptyCardH + kCardGap;
    ui.Panel(emptyCard);
    ui.EmptyState(emptyCard, icon::kGame, L"Waiting for input",
                  L"Connect a controller over USB or Bluetooth and press a button to see live values.");
  } else {
    // ------------------------------------------------------------- sticks ----
    section(L"Live sticks");
    Rect stickCard{area.x, y, w, kStickCardH};
    y += kStickCardH + kCardGap;
    ui.Card(Hash("calib.sticks"), stickCard, false);
    Rect si = stickCard.inset(kCardPad);

    auto drawStick = [&](Rect col, const wchar_t* label, float sx, float sy, bool isSelection) {
      Rect head = col.CutTop(22.0f);
      if (isSelection) {
        const float badgeW = ui.BadgeWidth(L"Selection stick", FontRole::Caption);
        ui.Badge(head.CutRight(badgeW).centeredV(18.0f), L"Selection stick", theme::kAccentSoft,
                 theme::kAccent, FontRole::Caption);
        head.CutRight(8.0f);
      }
      ui.Text(head, label, {FontRole::SmallStrong, isSelection ? theme::kAccent : theme::kText});
      col.CutTop(6.0f);

      const float side = std::min({col.w, col.h - 28.0f, 132.0f});
      Rect        box{col.x, col.y, side, side};
      ui.FillRound(box, theme::kRadiusControl, theme::kInput);
      ui.StrokeRound(box, theme::kRadiusControl, isSelection ? theme::kAccent : theme::kBorder,
                     isSelection ? 1.4f : 1.0f);

      const float cx = box.cx();
      const float cy = box.cy();
      const float radius = side * 0.5f - 9.0f;
      ui.Line(box.x + 8.0f, cy, box.right() - 8.0f, cy, theme::kBorder);
      ui.Line(cx, box.y + 8.0f, cx, box.bottom() - 8.0f, theme::kBorder);
      // Deadzone disc, in the same normalized units the selector uses.
      ui.FillCircle(cx, cy, radius * selCfg.enterDeadzone, theme::kAccentSoft);
      ui.Ring(cx, cy, radius, 1.0f, 0.0f, theme::kBorderStrong, theme::kBorderStrong);

      const float magnitude = std::sqrt(sx * sx + sy * sy);
      const bool  armed = magnitude > selCfg.enterDeadzone;
      ui.FillCircle(cx + std::clamp(sx, -1.0f, 1.0f) * radius,
                    cy + std::clamp(sy, -1.0f, 1.0f) * radius, 5.0f,
                    armed ? theme::kAccent : theme::kTextDim);

      ui.Text({col.x, box.bottom() + 8.0f, col.w, 20.0f},
              L"X " + Dec2(sx) + L"    Y " + Dec2(sy), {FontRole::MonoSmall, theme::kTextDim});
    };

    Rect leftCol = si.CutLeft((si.w - 20.0f) * 0.5f);
    si.CutLeft(20.0f);
    drawStick(leftCol, L"Left stick", diag.leftX, diag.leftY, useLeft);
    drawStick(si, L"Right stick", diag.rightX, diag.rightY, !useLeft);

    // ---------------------------------------------------------- processed ----
    section(L"Processed selection");
    Rect processedCard{area.x, y, w, kProcessedCardH};
    y += kProcessedCardH + kCardGap;
    ui.HLine(area.x, area.x + w, processedCard.bottom());
    Rect pi = processedCard.inset(kCardPad);

    auto kv = [&](std::wstring_view key, std::wstring_view value,
                  const D2D1_COLOR_F& color = theme::kText) {
      Rect row = pi.CutTop(kKvRowH);
      ui.Text(row.CutLeft(kKeyColumnW), key, {FontRole::Small, theme::kTextDim});
      ui.Text(row, value, {FontRole::Small, color});
    };

    // Which wheel a release would fire from: the radial entry page for this profile.
    const size_t wheelCount = profile ? profile->wheels.size() : 0;
    size_t       wheelIndex = 0;
    if (wheelCount > 0) {
      const int start = ResolveRadialStartWheel(settings, profile);
      wheelIndex = start <= 0 ? 0 : static_cast<size_t>(start);
      if (wheelIndex >= wheelCount) wheelIndex = wheelCount - 1;
    }
    const QuickChatWheel* wheel = wheelCount > 0 ? &profile->wheels[wheelIndex] : nullptr;

    const QuickChatSlot* slot = nullptr;
    if (sample.armed && wheel && sample.sector >= 0 &&
        static_cast<size_t>(sample.sector) < wheel->slots.size()) {
      slot = &wheel->slots[static_cast<size_t>(sample.sector)];
    }

    kv(L"Selection stick", RadialStickName(tuning.stick));
    kv(L"Magnitude", Dec2(sample.magnitude) + L"    (enter " + Dec2(selCfg.enterDeadzone) +
                         L"  ·  exit " + Dec2(selCfg.exitDeadzone) + L")");
    kv(L"Deadzone state", sample.armed ? L"Armed" : L"Inside deadzone",
       sample.armed ? theme::kSuccess : theme::kTextDim);
    kv(L"Raw angle", Dec1(sample.rawAngleDeg) + L"°");
    kv(L"Processed angle", sample.armed ? Dec1(RadialSectorCenterDeg(sample.sector)) + L"°"
                                       : std::wstring(L"—"));
    kv(L"Selected sector",
       sample.armed ? RadialSectorName(static_cast<size_t>(sample.sector)) : std::wstring(L"—"));
    kv(L"Wheel a release would use",
       wheel ? (wheel->name.empty() ? DefaultWheelName(wheelIndex) : wheel->name) + L"  (page " +
                   std::to_wstring(wheelIndex + 1) + L" of " + std::to_wstring(wheelCount) + L")"
             : std::wstring(L"—"));

    Rect divider = pi.CutTop(10.0f);
    ui.Line(divider.x, divider.cy(), divider.right(), divider.cy(), theme::kBorder);
    ui.Text(pi.CutTop(18.0f), L"Radial action that would occur",
            {FontRole::Caption, theme::kTextMuted});

    std::wstring actionText;
    D2D1_COLOR_F actionColor = theme::kTextDim;
    if (!sample.armed) {
      actionText = L"Nothing — the stick is inside the deadzone, so no sector is selected.";
    } else if (!wheel) {
      actionText = L"Nothing — the active profile has no radial wheel to send from.";
    } else {
      const CooldownInfo slotCd = slot ? ctx.chat.SlotCooldown(slot->id) : CooldownInfo{};
      const CooldownInfo globalCd = ctx.chat.GlobalCooldown();
      const SectorStatus status = ComputeSectorStatus({
          .hasSlot = slot != nullptr,
          .enabled = slot != nullptr && slot->enabled,
          .hasMessage = slot != nullptr && slot->hasMessage(),
          .selected = true,
          .slotCooldownRemainingMs = slotCd.remainingMs,
          .slotCooldownTotalMs = slotCd.totalMs,
          .globalCooldownRemainingMs = globalCd.remainingMs,
          .globalCooldownTotalMs = globalCd.totalMs,
      });
      const std::wstring slotName =
          slot && !slot->name.empty() ? slot->name : std::wstring(L"This slot");
      switch (status.state) {
        case SectorState::Empty:
          actionText = L"Nothing — " + RadialSectorName(static_cast<size_t>(sample.sector)) +
                       L" is empty on this wheel.";
          break;
        case SectorState::Disabled:
          actionText = L"Nothing — " + slotName + L" is switched off or has no message to send.";
          actionColor = theme::kWarning;
          break;
        case SectorState::Cooldown:
          actionText = L"Nothing yet — " + slotName + L" is cooling down, " +
                       FormatCooldown(status.cooldownRemainingMs) + L" left.";
          actionColor = theme::kWarning;
          break;
        case SectorState::Available:
          actionText = L"Send " + slotName + L" to " +
                       std::wstring(ChannelDisplayName(slot->channel)) + L".";
          actionColor = theme::kSuccess;
          break;
      }
    }
    ui.Text(pi.CutTop(40.0f), actionText,
            {FontRole::Body, actionColor, Align::Left, false, true, false});

    // ------------------------------------------------------------- input -----
    section(L"Buttons & triggers");
    Rect inputCard{area.x, y, w, kInputCardH};
    y += kInputCardH + kCardGap;
    ui.Card(Hash("calib.input"), inputCard, false);
    Rect ii = inputCard.inset(kCardPad);

    const std::wstring pressed = GamepadButtonDisplay(diag.buttons, settings.controllerNamingStyle);
    ui.Text(ii.CutTop(18.0f), L"Pressed", {FontRole::Caption, theme::kTextMuted});
    ui.Text(ii.CutTop(24.0f), pressed.empty() ? std::wstring(L"No buttons pressed") : pressed,
            {FontRole::BodyStrong, pressed.empty() ? theme::kTextDim : theme::kText});
    ii.CutTop(6.0f);

    auto trigger = [&](const wchar_t* label, int16_t raw) {
      Rect row = ii.CutTop(kKvRowH);
      ui.Text(row.CutLeft(34.0f), label, {FontRole::SmallStrong, theme::kTextDim});
      Rect value = row.CutRight(64.0f);
      ui.ProgressBar(row.insetLTRB(0.0f, 9.0f, 12.0f, 9.0f),
                     static_cast<float>(raw) / kStickAxisMax, theme::kAccent);
      ui.Text(value, std::to_wstring(raw), {FontRole::MonoSmall, theme::kTextDim, Align::Right});
    };
    trigger(L"LT", diag.rawLt);
    trigger(L"RT", diag.rawRt);
  }

  // ----------------------------------------------------------- calibration ----
  section(L"Deadzone calibration");
  Rect calibCard{area.x, y, w, calibCardH};
  y += calibCardH + kCardGap;
  ui.HLine(area.x, area.x + w, calibCard.bottom());
  Rect ci = calibCard.inset(kCardPad);

  if (calibrator_.running()) {
    const bool resting = calibrator_.phase() == CalibrationPhase::Resting;
    ui.Text(ci.CutTop(24.0f),
            resting ? L"Let go of the stick" : L"Roll the stick slowly around its full range",
            {FontRole::Heading, theme::kAccent});
    ui.Text(ci.CutTop(20.0f),
            resting ? L"Measuring how far this stick drifts while it is released."
                    : L"Measuring how far this stick actually travels.",
            {FontRole::Small, theme::kTextDim});
    ci.CutTop(6.0f);
    ui.ProgressBar(ci.CutTop(8.0f), calibrator_.progress(), theme::kAccent);
    ci.CutTop(6.0f);
    Rect footer = ci.CutTop(30.0f);
    Rect cancel = footer.CutRight(110.0f);
    footer.CutRight(10.0f);
    ui.Text(footer,
            std::to_wstring(calibrator_.phaseSecondsLeft()) + L"s left in this step  ·  live magnitude " +
                Dec2(sample.magnitude),
            {FontRole::Small, theme::kTextDim});
    if (ui.Button(Hash("calib.cancel"), cancel.centeredV(30.0f), L"Cancel")) calibrator_.Cancel();
  } else if (calibrator_.complete()) {
    const DeadzoneRecommendation rec = calibrator_.Result();
    ui.Text(ci.CutTop(24.0f), rec.valid ? L"Calibration complete" : L"Calibration inconclusive",
            {FontRole::Heading, rec.valid ? theme::kSuccess : theme::kWarning});
    if (rec.valid) {
      ui.Text(ci.CutTop(22.0f),
              L"Recommended enter deadzone " + std::to_wstring(rec.enterDeadzone) + L", exit " +
                  std::to_wstring(rec.exitDeadzone) + L"  (current " +
                  std::to_wstring(tuning.enterDeadzone) + L" / " +
                  std::to_wstring(tuning.exitDeadzone) + L")",
              {FontRole::Body});
      ui.Text(ci.CutTop(20.0f),
              L"Rest noise " + Dec2(rec.restNoise) + L"  ·  peak travel " + Dec2(rec.peak),
              {FontRole::Small, theme::kTextDim});
      Rect warn = ci.CutTop(20.0f);
      if (rec.noisyStick) {
        ui.Text(warn, L"This stick rests noisily, so the recommended deadzone is larger than usual.",
                {FontRole::Small, theme::kWarning});
      }
      ci.CutTop(6.0f);
      Rect buttons = ci.CutTop(34.0f);
      if (ui.Button(Hash("calib.apply"), buttons.CutLeft(186.0f), L"Apply recommendation",
                    {.variant = ButtonVariant::Primary})) {
        settings.radial.enterDeadzone = rec.enterDeadzone;
        settings.radial.exitDeadzone = rec.exitDeadzone;
        ClampRadialTuning(settings.radial);
        ctx.host.ConfigChanged(false);
        ctx.host.Toast(L"Deadzone calibration applied.", ToastKind::Success);
        applied_ = true;
        calibrator_.Cancel();
      }
      buttons.CutLeft(10.0f);
      if (ui.Button(Hash("calib.discard"), buttons.CutLeft(110.0f), L"Discard")) calibrator_.Cancel();
    } else {
      ui.Text(ci.CutTop(40.0f),
              L"The stick did not travel far enough to derive a deadzone. Roll it all the way "
              L"around its rim during the second step, then try again.",
              {FontRole::Small, theme::kTextDim, Align::Left, false, true, false});
      Rect buttons = ci.CutTop(34.0f);
      if (ui.Button(Hash("calib.retry"), buttons.CutLeft(160.0f), L"Retry calibration",
                    {.variant = ButtonVariant::Primary, .enabled = present})) {
        applied_ = false;
        calibrator_.Begin(GetTickCount64());
      }
      buttons.CutLeft(10.0f);
      if (ui.Button(Hash("calib.discard.invalid"), buttons.CutLeft(110.0f), L"Discard"))
        calibrator_.Cancel();
    }
  } else {
    ui.Text(ci.CutTop(24.0f), applied_ ? L"Calibration applied" : L"Calibrate this stick's deadzone",
            {FontRole::Heading, applied_ ? theme::kSuccess : theme::kText});
    std::wstring desc =
        L"Two short steps: hands off the stick, then roll it around its full range. Nothing is "
        L"written to your configuration until you press Apply.";
    if (tuningOverridden) {
      desc += L" The active profile overrides the global tuning, so applying a recommendation "
              L"changes the global values only.";
    }
    ui.Text(ci.CutTop(idleDescH), desc, {FontRole::Small, theme::kTextDim, Align::Left, false, true, false});
    ci.CutTop(4.0f);
    Rect buttons = ci.CutTop(34.0f);
    if (ui.Button(Hash("calib.start"), buttons.CutLeft(170.0f), L"Start calibration",
                  {.variant = ButtonVariant::Primary, .enabled = present})) {
      applied_ = false;
      calibrator_.Begin(GetTickCount64());
    }
    buttons.CutLeft(12.0f);
    ui.Text(buttons,
            present ? L"Current: enter " + std::to_wstring(tuning.enterDeadzone) + L", exit " +
                          std::to_wstring(tuning.exitDeadzone)
                    : std::wstring(L"Connect a controller to calibrate."),
            {FontRole::Small, theme::kTextDim});
  }

  // --------------------------------------------------------------- actions ----
  section(L"Actions");
  Rect actionsCard{area.x, y, w, kActionsCardH};
  y += kActionsCardH + 24.0f;
  Rect ai = actionsCard.inset(0, 4);
  ui.Text(ai.CutTop(20.0f),
          L"Check the overlay and haptics without launching the game.",
          {FontRole::Small, theme::kTextDim});
  ai.CutTop(8.0f);

  Rect actionRow = ai.CutTop(34.0f);
  const bool canRumble = present && diag.rumbleSupported && settings.rumbleEnabled;
  if (ui.Button(Hash("calib.rumble"), actionRow.CutLeft(130.0f), L"Test rumble",
                {.enabled = canRumble,
                 .tooltip = canRumble ? nullptr
                                      : L"Enable rumble in Settings and connect a pad that supports it"})) {
    // Push the configured intensity first: the test must feel like the real thing.
    ctx.hotkeys.SetGamepadRumble(settings.rumbleEnabled, settings.rumbleStrengthPercent);
    ctx.hotkeys.RumbleGamepad(RumbleEvent::Confirm);
  }
  ai.CutTop(6.0f);
  ui.Text(ai.CutTop(18.0f),
          canRumble ? L"Rumble is enabled at " + std::to_wstring(settings.rumbleStrengthPercent) +
                          L"% strength."
                    : std::wstring(L"Rumble is off, unsupported by this device, or no device is connected."),
          {FontRole::Small, theme::kTextDim});

  ui.EndScroll();

  // The shared animation timer drives the live readout while this page is visible; only
  // the timed calibration workflow needs its countdown nudged along.
  if (calibrator_.running()) ctx.host.RequestRepaint();
}

}  // namespace chatter::ui
