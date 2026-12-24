#include "ui/Pages.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "config/Serialize.h"
#include "core/StringUtil.h"
#include "input/KeyNames.h"
#include "input/RadialSelection.h"
#include "ui/ColorPicker.h"
#include "ui/ControllerTextures.h"
#include "ui/Motion.h"
#include "ui/RadialPresentation.h"

namespace chatter::ui {

namespace {

constexpr float kCardPad = 14.0f;
constexpr float kSectionH = 34.0f;
constexpr float kCardGap = 14.0f;
constexpr float kDeviceCardH = 82.0f;
constexpr float kDeviceRowH = 22.0f;
constexpr float kStickCardH = 216.0f;
constexpr float kProcessedCardH = 264.0f;
constexpr float kInputCardH = 124.0f;
constexpr float kEmptyCardH = 116.0f;
constexpr float kKeyColumnW = 204.0f;
constexpr float kKvRowH = 24.0f;

std::wstring Dec2(float v) { return Fmt(L"%.2f", v); }
std::wstring Dec1(float v) { return Fmt(L"%.1f", v); }

int TravelPercent(int raw) {
  return static_cast<int>(std::lround(raw * 100.0f / kStickAxisMax));
}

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

const std::vector<std::wstring>& PartNames(int style) {
  static const std::vector<std::wstring> xbox{
      L"Shell", L"Shell fade", L"Grips", L"Buttons", L"Sticks", L"Shoulders & menu",
      L"Guide button", L"Lights", L"Pressed button", L"Selected button",
      L"A button", L"B button", L"X button", L"Y button", L"D-pad",
      L"Left stick", L"Right stick", L"Left grip", L"Right grip", L"Left stick ring", L"Right stick ring",
      L"LB bumper", L"RB bumper", L"LT trigger", L"RT trigger"};
  static const std::vector<std::wstring> ps{
      L"Shell", L"Shell fade", L"Inner panel", L"Buttons", L"Sticks", L"Shoulders & menu",
      L"Touchpad", L"Lights", L"Pressed button", L"Selected button",
      L"Cross", L"Circle", L"Square", L"Triangle", L"D-pad",
      L"Left stick", L"Right stick", L"Left grip", L"Right grip", L"Left stick ring", L"Right stick ring",
      L"L1 bumper", L"R1 bumper", L"L2 trigger", L"R2 trigger"};
  return IsPlayStation(style) ? ps : xbox;
}

ControllerSkin Custom(const ControllerSkin& skin, int style) {
  return {-1, skin.Colors(style), skin.effect, skin.effectSpeed};
}

void RememberColor(Settings& settings, uint32_t rgb) {
  auto& colors = settings.recentSkinColors;
  if (!colors.empty() && colors.front() == rgb) return;
  std::erase(colors, rgb);
  if (colors.size() == kSkinSwatchCount) colors.pop_back();
  colors.insert(colors.begin(), rgb);
}

void DrawOverlay(Context& ui, Rect area, PageContext& ctx) {
  auto& settings = ctx.config.settings();
  const int style = settings.controllerNamingStyle;
  const auto diag = ctx.hotkeys.GamepadDiagnostics();
  Rect options = area.CutBottom(184);
  area.CutBottom(18);
  ui.Panel(area);
  area = area.inset(14);
  ui.SectionHeading(area.CutTop(24), L"Live preview");
  ui.Text(area.CutBottom(24), diag.present ? L"Press a button to see it light up." :
      L"Connect a controller to see live input.", {FontRole::Small, theme::kTextDim, Align::Center});
  ui.Controller(area, style, settings.controllerSkins[style], ctx.host.controllerTextures().Get(style), diag);

  if (ui.Toggle(Hash("controller.overlay.enabled"), ui.FieldRow(options.CutTop(60),
      L"Show my controller in Rocket League", L"Shows your button presses while the game is in focus.", 42),
      &settings.controllerOverlayEnabled)) ctx.host.AppearanceChanged();
  const int requested = MulDiv(320, settings.controllerOverlayScale, 100);
  if (ui.Slider(Hash("controller.overlay.size"), ui.FieldRow(options.CutTop(60),
      L"Controller size", Fmt(L"%d px wide, capped to fit your screen.", requested),
      std::clamp(options.w * .52f, 340.0f, 640.0f)),
      &settings.controllerOverlayScale, 50, kMaxControllerScale, L"%")) ctx.host.AppearanceChanged();
  const bool placing = ctx.host.placingControllerOverlay();
  Rect place = ui.FieldRow(options, L"Screen position", placing ? L"Drag the controller, then save its position."
      : L"You can move the overlay even when the game is closed.", 174, false);
  if (ui.Button(Hash("controller.overlay.place"), place, placing ? L"Save position" : L"Position overlay",
                {.variant = ButtonVariant::Primary})) ctx.host.ToggleControllerPlacement();
}

void DrawDiagnostics(Context& ui, Rect area, PageContext& ctx, const ControllerDiagnostics& diag) {
  const auto& settings = ctx.config.settings();
  const auto* profile = ctx.config.activeProfile();
  const auto tuning = ResolveRadialTuning(settings, profile);
  const auto selCfg = MakeSelectionConfig(tuning);
  const bool useLeft = tuning.stick == RadialStick::Left;
  // Show the nearest sector without carrying over a previous stick selection.
  RadialSelector selector;
  selector.Configure(selCfg);
  const auto sample = selector.Update(useLeft ? diag.leftX : diag.rightX, useLeft ? diag.leftY : diag.rightY);
  const auto all = ctx.hotkeys.AllGamepadDiagnostics();
  const bool present = diag.present;
  const size_t extraDevices = all.size() > 1 ? all.size() - 1 : 0;
  const float deviceCardH = extraDevices ? 96.0f + static_cast<float>(extraDevices) * kDeviceRowH : kDeviceCardH;
  const float contentHeight = kSectionH + deviceCardH + kCardGap + (present ?
      3 * (kSectionH + kCardGap) + kStickCardH + kProcessedCardH + kInputCardH + 72 : kEmptyCardH);
  float y = area.y - ui.BeginScroll(Hash("controller.diagnostics"), area, contentHeight);
  const float w = area.w - 12;
  auto section = [&](std::wstring_view title) {
    ui.SectionHeading({area.x, y, w, 30}, title);
    y += kSectionH;
  };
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
      if (diag.isRadialOwner) line += L"  ·  controls the open wheel";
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
      if (other.isRadialOwner) row += L"  ·  controls the open wheel";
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
                 theme::kAccentText, FontRole::Caption);
        head.CutRight(8.0f);
      }
      ui.Text(head, label, {FontRole::SmallStrong, isSelection ? theme::kAccentText : theme::kText});
      col.CutTop(6.0f);

