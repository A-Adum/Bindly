#include "ui/Pages.h"

#include <algorithm>
#include <vector>
#include <shellapi.h>

#include "app/App.h"
#include "config/Serialize.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "game/Playlists.h"
#include "input/GamepadDefs.h"
#include "input/KeyNames.h"
#include "input/RadialControls.h"
#include "net/UpdateChecker.h"
#include "net/UsageAnalytics.h"

namespace chatter::ui {

namespace {

std::wstring BuildDiagnosticsReport(PageContext& ctx) {
  std::wstring r;
  r += L"=========================================\n";
  r += L" Bindly Diagnostic Report\n";
  r += L"=========================================\n\n";

  // System & App
  r += L"[Application]\n";
  r += L"Version: " BINDLY_VERSION_STRING L"\n";
  r += L"Repository: ";
  r += net::UpdateChecker::RepositoryUrl();
  r += L"\n";
  r += L"Architecture: x64\n";
  r += L"Config Schema: Version " + std::to_wstring(ctx.config.config().version) + L"\n\n";

  // Game Detection
  const auto game = ctx.game.Snapshot();
  r += L"[Game Detection]\n";
  r += L"Process Name: " + ctx.config.settings().processName + L"\n";
  r += L"Running: " + std::wstring(game.running ? L"Yes" : L"No") + L"\n";
  r += L"Foreground (Focused): " + std::wstring(game.foreground ? L"Yes" : L"No") + L"\n";
  if (game.running) {
    r += L"Process ID: " + std::to_wstring(game.pid) + L"\n";
    r += L"Window Title: " + game.title + L"\n";
  }
  r += L"\n";

  const auto live = ctx.opponents.Snapshot();
  r += L"[Live Opponent API]\n";
  r += L"Stats API Connected: " + std::wstring(live.statsConnected ? L"Yes" : L"No") + L"\n";
  r += L"Local Team Detected: " + std::wstring(live.localTeamKnown ? L"Yes" : L"No") + L"\n";
  r += L"Playlist: " + game::PlaylistName(live.playlistId) + L" (" + std::to_wstring(live.playlistId) + L")\n";
  r += L"Opponent Count: " + std::to_wstring(live.opponents.size()) + L"\n";
  r += L"Rank Provider: " + (live.rankLookupConfigured ? live.rankSource : std::wstring(L"disabled")) + L"\n";
  r += L"Rank Status: " + live.rankStatus + L"\n";
  r += L"Live Status: " + live.status + L"\n\n";

  // Profiles & Binds
  r += L"[Profiles & Bindings]\n";
  const auto* active = ctx.config.activeProfile();
  r += L"Active Profile: " + (active ? active->name : L"None") + L"\n";
  r += L"Total Profiles: " + std::to_wstring(ctx.config.config().profiles.size()) + L"\n";
  r += L"Active Profile Slots: " + std::to_wstring(active ? ProfileSlotCount(*active) : 0) + L"\n";
  r += L"Active Profile Wheels: " + std::to_wstring(active ? active->wheels.size() : 0) + L"\n";
  r += L"Registered Hotkeys: " + std::to_wstring(ctx.hotkeys.status().size()) + L"\n";
  r += L"Binding Conflicts: " + std::to_wstring(ctx.hotkeys.failureCount()) + L"\n";
  r += L"\n";

  // Controller
  r += L"[Controller]\n";
  int padCount = ctx.hotkeys.ConnectedGamepadCount();
  r += L"Connected Controllers: " + std::to_wstring(padCount) + L"\n";
  if (padCount > 0) {
    r += L"Model: " + ctx.hotkeys.ConnectedGamepadName() + L"\n";
  }
  r += L"Naming Style: " + std::wstring(ctx.config.settings().controllerNamingStyle == 1 ? L"PlayStation" : L"Xbox") + L"\n";
  r += L"\n";

  // Timing
  const auto& s = ctx.config.settings();
  r += L"[Timing Configuration]\n";
  const wchar_t* presetName = s.timingPreset == TimingPreset::Fast ? L"Fast" :
                              s.timingPreset == TimingPreset::Balanced ? L"Balanced" :
                              s.timingPreset == TimingPreset::Compatibility ? L"Compatibility" : L"Custom";
  r += L"Preset: " + std::wstring(presetName) + L"\n";
  r += L"Character Delay: " + std::to_wstring(s.charDelayMs) + L" ms\n";
  r += L"Randomize Typing: " + std::wstring(s.randomizeTyping ? L"Enabled" : L"Disabled") + L"\n";
  r += L"Jitter Variation: " + std::to_wstring(s.charJitterPercent) + L" %\n";
  r += L"Chat Open Delay: " + std::to_wstring(s.chatOpenDelayMs) + L" ms\n";
  r += L"Pre-Send Delay: " + std::to_wstring(s.sendDelayMs) + L" ms\n";
  r += L"Adaptive Typing: " + std::wstring(s.adaptiveTyping ? L"Enabled" : L"Disabled") + L"\n";
  r += L"Focus Stability: " + std::to_wstring(s.focusStabilityMs) + L" ms\n";
  r += L"Retry Rejected Keystroke: " + std::wstring(s.retryFailedKeystroke ? L"Enabled" : L"Disabled") + L"\n";
  r += L"Global Cooldown: " + std::to_wstring(s.globalCooldownMs) + L" ms\n";
  r += L"Per-Message Cooldown: " + std::to_wstring(s.perMessageCooldownMs) + L" ms\n";
  r += L"\n";

  // Radial menu (resolved through the active profile's overrides)
  const RadialTuning tuning = ResolveRadialTuning(s, active);
  r += L"[Radial Menu]\n";
  r += L"Selection Deadzone (enter): " + std::to_wstring(tuning.enterDeadzone) + L"\n";
  r += L"Release Deadzone (exit): " + std::to_wstring(tuning.exitDeadzone) + L"\n";
  r += L"Sector Hysteresis: " + std::to_wstring(tuning.hysteresisDeg) + L" deg\n";
  r += L"Sector Snap Assist: " + std::to_wstring(tuning.snapDeg) + L" deg\n";
  r += L"Selection Stick: " + std::wstring(RadialStickName(tuning.stick)) + L"\n";
  r += L"Variant Mode: " + std::wstring(VariantModeName(s.variantMode)) + L"\n";
  r += L"Next Wheel Buttons: " +
       (s.radialNextWheelButtons != 0 ? GamepadButtonStorage(s.radialNextWheelButtons)
                                      : std::wstring(L"None")) + L"\n";
  r += L"Previous Wheel Buttons: " +
       (s.radialPrevWheelButtons != 0 ? GamepadButtonStorage(s.radialPrevWheelButtons)
                                      : std::wstring(L"None")) + L"\n";
  r += L"Confirm Buttons: " +
       (s.radialConfirmButtons != 0 ? GamepadButtonStorage(s.radialConfirmButtons)
                                    : std::wstring(L"None")) + L"\n";
  r += L"Rumble: " + std::wstring(s.rumbleEnabled ? L"Enabled" : L"Disabled") +
       L" (" + std::to_wstring(s.rumbleStrengthPercent) + L" %)\n";
  RadialControlSet diagControls{};
  diagControls.activationIsGamepad = s.radialHotkey.isGamepad();
  diagControls.activation = s.radialHotkey.gamepadButtons;
  diagControls.nextWheel = s.radialNextWheelButtons;
  diagControls.prevWheel = s.radialPrevWheelButtons;
  diagControls.confirm = s.radialConfirmButtons;
  diagControls.multiplePages = active != nullptr && active->wheels.size() > 1;
  const wchar_t* diagIssue = RadialControlIssueText(ValidateRadialControls(diagControls));
  if (diagIssue[0] != L'\0') r += L"Control Warning: " + std::wstring(diagIssue) + L"\n";
  r += L"\n";

  // Session Stats
  r += L"[Session Statistics]\n";
  r += L"Messages Sent: " + std::to_wstring(ctx.chat.sentCount()) + L"\n";
  r += L"Messages Aborted: " + std::to_wstring(ctx.chat.abortedCount()) + L"\n";
  r += L"Test Mode Messages: " + std::to_wstring(ctx.chat.testSentCount()) + L"\n";
  r += L"\n";

  // File Paths
  r += L"[Files]\n";
  r += L"Config File: " + ConfigPath() + L"\n";
  r += L"Log File: " + LogPath() + L"\n";
  r += L"=========================================\n";
  return r;
}

}  // namespace

void DrawHotkeyControl(Context& ui, Rect control, PageContext& ctx, Id id, Hotkey& key) {
  if (control.empty()) return;
  const auto& s = ctx.config.settings();
  const bool chat = &key == &s.allChatKey || &key == &s.teamChatKey || &key == &s.partyChatKey;
  auto apply = [&key, &host = ctx.host, chat](bool captured, Hotkey value) {
    if (!captured || value == key) return;
    if (chat && (value.isGamepad() || IsMouseVk(value.vk))) {
      host.Toast(L"Choose the keyboard key that opens this chat in Rocket League.", ToastKind::Warning);
      return;
    }
    if (auto error = ValidateHotkey(value); !error.empty()) {
      host.Toast(error, ToastKind::Warning);
      return;
    }
    key = value;
    host.ConfigChanged(true);
  };
  if (!chat) {
    if (ui.IconButton(Id2("bind.editor", id), control.CutRight(40), icon::kGame,
                      {.tooltip = L"Choose buttons on a controller diagram"}))
      ctx.host.BeginControllerEditor(apply, key);
    control.CutRight(6);
  }
  if (ui.Button(Id2("bind.record", id), control.CutRight(86), L"Set bind"))
    ctx.host.BeginBindCapture(apply);
  control.CutRight(8);
  ui.Text(control, HotkeyDisplay(key, s.controllerNamingStyle), {FontRole::Small, theme::kTextDim});
}

void DrawWheelControl(Context& ui, Rect control, PageContext& ctx, Id id, uint32_t& buttons) {
  if (control.empty()) return;
  auto apply = [&buttons, &host = ctx.host](bool captured, Hotkey value) {
    if (!captured) return;
    if (!value.isGamepad()) {
      host.Toast(L"Wheel controls require a controller button.", ToastKind::Warning);
      return;
    }
    buttons = value.gamepadButtons;
    host.ConfigChanged(true);
  };
  if (ui.Button(Id2("wheel.clear", id), control.CutRight(54), L"Clear", {.enabled = buttons != 0})) {
    buttons = 0;
    ctx.host.ConfigChanged(true);
  }
  control.CutRight(6);
  if (ui.IconButton(Id2("wheel.editor", id), control.CutRight(40), icon::kGame,
                    {.tooltip = L"Choose buttons on a controller diagram. Each button works separately."}))
    ctx.host.BeginControllerEditor(apply, {InputDevice::Gamepad, 0, 0, buttons});
  control.CutRight(6);
  if (ui.Button(Id2("wheel.record", id), control.CutRight(54), L"Set"))
    ctx.host.BeginBindCapture(apply);
  control.CutRight(8);
  ui.Text(control, buttons ? GamepadButtonDisplay(buttons, ctx.config.settings().controllerNamingStyle)
                           : L"Unbound", {FontRole::Small, theme::kTextDim});
}

void SettingsPage::DrawSearch(Context& ui, Rect bar) {
  Rect clear = bar.CutRight(48);
  bar.CutRight(5);
  bool changed = ui.TextBox(Hash("settings.search"), bar, &query_,
                            {.placeholder = L"Find a setting", .maxLength = 80, .font = FontRole::Small});
  if (ui.Button(Hash("settings.clear"), clear, L"Clear", {.enabled = !query_.empty()})) {
    query_.clear();
    changed = true;
  }
  if (changed) ui.ScrollTo(Hash("settings.scroll"), 0);
}

void SettingsPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const bool modal = confirmReset_;
  if (modal) ui.BeginInert();

