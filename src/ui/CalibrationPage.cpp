#include "ui/Pages.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "config/Serialize.h"
#include "core/StringUtil.h"
#include "input/KeyNames.h"
#include "input/RadialSelection.h"
#include "ui/RadialPresentation.h"

namespace chatter::ui {

namespace {

// Card geometry. Every card height is fixed so the scroll extent can be computed before
// the layout runs, exactly like the other pages.
constexpr float kCardPad = 14.0f;
constexpr float kSectionH = 34.0f;
constexpr float kCardGap = 14.0f;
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

}  // namespace

void CalibrationPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32.0f), L"Controller", {FontRole::Title});
  ui.Text(area.CutTop(26.0f),
          L"Live stick, button and radial diagnostics, plus optional deadzone calibration.",
          {FontRole::Body, theme::kTextDim});
  area.CutTop(10.0f);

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

  float contentHeight = kSectionH + deviceCardH + kCardGap;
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
    ui.SectionLabel({area.x, y, w, 30.0f}, title);
    y += kSectionH;
  };

  // ---------------------------------------------------------------- device ----
  section(L"DETECTED CONTROLLER");
  Rect deviceCard{area.x, y, w, deviceCardH};
  y += deviceCardH + kCardGap;
  ui.Card(Hash("calib.device"), deviceCard, false);
  Rect di = deviceCard.inset(kCardPad);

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
    ui.Text(di.CutTop(18.0f), L"OTHER CONNECTED DEVICES", {FontRole::Caption, theme::kTextMuted});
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
    ui.Card(Hash("calib.empty"), emptyCard, false);
    Rect ei = emptyCard.inset(kCardPad);
    ui.Text(ei.CutTop(26.0f), L"No live values to show", {FontRole::Heading, theme::kWarning});
    ui.Text(ei.CutTop(58.0f),
            L"Stick positions, processed radial selection and button state appear here as soon "
            L"as a controller is detected. Connect a pad over USB or Bluetooth and press any "
            L"button to wake it.",
            {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
  } else {
    // ------------------------------------------------------------- sticks ----
    section(L"LIVE STICKS");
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
    drawStick(leftCol, L"LEFT STICK", diag.leftX, diag.leftY, useLeft);
    drawStick(si, L"RIGHT STICK", diag.rightX, diag.rightY, !useLeft);

    // ---------------------------------------------------------- processed ----
    section(L"PROCESSED SELECTION");
    Rect processedCard{area.x, y, w, kProcessedCardH};
    y += kProcessedCardH + kCardGap;
    ui.Card(Hash("calib.processed"), processedCard, false);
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
    ui.Text(pi.CutTop(18.0f), L"RADIAL ACTION THAT WOULD OCCUR",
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
    section(L"BUTTONS & TRIGGERS");
    Rect inputCard{area.x, y, w, kInputCardH};
    y += kInputCardH + kCardGap;
    ui.Card(Hash("calib.input"), inputCard, false);
    Rect ii = inputCard.inset(kCardPad);

    const std::wstring pressed = GamepadButtonDisplay(diag.buttons, settings.controllerNamingStyle);
    ui.Text(ii.CutTop(18.0f), L"PRESSED", {FontRole::Caption, theme::kTextMuted});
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
  section(L"DEADZONE CALIBRATION");
  Rect calibCard{area.x, y, w, calibCardH};
  y += calibCardH + kCardGap;
  ui.Card(Hash("calib.workflow"), calibCard, false);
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
  section(L"ACTIONS");
  Rect actionsCard{area.x, y, w, kActionsCardH};
  y += kActionsCardH + 24.0f;
  ui.Card(Hash("calib.actions"), actionsCard, false);
  Rect ai = actionsCard.inset(kCardPad);
  ui.Text(ai.CutTop(20.0f),
          L"Check the overlay and haptics without launching the game.",
          {FontRole::Small, theme::kTextDim});
  ai.CutTop(8.0f);

  Rect actionRow = ai.CutTop(34.0f);
  if (ui.Button(Hash("calib.preview"), actionRow.CutLeft(186.0f), L"Preview radial menu",
                {.icon = icon::kPlay})) {
    ctx.host.PreviewRadialMenu();
  }
  actionRow.CutLeft(10.0f);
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