      const float side = std::min({col.w, col.h - 28.0f, 132.0f});
      Rect        box{col.cx() - side / 2, col.y, side, side};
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
              L"X " + Dec2(sx) + L"    Y " + Dec2(sy), {FontRole::MonoSmall, theme::kTextDim, Align::Center});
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
    ui.Text(pi.CutTop(18.0f), L"What happens on release",
            {FontRole::Caption, theme::kTextMuted});

    std::wstring actionText;
    D2D1_COLOR_F actionColor = theme::kTextDim;
    if (!sample.armed) {
      actionText = L"The stick is inside the deadzone. No message selected.";
    } else if (!wheel) {
      actionText = L"The active profile has no wheel.";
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
          actionText = RadialSectorName(static_cast<size_t>(sample.sector)) +
                       L" is empty on this wheel.";
          break;
        case SectorState::Disabled:
          actionText = slotName + L" is off or has no message.";
          actionColor = theme::kWarning;
          break;
        case SectorState::Cooldown:
          actionText = slotName + L" is cooling down, " +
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
    trigger(IsPlayStation(settings.controllerNamingStyle) ? L"L2" : L"LT", diag.rawLt);
    trigger(IsPlayStation(settings.controllerNamingStyle) ? L"R2" : L"RT", diag.rawRt);
    const bool canRumble = diag.rumbleSupported && settings.rumbleEnabled;
    Rect test = ui.FieldRow({area.x, y, w, 64}, L"Vibration",
        !diag.rumbleSupported ? std::wstring(L"This controller doesn't support vibration.") :
        settings.rumbleEnabled ? std::to_wstring(settings.rumbleStrengthPercent) + L"% strength" :
        std::wstring(L"Turn on vibration in Settings first."), 156, false);
    if (ui.Button(Hash("calib.rumble"), test, L"Test vibration", {.enabled = canRumble})) {
      ctx.hotkeys.SetGamepadRumble(settings.rumbleEnabled, settings.rumbleStrengthPercent);
      ctx.hotkeys.RumbleGamepad(RumbleEvent::Confirm);
    }
  }
  ui.EndScroll();
}

}  // namespace

void CalibrationPage::DrawCalibration(Context& ui, Rect area, PageContext& ctx, const ControllerDiagnostics& diag) {
  auto& settings = ctx.config.settings();
  const auto* profile = ctx.config.activeProfile();
  const auto tuning = ResolveRadialTuning(settings, profile);
  const bool overridden = profile && profile->radial.overrideTuning;
  const bool left = tuning.stick == RadialStick::Left;
  const float x = left ? diag.leftX : diag.rightX, y = left ? diag.leftY : diag.rightY;
  const float magnitude = std::sqrt(x * x + y * y);
  if ((calibrator_.running() || calibrator_.complete() || applied_) &&
      (calibrationDevice_ != diag.instanceId || calibrationStick_ != tuning.stick || !diag.present)) {
    if (calibrator_.running()) ctx.host.Toast(L"Controller changed. Start calibration again.", ToastKind::Warning);
    calibrator_.Cancel();
    applied_ = false;
  }
  if (calibrator_.running()) calibrator_.Sample(magnitude, GetTickCount64());

  const float height = std::max(448.0f, area.h);
  const float offset = ui.BeginScroll(Hash("calib.scroll"), area, height);
  area = {area.x, area.y - offset, area.w - (height > area.h ? 12 : 0), height};
  Rect controls = area.CutBottom(202);
  area.CutBottom(18);
  ui.Panel(area);
  Rect copy = area.inset(18);
  Rect display = copy.CutLeft(std::min(copy.w * .35f, copy.h));
  copy.CutLeft(22);
  const float cx = display.cx(), cy = display.cy() - 14;
  const float radius = std::min(display.w, display.h - 32) / 2 - 5;
  ui.FillCircle(cx, cy, radius, theme::kInput);
  ui.FillCircle(cx, cy, radius * tuning.enterDeadzone / kStickAxisMax, theme::kAccentSoft);
  ui.Line(cx - radius, cy, cx + radius, cy, theme::kBorder);
  ui.Line(cx, cy - radius, cx, cy + radius, theme::kBorder);
  ui.Ring(cx, cy, radius, 1.5f, 0, theme::kBorderStrong, theme::kBorderStrong);
  if (diag.present) {
    const float pixels = radius / std::max(1.0f, magnitude);
    ui.FillCircle(cx + x * pixels, cy + y * pixels, 6, theme::kAccentText);
  }
  ui.Text(display.CutBottom(24), left ? L"Left stick" : L"Right stick",
          {FontRole::BodyStrong, theme::kText, Align::Center});

  copy = copy.centeredV(std::min(copy.h, 184.0f));
  const bool running = calibrator_.running();
  const bool complete = calibrator_.complete();
  const bool resting = calibrator_.phase() == CalibrationPhase::Resting;
  const auto rec = calibrator_.Result();
  const auto* title = running ? (resting ? L"Let go of the stick" : L"Roll the stick around the edge") :
      complete ? (rec.valid ? L"Calibration complete" : L"Try another full circle") :
      applied_ ? L"Deadzone updated" : L"Calibrate the wheel stick";
  ui.SectionHeading(copy.CutTop(28), title);
  Rect buttons = copy.CutBottom(36);
  if (running) {
    ui.Text(copy.CutTop(44), resting ? L"Keep your hands off the stick while Bindly measures drift."
        : L"Push the stick all the way out and roll it around the rim.",
        {FontRole::Body, theme::kTextDim, Align::Left, true, true});
    ui.ProgressBar(copy.CutTop(8), calibrator_.progress(), theme::kAccent);
    ui.Text(copy.CutTop(32), Fmt(L"%d s left in this step    Stick travel %.0f%%",
            calibrator_.phaseSecondsLeft(), magnitude * 100),
            {FontRole::SmallStrong, theme::kTextDim});
    if (ui.Button(Hash("calib.cancel"), buttons.CutLeft(112), L"Cancel") || ui.ConsumeKey(VK_ESCAPE))
      calibrator_.Cancel();
  } else {
    if (complete && rec.valid) {
      ui.Text(copy.CutTop(24), Fmt(L"Recommended: select at %d%%, clear at %d%%",
              TravelPercent(rec.enterDeadzone), TravelPercent(rec.exitDeadzone)), {FontRole::BodyStrong});
      ui.Text(copy.CutTop(22), Fmt(L"Current: %d%% / %d%%    Drift %.1f%%    Peak %.1f%%",
              TravelPercent(settings.radial.enterDeadzone), TravelPercent(settings.radial.exitDeadzone),
              rec.restNoise * 100, rec.peak * 100),
              {FontRole::Small, theme::kTextDim});
      if (rec.noisyStick) ui.Text(copy.CutTop(22), L"Extra drift calls for a larger deadzone.", {FontRole::Small, theme::kWarning});
      if (ui.Button(Hash("calib.apply"), buttons.CutLeft(196), L"Apply recommendation",
                    {.variant = ButtonVariant::Primary})) {
        settings.radial.enterDeadzone = rec.enterDeadzone;
        settings.radial.exitDeadzone = rec.exitDeadzone;
        ClampRadialTuning(settings.radial);
        ctx.host.ConfigChanged(false);
        applied_ = true;
        calibrator_.Cancel();
        ctx.host.Toast(L"Updated the default deadzone.", ToastKind::Success);
      }
    } else {
      ui.Text(copy.CutTop(60), !diag.present ? L"Connect a controller over USB or Bluetooth, then press a button." :
          complete ? L"The stick didn't move far enough. On the second step, push it to the edge and roll it in a full circle." :
          L"First, let go of the stick. Then roll it in a full circle. You can review the new deadzone before applying it.",
          {FontRole::Body, theme::kTextDim, Align::Left, true, true});
      if (ui.Button(Hash("calib.start"), buttons.CutLeft(176), complete ? L"Try again" : L"Start calibration",
                    {.variant = ButtonVariant::Primary, .enabled = diag.present})) {
        calibrationDevice_ = diag.instanceId;
        calibrationStick_ = tuning.stick;
        applied_ = false;
        calibrator_.Begin(GetTickCount64());
      }
    }
    if (overridden) ui.Text(copy, L"This profile has its own tuning. Apply changes the defaults only.",
                            {FontRole::Small, theme::kWarning, Align::Left, true, true});
    buttons.CutLeft(10);
    if (complete && ui.Button(Hash("calib.discard"), buttons.CutLeft(104), L"Discard")) calibrator_.Cancel();
  }

  ui.SectionHeading(controls.CutTop(28), L"Default stick sensitivity");
  static const std::vector<std::wstring> sticks{L"Left", L"Right"};
  int stick = settings.radial.stick == RadialStick::Left ? 0 : 1;
  const bool enabled = !running && !complete;
  bool changed = ui.Segmented(Hash("calib.stick"), ui.FieldRow(controls.CutTop(56), L"Wheel stick",
      overridden ? L"This profile uses its own settings. Change them in Profiles." :
                   L"Choose which stick selects a message.", 212), &stick, sticks, enabled);
  if (changed) settings.radial.stick = stick ? RadialStick::Right : RadialStick::Left;
  // Keep the original raw thresholds until the user actually moves a slider.
  auto travel = [&](Id id, Rect r, int& raw, int low, int high) {
    int percent = TravelPercent(raw);
    if (TravelPercent(low) == TravelPercent(high)) {
      ui.Text(r, std::to_wstring(percent) + L"%", {FontRole::BodyStrong, theme::kTextDim, Align::Right});
      return false;
    }
    if (!ui.Slider(id, r, &percent, TravelPercent(low), TravelPercent(high), L"%", enabled)) return false;
    raw = std::clamp(static_cast<int>(std::lround(percent * kStickAxisMax / 100)), low, high);
    return true;
  };
  changed |= travel(Hash("calib.enter"), ui.FieldRow(controls.CutTop(56), L"Select a message",
      L"Raise this if the stick drifts and selects messages on its own.", 236),
      settings.radial.enterDeadzone, 1000, 30000);
  if (changed) ClampRadialTuning(settings.radial);
  changed |= travel(Hash("calib.exit"), ui.FieldRow(controls, L"Clear the selection",
      L"Move the stick back inside this distance to clear your choice.", 236, false),
      settings.radial.exitDeadzone, 500, settings.radial.enterDeadzone - 250);
  if (changed) {
    applied_ = false;
    ctx.host.ConfigChanged(false);
  }
  ui.EndScroll();
}