  Rect area = body.inset(theme::kPagePadding);
  area.w = std::min(area.w, 940.0f);
  auto& settings = ctx.config.settings();
  const Profile* activeProfile = ctx.config.activeProfile();

  // Validation of the radial control set drives an inline warning card, so its presence
  // has to be known before the scroll extent is committed.
  RadialControlSet radialControls{};
  radialControls.activationIsGamepad = settings.radialHotkey.isGamepad();
  radialControls.activation = settings.radialHotkey.gamepadButtons;
  radialControls.nextWheel = settings.radialNextWheelButtons;
  radialControls.prevWheel = settings.radialPrevWheelButtons;
  radialControls.confirm = settings.radialConfirmButtons;
  radialControls.multiplePages = activeProfile != nullptr && activeProfile->wheels.size() > 1;
  const RadialControlIssue radialIssue = ValidateRadialControls(radialControls);

  const std::wstring query = ToLower(Trim(query_));
  auto matches = [&](std::wstring_view value) {
    return query.empty() || ToLower(std::wstring(value)).find(query) != std::wstring::npos;
  };
  const float offset = ui.BeginScroll(Hash("settings.scroll"), area, contentHeight_);
  const float start = area.y - offset;
  float y = start;
  std::wstring_view heading;
  bool matchGroup = false, pending = false;
  auto section = [&](std::wstring_view title) {
    heading = title;
    matchGroup = matches(title);
    pending = true;
  };
  // Delay the heading until the first match. Hidden controls get an empty rectangle.
  auto row = [&](std::wstring_view title, std::wstring_view description, float width = 180) {
    if (!matchGroup && !matches(title) && !matches(description)) return Rect{};
    if (pending) {
      if (y != start) y += 16;
      ui.SectionHeading({area.x, y, area.w - 10, 26}, heading);
      y += 26;
      pending = false;
    }
    Rect line{area.x, y, area.w - 10, theme::kRowHeight};
    y += line.h;
    return ui.FieldRow(line, title, description, width);
  };

