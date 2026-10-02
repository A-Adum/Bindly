#include "ui/Pages.h"

#include <algorithm>
#include <vector>
#include <shellapi.h>

#include "app/App.h"
#include "config/Serialize.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "input/GamepadDefs.h"
#include "input/KeyNames.h"
#include "input/RadialControls.h"
#include "net/UpdateChecker.h"

namespace chatter::ui {

namespace {

std::wstring BuildDiagnosticsReport(PageContext& ctx) {
  std::wstring r;
  r += L"=========================================\n";
  r += L" Chatter 1.1.0 Diagnostic Report\n";
  r += L"=========================================\n\n";

  // System & App
  r += L"[Application]\n";
  r += L"Version: " + std::wstring(App::kVersion) + L"\n";
  r += L"Repository: https://github.com/A-Adum/ChatPad\n";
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
  r += L"Playlist: " + std::to_wstring(live.playlistId) + L"\n";
  r += L"Opponent Count: " + std::to_wstring(live.opponents.size()) + L"\n";
  r += L"Rank Provider Configured: " + std::wstring(live.rankLookupConfigured ? L"Yes" : L"No") + L"\n";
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

void SettingsPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const bool modal = confirmReset_;
  if (modal) ui.BeginInert();

  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32.0f), L"Settings", {FontRole::Title});
  ui.Text(area.CutTop(26.0f), L"Configure hotkeys, controller mapping, timing presets, and system behavior.",
          {FontRole::Body, theme::kTextDim});
  area.CutTop(10.0f);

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

  // 50 unconditional rows (80 each), 12 section labels (38), the release-notes card at its
  // 180 px maximum, and the reset button. The two tuning groups and the conflict card only
  // occupy space while they are shown.
  const float totalContentHeight = 4730.0f + (showAdvancedTiming_ ? 640.0f : 0.0f) +
                                   (showRadialAdvanced_ ? 160.0f : 0.0f) +
                                   (radialIssue != RadialControlIssue::None ? 104.0f : 0.0f);
  const float offset = ui.BeginScroll(Hash("settings.scroll"), area, totalContentHeight);
  float y = area.y - offset;

  auto section = [&](std::wstring_view title) {
    ui.SectionLabel({area.x, y, area.w - 10, 32}, title);
    y += 38;
  };