void CalibrationPage::ApplySkin(PageContext& ctx, const ControllerSkin& next, bool dragging) {
  auto& settings = ctx.config.settings();
  const int style = settings.controllerNamingStyle;
  auto& current = settings.controllerSkins[style];
  if (current == next) return;
  auto& h = history_[style];
  if (!h.dragging) {
    if (h.undo.size() == 64) h.undo.erase(h.undo.begin());
    h.undo.push_back({current, h.part});
    h.redo.clear();
  }
  h.dragging = dragging;
  current = h.last = next;
  ctx.host.AppearanceChanged();
}

void CalibrationPage::DrawPreview(Context& ui, Rect area, PageContext& ctx) {
  const auto& settings = ctx.config.settings();
  const int style = settings.controllerNamingStyle;
  const auto& skin = settings.controllerSkins[style];
  const auto& image = ctx.host.controllerTextures().Get(style);
  auto& part = history_[style].part;
  ui.Panel(area);
  Rect canvas = area.inset(12, 8);
  Rect heading = canvas.CutTop(34);
  Rect hint = canvas.CutBottom(24);
  const bool expanded = expanded_;
  if (ui.Button(Hash("skin.expand"), heading.CutRight(expanded ? 150 : 96),
                expanded ? L"Back to editor" : L"Expand",
                {.variant = ButtonVariant::Ghost, .icon = expanded ? icon::kLeft : icon::kMaximize,
                 .tooltip = expanded ? L"Back to editor (Esc)" : L"Open the large live preview"}) ||
      (expanded && ui.ConsumeKey(VK_ESCAPE))) {
    expanded_ = !expanded;
    ui.ClearFocus();
    ui.RequestRepaint();
  }
  heading.CutRight(8);
  if (image.pixels || image.unreadable) {
    const wchar_t* status = image.pixels ? L"PNG" : L"PNG error";
    ui.Badge(heading.CutRight(ui.BadgeWidth(status)).centeredV(22), status,
             image.pixels ? theme::kAccentSoft : theme::kWarningSoft,
             image.pixels ? theme::kAccentText : theme::kWarning);
    heading.CutRight(8);
  }
  const auto* model = kControllerNames[style];
  ui.Text(heading.CutLeft(ui.Measure(model, FontRole::BodyStrong).width + 10), model, {FontRole::BodyStrong});
  ui.VLine(heading.x, heading.cy() - 7, heading.cy() + 7, theme::kBorderStrong);
  heading.CutLeft(10);
  const wchar_t* name = skin.preset == 0 ? L"Factory" : skin.preset > 0 ?
      kControllerFinishes[skin.preset - 1].name : L"Custom";
  if (skin.preset == -1) {
    const wchar_t* match = nullptr;
    for (const auto& item : settings.savedControllerSkins[style]) {
      if (item.skin != skin) continue;
      if (match) { match = nullptr; break; }
      match = item.name.c_str();
    }
    if (match) name = match;
  }
  ui.Text(heading, name, {FontRole::Body, theme::kTextDim});
  if (ui.Hovered(heading)) ui.SetTooltip(heading, name);

  auto diag = ctx.hotkeys.GamepadDiagnostics();
  // Only the color inspector needs a sample. The expanded view shows actual inputs.
  const bool example = !expanded && (part == SkinPart::Live || part == SkinPart::Selected);
  if (example && part == SkinPart::Live) diag.buttons |= Pad::A;
  const auto selected = example && part == SkinPart::Selected ? Pad::A : 0u;
  SkinPart hovered = SkinPart::Count;
  if (ui.controller_.Draw(ui.rt_, ui.renderer_->dwrite(), canvas.d2d(), style, skin.Colors(style), image, diag,
      selected, 0, SkinMotion::Now(skin.effect, skin.effectSpeed)) && ui.Hovered(canvas)) {
    hovered = ui.controller_.HighlightPart(canvas.d2d(), style, ui.input().mouseX, ui.input().mouseY, theme::kAccentText);
    if (hovered != SkinPart::Count && ui.Clicked(Id2("skin.pick", static_cast<size_t>(hovered)), canvas, true)) {
      part = hovered;
      expanded_ = false;
      ui.ClearFocus();
      ui.ScrollTo(Hash("skin.inspector"), 0);
    }
  }
  const bool hover = hovered != SkinPart::Count;
  const auto* tip = hover ? PartNames(style)[static_cast<size_t>(hovered)].c_str() :
      example ? (IsPlayStation(style) ? L"Cross shows a sample highlight." : L"A shows a sample highlight.") :
      skin.effect != SkinEffect::None && !MotionEnabled() ? L"Animations are off." :
      skin.effect == SkinEffect::Echo ? L"Press a button to light it up. Release it to see it fade." :
      expanded ? L"Click a part to edit its color or press Esc to go back." :
      image.pixels ? L"Your PNG covers the shell. Click a control to recolor it." :
      L"Click a part to change its color.";
  ui.Text(hint, tip, {FontRole::SmallStrong, hover ? theme::kAccentText : theme::kTextDim, Align::Center});
}