  auto toggle = [&](const char* id, const wchar_t* title, const wchar_t* description, bool& value, bool rebind = false) {
    if (ui.Toggle(Hash(id), row(title, description, 44), &value)) ctx.host.ConfigChanged(rebind);
  };

  auto number = [&](const char* id, const wchar_t* title, const wchar_t* description, int& value, int low, int high, int step, const wchar_t* suffix) {
    if (ui.Stepper(Hash(id), row(title, description), &value, low, high, step, suffix)) {
      ClampSettings(settings);
      ctx.host.ConfigChanged(false);
    }
  };

  auto bind = [&](int kind, const wchar_t* title, const wchar_t* description, Hotkey& key) {
    DrawHotkeyControl(ui, row(title, description, 260), ctx, kind, key);
  };
  auto padSetRow = [&](int slot, const wchar_t* title, const wchar_t* description, uint32_t& mask) {
    DrawWheelControl(ui, row(title, description, 300), ctx, slot, mask);
  };

  section(L"Appearance");
  Rect swatches = row(L"Accent color", theme::PaletteName(settings.appTheme), 180);
  if (!swatches.empty()) {
    for (int i = 0; i < kAppThemeCount; ++i) {
      const auto accent = static_cast<AppTheme>(i);
      Rect chip = swatches.CutLeft(30);
      if (ui.Button(Id2("settings.theme", i), chip, L"",
                    {.variant = ButtonVariant::Ghost, .tooltip = theme::PaletteName(accent)})) {
        settings.appTheme = accent;
        theme::ApplyTheme(accent);
        ctx.host.ConfigChanged(false);
      }
      ui.FillCircle(chip.cx(), chip.cy(), 8, Rgb(theme::PaletteFor(accent).accent));
      if (accent == settings.appTheme)
        ui.Ring(chip.cx(), chip.cy(), 11, 1.5f, 0, theme::kText, theme::kText);
    }
  }