  auto row = [&](std::wstring_view title, std::wstring_view description, float width = 174) {
    Rect control = ui.SettingRow({area.x, y, area.w - 10, 72}, title, description, width);
    y += 80;
    return control.centeredV(32);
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

  auto bind = [&](int kind, const wchar_t* title, const wchar_t* description, const Hotkey& key) {
    Rect control = row(title, description, 260);
    ui.Text(control.CutLeft(120), HotkeyDisplay(key, settings.controllerNamingStyle), {FontRole::Small, theme::kTextDim});
    control.CutLeft(8);

    Rect padBtn = control.CutRight(40);
    control.CutRight(6);

    if (ui.IconButton(Id2("settings.padbtn", kind), padBtn, icon::kGame,
                      {.variant = ButtonVariant::Secondary, .tooltip = L"Visual Controller Editor"})) {
      auto* config = &ctx.config;
      auto* host = &ctx.host;
      ctx.host.BeginControllerEditor([config, host, kind](bool captured, Hotkey capturedKey) {
        if (!captured) return;
        auto& model = config->settings();
        if (kind == 1) model.allChatKey = capturedKey;
        else if (kind == 2) model.teamChatKey = capturedKey;
        else if (kind == 3) model.partyChatKey = capturedKey;
        else if (kind == 4) model.cancelHotkey = capturedKey;
        else if (kind == 5) model.nextProfileHotkey = capturedKey;
        else if (kind == 6) model.prevProfileHotkey = capturedKey;
        else if (kind == 7) model.radialHotkey = capturedKey;
        host->ConfigChanged(true);
      }, key);
    }

    if (ui.Button(Id2("settings.bind", kind), control, ctx.host.capturingBind() ? L"Waiting…" : L"Set bind",
                  {.enabled = !ctx.host.capturingBind()})) {
      auto* config = &ctx.config;
      auto* host = &ctx.host;
      ctx.host.BeginBindCapture([config, host, kind](bool captured, Hotkey capturedKey) {
        if (!captured) return;
        auto& model = config->settings();
        // Duplicates between the four control binds are refused by HotkeyManager.
        if (kind == 1) model.allChatKey = capturedKey;
        else if (kind == 2) model.teamChatKey = capturedKey;
        else if (kind == 3) model.partyChatKey = capturedKey;
        else if (kind == 4) model.cancelHotkey = capturedKey;
        else if (kind == 5) model.nextProfileHotkey = capturedKey;
        else if (kind == 6) model.prevProfileHotkey = capturedKey;
        else if (kind == 7) model.radialHotkey = capturedKey;
        host->ConfigChanged(true);
      });
    }
  };

  // Wheel navigation / confirmation are button *sets*, not chords, and controller-only:
  // a keyboard key could never be read while the radial hold chord owns a pad.
  auto padSetRow = [&](int slot, const wchar_t* title, const wchar_t* description, uint32_t& mask) {
    Rect control = row(title, description, 300);
    std::wstring shown = mask != 0 ? GamepadButtonDisplay(mask, settings.controllerNamingStyle)
                                   : std::wstring(L"Unbound");
    ui.Text(control.CutLeft(148), shown, {FontRole::Small, theme::kTextDim});
    control.CutLeft(8);

    Rect clearBtn = control.CutRight(62);
    control.CutRight(6);

    if (ui.Button(Id2("settings.radial.set", slot), control,
                  ctx.host.capturingBind() ? L"Waiting…" : L"Set",
                  {.enabled = !ctx.host.capturingBind()})) {
      auto* config = &ctx.config;
      auto* host = &ctx.host;
      ctx.host.BeginBindCapture([config, host, slot](bool captured, Hotkey capturedKey) {
        if (!captured) return;
        if (!capturedKey.isGamepad()) {
          host->Toast(L"Radial navigation is controller-only. Press a controller button.",
                      ToastKind::Warning);
          return;
        }
        auto& model = config->settings();
        if (slot == 0) model.radialNextWheelButtons = capturedKey.gamepadButtons;
        else if (slot == 1) model.radialPrevWheelButtons = capturedKey.gamepadButtons;
        else model.radialConfirmButtons = capturedKey.gamepadButtons;
        host->ConfigChanged(true);
      });
    }

    if (ui.Button(Id2("settings.radial.clear", slot), clearBtn, L"Clear", {.enabled = mask != 0})) {
      mask = 0;
      ctx.host.ConfigChanged(true);
    }
  };

  // 0. APPEARANCE & THEME
  section(L"APPEARANCE & THEME");
  int themeIdx = static_cast<int>(settings.appTheme);
  static const std::vector<std::wstring> themeNames{
    L"Electric Cyan (Rocket League Azure & Obsidian)",
    L"Midnight Nebula (Cosmic Violet & Indigo Glass)",
    L"Cyber Mint (Tactical Emerald & Carbon)",
    L"Sunset Ember (Warm Sunrise & Charcoal)",
    L"Stealth Onyx (Monochrome Platinum & Matte Black)"
  };
  if (ui.Dropdown(Hash("settings.theme"), row(L"Visual theme preset", L"Custom color palette applied across the entire app and overlays."), &themeIdx, themeNames)) {
    settings.appTheme = static_cast<AppTheme>(themeIdx);
    theme::ApplyTheme(settings.appTheme);
    ctx.host.ConfigChanged(false);
    ctx.host.RequestRepaint();
  }

  // 1. SAFETY & ACTIVATION
  section(L"SAFETY & ACTIVATION");
  toggle("settings.master", L"Enable quick chats", L"Master switch for all user-triggered messages.", settings.quickChatEnabled, true);
  bool foreground = true;
  ui.Toggle(Hash("settings.foreground"), row(L"Require Rocket League foreground · Locked on",
                                            L"No background typing. Focus loss immediately aborts output.", 44), &foreground, false);
  bind(4, L"Emergency cancel", L"Abort typing and discard queued messages. Escape cancels bind capture.", settings.cancelHotkey);
  number("settings.global", L"Global cooldown", L"Minimum spacing between any quick-chat activation.", settings.globalCooldownMs, 250, 60000, 50, L" ms");
  number("settings.permessage", L"Per-message cooldown", L"Additional cooldown against repeating the same slot.", settings.perMessageCooldownMs, 500, 300000, 100, L" ms");
  toggle("settings.queue", L"Queue messages while busy", L"Off is recommended: a busy sender rejects new triggers.", settings.queueMessages);
  number("settings.queue.length", L"Maximum queue length", L"Maximum allowed queued triggers when queuing is enabled.", settings.maxQueueLength, 1, 20, 1, L"");
  number("settings.length", L"Maximum message length", L"Maximum message length in characters. Longer messages are rejected.", settings.maxMessageLength, 1, 500, 10, L" chars");

  // 2. PROFILE SWITCHING (Item 4)
  section(L"PROFILE SWITCHING");
  bind(5, L"Next profile", L"Quickly cycle to the next profile during a match (Default: Back + RB).", settings.nextProfileHotkey);
  bind(6, L"Previous profile", L"Quickly cycle to the previous profile (Default: Back + LB).", settings.prevProfileHotkey);

  // 3. CONTROLLER SUPPORT (Item 3)
  section(L"CONTROLLER SUPPORT");
  int padCount = ctx.hotkeys.ConnectedGamepadCount();
  std::wstring padName = ctx.hotkeys.ConnectedGamepadName();
  std::wstring padStatus = padCount > 0 ? (!padName.empty() ? padName : L"1 Controller Connected")
                                        : L"No gamepads detected (SDL2 detects Xbox/PS5/PS4/Switch on plug-in)";
  Rect padRow = row(L"Controller status", padStatus.c_str(), 110);
  ui.Badge(padRow, padCount > 0 ? L"Connected" : L"Standby",
           padCount > 0 ? theme::kSuccess : theme::kSurface,
           padCount > 0 ? theme::kTextOnAccent : theme::kTextDim);

  auto controllers = ctx.hotkeys.ConnectedControllers();
  std::vector<std::wstring> ctrlOptions = { L"Auto (Use first active controller)" };
  int selectedCtrlIdx = 0;
  for (size_t i = 0; i < controllers.size(); ++i) {
    ctrlOptions.push_back(controllers[i].name);
    if (!settings.preferredController.empty() &&
        settings.preferredController != L"auto" &&
        settings.preferredController == controllers[i].name) {
      selectedCtrlIdx = static_cast<int>(i + 1);
    }
  }
  if (ui.Dropdown(Hash("settings.pad.active"), row(L"Active controller", L"Chooses which controller Chatter accepts inputs from."), &selectedCtrlIdx, ctrlOptions)) {
    if (selectedCtrlIdx == 0) {
      settings.preferredController = L"auto";
    } else if (static_cast<size_t>(selectedCtrlIdx - 1) < controllers.size()) {
      settings.preferredController = controllers[selectedCtrlIdx - 1].name;
    }
    ctx.hotkeys.SetPreferredController(settings.preferredController);
    ctx.host.ConfigChanged(false);
  }
  int styleIdx = settings.controllerNamingStyle;
  static const std::vector<std::wstring> namingOptions{L"Xbox (A, B, X, Y, LB, RB, View)", L"PlayStation (Cross, Circle, Square, L1, Share)"};
  if (ui.Dropdown(Hash("settings.pad.naming"), row(L"Button naming style", L"Chooses button labels used in chord displays and editor."), &styleIdx, namingOptions)) {
    settings.controllerNamingStyle = styleIdx;
    ctx.host.ConfigChanged(false);
  }

  Rect editorLaunchRow = row(L"Visual controller editor", L"Interactive diagram to construct and test controller chords.", 160);
  if (ui.Button(Hash("settings.launch.editor"), editorLaunchRow, L"Open Controller Editor", {.variant = ButtonVariant::Secondary})) {
    ctx.host.BeginControllerEditor([](bool, Hotkey) {});
  }

  Rect calibrationRow = row(L"Controller test & calibration",
                            L"Live stick and button readout plus a guided deadzone measurement for the radial menu.", 268);
  if (ui.Button(Hash("settings.launch.calibration"), calibrationRow,
                L"Open controller test & calibration", {.variant = ButtonVariant::Secondary})) {
    ctx.host.NavigateTo(PageId::Calibration);
  }

  // 4. RADIAL QUICK CHAT MENU (Item 5 & Customization)
  section(L"RADIAL QUICK CHAT MENU");
  toggle("settings.radial.enable", L"Enable radial menu overlay", L"Topmost circular selector displayed while holding activation chord.", settings.enableRadialMenu, true);
  bind(7, L"Radial activation chord", L"Hold button/chord to open the radial wheel, tilt stick to select, release to send.", settings.radialHotkey);
  number("settings.radial.scale", L"Radial menu scale", L"Adjust the overall size of the radial selector on screen (default: 100%).", settings.radialScalePercent, 60, 200, 5, L" %");

  int posMode = settings.radialPositionMode;
  static const std::vector<std::wstring> posModes{
    L"Centered on Game Window",
    L"Top-Center (Above playfield)",
    L"Bottom-Center (Above boost gauge)",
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
               L"How far the stick must be pushed before a sector becomes selected (raw axis units, default: 8000). A separate, lower release threshold below stops the selection flickering on and off at the deadzone edge.",
               settings.radial.enterDeadzone, 1000, 30000, 500, L"");
  tuningNumber("settings.radial.exitdz", L"Release deadzone (exit)",
               L"How far back the stick may fall before the selection is dropped (default: 5200). Kept below the enter threshold on purpose: a single shared value makes the selection flicker on and off while the stick rests at the deadzone edge.",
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
  if (showRadialAdvanced_) {
    tuningNumber("settings.radial.hysteresis", L"Sector hysteresis",
                 L"Extra angle the stick must travel past a boundary before the highlight leaves the current sector. Higher is steadier when you hold the stick on an edge; lower hands over sooner.",
                 settings.radial.hysteresisDeg, 0, 20, 1, L" °");
    tuningNumber("settings.radial.snap", L"Sector snap assist",
                 L"A sweep wider than this counts as a deliberate flick and jumps straight to the new sector, ignoring hysteresis. 0 disables the assist, so every move is damped.",
                 settings.radial.snapDeg, 0, 22, 1, L" °");
  }

  toggle("settings.radial.cooldowns", L"Show cooldowns on the wheel",
         L"Dims a sector and draws the time remaining while its message is still cooling down.",
         settings.radialShowCooldowns);

  Rect prevRow = row(L"Preview size & location", L"Opens the radial menu on screen for 4 seconds so you can see its size and placement.", 180);
  if (ui.Button(Hash("settings.radial.preview"), prevRow, L"Preview Radial Menu")) {
    ctx.host.PreviewRadialMenu();
  }

  // 5. RADIAL CONTROLS
  section(L"RADIAL CONTROLS");
  padSetRow(0, L"Next wheel",
            L"Flips to the next wheel while the menu is open (default: RB or RT). Navigation is a set of buttons, and any one of them acts on its own.",
            settings.radialNextWheelButtons);
  padSetRow(1, L"Previous wheel",
            L"Flips to the previous wheel (default: LB or LT). Also a set: any one of the listed buttons acts on its own.",
            settings.radialPrevWheelButtons);
  padSetRow(2, L"Confirm selection (optional)",
            L"Sends the highlighted message on press instead of on release. Unbound by default, because releasing the activation chord already sends.",
            settings.radialConfirmButtons);

  if (radialIssue != RadialControlIssue::None) {
    const std::wstring warnText = RadialControlIssueText(radialIssue);
    const float badgeW = ui.BadgeWidth(L"CONFLICT");
    const float warnTextW = std::max(140.0f, area.w - 10.0f - 24.0f - badgeW - 12.0f);
    const float warnH = std::clamp(ui.Measure(warnText, FontRole::Small, warnTextW, true).height + 28.0f,
                                   60.0f, 96.0f);
    Rect warnCard{area.x, y, area.w - 10.0f, warnH};
    ui.Card(Hash("settings.radial.conflict"), warnCard, false);
    Rect warnInner = warnCard.inset(12);
    ui.Badge({warnInner.x, warnInner.y + 2.0f, badgeW, 20.0f}, L"CONFLICT",
             theme::kWarning, theme::kTextOnAccent);
    ui.Text({warnInner.x + badgeW + 12.0f, warnInner.y, warnTextW, warnInner.h}, warnText,
            {FontRole::Small, theme::kText, Align::Left, false, true, false});
    y += warnH + 8.0f;
  }

  // 6. MESSAGE VARIANTS
  section(L"MESSAGE VARIANTS");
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

  // 7. CONTROLLER FEEDBACK
  section(L"CONTROLLER FEEDBACK");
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

  // 8. IN-GAME CHAT KEYS
  section(L"IN-GAME CHAT KEYS");
  bind(1, L"All chat", L"Must match the All Chat key in Rocket League bindings.", settings.allChatKey);
  bind(2, L"Team chat", L"Must match the Team Chat key in Rocket League bindings.", settings.teamChatKey);
  bind(3, L"Party chat", L"Must match the Party Chat key in Rocket League bindings.", settings.partyChatKey);

  // 9. TYPING & TIMING PRESETS (Item 8)
  section(L"TYPING & TIMING PRESETS");
  int presetIdx = static_cast<int>(settings.timingPreset);
  static const std::vector<std::wstring> presetNames{
    L"Fast (10ms char, 45ms open, 30ms send)",
    L"Balanced (22ms char, 90ms open, 60ms send)",
    L"Compatibility (45ms char, 150ms open, 100ms send)",
    L"Custom (manual timing parameters)"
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
      settings.chatOpenDelayMs = 90;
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
  static const std::vector<std::wstring> modes{L"Auto (layout-aware, best for games)", L"Unicode (direct character input)"};
  if (ui.Dropdown(Hash("settings.typing"), row(L"Typing mode", L"Auto translates characters through keyboard layout; Unicode sends text events directly."), &typing, modes)) {
    settings.typingMode = typing == 1 ? TypingMode::Unicode : TypingMode::Auto;
    ctx.host.ConfigChanged(false);
  }

  ui.Toggle(Hash("settings.show.advanced"), row(L"Show advanced timing parameters", L"Fine-tune exact millisecond pacing for characters, open delay, and pre-send wait.", 44), &showAdvancedTiming_);

  if (showAdvancedTiming_) {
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
    toggle("settings.retrykey", L"Retry one rejected character", L"If Windows rejects one character event, retry it once only while Rocket League is still safely focused.", settings.retryFailedKeystroke);
  }

  // 10. WINDOWS & TRAY (Item 17)
  section(L"WINDOWS & TRAY");
  bool startup = ctx.host.startWithWindowsActive();
  if (ui.Toggle(Hash("settings.startup"), row(L"Start with Windows", L"Launch Chatter automatically when you sign in to Windows.", 44), &startup)) {
    ctx.host.ApplyStartWithWindows(startup);
    settings.startWithWindows = ctx.host.startWithWindowsActive();
    ctx.host.ConfigChanged(false);
  }
  toggle("settings.minimized", L"Start minimized", L"Begin in the system notification area on launch.", settings.startMinimized);
  toggle("settings.tray", L"Minimize to tray", L"Keep hotkeys and controller active when minimized.", settings.minimizeToTray);
  toggle("settings.closetray", L"Close button minimizes to tray", L"Clicking the window close button hides to tray instead of quitting.", settings.closeToTray);
  toggle("settings.notify", L"Notify on send", L"Show a desktop notification balloon when a quick chat completes.", settings.notifyOnSend);

  // 11. UPDATES & ONBOARDING (Item 12, Item 18)
  section(L"UPDATES & WELCOME TOUR");
  toggle("settings.autocheck", L"Check for updates on launch", L"Silently checks GitHub for new Chatter releases in background.", settings.autoCheckUpdates);

  auto uInfo = ctx.updates.GetInfo();
  std::wstring updateStatusText;
  D2D1_COLOR_F updateColor = theme::kTextDim;
  if (uInfo.status == net::UpdateStatus::Checking) {
    updateStatusText = L"Checking GitHub for updates…";
    updateColor = theme::kAccent;
  } else if (uInfo.status == net::UpdateStatus::UpdateAvailable) {
    updateStatusText = L"New version available: " + uInfo.latestVersion;
    updateColor = theme::kSuccess;
  } else if (uInfo.status == net::UpdateStatus::UpToDate) {
    updateStatusText = L"Chatter is up to date (" + uInfo.currentVersion + L")";
    updateColor = theme::kSuccess;
  } else if (uInfo.status == net::UpdateStatus::Failed) {
    updateStatusText = uInfo.errorMessage.empty() ? L"Unable to connect to GitHub." : uInfo.errorMessage;
    updateColor = theme::kWarning;
  } else {
    updateStatusText = L"Current version: v1.1.0";
  }

  Rect updateControl = row(L"Chatter updates", updateStatusText.c_str(), 150);
  if (uInfo.status == net::UpdateStatus::UpdateAvailable) {
    if (ui.Button(Hash("settings.update.open"), updateControl, L"Download Update", {.variant = ButtonVariant::Success})) {
      ctx.updates.OpenDownloadPage();
    }
  } else {
    if (ui.Button(Hash("settings.update.check"), updateControl, L"Check Now",
                  {.enabled = uInfo.status != net::UpdateStatus::Checking})) {
      ctx.updates.CheckForUpdatesAsync(true);
    }
  }

  Rect tourControl = row(L"First-run welcome tour", L"Reopen the step-by-step introduction and controller setup wizard.", 150);
  if (ui.Button(Hash("settings.tour.open"), tourControl, L"Show Welcome Tour")) {
    ctx.host.ShowOnboarding();
  }

  Rect repoRow = row(L"GitHub repository", L"https://github.com/A-Adum/ChatPad", 150);
  if (ui.Button(Hash("settings.repo.open"), repoRow, L"Visit GitHub")) {
    ShellExecuteW(nullptr, L"open", net::UpdateChecker::RepositoryUrl(), nullptr, nullptr, SW_SHOW);
  }

  ui.SectionLabel({area.x, y, area.w - 10, 26}, L"LATEST UPDATE NOTES");
  y += 30;
  std::wstring notes = ctx.updates.GetReleaseNotes();
  float notesW = area.w - 30;
  float notesH = std::min(180.0f, ui.Measure(notes, FontRole::Small, notesW, true).height + 24);
  Rect notesCard{area.x, y, area.w - 10, notesH};
  y += notesH + 16;
  ui.Card(Hash("settings.notes.card"), notesCard, false);
  float nScroll = ui.BeginScroll(Hash("settings.notes.scroll"), notesCard.inset(10), ui.Measure(notes, FontRole::Small, notesW, true).height + 10);
  ui.Text({notesCard.x + 12, notesCard.y + 10 - nScroll, notesW, 2000.0f}, notes,
          {FontRole::Small, theme::kTextDim, Align::Left, false, true, false});
  ui.EndScroll();
  // 12. DIAGNOSTICS & BACKUP (Item 11, Item 15)
  section(L"DIAGNOSTICS & BACKUP");
  Rect diagRow = row(L"Diagnostics report", L"Copy a sanitized system and configuration summary to clipboard.", 160);
  if (ui.Button(Hash("settings.diag.copy"), diagRow, L"Copy Diagnostics")) {
    ctx.host.CopyToClipboard(BuildDiagnosticsReport(ctx));
  }

  Rect fileActions = row(L"Application folders", L"Open local config, log, or profile files in Windows Explorer.", 230);
  if (ui.Button(Hash("settings.open.log"), fileActions.CutLeft(70), L"Log File")) {
    ShellExecuteW(nullptr, L"open", LogPath().c_str(), nullptr, nullptr, SW_SHOW);
  }
  fileActions.CutLeft(8);
  if (ui.Button(Hash("settings.open.logdir"), fileActions.CutLeft(72), L"Logs Dir")) {
    ShellExecuteW(nullptr, L"open", AppDataDir().c_str(), nullptr, nullptr, SW_SHOW);
  }
  fileActions.CutLeft(8);
  if (ui.Button(Hash("settings.open.cfgdir"), fileActions, L"Config Dir")) {
    ShellExecuteW(nullptr, L"open", AppDataDir().c_str(), nullptr, nullptr, SW_SHOW);
  }

  Rect backupActions = row(L"Full configuration backup", L"Export or import all profiles, slots, and settings to a JSON file.", 220);
  if (ui.Button(Hash("settings.backup.export"), backupActions.CutLeft(104), L"Export Full")) {
    std::wstring path;
    if (ctx.host.PickFile(true, L"Export Chatter Full Backup", L"chatter-backup.json", &path)) {
      std::wstring err;
      if (ctx.config.ExportFullBackup(path, &err)) {
        ctx.host.Toast(L"Full backup exported successfully.", ToastKind::Success);
      } else {
        ctx.host.Toast(err.empty() ? L"Failed to export backup." : err, ToastKind::Error);
      }
    }
  }
  backupActions.CutLeft(10);
  if (ui.Button(Hash("settings.backup.import"), backupActions, L"Import Full")) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import Chatter Full Backup", L"chatter-backup.json", &path)) {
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

  if (ui.Button(Hash("settings.reset"), {area.x, y + 8, 180, 36}, L"Reset settings…", {.variant = ButtonVariant::Danger})) {
    confirmReset_ = true;
    ui.ClearFocus();
  }

  ui.EndScroll();

  if (modal) ui.EndInert();
  if (!modal) return;

  ui.DimBackground();
  const float width = std::min(500.0f, body.w - 40);
  Rect dialog{body.cx() - width / 2, body.cy() - 130, width, 260};
  ui.Card(Hash("settings.reset.modal"), dialog, false);
  Rect inner = dialog.inset(24);
  ui.Text(inner.CutTop(38), L"Reset settings?", {FontRole::Heading});
  ui.Text(inner.CutTop(108),
          L"Restore default timing, chat keys, safety and Windows behavior. Your profiles, slot names, messages and binds are kept. Start with Windows will be turned off.",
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