void CalibrationPage::DrawSkins(Context& ui, Rect area, PageContext& ctx) {
  auto& settings = ctx.config.settings();
  const int style = settings.controllerNamingStyle;
  auto& skin = settings.controllerSkins[style];
  const auto& saved = settings.savedControllerSkins[style];
  const auto& image = ctx.host.controllerTextures().Get(style);
  const auto& factory = FactoryColors(style);
  auto& h = history_[style];
  if (h.last != skin) {  // Settings can be restored from a backup outside this page.
    h = {};
    h.last = skin;
  }
  const auto& parts = PartNames(style);
  Rect colors = area.CutRight(std::clamp(area.w * .42f, 338.0f, 442.0f));
  area.CutRight(20);
  Rect tools = area.CutTop(36);
  const auto open = [&](Dialog next) {
    dialog_ = next;
    ui.ClearFocus();
    ui.RequestRepaint();
  };
  if (ui.Button(Hash("skin.gallery"), tools.CutLeft(98), L"Skins", {.icon = icon::kGrid})) open(Dialog::Gallery);
  tools.CutLeft(6);
  const bool room = saved.size() < kMaxControllerSkins;
  if (ui.Button(Hash("skin.save"), tools.CutLeft(96), L"Save as",
                {.variant = ButtonVariant::Primary, .enabled = room,
                 .tooltip = room ? L"Save these colors, material, design and effects without the PNG."
                                 : L"Remove a saved skin before adding another."})) {
    skinName_.clear();
    open(Dialog::Save);
  }
  if (ui.Button(Hash("skin.reset.all"), tools.CutRight(88), L"Reset all",
                {.variant = ButtonVariant::Ghost, .enabled = skin != ControllerSkin{0, factory},
                 .tooltip = L"Restore the factory skin. Saved skins and PNG artwork stay in place."}))
    ApplySkin(ctx, ControllerSkin{0, factory});
  Rect redo = tools.CutRight(38);
  Rect undo = tools.CutRight(38);
  auto restore = [&](std::vector<Change>& from, std::vector<Change>& to) {
    if (from.empty() || h.dragging) return;
    h.part = from.back().part;
    to.push_back({skin, h.part});
    skin = h.last = from.back().skin;
    from.pop_back();
    ctx.host.AppearanceChanged();
  };
  if (ui.IconButton(Hash("skin.undo"), undo, L"\uE7A7",
          {.variant = ButtonVariant::Ghost, .enabled = !h.undo.empty(), .tooltip = L"Undo (Ctrl+Z)"}) ||
          ui.ConsumeKey('Z', Mod::Ctrl)) restore(h.undo, h.redo);
  if (ui.IconButton(Hash("skin.redo"), redo, L"\uE7A6",
          {.variant = ButtonVariant::Ghost, .enabled = !h.redo.empty(), .tooltip = L"Redo (Ctrl+Y)"}) ||
          ui.ConsumeKey('Y', Mod::Ctrl)) restore(h.redo, h.undo);

  area.CutTop(12);
  Rect details = area.CutBottom(136);
  DrawPreview(ui, area, ctx);

  static const std::vector<std::wstring> materials{L"Satin", L"Brushed", L"Carbon", L"Translucent"};
  static const std::vector<std::wstring> designs{L"Clean", L"Racing", L"Pulse", L"Bolt", L"Circuit",
      L"Hex", L"Topo", L"Camo", L"Nova", L"Ghost", L"Tide", L"Alpine", L"Kintsugi"};
  static const std::vector<std::wstring> effects{L"Off", L"RGB", L"Breathe", L"Sweep", L"Aurora",
      L"Sparkle", L"Embers", L"Ripple", L"Echo"};
  static const std::vector<std::wstring> speeds{L"Slow", L"Normal", L"Fast"};
  details.CutTop(8);
  const float column = (details.w - 16) * .5f;
  Rect design = details.CutTop(44).centeredV(34);
  Rect material = design.CutLeft(column);
  design.CutLeft(16);
  ui.Text(material.CutLeft(68), L"Material", {FontRole::BodyStrong});
  ui.Text(design.CutLeft(58), L"Design", {FontRole::BodyStrong});
  int finish = static_cast<int>(skin.Colors(style).material);
  const bool ghost = !image.pixels && skin.Colors(style).design == ShellDesign::Ghost;
  if (ui.Dropdown(Hash("skin.material"), material, &finish, materials, !ghost)) {
    auto next = Custom(skin, style);
    next.custom.material = static_cast<ShellMaterial>(finish);
    ApplySkin(ctx, next);
  }
  if (ghost && ui.Hovered(material)) ui.SetTooltip(material, L"The Ghost design hides the shell material.");
  int pattern = static_cast<int>(skin.Colors(style).design);
  if (ui.Dropdown(Hash("skin.design"), design, &pattern, designs, !image.pixels)) {
    auto next = Custom(skin, style);
    next.custom.design = static_cast<ShellDesign>(pattern);
    ApplySkin(ctx, next);
  }
  if (image.pixels && ui.Hovered(design))
    ui.SetTooltip(design, L"Your PNG replaces the printed design. Remove it to see the design again.");
  Rect speed = details.CutTop(44).centeredV(34);
  Rect effect = speed.CutLeft(column);
  speed.CutLeft(16);
  ui.Text(effect.CutLeft(68), L"Effect", {FontRole::BodyStrong});
  ui.Text(speed.CutLeft(58), L"Speed", {FontRole::BodyStrong});
  int effectId = static_cast<int>(skin.effect);
  if (ui.Dropdown(Hash("skin.effect"), effect, &effectId, effects)) {
    auto next = skin;
    next.effect = static_cast<SkinEffect>(effectId);
    ApplySkin(ctx, next);
  }
  int rate = skin.effectSpeed;
  if (ui.Dropdown(Hash("skin.speed"), speed, &rate, speeds, skin.effect != SkinEffect::None)) {
    auto next = skin;
    next.effectSpeed = rate;
    ApplySkin(ctx, next);
  }
  if (ui.Hovered(speed)) ui.SetTooltip(speed, L"Animation speed");
  if (ui.Hovered(effect)) ui.SetTooltip(effect, skin.effect == SkinEffect::Echo ?
      L"Each button lights up when pressed, then fades after release." : skin.effect == SkinEffect::Ripple ?
      L"Press a controller button to send out ripples." : skin.effect == SkinEffect::Aurora ?
      L"Uses the lights, pressed button and selected button colors." : L"Shown here and in the game overlay.");
  bool classic = skin.Colors(style).classicIcons;
  const bool compact = details.w < 500;
  Rect community = details.CutRight(compact ? 126 : 166).centeredV(34);
  details.CutRight(8);
  Rect artwork = details.CutRight(134).centeredV(34);
  Rect icons = details.CutLeft(compact ? 138 : 180);
  if (ui.Checkbox(Hash("skin.icons"), icons, &classic, compact ? L"Classic icons" : L"Classic button colors")) {
    auto next = Custom(skin, style);
    next.custom.classicIcons = classic;
    ApplySkin(ctx, next);
  }
  if (ui.Hovered(icons)) ui.SetTooltip(icons, L"Use the original colors for button letters and symbols.");
  if (ui.Button(Hash("skin.art"), artwork, image.pixels || image.unreadable ? L"Manage PNG" : L"PNG artwork",
                {.icon = icon::kImport})) open(Dialog::Artwork);
  if (ui.Button(Hash("skin.community"), community, compact ? L"Community" : L"Community skins",
                {.variant = ButtonVariant::Ghost, .icon = icon::kPeople, .tooltip = L"Browse community skins"})) {
    ctx.host.BrowseCommunity(true);
  }

  const float pickerH = std::clamp(colors.h - 244, 200.0f, 316.0f);
  const float inspectorH = pickerH + 244 + (colorValues_ ? 100 : 0);
  const float scroll = ui.BeginScroll(Hash("skin.inspector"), colors, inspectorH);
  colors = {colors.x, colors.y - scroll, colors.w - (colors.h < inspectorH ? 12 : 0), inspectorH};
  Rect part = colors.CutTop(36);
  ui.Text(part.CutLeft(40), L"Part", {FontRole::BodyStrong});
  int choice = static_cast<int>(h.part);
  Rect reset = part.CutRight(102);
  part.CutRight(8);
  if (ui.Dropdown(Hash("skin.part"), part, &choice, parts)) h.part = static_cast<SkinPart>(choice);
  const bool detail = IsDetail(h.part);
  const auto current = [&]() { return skin.Colors(style).Color(h.part); };
  const auto stored = [&]() {
    return detail ? skin.Colors(style).details[static_cast<size_t>(h.part) - kFirstDetail] : current();
  };
  auto setColor = [&](uint32_t rgb, bool dragging = false) {
    if (rgb == stored()) return;
    auto next = Custom(skin, style);
    next.custom.Field(h.part) = rgb;
    if (!dragging && rgb != kInheritColor) RememberColor(settings, rgb);
    ApplySkin(ctx, next, dragging);
  };
  const auto resetValue = detail ? kInheritColor : factory.Color(h.part);
  if (ui.Button(Hash("skin.reset"), reset, detail ? L"Use group" : L"Reset color",
                {.enabled = stored() != resetValue,
                 .tooltip = detail ? L"Follow the group color again, including future changes."
                                   : L"Use the factory color for this part."}))
    setColor(resetValue);
  colors.CutTop(8);
  uint32_t color = current();
  const auto pickerId = Id2("skin.picker", style * static_cast<size_t>(SkinPart::Count) + static_cast<size_t>(h.part));
  if (DrawColorPicker(ui, pickerId, colors.CutTop(pickerH), color)) setColor(color, ui.input().leftDown);
  if (h.dragging && !ui.input().leftDown) {
    h.dragging = false;
    RememberColor(settings, current());
    ctx.host.AppearanceChanged();
  }

  Rect compare = colors.CutTop(44);
  uint32_t before = current();
  for (auto it = h.undo.rbegin(); it != h.undo.rend(); ++it) {
    before = it->skin.Colors(style).Color(h.part);
    if (before != current()) break;
  }
  auto chip = [&](Rect r, uint32_t value, const wchar_t* label) {
    const auto box = r.CutLeft(28).centeredV(26);
    ui.FillRound(box, theme::kRadiusControl, Rgb(value));
    ui.StrokeRound(box.inset(0.5f), theme::kRadiusControl, theme::kBorderStrong);
    r.CutLeft(7);
    ui.Text(r, label, {FontRole::SmallStrong, theme::kTextDim});
  };
  Rect previous = compare.CutLeft(94);
  if (ui.Clicked(Hash("skin.before"), previous, before != current())) setColor(before);
  if (ui.Hovered(previous)) ui.SetTooltip(previous, L"Use the previous color");
  chip(previous, before, L"Before");
  chip(compare.CutLeft(84), current(), L"Now");
  auto& favorites = settings.favoriteSkinColors;
  const auto found = std::find(favorites.begin(), favorites.end(), current());
  const bool favorite = found != favorites.end();
  const bool canFavorite = favorite || favorites.size() < kSkinSwatchCount;
  if (ui.Button(Hash("skin.favorite"), compare.CutRight(134).centeredV(34), favorite ? L"Unfavorite" : L"Favorite",
                {.enabled = canFavorite, .active = favorite, .icon = favorite ? L"\uE735" : L"\uE734",
                 .tooltip = canFavorite ? L"Add or remove this color from Favorites."
                                        : L"Select a favorite and remove it to make room."})) {
    if (favorite) favorites.erase(found);
    else favorites.push_back(current());
    ctx.host.AppearanceChanged();
  }

  Rect advanced = colors.CutTop(36);
  if (ui.Button(Hash("skin.values"), advanced, L"Hex and RGB values",
                {.variant = ButtonVariant::Ghost, .active = colorValues_,
                 .icon = colorValues_ ? icon::kUp : icon::kDown, .align = Align::Left})) {
    colorValues_ = !colorValues_;
    ui.RequestRepaint();
  }
  if (colorValues_) {
    Rect fields = colors.CutTop(72);
    Rect labels = fields.CutTop(26);
    fields = fields.CutTop(36);
    ui.Text(labels.CutLeft(110), L"Hex", {FontRole::SmallStrong, theme::kTextDim});
    const auto hexId = Hash("skin.hex");
    uint32_t parsed;
    if (!ui.HasFocus(hexId) && (!ParseSkinColor(skinHex_, parsed) || parsed != current()))
      skinHex_ = Fmt(L"#%06X", current());
    bool typed = ui.TextBox(hexId, fields.CutLeft(102), &skinHex_,
        {.placeholder = L"#RRGGBB", .maxLength = 7, .font = FontRole::Mono, .selectAllOnFocus = true});
    fields.CutLeft(8);
    const bool hexOK = ParseSkinColor(skinHex_, parsed);
    if (typed && hexOK) setColor(parsed);
    bool valid = hexOK;
    const float step = fields.w / 3;
    static constexpr const wchar_t* names[]{L"Red", L"Green", L"Blue"};
    for (size_t i = 0; i < 3; ++i) {
      const auto key = Id2("skin.channel", i);
      const auto shift = (2 - i) * 8;
      const auto value = (current() >> shift) & 255u;
      ui.Text(labels.CutLeft(step), names[i], {FontRole::SmallStrong, theme::kTextDim});
      auto& text = channels_[i];
      if (!ui.HasFocus(key)) text = std::to_wstring(value);
      typed = ui.TextBox(key, fields.CutLeft(step).inset(3, 0), &text,
                         {.placeholder = L"0-255", .maxLength = 3, .font = FontRole::Mono, .selectAllOnFocus = true});
      if (text.empty() || text.find_first_not_of(L"0123456789") != std::wstring::npos) { valid = false; continue; }
      uint32_t number = 0;
      for (const auto ch : text) number = number * 10 + (ch - L'0');
      if (number > 255) valid = false;
      else if (typed) setColor((current() & ~(255u << shift)) | (number << shift));
    }
    ui.Text(colors.CutTop(28), !hexOK ? L"Use six hex digits, like #42EBC3." : !valid ?
        L"Enter a number from 0 to 255." : L"Values update as you type.",
        {FontRole::Small, valid ? theme::kTextDim : theme::kWarning});
  }
  auto swatch = [&](Rect cell, Id id, uint32_t rgb, float radius) {
    if (ui.Clicked(id, cell, true)) setColor(rgb);
    const bool over = ui.Hovered(cell);
    if (over) ui.SetTooltip(cell, Fmt(L"#%06X", rgb).c_str());
    ui.FillCircle(cell.cx(), cell.cy(), radius + 1, theme::kBorderStrong);
    ui.FillCircle(cell.cx(), cell.cy(), radius, Rgb(rgb));
    if (current() == rgb || over) {
      const auto edge = over ? theme::kAccentText : theme::kText;
      ui.Ring(cell.cx(), cell.cy(), radius + 3, 1.5f, 0, edge, edge);
    }
  };
  static constexpr uint32_t swatches[] = {0x07080C, 0x343841, 0x8692A7, 0xFFFFFF, 0xFF3D55, 0xFF863D,
      0xFFDA47, 0xB6FF31, 0x42EBC3, 0x36CAFF, 0x3673FA, 0x845AFF, 0xCB6AFF, 0xFF60B4, 0xFFC2D8};
  Rect palette = colors.CutTop(40);
  const float step = palette.w / std::size(swatches);
  for (const auto rgb : swatches) swatch(palette.CutLeft(step), Id2("skin.swatch", rgb), rgb, std::min(10.0f, step / 2 - 3));
  auto row = [&](const wchar_t* label, const std::vector<uint32_t>& values, Id id, const wchar_t* empty) {
    Rect r = colors.CutTop(40);
    ui.Text(r.CutLeft(88), label, {FontRole::BodyStrong});
    if (values.empty()) ui.Text(r, empty, {FontRole::Small, theme::kTextDim});
    const float pitch = r.w / kSkinSwatchCount;
    for (size_t i = 0; i < values.size(); ++i)
      swatch(r.CutLeft(pitch), Id2("skin.chip", id + i), values[i], 11);
  };
  row(L"Favorites", favorites, 0, L"Choose a color and click Favorite.");
  row(L"Recent", settings.recentSkinColors, kSkinSwatchCount, L"Your last six colors appear here.");
  ui.EndScroll();
}