  section(L"Safety & activation");
  bool foreground = true;
  ui.Toggle(Hash("settings.foreground"), row(L"Only send while Rocket League is active",
                                            L"Always on. Switching windows stops typing immediately.", 44), &foreground, false);
  bind(4, L"Emergency cancel", L"Abort typing and discard queued messages. Escape cancels bind capture.", settings.cancelHotkey);
  number("settings.global", L"Global cooldown", L"Minimum spacing between any quick-chat activation.", settings.globalCooldownMs, 250, 60000, 50, L" ms");
  number("settings.permessage", L"Per-message cooldown", L"Additional cooldown against repeating the same slot.", settings.perMessageCooldownMs, 500, 300000, 100, L" ms");
  toggle("settings.queue", L"Queue messages while busy", L"Off is recommended: a busy sender rejects new triggers.", settings.queueMessages);
  number("settings.queue.length", L"Maximum queue length", L"Maximum allowed queued triggers when queuing is enabled.", settings.maxQueueLength, 1, 20, 1, L"");
  number("settings.length", L"Maximum message length", L"Maximum message length in characters. Longer messages are rejected.", settings.maxMessageLength, 1, 500, 10, L" chars");

  section(L"Live stats & privacy");
  toggle("settings.compareOwnMmr", L"Compare my MMR",
         L"Sends your player ID to the configured rank provider (default: mmr.kmdw.dev) for MMR gaps. Off by default.",
         settings.compareOwnMmr);

  section(L"Profile switching");
  bind(5, L"Next profile", L"Quickly cycle to the next profile during a match (Default: Back + RB).", settings.nextProfileHotkey);
  bind(6, L"Previous profile", L"Quickly cycle to the previous profile (Default: Back + LB).", settings.prevProfileHotkey);

  section(L"Controller support");
  int padCount = ctx.hotkeys.ConnectedGamepadCount();
  std::wstring padName = ctx.hotkeys.ConnectedGamepadName();
  std::wstring padStatus = padCount > 0 ? (!padName.empty() ? padName : L"1 Controller Connected")
                                        : L"No gamepads detected (SDL2 detects Xbox/PS5/PS4/Switch on plug-in)";
  Rect padRow = row(L"Controller status", padStatus.c_str(), 110);
  ui.Badge(padRow, padCount > 0 ? L"Connected" : L"Standby",
           padCount > 0 ? theme::kSuccess : theme::kSurface,
           padCount > 0 ? theme::kTextOnAccent : theme::kTextDim);

  auto controllers = ctx.hotkeys.ConnectedControllers();
  std::vector<std::wstring> ctrlOptions = { L"Auto" };
  int selectedCtrlIdx = 0;
  for (size_t i = 0; i < controllers.size(); ++i) {
    ctrlOptions.push_back(controllers[i].name);
    if (!settings.preferredController.empty() &&
        settings.preferredController != L"auto" &&
        settings.preferredController == controllers[i].name) {
      selectedCtrlIdx = static_cast<int>(i + 1);
    }
  }
  if (ui.Dropdown(Hash("settings.pad.active"), row(L"Active controller", L"Chooses which controller Bindly accepts inputs from."), &selectedCtrlIdx, ctrlOptions)) {
    if (selectedCtrlIdx == 0) {
      settings.preferredController = L"auto";
    } else if (static_cast<size_t>(selectedCtrlIdx - 1) < controllers.size()) {
      settings.preferredController = controllers[selectedCtrlIdx - 1].name;
    }
    ctx.hotkeys.SetPreferredController(settings.preferredController);
    ctx.host.ConfigChanged(false);
  }
  int styleIdx = settings.controllerNamingStyle;
  static const std::vector<std::wstring> namingOptions{L"Xbox", L"PlayStation"};
  if (ui.Dropdown(Hash("settings.pad.naming"), row(L"Button naming style", L"Sets the controller layout, labels and live overlay."), &styleIdx, namingOptions)) {
    settings.controllerNamingStyle = styleIdx;
    ctx.host.ConfigChanged(false);
  }

  Rect overlay = row(L"Controller overlay", L"Customize skins, colors, size and placement over Rocket League.", 160);
  if (ui.Button(Hash("settings.overlay"), overlay, L"Overlay settings")) {
    ui.ScrollTo(Hash("calibration.scroll"), 0);
    ctx.host.NavigateTo(PageId::Calibration);
  }

  Rect editorLaunchRow = row(L"Radial binding", L"Choose the controller buttons that open the wheel.", 160);
  if (ui.Button(Hash("settings.launch.editor"), editorLaunchRow, L"Open editor", {.variant = ButtonVariant::Secondary})) {
    ctx.host.EditRadialBinding(settings);
  }

  Rect calibrationRow = row(L"Controller test & calibration",
                            L"Live stick and button readout plus a guided deadzone measurement for the radial menu.", 180);
  if (ui.Button(Hash("settings.launch.calibration"), calibrationRow,
                L"Open calibration", {.variant = ButtonVariant::Secondary})) {
    ctx.host.NavigateTo(PageId::Calibration);
  }

  section(L"Radial quick chat menu");
  toggle("settings.radial.enable", L"Enable radial menu overlay", L"Topmost circular selector displayed while holding activation chord.", settings.enableRadialMenu, true);
  bind(7, L"Radial activation chord", L"Hold to open, tilt to select and release to send.", settings.radialHotkey);
  number("settings.radial.scale", L"Radial menu scale", L"Adjust the overall size of the radial selector on screen (default: 100%).", settings.radialScalePercent, 60, 200, 5, L" %");