void CalibrationPage::CloseDialog(Context& ui) {
  dialog_ = Dialog::None;
  thumbnails_.clear();
  ui.ClearFocus();
  ui.RequestRepaint();
}

void CalibrationPage::DrawGallery(Context& ui, PageContext& ctx) {
  const auto& settings = ctx.config.settings();
  const int style = settings.controllerNamingStyle;
  const auto& saved = settings.savedControllerSkins[style];
  const auto& skin = settings.controllerSkins[style];
  const bool png = ctx.host.controllerTextures().Get(style).pixels != nullptr;
  Rect inner = ui.Modal(ui.bounds(), 1160, 860, Fmt(L"%ls skins", kControllerNames[style]),
      png ? L"Previews show the design under your PNG. Choosing a skin leaves the PNG in place."
          : L"Choose a skin to use it. Your edits won't change the saved copy.");
  Rect footer = inner.CutBottom(48);
  if (ui.Button(Hash("skin.gallery.close"), footer.CutRight(108).centeredV(36), L"Close") ||
      ui.ConsumeKey(VK_ESCAPE)) {
    CloseDialog(ui);
    return;
  }
  if (ui.Button(Hash("skin.browse"), footer.CutLeft(184).centeredV(36), L"Community skins",
                {.variant = ButtonVariant::Ghost, .icon = icon::kPeople})) {
    CloseDialog(ui);
    ctx.host.BrowseCommunity(true);
    return;
  }
  constexpr size_t count = std::size(kControllerFinishes) + 2;  // Hardware, finishes and the working copy.
  constexpr float gap = 12, rowHeight = 88, titleHeight = 36;
  const float width = inner.w - 16;
  const auto columns = std::clamp(static_cast<size_t>((width + gap) / (144 + gap)), size_t{1}, size_t{6});
  const auto rows = (count + columns - 1) / columns;
  const float tileW = std::floor((width + gap) / columns) - gap;
  const float tileH = std::round((tileW - 20) * .65f) + 40;
  const float gridH = rows * (tileH + gap) - gap;
  const float savedTop = titleHeight + gridH + 16;
  const float height = savedTop + titleHeight + (saved.empty() ? 40 : saved.size() * rowHeight);
  const auto library = Id2("skin.library", style);
  const float scroll = ui.BeginScroll(library, inner, height);
  Rect list{inner.x, inner.y - scroll, width, height};
  thumbnails_.resize(count + saved.size());
  auto draw = [&](size_t index, Rect box, const ControllerSkin& item) {
    if (box.intersect(inner).empty()) return;
    thumbnails_[index].Draw(ui.rt_, ui.renderer_->dwrite(), box.d2d(), style, item.Colors(style), {}, {},
                            0, 0, SkinMotion{item.effect});
  };
  bool used = false;
  ui.SectionHeading(list.CutTop(titleHeight), L"Built-in skins and custom colors");
  Rect presets = list.CutTop(gridH);
  auto item = skin;
  for (size_t i = 0; i < count; ++i) {
    Rect tile{presets.x + (i % columns) * (tileW + gap), presets.y + (i / columns) * (tileH + gap), tileW, tileH};
    item.preset = i == count - 1 ? -1 : static_cast<int>(i);
    auto* name = i == count - 1 ? L"Custom" : i == 0 ? L"Factory" : kControllerFinishes[i - 1].name;
    const bool active = item.preset == skin.preset;
    if (ui.Card(Id2("skin.preset", i), tile, true, active)) {
      ApplySkin(ctx, item);
      used = true;
    }
    Rect label = tile.CutBottom(30).withH(24);
    ui.Text(label, name, {FontRole::BodyStrong, active ? theme::kAccentText : theme::kText, Align::Center});
    if (active) ui.Icon(label.rightAligned(30), icon::kCheck, theme::kAccentText, FontRole::IconSmall);
    draw(i, tile.insetLTRB(10, 10, 10, 0), item);
  }

  list.CutTop(16);
  Rect title = list.CutTop(titleHeight);
  ui.Text(title.CutRight(148), Fmt(L"%zu of %zu saved", saved.size(), kMaxControllerSkins),
          {FontRole::Small, theme::kTextDim, Align::Right});
  ui.SectionHeading(title, L"Saved skins");
  if (saved.empty()) {
    ui.Text(list, L"Use Save as in Appearance to keep a named copy of your skin.",
            {FontRole::Body, theme::kTextDim});
  }
  for (size_t i = 0; i < saved.size(); ++i) {
    Rect row = list.CutTop(rowHeight);
    ui.HLine(row.x, row.right(), row.bottom() - 1);
    const auto& entry = saved[i];
    Rect buttons = row.CutRight(306).centeredV(34);
    auto action = [&](const char* key, float buttonW, const wchar_t* label, Dialog dialog, bool enabled = true) {
      if (ui.Button(Id2(key, i), buttons.CutLeft(buttonW), label,
                    {.variant = dialog == Dialog::Remove ? ButtonVariant::Danger : ButtonVariant::Ghost,
                     .enabled = enabled, .tooltip = enabled ? nullptr : L"Remove a saved skin before adding another."})) {
        savedIndex_ = i;
        skinName_ = dialog == Dialog::Duplicate ? L"" : entry.name;
        dialog_ = dialog;
        ui.ClearFocus();
        ui.RequestRepaint();
      }
    };
    action("skin.rename", 92, L"Rename", Dialog::Rename);
    action("skin.duplicate", 100, L"Duplicate", Dialog::Duplicate, saved.size() < kMaxControllerSkins);
    buttons.CutLeft(22);
    action("skin.delete", 92, L"Delete", Dialog::Remove);
    row.CutRight(14);
    const bool active = entry.skin == skin;
    if (ui.Button(Id2("skin.saved", i), row.inset(0, 4), L"",
                  {.variant = ButtonVariant::Ghost, .active = active, .tooltip = entry.name.c_str()})) {
      ApplySkin(ctx, entry.skin);
      used = true;
    }
    draw(count + i, row.CutLeft(116).inset(6, 10), entry.skin);
    row.CutLeft(8);
    row.CutRight(8);
    ui.Text(row.CutRight(74), active ? L"Matches" : L"Use skin",
            {FontRole::SmallStrong, active ? theme::kAccentText : theme::kTextDim, Align::Center});
    ui.Text(row, entry.name, {FontRole::BodyStrong});
  }
  ui.EndScroll();
  if (!saved.empty() && height > inner.h) {
    const bool atSaved = scroll >= std::min(savedTop, height - inner.h) - 1;
    if (ui.Button(Hash("skin.gallery.jump"), footer.CutLeft(160).centeredV(36),
                  atSaved ? L"Back to top" : L"Saved skins",
                  {.variant = ButtonVariant::Ghost, .icon = atSaved ? icon::kUp : icon::kDown}))
      ui.ScrollTo(library, atSaved ? 0 : savedTop);
  }
  if (used) CloseDialog(ui);
}

void CalibrationPage::DrawSkinDialog(Context& ui, PageContext& ctx) {
  if (dialog_ == Dialog::Gallery) {
    DrawGallery(ui, ctx);
    return;
  }
  auto& settings = ctx.config.settings();
  const int style = settings.controllerNamingStyle;
  auto& saved = settings.savedControllerSkins[style];
  if (dialog_ == Dialog::Artwork || dialog_ == Dialog::RemoveArtwork) {
    auto& files = ctx.host.controllerTextures();
    const auto& image = files.Get(style);
    const bool confirm = dialog_ == Dialog::RemoveArtwork;
    const bool installed = image.pixels || image.unreadable;
    Rect inner = ui.Modal(ui.bounds(), 560, 304,
        confirm ? L"Remove PNG artwork?" : L"PNG artwork", kControllerNames[style]);
    Rect footer = inner.CutBottom(36);
    if (ui.Button(Hash("skin.art.close"), footer.CutRight(98), confirm ? L"Cancel" : L"Close") ||
        ui.ConsumeKey(VK_ESCAPE)) {
      CloseDialog(ui);
      return;
    }
    if (confirm) {
      ui.Text(inner, L"Bindly will remove the local copy and show your shell colors and design again. "
                     L"Your original PNG and saved skins won't change.",
              {FontRole::Body, theme::kTextDim, Align::Left, true, true});
      if (ui.Button(Hash("skin.art.confirm"), footer.CutLeft(136), L"Remove PNG",
                    {.variant = ButtonVariant::Danger, .enabled = !files.busy() && installed})) {
        files.Remove(style);
        CloseDialog(ui);
      }
      return;
    }
    ui.Text(inner.CutTop(26), files.busy() ? L"Loading artwork…" : image.unreadable ? L"Can't read this PNG. Replace or remove it." :
            image.pixels ? L"Using a local PNG on the shell." : L"No PNG installed.",
            {FontRole::BodyStrong, image.unreadable ? theme::kWarning : theme::kText});
    ui.Text(inner.CutTop(64), L"This PNG replaces the print on every skin for this model. "
            L"You can still change the material, controls and effects. Saved skins don't include the PNG.",
            {FontRole::Body, theme::kTextDim, Align::Left, true, true});
    ui.Text(inner, L"Use a wide PNG up to 2048 × 2048 pixels and 4 MiB. Bindly centers it and crops the edges to fit.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
    if (ui.Button(Hash("skin.art.import"), footer.CutLeft(144), installed ? L"Replace PNG" : L"Import PNG",
                  {.variant = ButtonVariant::Primary, .enabled = !files.busy(), .icon = icon::kImport})) {
      std::wstring path;
      if (ctx.host.PickFile(false, L"Choose controller artwork", L"", &path, FileKind::SkinPng))
        files.Import(style, std::move(path));
    }
    footer.CutLeft(10);
    if (ui.Button(Hash("skin.art.remove"), footer.CutLeft(132), L"Remove PNG",
                  {.enabled = !files.busy() && installed})) {
      dialog_ = Dialog::RemoveArtwork;
      ui.RequestRepaint();
    }
    return;
  }

  const bool creating = dialog_ == Dialog::Save;
  const bool removing = dialog_ == Dialog::Remove;
  const bool renaming = dialog_ == Dialog::Rename;
  auto back = [&] {
    if (creating) CloseDialog(ui);
    else {
      dialog_ = Dialog::Gallery;
      ui.ClearFocus();
      ui.RequestRepaint();
    }
  };
  Rect inner = ui.Modal(ui.bounds(), 520, 258, creating ? L"Save a skin" :
      removing ? L"Delete this skin?" : renaming ? L"Rename skin" : L"Duplicate skin",
      kControllerNames[style]);
  Rect footer = inner.CutBottom(36);
  if (ui.Button(Hash("skin.name.cancel"), footer.CutLeft(100), L"Cancel") || ui.ConsumeKey(VK_ESCAPE)) {
    back();
    return;
  }
  if (removing) {
    ui.Text(inner, L"Delete \"" + saved[savedIndex_].name + L"\" from your saved skins? "
            L"The colors you're using now won't change.",
            {FontRole::Body, theme::kTextDim, Align::Left, true, true});
    if (ui.Button(Hash("skin.name.delete"), footer.CutRight(136), L"Delete skin", {.variant = ButtonVariant::Danger})) {
      saved.erase(saved.begin() + savedIndex_);
      ctx.host.AppearanceChanged();
      back();
    }
    return;
  }
  ui.TextBox(Hash("skin.name"), inner.CutTop(38), &skinName_,
             {.placeholder = L"Skin name", .maxLength = kMaxSkinName, .selectAllOnFocus = true});
  const auto name = Trim(SanitizeMessage(skinName_));
  bool taken = false;
  for (size_t i = 0; i < saved.size(); ++i) {
    if ((!renaming || savedIndex_ != i) && IEquals(name, saved[i].name)) { taken = true; break; }
  }
  ui.Text(inner, taken ? L"That name is already in use. Enter a different name." :
      renaming ? L"Use a different name for each skin." : L"Saves colors, material, design and effects. PNG artwork stays separate.",
      {FontRole::Small, taken ? theme::kWarning : theme::kTextDim, Align::Left, true, true});
  if (ui.Button(Hash("skin.name.accept"), footer.CutRight(130), creating ? L"Save skin" : renaming ? L"Rename" : L"Duplicate",
                {.variant = ButtonVariant::Primary, .enabled = !name.empty() && !taken})) {
    if (renaming) saved[savedIndex_].name = name;
    else {
      const auto copy = creating ? Custom(settings.controllerSkins[style], style) : saved[savedIndex_].skin;
      saved.push_back({name, copy});
      if (!creating) ui.ScrollTo(Id2("skin.library", style), std::numeric_limits<float>::max());
    }
    ctx.host.AppearanceChanged();
    if (creating) ctx.host.Toast(L"Skin saved.", ToastKind::Success);
    back();
  }
}

void CalibrationPage::OnLeave() {
  calibrator_.Cancel();
  applied_ = false;
  dialog_ = Dialog::None;
  expanded_ = false;
  thumbnails_.clear();
  for (auto& h : history_) h.dragging = false;
}

void CalibrationPage::OpenTab(ControllerTab tab) {
  if (tab_ != tab) OnLeave();
  tab_ = tab;
}

bool CalibrationPage::DrawTabs(Context& ui, Rect& area, PageContext& ctx, bool mapping) {
  static const std::vector<std::wstring> tabs{L"Appearance", L"Overlay", L"Buttons", L"Calibration", L"Diagnostics"};
  static const std::vector<std::wstring> shortNames{L"Xbox", L"PS5", L"PS4"};
  static const std::vector<std::wstring> fullNames(std::begin(kControllerNames), std::end(kControllerNames));
  Rect row = area.CutTop(38);
  area.CutTop(16);
  const bool compact = row.w < 940;
  Rect style = row.CutRight(compact ? 228 : 408);
  row.CutRight(16);
  int current = static_cast<int>(mapping ? ControllerTab::Buttons : tab_);
  if (ui.Segmented(Hash("controller.tabs"), row.withW(std::min(680.0f, row.w)), &current, tabs)) {
    const auto tab = static_cast<ControllerTab>(current);
    ui.ClearFocus();
    if (tab == ControllerTab::Buttons) {
      ctx.host.NavigateTo(PageId::Mapping);
      return false;
    }
    OpenTab(tab);
    if (mapping) {
      ctx.host.NavigateTo(PageId::Calibration);
      return false;
    }
  }
  if (ui.Segmented(Hash("controller.style"), style, &ctx.config.settings().controllerNamingStyle,
                   compact ? shortNames : fullNames)) {
    ui.ClearFocus();
    ui.ScrollTo(Hash("skin.inspector"), 0);
    ctx.host.AppearanceChanged();
  }
  if (compact && ui.Hovered(style)) {
    const float width = style.w / kControllerModelCount;
    for (const auto* name : kControllerNames) {
      Rect segment = style.CutLeft(width);
      if (ui.Hovered(segment)) ui.SetTooltip(segment, name);
    }
  }
  return true;
}

void CalibrationPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  if (expanded_) {
    DrawPreview(ui, area, ctx);
    return;
  }
  const bool modal = modalOpen();
  if (modal) ui.BeginInert();
  if (DrawTabs(ui, area, ctx, false)) {
    switch (tab_) {
      case ControllerTab::Appearance: DrawSkins(ui, area, ctx); break;
      case ControllerTab::Overlay: DrawOverlay(ui, area, ctx); break;
      case ControllerTab::Buttons: ctx.host.NavigateTo(PageId::Mapping); break;
      case ControllerTab::Calibration: DrawCalibration(ui, area, ctx, ctx.hotkeys.GamepadDiagnostics()); break;
      case ControllerTab::Diagnostics: DrawDiagnostics(ui, area, ctx, ctx.hotkeys.GamepadDiagnostics()); break;
    }
  }
  if (modal) {
    ui.EndInert();
    ui.Defer([this, &ui, ctx]() mutable { DrawSkinDialog(ui, ctx); });
  }
}

}  // namespace chatter::ui