  int posMode = settings.radialPositionMode;
  static const std::vector<std::wstring> posModes{
    L"Center",
    L"Top center",
    L"Bottom center",
    L"Left Screen Edge",
    L"Right Screen Edge",
    L"Custom X / Y Offsets"
  };
  if (ui.Dropdown(Hash("settings.radial.pos"), row(L"Screen position anchor", L"Chooses where the radial wheel anchors relative to the game window."), &posMode, posModes)) {
    settings.radialPositionMode = posMode;
    ctx.host.ConfigChanged(false);
  }

  number("settings.radial.offx", L"Horizontal offset (X)", L"Adjust position left (negative) or right (positive) in pixels.", settings.radialOffsetX, -1500, 1500, 10, L" px");
  number("settings.radial.offy", L"Vertical offset (Y)", L"Adjust position up (negative) or down (positive) in pixels.", settings.radialOffsetY, -1500, 1500, 10, L" px");
  // Selection tuning is clamped as a group: the exit threshold is defined relative to the
  // enter threshold, so neither stepper can be validated on its own.
  auto tuningNumber = [&](const char* id, const wchar_t* title, const wchar_t* desc,
                          int& value, int low, int high, int step, const wchar_t* suffix) {
    if (ui.Stepper(Hash(id), row(title, desc), &value, low, high, step, suffix)) {
      ClampRadialTuning(settings.radial);
      ctx.host.ConfigChanged(false);
    }
  };
  tuningNumber("settings.radial.enterdz", L"Selection deadzone (enter)",
               L"Stick travel needed to select a sector. Default: 8000.",
               settings.radial.enterDeadzone, 1000, 30000, 500, L"");
  tuningNumber("settings.radial.exitdz", L"Release deadzone (exit)",
               L"Return below this point to clear the selection. Default: 5200.",
               settings.radial.exitDeadzone, 500, 29750, 500, L"");

  int stickIdx = static_cast<int>(settings.radial.stick);
  static const std::vector<std::wstring> stickOptions{
    RadialStickName(RadialStick::Right),
    RadialStickName(RadialStick::Left)
  };
  if (ui.Dropdown(Hash("settings.radial.stick"), row(L"Selection stick", L"Which analog stick aims the wheel while the activation chord is held."), &stickIdx, stickOptions)) {
    settings.radial.stick = stickIdx == 1 ? RadialStick::Left : RadialStick::Right;
    ctx.host.ConfigChanged(false);
  }

  ui.Toggle(Hash("settings.radial.advanced"), row(L"Show advanced selection tuning",
                                                  L"Boundary hysteresis and flick snap assist. The defaults suit most players.", 44),
            &showRadialAdvanced_);
  if (showRadialAdvanced_ || !query.empty()) {
    tuningNumber("settings.radial.hysteresis", L"Sector hysteresis",
                 L"Extra angle needed to switch sectors. Increase it for steadier selection.",
                 settings.radial.hysteresisDeg, 0, 20, 1, L" °");
    tuningNumber("settings.radial.snap", L"Sector snap assist",
                 L"Flick past this angle to switch immediately. Set to 0 to disable.",
                 settings.radial.snapDeg, 0, 22, 1, L" °");
  }

  toggle("settings.radial.cooldowns", L"Show cooldowns on the wheel",
         L"Dims a sector and draws the time remaining while its message is still cooling down.",
         settings.radialShowCooldowns);

  Rect prevRow = row(L"Preview size & location", L"Opens the radial menu on screen for 4 seconds so you can see its size and placement.", 180);
  if (ui.Button(Hash("settings.radial.preview"), prevRow, L"Preview wheel")) {
    ctx.host.PreviewRadialMenu();
  }

  section(L"Radial controls");
  padSetRow(0, L"Next wheel",
            L"Press any listed button to advance. Default: RB or RT.",
            settings.radialNextWheelButtons);
  padSetRow(1, L"Previous wheel",
            L"Press any listed button to go back. Default: LB or LT.",
            settings.radialPrevWheelButtons);
  padSetRow(2, L"Confirm selection (optional)",
            L"Press to send before releasing the activation chord.",
            settings.radialConfirmButtons);

  if (!pending && radialIssue != RadialControlIssue::None) {
    const std::wstring warnText = RadialControlIssueText(radialIssue);
    const float badgeW = ui.BadgeWidth(L"Conflict");
    const float warnTextW = std::max(140.0f, area.w - 10.0f - 24.0f - badgeW - 12.0f);
    const float warnH = std::clamp(ui.Measure(warnText, FontRole::Small, warnTextW, true).height + 28.0f,
                                   60.0f, 96.0f);
    Rect warnCard{area.x, y, area.w - 10.0f, warnH};
    ui.Card(Hash("settings.radial.conflict"), warnCard, false);
    Rect warnInner = warnCard.inset(12);
    ui.Badge({warnInner.x, warnInner.y + 2.0f, badgeW, 20.0f}, L"Conflict",
             theme::kWarning, theme::kTextOnAccent);
    ui.Text({warnInner.x + badgeW + 12.0f, warnInner.y, warnTextW, warnInner.h}, warnText,
            {FontRole::Small, theme::kText, Align::Left, false, true, false});
    y += warnH + 8.0f;
  }

  section(L"Message variants");
  int variantIdx = static_cast<int>(settings.variantMode);
  static const std::vector<std::wstring> variantOptions{
    VariantModeName(VariantMode::Random),
    std::wstring(VariantModeName(VariantMode::ShuffleBag)) + L" (recommended)",
    VariantModeName(VariantMode::OrderedCycle)
  };
  if (ui.Dropdown(Hash("settings.variant.mode"),
                  row(L"Variant selection mode",
                      L"How a slot picks among its interchangeable lines. Random: uniform, never an immediate repeat. Shuffle bag: every line is used once before any of them repeats. Ordered cycle: strict authored order, top to bottom."),
                  &variantIdx, variantOptions)) {
    settings.variantMode = static_cast<VariantMode>(variantIdx);
    ctx.host.ConfigChanged(false);
  }

  section(L"Controller feedback");
  toggle("settings.rumble.enable", L"Subtle rumble feedback",
         L"Off by default. A short pulse when the selection or wheel changes; rate limited, and silently ignored by controllers without motors.",
         settings.rumbleEnabled, true);
  if (ui.Stepper(Hash("settings.rumble.strength"),
                 row(L"Rumble strength", L"Motor intensity of a feedback pulse (default: 45%)."),
                 &settings.rumbleStrengthPercent, 5, 100, 5, L" %")) {
    ClampSettings(settings);
    ctx.host.ConfigChanged(true);
  }
  Rect rumbleTestRow = row(L"Test rumble", L"Fires one confirmation pulse on the active controller.", 150);
  if (ui.Button(Hash("settings.rumble.test"), rumbleTestRow, L"Test rumble",
                {.enabled = settings.rumbleEnabled})) {
    ctx.hotkeys.RumbleGamepad(RumbleEvent::Confirm);
  }

  section(L"In-game chat keys");
  bind(1, L"All chat", L"Must match the All Chat key in Rocket League bindings.", settings.allChatKey);
  bind(2, L"Team chat", L"Must match the Team Chat key in Rocket League bindings.", settings.teamChatKey);
  bind(3, L"Party chat", L"Must match the Party Chat key in Rocket League bindings.", settings.partyChatKey);

  section(L"Typing & timing presets");
  int presetIdx = static_cast<int>(settings.timingPreset);
  static const std::vector<std::wstring> presetNames{
    L"Fast",
    L"Balanced",
    L"Compatibility",
    L"Custom"
  };
  if (ui.Dropdown(Hash("settings.preset"), row(L"Timing preset", L"Balanced is recommended for most PCs. Compatibility helps if keystrokes drop."), &presetIdx, presetNames)) {
    settings.timingPreset = static_cast<TimingPreset>(presetIdx);
    if (settings.timingPreset == TimingPreset::Fast) {
      settings.charDelayMs = 10;
      settings.chatOpenDelayMs = 45;
      settings.sendDelayMs = 30;
      settings.charJitterPercent = 20;
    } else if (settings.timingPreset == TimingPreset::Balanced) {
      settings.charDelayMs = 22;
      settings.chatOpenDelayMs = kBalancedChatOpenMs;
      settings.sendDelayMs = 60;
      settings.charJitterPercent = 35;
    } else if (settings.timingPreset == TimingPreset::Compatibility) {
      settings.charDelayMs = 45;
      settings.chatOpenDelayMs = 150;
      settings.sendDelayMs = 100;
      settings.charJitterPercent = 15;
    }
    ctx.host.ConfigChanged(false);
  }

  int typing = settings.typingMode == TypingMode::Unicode ? 1 : 0;
  static const std::vector<std::wstring> modes{L"Auto", L"Unicode"};
  if (ui.Dropdown(Hash("settings.typing"), row(L"Typing mode", L"Auto translates characters through keyboard layout; Unicode sends text events directly."), &typing, modes)) {
    settings.typingMode = typing == 1 ? TypingMode::Unicode : TypingMode::Auto;
    ctx.host.ConfigChanged(false);
  }

  ui.Toggle(Hash("settings.show.advanced"), row(L"Show advanced timing parameters", L"Fine-tune exact millisecond pacing for characters, open delay, and pre-send wait.", 44), &showAdvancedTiming_);

  if (showAdvancedTiming_ || !query.empty()) {
    auto advNumber = [&](const char* id, const wchar_t* title, const wchar_t* desc, int& val, int low, int high, int step, const wchar_t* suf) {
      if (ui.Stepper(Hash(id), row(title, desc), &val, low, high, step, suf)) {
        settings.timingPreset = TimingPreset::Custom;
        ClampSettings(settings);
        ctx.host.ConfigChanged(false);
      }
    };
    advNumber("settings.char", L"Character delay", L"Delay between keystrokes (0 ms allowed for maximum speed).", settings.charDelayMs, 0, 1000, 1, L" ms");
    toggle("settings.randomize", L"Randomize typing delay", L"Adds natural variation to typing delay; does not automate gameplay.", settings.randomizeTyping);
    advNumber("settings.jitter", L"Pacing variation (jitter)", L"Variation percentage around base delay when randomization is enabled.", settings.charJitterPercent, 0, 100, 5, L" %");
    advNumber("settings.open", L"Chat-open delay", L"Delay after pressing channel key before beginning character typing.", settings.chatOpenDelayMs, 0, 5000, 5, L" ms");
    advNumber("settings.send", L"Pre-send delay", L"Delay after the final character before pressing Enter.", settings.sendDelayMs, 0, 5000, 5, L" ms");
    toggle("settings.adaptive", L"Adaptive character pacing", L"Adds a small amount of extra spacing after punctuation and complex Unicode characters.", settings.adaptiveTyping);
    advNumber("settings.focusstable", L"Foreground stability window", L"Rocket League must remain the foreground target for this long immediately before opening chat and pressing Enter.", settings.focusStabilityMs, 0, 500, 5, L" ms");
    toggle("settings.retrykey", L"Retry one rejected character", L"Retry once only if Windows accepted no input for that character and the game is still focused.", settings.retryFailedKeystroke);
  }

  section(L"Windows & tray");
  bool startup = ctx.host.startWithWindowsActive();
  if (ui.Toggle(Hash("settings.startup"), row(L"Start with Windows", L"Launch Bindly automatically when you sign in to Windows.", 44), &startup)) {
    ctx.host.ApplyStartWithWindows(startup);
    settings.startWithWindows = ctx.host.startWithWindowsActive();
    ctx.host.ConfigChanged(false);
  }
  toggle("settings.minimized", L"Start minimized", L"Begin in the system notification area on launch.", settings.startMinimized);
  toggle("settings.tray", L"Minimize to tray", L"Keep hotkeys and controller active when minimized.", settings.minimizeToTray);
  toggle("settings.closetray", L"Close button minimizes to tray", L"Clicking the window close button hides to tray instead of quitting.", settings.closeToTray);
  toggle("settings.notify", L"Notify on send", L"Show a desktop notification balloon when a quick chat completes.", settings.notifyOnSend);

  section(L"Updates & welcome tour");
  toggle("settings.autocheck", L"Check for updates on launch", L"Silently checks GitHub for new Bindly releases in background.", settings.autoCheckUpdates);

  auto uInfo = ctx.updates.GetInfo();
  std::wstring updateStatusText;
  if (uInfo.status == net::UpdateStatus::Checking) {
    updateStatusText = L"Checking GitHub for updates…";
  } else if (uInfo.status == net::UpdateStatus::UpdateAvailable) {
    updateStatusText = uInfo.errorMessage.empty() ? L"New version available: " + uInfo.latestVersion : uInfo.errorMessage;
  } else if (uInfo.status == net::UpdateStatus::Downloading) {
    updateStatusText = L"Downloading Bindly " + uInfo.latestVersion + L"… " + std::to_wstring(uInfo.progress) + L"%";
  } else if (uInfo.status == net::UpdateStatus::Ready) {
    updateStatusText = L"Restarting into Bindly " + uInfo.latestVersion + L"…";
  } else if (uInfo.status == net::UpdateStatus::UpToDate) {
    updateStatusText = L"Bindly is up to date (" BINDLY_VERSION_STRING L")";
  } else if (uInfo.status == net::UpdateStatus::Failed) {
    updateStatusText = uInfo.errorMessage.empty() ? L"Unable to connect to GitHub." : uInfo.errorMessage;
  } else {
    updateStatusText = L"Current version: " BINDLY_VERSION_STRING;
  }

  Rect updateControl = row(L"Bindly updates", updateStatusText.c_str(), 150);
  if (uInfo.status == net::UpdateStatus::UpdateAvailable) {
    const bool install = !uInfo.sha256.empty() && uInfo.errorMessage.empty();
    if (ui.Button(Hash("settings.update.open"), updateControl, install ? L"Update now" : L"Download page",
                  {.variant = ButtonVariant::Success})) {
      if (install) ctx.updates.InstallAsync();
      else ctx.updates.OpenDownloadPage();
    }
  } else {
    if (ui.Button(Hash("settings.update.check"), updateControl, L"Check now",
                  {.enabled = !ctx.updates.busy()})) {
      ctx.updates.CheckForUpdatesAsync(true);
    }
  }

  Rect tourControl = row(L"First-run welcome tour", L"Choose your binds, chat keys and stick, then try a simulated send.", 150);
  if (ui.Button(Hash("settings.tour.open"), tourControl, L"Show welcome tour")) {
    ctx.host.ShowOnboarding();
  }

  Rect repoRow = row(L"GitHub repository", net::UpdateChecker::RepositoryUrl(), 150);
  if (ui.Button(Hash("settings.repo.open"), repoRow, L"Visit GitHub")) {
    ShellExecuteW(nullptr, L"open", net::UpdateChecker::RepositoryUrl(), nullptr, nullptr, SW_SHOW);
  }

  if (matchGroup || matches(L"Release notes")) {
    const auto notes = net::UpdateChecker::GetReleaseNotes(uInfo);
    if (!notes.empty()) {
      const float width = area.w - 40;
      const float height = ui.Measure(notes, FontRole::Small, width, true).height;
      Rect notesCard{area.x, y + 8, area.w - 10, std::min(180.0f, height + 24)};
      y = notesCard.bottom();
      ui.Panel(notesCard);
      const float scroll = ui.BeginScroll(Hash("settings.notes.scroll"), notesCard.inset(10), height + 4);
      ui.Text({notesCard.x + 12, notesCard.y + 10 - scroll, width, height + 4}, notes,
              {FontRole::Small, theme::kTextDim, Align::Left, false, true, false});
      ui.EndScroll();
    }
  }
  section(L"Diagnostics & backup");
  Rect usageRow = row(L"Share usage analytics", L"On by default. Turn off here to stop future reports from this PC.", 44);
  if (!usageRow.empty()) {
    bool enabled = UsageAnalytics::Get().Enabled();
    if (ui.Toggle(Hash("settings.usage"), usageRow, &enabled)) ctx.host.SetUsageConsent(enabled);
    static constexpr wchar_t disclosure[] =
        L"Bindly periodically sends bindly.org the app version, time open, a random ID for this session and a report number. "
        L"Totals include wheel opens, sends by channel, blocked and aborted attempts, failure stages, retries, send duration, simulations, profile switches, profiles, wheels and slots. "
        L"It also reports whether a controller or Stats API connected and whether the overlay or mappings were enabled. "
        L"To count active installs, it says if this is the PC's first report of the day, week or month. Only that date is saved, on this PC. "
        L"No chat text, names, account data, logs or persistent IDs. This choice is not included in backups.";
    const float width = area.w - 10;
    const float height = ui.Measure(disclosure, FontRole::Small, width, true).height + 4;
    ui.Text({area.x, y, width, height}, disclosure, {FontRole::Small, theme::kTextDim, Align::Left, false, true, false});
    y += height + 8;
  }
  Rect diagRow = row(L"Diagnostics report", L"Copy a sanitized system and configuration summary to clipboard.", 160);
  if (ui.Button(Hash("settings.diag.copy"), diagRow, L"Copy diagnostics")) {
    ctx.host.CopyToClipboard(BuildDiagnosticsReport(ctx));
  }

  Rect fileActions = row(L"Application folders", L"Open local config, log, or profile files in Windows Explorer.", 230);
  if (ui.Button(Hash("settings.open.log"), fileActions.CutLeft(70), L"Log")) {
    ShellExecuteW(nullptr, L"open", LogPath().c_str(), nullptr, nullptr, SW_SHOW);
  }
  fileActions.CutLeft(8);
  if (ui.Button(Hash("settings.open.logdir"), fileActions.CutLeft(72), L"Logs")) {
    ShellExecuteW(nullptr, L"open", AppDataDir().c_str(), nullptr, nullptr, SW_SHOW);
  }
  fileActions.CutLeft(8);
  if (ui.Button(Hash("settings.open.cfgdir"), fileActions, L"Config")) {
    ShellExecuteW(nullptr, L"open", AppDataDir().c_str(), nullptr, nullptr, SW_SHOW);
  }

  Rect backupActions = row(L"Full configuration backup", L"Export or import all profiles, slots, and settings to a JSON file.", 220);
  if (ui.Button(Hash("settings.backup.export"), backupActions.CutLeft(104), L"Export")) {
    std::wstring path;
    if (ctx.host.PickFile(true, L"Export Bindly Full Backup", L"chatter-backup.json", &path)) {
      std::wstring err;
      if (ctx.config.ExportFullBackup(path, &err)) {
        ctx.host.Toast(L"Full backup exported successfully.", ToastKind::Success);
      } else {
        ctx.host.Toast(err.empty() ? L"Failed to export backup." : err, ToastKind::Error);
      }
    }
  }
  backupActions.CutLeft(10);
  if (ui.Button(Hash("settings.backup.import"), backupActions, L"Import")) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import Bindly Full Backup", L"chatter-backup.json", &path)) {
      std::wstring err;
      if (ctx.config.ImportFullBackup(path, &err)) {
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Backup imported successfully. Previous config saved as .bak", ToastKind::Success);
      } else {
        ctx.host.Toast(err.empty() ? L"Failed to import backup." : err, ToastKind::Error);
      }
    }
  }

  number("settings.detect", L"Game detection interval", L"Background polling frequency for RocketLeague.exe status.", settings.detectIntervalMs, 100, 10000, 100, L" ms");
  toggle("settings.logging", L"Write diagnostic log", L"Local log file helps diagnose hotkey and input timing issues.", settings.logToFile);
  int level = settings.logLevel;
  static const std::vector<std::wstring> levels{L"Trace", L"Debug", L"Info", L"Warning", L"Error"};
  if (ui.Dropdown(Hash("settings.loglevel"), row(L"Log level", L"Select the minimum diagnostic severity written to chatter.log."), &level, levels)) {
    settings.logLevel = level;
    ctx.host.ConfigChanged(false);
  }

  if (matchGroup || matches(L"Reset settings")) {
    if (ui.Button(Hash("settings.reset"), {area.x, y + 12, 142, 30}, L"Reset settings…", {.variant = ButtonVariant::Danger})) {
      confirmReset_ = true;
      ui.ClearFocus();
    }
    y += 46;
  }
  ui.EndScroll();
  if (y == start) ui.EmptyState(area, icon::kSearch, L"No matching settings", L"Try a shorter search or clear the filter.");
  if (contentHeight_ != y - start) {
    contentHeight_ = y - start;
    ui.RequestRepaint();
  }
  if (modal) ui.EndInert();
  if (!modal) return;
  Rect inner = ui.Modal(body, 480, 236, L"Reset settings?");
  ui.Text(inner.CutTop(108),
          L"Restore default timing, chat keys, safety and Windows behavior. Your profiles and messages are kept. Global bindings reset. Start with Windows will be turned off.",
          {FontRole::Body, theme::kTextDim, Align::Left, true, true});
  Rect buttons = inner.CutBottom(36);
  if (ui.Button(Hash("settings.reset.cancel"), buttons.CutLeft(110), L"Cancel")) confirmReset_ = false;
  if (ui.Button(Hash("settings.reset.confirm"), buttons.CutRight(152), L"Reset settings", {.variant = ButtonVariant::Danger})) {
    Settings def;
    def.startWithWindows = false;
    ctx.host.ApplyStartWithWindows(false);
    settings = def;
    ctx.host.ConfigChanged(true);
    confirmReset_ = false;
    ui.ClearFocus();
    ctx.host.Toast(L"Settings reset to defaults.", ToastKind::Info);
  }
}

}  // namespace chatter::ui
