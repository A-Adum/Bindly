#include "ui/Pages.h"

#include <algorithm>
#include <array>
#include <vector>

#include "app/App.h"
#ifdef BINDLY_FLIPKIT
#include "chat/DirectChat.h"
#endif
#include "config/Serialize.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "game/Playlists.h"
#include "input/GamepadDefs.h"
#include "input/KeyNames.h"
#include "input/RadialControls.h"
#include "net/UpdateChecker.h"
#include "net/UsageAnalytics.h"
#include "ui/AppearanceOptions.h"

namespace chatter::ui {

namespace {

RadialControlIssue ControlIssue(const Settings& s, const Profile* profile) {
  return ValidateRadialControls({s.radialHotkey.isGamepad(), s.radialHotkey.gamepadButtons,
                                 ResolveRadialNextButtons(s, profile), ResolveRadialPrevButtons(s, profile),
                                 s.radialConfirmButtons, profile && profile->wheels.size() > 1});
}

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
  r += L"Auto-Queue: " + (s.autoQueue ? HotkeyDisplay(s.autoQueueKey) + L" after " +
                                         std::to_wstring(s.autoQueueDelayMs) + L" ms"
                                       : std::wstring(L"Disabled")) + L"\n";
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
  const auto next = ResolveRadialNextButtons(s, active);
  const auto prev = ResolveRadialPrevButtons(s, active);
  r += L"Next Wheel Buttons: " + (next ? GamepadButtonStorage(next) : std::wstring(L"None")) + L"\n";
  r += L"Previous Wheel Buttons: " + (prev ? GamepadButtonStorage(prev) : std::wstring(L"None")) + L"\n";
  r += L"Confirm Buttons: " + (s.radialConfirmButtons ? GamepadButtonStorage(s.radialConfirmButtons)
                                                     : std::wstring(L"None")) + L"\n";
  r += L"Rumble: " + std::wstring(s.rumbleEnabled ? L"Enabled" : L"Disabled") +
       L" (" + std::to_wstring(s.rumbleStrengthPercent) + L" %)\n";
  const wchar_t* diagIssue = RadialControlIssueText(ControlIssue(s, active));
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
  const bool requeue = &key == &s.autoQueueKey;
  // Bindly presses these in the game, so they must be keyboard keys.
  const bool chat = requeue || &key == &s.allChatKey || &key == &s.teamChatKey || &key == &s.partyChatKey;
  auto apply = [&key, &host = ctx.host, chat, requeue](bool captured, Hotkey value) {
    if (!captured || value == key) return;
    if (chat && (value.isGamepad() || IsMouseVk(value.vk))) {
      host.Toast(requeue ? L"Choose the keyboard key bound to Post Match Requeue in Rocket League."
                         : L"Choose the keyboard key that opens this chat in Rocket League.", ToastKind::Warning);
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
  if (ui.Button(Id2("bind.record", id), control.CutRight(86), L"Change",
                {.tooltip = chat ? L"Press the keyboard shortcut you use in Rocket League. Esc cancels."
                                 : L"Press your new shortcut. Esc cancels."}))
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
                           : L"None", {FontRole::Small, theme::kTextDim});
}

namespace {

enum Section { General, Chat, Appearance, Privacy, Advanced, All };
const std::vector<std::wstring> sections{L"General", L"Chat & controls", L"Appearance", L"Privacy", L"Advanced"};
constexpr Id searchId = Hash("settings.search");
constexpr Id scrollId = Hash("settings.scroll");
constexpr float rowHeight = std::max(56.0f, theme::kRowHeight);

bool Contains(std::wstring_view text, std::wstring_view word) {
  return text.size() >= word.size() &&
         FindStringOrdinal(FIND_FROMSTART, text.data(), static_cast<int>(text.size()),
                           word.data(), static_cast<int>(word.size()), TRUE) >= 0;
}

// A search spans all five sections. Match words in any order, including words
// from the section and group, without making lowercase copies of every label.
struct Rows {
  Context& ui;
  PageContext& ctx;
  Rect area;
  std::wstring_view query;
  float height = 0;
  int section = General;
  std::wstring_view group{};
  std::wstring_view aliases{};
  bool pending = true;
  const wchar_t* jump = nullptr;
  int jumpSection = Chat;

  void Group(std::wstring_view name, std::wstring_view keywords = {}) {
    group = name;
    aliases = keywords;
    pending = true;
  }

  bool Matches(std::wstring_view title, std::wstring_view description = {}, std::wstring_view keywords = {}) const {
    constexpr std::wstring_view separators = L" \t-/&";
    auto remaining = query;
    while (!remaining.empty()) {
      const size_t first = remaining.find_first_not_of(separators);
      if (first == remaining.npos) break;
      remaining.remove_prefix(first);
      const auto word = remaining.substr(0, remaining.find_first_of(separators));
      if (!Contains(sections[section], word) && !Contains(group, word) && !Contains(aliases, word) &&
          !Contains(title, word) && !Contains(description, word) && !Contains(keywords, word)) return false;
      remaining.remove_prefix(word.size());
    }
    return true;
  }

  Rect Take(float h) {
    const Rect rect{area.x, area.y + height, area.w, h};
    height += h;
    return rect;
  }

  void Heading() {
    if (!pending) return;
    pending = false;
    if (height > 0) height += 16;
    Rect line = Take(30);
    if (!query.empty()) ui.Text(line.CutRight(170), sections[section], {FontRole::SmallStrong, theme::kTextDim, Align::Right});
    ui.SectionHeading(line, group);
  }

  Rect Field(std::wstring_view title, std::wstring_view note, float width = 180, std::wstring_view keywords = {}) {
    if (!Matches(title, note, keywords)) return {};
    Heading();
    return ui.FieldRow(Take(rowHeight), title, note, width);
  }

  void Paragraph(std::wstring_view text, const D2D1_COLOR_F& color = theme::kTextDim) {
    const float width = std::min(720.0f, area.w);
    const float h = ui.Measure(text, FontRole::Body, width, true).height + 4;
    height += 8;
    ui.Text(Take(h).withW(width), text, {FontRole::Body, color, Align::Left, false, true, false});
  }

  bool Button(Id id, std::wstring_view title, std::wstring_view note, std::wstring_view label,
              std::wstring_view keywords = {}) {
    const auto rect = Field(title, note, 180, keywords);
    return !rect.empty() && ui.Button(id, rect, label);
  }

  void Toggle(Id id, std::wstring_view title, std::wstring_view note, bool& value,
              std::wstring_view keywords = {}, bool rebind = false) {
    const auto rect = Field(title, note, 48, keywords);
    if (!rect.empty() && ui.Toggle(id, rect, &value)) ctx.host.ConfigChanged(rebind);
  }

  void Number(Id id, std::wstring_view title, std::wstring_view note, int& value,
              int low, int high, int step, std::wstring_view unit = L" ms", bool timing = false) {
    if (ui.Stepper(id, Field(title, note), &value, low, high, step, unit)) {
      auto& settings = ctx.config.settings();
      if (timing) settings.timingPreset = TimingPreset::Custom;
      ClampSettings(settings);
      ctx.host.ConfigChanged(false);
    }
  }

  void Bind(int index, std::wstring_view title, std::wstring_view note, Hotkey& key, std::wstring_view keywords = {}) {
    DrawHotkeyControl(ui, Field(title, note, 302, keywords), ctx, index, key);
  }
};

void DrawGeneral(Rows& rows) {
  auto& ui = rows.ui;
  auto& ctx = rows.ctx;
  auto& s = ctx.config.settings();
  rows.Group(L"Windows", L"startup launch");
  const Rect startup = rows.Field(L"Start with Windows", L"Open Bindly when you sign in.", 48, L"autostart boot");
  if (!startup.empty()) {
    bool enabled = ctx.host.startWithWindowsActive();
    if (ui.Toggle(Hash("settings.startup"), startup, &enabled)) ctx.host.ApplyStartWithWindows(enabled);
  }
  rows.Toggle(Hash("settings.minimized"), L"Start minimized", L"Open Bindly in the system tray instead of showing the window.", s.startMinimized);
  rows.Toggle(Hash("settings.tray"), L"Minimize to tray", L"Hide the window from the taskbar when you minimize it.", s.minimizeToTray);
  rows.Toggle(Hash("settings.closetray"), L"Keep running when closed", L"The close button hides Bindly in the tray. Quit from the tray menu.", s.closeToTray, L"close to tray exit");
  rows.Toggle(Hash("settings.notify"), L"Notify me after sending", L"Show a Windows notification when Bindly finishes typing.", s.notifyOnSend, L"notifications popups");

  rows.Group(L"Updates", L"release notes version upgrade");
  if (rows.Matches(L"Bindly updates", {}, L"check now download install github")) {
    rows.Heading();
    const auto update = ctx.updates.GetInfo();
    AboutPage::DrawUpdateRow(ui, rows.Take(rowHeight), ctx, update);
    if (!update.releaseNotes.empty()) rows.Paragraph(update.releaseNotes);
  }
  rows.Toggle(Hash("settings.autocheck"), L"Check for updates on launch", L"Look for new releases on GitHub when Bindly starts.", s.autoCheckUpdates, L"automatic startup");

  rows.Group(L"Setup and backups");
  if (rows.Button(Hash("settings.tour.open"), L"Run setup again", L"Check your buttons and try the wheel without replacing your profiles.", L"Start setup", L"welcome first run wizard tour onboarding"))
    ctx.host.ShowOnboarding();
  if (rows.Button(Hash("settings.sendcheck"), L"Send check", L"Send one real chat and fix it if nothing shows up in the game.", L"Check sending", L"test chat not sending working"))
    ctx.host.ShowOnboarding(true);
  if (rows.Button(Hash("settings.backups"), L"Backups and local files", L"Export or restore a backup, open the log or visit GitHub.", L"Open About", L"about import json data folder repository profiles config support release notes"))
    ctx.host.NavigateTo(PageId::About);
}

constexpr std::array<RadialTuning, 3> sensitivities{{
    {12000, 8500, 10, 10}, {}, {5500, 3500, 4, 14}
}};

void DrawSensitivity(Rows& rows, RadialTuning& tuning) {
  static const std::vector<std::wstring> options{L"Steady", L"Standard", L"Sensitive", L"Custom"};
  int index = static_cast<int>(sensitivities.size());
  for (size_t i = 0; i < sensitivities.size(); ++i) {
    auto preset = sensitivities[i];
    preset.stick = tuning.stick;
    if (preset == tuning) index = static_cast<int>(i);
  }
  const auto control = rows.Field(L"Stick sensitivity", L"Standard is recommended. Try Steady if the stick drifts.", 200,
                                  L"deadzone dead zone drift aim threshold custom radial joystick");
  if (control.empty()) return;
  const bool changed = rows.ui.Dropdown(Hash("settings.sensitivity"), control, &index, options);
  if (index == static_cast<int>(sensitivities.size())) {
    if (changed || rows.Button(Hash("settings.tuning"), L"Custom stick sensitivity", L"Adjust deadzones and switching angles in Advanced.", L"Adjust sensitivity", L"stick tuning aim")) {
      rows.jump = L"Stick tuning";
      rows.jumpSection = Advanced;
    }
  } else if (changed) {
    const auto stick = tuning.stick;
    tuning = sensitivities[index];
    tuning.stick = stick;
    rows.ctx.host.ConfigChanged(false);
  }
}

void DrawDevice(Rows& rows) {
  auto& ctx = rows.ctx;
  auto& s = ctx.config.settings();
  if (rows.Matches(L"Active controller", L"Connected device", L"status preferred automatic auto gamepad xbox playstation ps4 ps5 switch")) {
    const auto controllers = ctx.hotkeys.ConnectedControllers();
    std::vector<std::wstring> options;
    options.reserve(controllers.size() + 2);
    options.emplace_back(L"Automatic");
    int selected = 0;
    const bool automatic = s.preferredController.empty() || s.preferredController == L"auto";
    for (const auto& device : controllers) {
      if (!automatic && device.name == s.preferredController) selected = static_cast<int>(options.size());
      options.push_back(device.name);
    }
    const bool missing = !automatic && selected == 0;
    if (missing) {
      selected = static_cast<int>(options.size());
      options.push_back(s.preferredController);
    }
    const auto active = ctx.hotkeys.GetActiveControllerName();
    rows.Heading();
    const auto control = rows.ui.FieldRow(rows.Take(rowHeight), L"Active controller",
        missing ? L"Saved controller disconnected. Choose Automatic to use another." :
        controllers.empty() ? L"No controller detected. Connect one by USB or Bluetooth." :
        active.empty() ? L"Controller connected. Press a button to test it." : active.c_str(), 278);
    if (rows.ui.Dropdown(Hash("settings.pad.active"), control, &selected, options)) {
      s.preferredController = selected ? options[selected] : L"auto";
      ctx.hotkeys.SetPreferredController(s.preferredController);
      ctx.host.ConfigChanged(false);
    }
  }
  static const std::vector<std::wstring> naming{L"Xbox", L"PlayStation"};
  if (rows.ui.Dropdown(Hash("settings.pad.naming"), rows.Field(L"Button labels", L"Match the button names and overlay to your controller.", 200,
                                                             L"xbox playstation dualsense icons naming style"),
                       &s.controllerNamingStyle, naming)) ctx.host.ConfigChanged(false);
  if (rows.Button(Hash("settings.launch.calibration"), L"Test and calibrate", L"Measure stick drift or open Diagnostics to test buttons.", L"Open calibration", L"stick sensitivity deadzone"))
    ctx.host.OpenController(ControllerTab::Calibration);

  rows.Group(L"Vibration", L"controller rumble feedback haptics strength intensity motor pulse test");
  rows.Toggle(Hash("settings.rumble.enable"), L"Vibrate on selection", L"Feel a short pulse when you change messages or wheels.", s.rumbleEnabled, L"vibration", true);
  if (s.rumbleEnabled) {
    if (rows.ui.Stepper(Hash("settings.rumble.strength"), rows.Field(L"Vibration strength", L"Start with 45% for a light pulse."),
                        &s.rumbleStrengthPercent, 5, 100, 5, L"%")) ctx.host.ConfigChanged(true);
    if (rows.Button(Hash("settings.rumble.test"), L"Test vibration", L"Send one pulse to the active controller.", L"Vibrate once"))
      ctx.hotkeys.RumbleGamepad(RumbleEvent::Confirm);
  }
}

void DrawChat(Rows& rows) {
  auto& ctx = rows.ctx;
  auto& ui = rows.ui;
  auto& s = ctx.config.settings();
  const auto* profile = ctx.config.activeProfile();
  rows.Group(L"Quick chat wheel", L"radial menu");
  rows.Toggle(Hash("settings.radial.enable"), L"Enable the wheel", L"Turn this on to open the wheel with your shortcut.", s.enableRadialMenu,
              L"open wheel button hotkey activation chord bind combination selection stick sensitivity deadzone next previous confirm navigation", true);
  if (s.enableRadialMenu) {
    rows.Bind(7, L"Open wheel button", L"Hold to open, point to a message and release to send.", s.radialHotkey,
              L"activate activation chord combination bind hotkey keyboard shortcut controller");
    static const std::vector<std::wstring> sticks{L"Right stick", L"Left stick"};
    int stick = static_cast<int>(s.radial.stick);
    if (ui.Dropdown(Hash("settings.radial.stick"), rows.Field(L"Selection stick", L"Choose which stick points to a message.", 200, L"aim joystick left right"),
                    &stick, sticks)) {
      s.radial.stick = static_cast<RadialStick>(stick);
      ctx.host.ConfigChanged(false);
    }
    DrawSensitivity(rows, s.radial);
    if (profile && profile->radial.overrideTuning && !rows.pending)
      rows.Paragraph(L"This profile uses its own stick and sensitivity. Change them in My wheels under Profiles.", theme::kWarning);
    rows.Toggle(Hash("settings.radial.favorites"), L"Favorites wheel",
                L"Your most-sent lines, one flip back from the first wheel. Appears after three different lines.",
                s.favoritesWheel, L"most used frequent");
    auto& favorites = ctx.config.config().favoriteSends;
    if (profile && favorites.contains(profile->id) &&
        rows.Button(Hash("settings.radial.favorites.reset"), L"Reset favorites", L"Start counting again for the active profile.",
                    L"Reset favorites", L"wheel most used clear")) {
      favorites.erase(profile->id);
      ctx.host.AppearanceChanged();
    }
  }

  rows.Group(L"In-game chat keys", L"keyboard shortcuts channel bind button chat not sending rocket league");
  rows.Bind(1, L"Everyone", L"Match the All Chat key in Rocket League. Default: T.", s.allChatKey);
  rows.Bind(2, L"Team", L"Match the Team Chat key in Rocket League. Default: Y.", s.teamChatKey);
  rows.Bind(3, L"Party", L"Match the Party Chat key in Rocket League. Default: U.", s.partyChatKey);
  rows.Bind(4, L"Emergency cancel", L"Stop typing and clear the queue. Default: Ctrl+Shift+X.", s.cancelHotkey, L"abort stop panic cancel hotkey");

#ifdef BINDLY_FLIPKIT
  {
    // The page redraws every frame; the files behind this only change outside it.
    static direct::State state = direct::State::NotInstalled;
    static uint64_t checked = 0;
    if (const uint64_t tick = GetTickCount64(); !checked || tick - checked > 2000) {
      state = direct::Load(AppDataDir()).state;
      checked = tick;
    }
    constexpr std::wstring_view title = L"Send without typing";
    constexpr std::wstring_view keywords = L"instant patch stats api socket tagame";
    rows.Group(L"Direct chat", L"instant send private");
    if (state == direct::State::NotInstalled) {
      rows.Field(title, L"Not installed. Close Rocket League and run bindly-direct-chat.exe install.", 48, keywords);
    } else if (state == direct::State::Outdated) {
      rows.Field(title, L"Rocket League updated. Bindly types until you run remove, then install again.", 48, keywords);
    } else {
      bool on = state == direct::State::Ready;
      rows.Toggle(Hash("settings.directchat"), title,
                  L"Hand lines to the game at once. Bindly still types if the game can't be reached.", on, keywords);
      if (on != (state == direct::State::Ready) && direct::SetEnabled(AppDataDir(), on))
        state = on ? direct::State::Ready : direct::State::Off;
    }
    if (!rows.pending)
      rows.Paragraph(L"This uses a modified game file, which can break Epic's rules and get an account banned. "
                     L"Use it at your own risk.", theme::kWarning);
  }
#endif

  rows.Group(L"After a match", L"auto queue autoqueue requeue play again matchmaking search next game");
  rows.Toggle(Hash("settings.autoqueue"), L"Queue again automatically",
              L"Press Rocket League's requeue key for you when an online match ends. Off by default.", s.autoQueue);
  if (s.autoQueue) {
    rows.Bind(8, L"Requeue key", L"Match Post Match Requeue in Rocket League's keyboard bindings. Default: Tab.",
              s.autoQueueKey, L"play again binding");
    rows.Number(Hash("settings.autoqueue.delay"), L"Wait before queueing", L"Time after the match ends. Recommended: 2000 ms.",
                s.autoQueueDelayMs, 500, 10000, 250);
    if (!rows.pending)
      rows.Paragraph(L"Bindly presses the key once, only after matches you searched for and only while Rocket League is in front. "
                     L"It waits while you type or use the wheel, and skips the press if you queue yourself with the key or Y / Triangle. "
                     L"Pressing keys for you can break Epic's rules. Use it at your own risk.", theme::kWarning);
  }

  rows.Group(L"Messages", L"variant selection mode order cycle repeat");
  static const std::vector<std::wstring> orders{L"Random", L"Shuffle", L"In order"};
  int order = static_cast<int>(s.variantMode);
  const auto note = order == 0 ? L"Pick a random line without repeating the last one." :
                    order == 1 ? L"Use every line once before repeating. Recommended." :
                                 L"Use the lines from top to bottom, then start again.";
  if (ui.Dropdown(Hash("settings.variant.mode"), rows.Field(L"Message order", note, 200, L"random shuffle bag ordered cycle"), &order, orders)) {
    s.variantMode = static_cast<VariantMode>(order);
    ctx.host.ConfigChanged(false);
  }
  if (!rows.pending && profile && profile->radial.overrideVariantMode)
    rows.Paragraph(L"This profile has its own message order. Change it in My wheels under Profiles.", theme::kWarning);

  rows.Group(L"Controller", L"gamepad pad");
  DrawDevice(rows);
  if (s.enableRadialMenu) {
    rows.Group(L"Wheel buttons", L"controller radial controls navigation bind conflict");
    DrawWheelControl(ui, rows.Field(L"Next wheel", L"Use any listed button. Default: RB or RT.", 328), ctx, 0, s.radialNextWheelButtons);
    DrawWheelControl(ui, rows.Field(L"Previous wheel", L"Use any listed button. Default: LB or LT.", 328), ctx, 1, s.radialPrevWheelButtons);
    DrawWheelControl(ui, rows.Field(L"Confirm selection", L"Optional. Send before releasing the wheel button.", 328), ctx, 2, s.radialConfirmButtons);
    if (!rows.pending) {
      if (profile && profile->radial.overrideNav)
        rows.Paragraph(L"This profile has its own wheel buttons. Change them in My wheels under Profiles.", theme::kWarning);
      const auto issue = ControlIssue(s, profile);
      if (issue != RadialControlIssue::None) rows.Paragraph(RadialControlIssueText(issue), theme::kWarning);
    }
  }
  rows.Group(L"Profile shortcuts", L"button hotkey combination bind switch");
  rows.Bind(5, L"Next profile", L"Switch to the next set of wheels.", s.nextProfileHotkey);
  rows.Bind(6, L"Previous profile", L"Go back to the previous set of wheels.", s.prevProfileHotkey);
  if (ctx.hotkeys.failureCount() && rows.Matches(L"Shortcut conflicts", {}, L"hotkey errors shortcuts controls")) {
    rows.Heading();
    for (const auto& status : ctx.hotkeys.status()) {
      if (!status.registered)
        rows.Paragraph(HotkeyDisplay(status.key, s.controllerNamingStyle) + L": " + status.error, theme::kWarning);
    }
  }
}

void DrawAppearance(Rows& rows) {
  auto& ctx = rows.ctx;
  auto& ui = rows.ui;
  auto& s = ctx.config.settings();
  rows.Group(L"Appearance");
  if (rows.Matches(L"App theme and wheel appearance", {}, L"color colour picker accent custom dark light midnight graphite font text size position opacity transparency transparent background reduce motion animation contrast palette preset radial wheel style")) {
    if (!rows.query.empty()) rows.Heading();
    DrawAppearanceOptions(ui, rows.Take(420), ctx);
  }

  rows.Group(L"Wheel size and position", L"radial menu placement anchor location move offset");
  const auto scale = rows.Field(L"Wheel size", L"100% is recommended.", 260, L"scale zoom");
  if (!scale.empty() && ui.Slider(Hash("settings.radial.scale"), scale, &s.radialScalePercent, 60, 200, L"%"))
    ctx.host.AppearanceChanged();
  static const std::vector<std::wstring> positions{L"Center", L"Top center", L"Bottom center", L"Left edge", L"Right edge", L"Custom"};
  if (ui.Dropdown(Hash("settings.radial.pos"), rows.Field(L"Wheel position", L"Choose where to place the wheel in the game window.", 208),
                  &s.radialPositionMode, positions)) ctx.host.AppearanceChanged();
  rows.Number(Hash("settings.radial.offx"), L"Horizontal offset", L"Move left with a negative number or right with a positive one.", s.radialOffsetX, -2000, 2000, 10, L" px");
  rows.Number(Hash("settings.radial.offy"), L"Vertical offset", L"Move up with a negative number or down with a positive one.", s.radialOffsetY, -2000, 2000, 10, L" px");
  if (rows.Button(Hash("settings.radial.preview"), L"Preview wheel", L"Drag the preview to move the wheel. No game needed.", L"Preview and move", L"drag screen"))
    ctx.host.PreviewRadialMenu();
  const auto* active = ctx.config.activeProfile();
  if (!rows.pending && active && (active->radial.overrideScale || active->radial.overridePosition))
    rows.Paragraph(L"This profile uses its own size or position. The preview uses the profile's settings.", theme::kWarning);

  rows.Group(L"In-game display", L"overlay");
  rows.Toggle(Hash("settings.radial.cooldowns"), L"Show cooldowns on the wheel", L"Dim unavailable messages and show how long to wait.", s.radialShowCooldowns, L"timer repeat");
  if (rows.Button(Hash("settings.overlay"), L"Controller overlay", L"Choose where the controller appears during a match.", L"Open overlay",
                  L"gamepad skin color colour size position visibility placement"))
    ctx.host.OpenController(ControllerTab::Overlay);
}

void DrawPrivacy(Rows& rows) {
  auto& ctx = rows.ctx;
  rows.Group(L"Live stats and ranks", L"privacy player id rank lookups compare mmr stats api opponents");
  const auto mmr = rows.Field(L"Compare my MMR", L"Send my player ID to the rank provider to compare ratings. Off by default.", 48);
  if (!mmr.empty()) {
    if (rows.ui.Toggle(Hash("settings.compareOwnMmr"), mmr, &ctx.config.settings().compareOwnMmr))
      ctx.host.ConfigChanged(false);
    const auto live = ctx.opponents.Snapshot();
    rows.Paragraph(L"Bindly reads player names and IDs from Rocket League's local Stats API. Rank lookups send opponent IDs to the rank provider. Turning off this option stops lookups for your own ID.");
    rows.Paragraph((live.statsConnected ? std::wstring(L"Stats API connected. ") : std::wstring(L"Stats API disconnected. ")) +
                   (live.rankLookupConfigured ? L"Rank provider: " + live.rankSource : std::wstring(L"Rank lookups are off.")));
  }
  rows.Group(L"Usage reports", L"analytics telemetry usage data reporting sharing tracking consent anonymous statistics bindly.org");
  const auto usage = rows.Field(L"Share usage analytics", L"On by default. Turn this off to stop future reports from this PC.", 48);
  if (!usage.empty()) {
    bool enabled = UsageAnalytics::Get().Enabled();
    if (rows.ui.Toggle(Hash("settings.usage"), usage, &enabled)) ctx.host.SetUsageConsent(enabled);
    rows.Paragraph(L"Reports to bindly.org include the app version, time open, a random ID for this run and a report number. They never include messages, names, account details, logs or permanent IDs.");
    rows.Paragraph(L"Bindly counts wheel opens, sends by channel, blocked and canceled sends, failures by stage, retries, send time, practice messages, profile switches, profiles, wheels and slots. It reports whether a controller or Stats API connected and whether overlays or button mappings were on.");
    rows.Paragraph(L"To count active installs, Bindly marks the first report of each day, week and month. Only the date stays on this PC. Reports expire within 90 days. Backups don't change your choice.");
  }
}

void SetTiming(Settings& s, TimingPreset preset) {
  s.timingPreset = preset;
  switch (preset) {
    case TimingPreset::Fast:
      s.charDelayMs = 10; s.chatOpenDelayMs = 45; s.sendDelayMs = 30; s.charJitterPercent = 20;
      break;
    case TimingPreset::Balanced:
      s.charDelayMs = 22; s.chatOpenDelayMs = kBalancedChatOpenMs; s.sendDelayMs = 60; s.charJitterPercent = 35;
      break;
    case TimingPreset::Compatibility:
      s.charDelayMs = 45; s.chatOpenDelayMs = 150; s.sendDelayMs = 100; s.charJitterPercent = 15;
      break;
    case TimingPreset::Custom: break;
  }
}

void DrawHelp(Rows& rows) {
  auto& ctx = rows.ctx;
  const auto& s = ctx.config.settings();
  rows.Group(L"Fix a problem", L"troubleshoot troubleshooting support help issues");
  auto guide = [&](Id id, std::wstring_view title, std::wstring_view keywords, std::wstring_view steps, std::wstring_view action) {
    if (!rows.Matches(title, {}, keywords)) return false;
    rows.Heading();
    const float w = rows.area.w - 200;
    const float h = rows.ui.Measure(steps, FontRole::Body, w, true).height + 4;
    Rect line = rows.Take(h + 46);
    rows.ui.HLine(line.x, line.right(), line.bottom() - 0.5f);
    Rect button = line.CutRight(180).centeredV(36);
    line.w = w;
    line.CutTop(8);
    rows.ui.Text(line.CutTop(24), title, {FontRole::BodyStrong});
    rows.ui.Text(line, steps, {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
    return rows.ui.Button(id, button, action);
  };
  if (guide(Hash("help.controller"), L"My controller isn't detected", L"gamepad missing disconnected not found usb bluetooth",
            L"Reconnect the USB cable or pair the controller in Windows. Choose Automatic if Bindly is looking for a different controller.",
            L"Check controller")) rows.jump = L"Active controller";

  if (guide(Hash("help.wheel"), L"My wheel won't open", L"radial menu cannot open not opening button shortcut",
            L"Turn on the wheel and quick chat. Hold the assigned button while the game is in front, or try it in Practice. Change the button if it conflicts with another shortcut.",
            L"Check wheel button")) rows.jump = L"Open wheel button";

  if (guide(Hash("help.chat"), L"My messages aren't sending", L"chat not sending blocked muted",
            L"Send one real chat and tell Bindly if it showed up. If it didn't, the check helps you match your chat keys or slow down typing.",
            L"Run send check")) ctx.host.ShowOnboarding(true);

  const bool slower = s.timingPreset == TimingPreset::Compatibility;
  if (guide(Hash("help.letters"), L"My messages are missing letters", L"dropped characters skipped keystrokes lag slow typing",
            L"Try Compatibility to leave more time between keys. If the first letter still disappears, increase the delay after opening chat.",
            slower ? L"Adjust typing delays" : L"Use Compatibility")) {
    if (slower) {
      rows.jump = L"Typing delays";
      rows.jumpSection = Advanced;
    } else {
      SetTiming(ctx.config.settings(), TimingPreset::Compatibility);
      ctx.host.ConfigChanged(false);
      ctx.host.Toast(L"Typing speed set to Compatibility.", ToastKind::Success);
    }
  }

  if (guide(Hash("help.overlay"), L"My controller overlay isn't showing", L"hidden invisible missing overlay not showing",
            L"Open Overlay under Controller. Turn it on, move it into view and return to the game. Try borderless mode if fullscreen hides it.",
            L"Open overlay")) ctx.host.OpenController(ControllerTab::Overlay);
  if (guide(Hash("help.drift"), L"My stick drifts", L"controller drift drifting stick moves on its own",
            L"Let the stick rest before starting calibration. For a quick adjustment, choose Steady under Stick sensitivity.",
            L"Open calibration")) ctx.host.OpenController(ControllerTab::Calibration);
}

void DrawAdvanced(Rows& rows) {
  auto& ui = rows.ui;
  auto& ctx = rows.ctx;
  auto& s = ctx.config.settings();
  rows.Group(L"Typing", L"timing speed lag slow fast dropped letters compatibility balanced custom delay preset");
  int preset = static_cast<int>(s.timingPreset);
  static const std::vector<std::wstring> speeds{L"Fast", L"Balanced", L"Compatibility", L"Custom"};
  if (ui.Dropdown(Hash("settings.preset"), rows.Field(L"Typing speed", L"Balanced is recommended. Try Compatibility for missing letters.", 206), &preset, speeds)) {
    SetTiming(s, static_cast<TimingPreset>(preset));
    ctx.host.ConfigChanged(false);
  }
  static const std::vector<std::wstring> modes{L"Auto", L"Unicode"};
  int mode = static_cast<int>(s.typingMode);
  if (ui.Dropdown(Hash("settings.typing"), rows.Field(L"Typing mode", L"Auto uses your keyboard layout. Unicode sends characters directly.", 206, L"input language"),
                  &mode, modes)) {
    s.typingMode = static_cast<TypingMode>(mode);
    ctx.host.ConfigChanged(false);
  }

  rows.Group(L"Typing delays", L"pacing timing custom keystrokes");
  rows.Number(Hash("settings.char"), L"Character delay", L"Wait between letters. Recommended: 22 ms.", s.charDelayMs, 0, 1000, 1, L" ms", true);
  rows.Number(Hash("settings.open"), L"Delay after opening chat", L"Give the chat box time to open. Recommended: 150 ms.", s.chatOpenDelayMs, 0, 5000, 5, L" ms", true);
  rows.Number(Hash("settings.send"), L"Delay before sending", L"Wait before pressing Enter. Recommended: 60 ms.", s.sendDelayMs, 0, 5000, 5, L" ms", true);
  rows.Toggle(Hash("settings.randomize"), L"Vary typing speed", L"Allow small changes in the delay between letters.", s.randomizeTyping, L"randomize pacing variation jitter range");
  if (s.randomizeTyping)
    rows.Number(Hash("settings.jitter"), L"Delay variation", L"Vary each delay by up to this amount. Recommended: 35% jitter.", s.charJitterPercent, 0, 100, 5, L"%", true);
  rows.Toggle(Hash("settings.adaptive"), L"Pause after punctuation", L"Allow extra time for punctuation and complex characters.", s.adaptiveTyping, L"adaptive unicode");
  rows.Number(Hash("settings.focusstable"), L"Wait for game focus", L"Check focus before opening chat and sending. Recommended: 45 ms.", s.focusStabilityMs, 0, 500, 5, L" ms", true);
  rows.Toggle(Hash("settings.retrykey"), L"Retry a rejected character once", L"Only retry if Windows refused the key and the game is still in front.", s.retryFailedKeystroke);

  rows.Group(L"Stick tuning", L"sensitivity selection radial deadzone dead zone drift joystick aim threshold");
  rows.Number(Hash("settings.radial.enterdz"), L"Selection deadzone", L"How far to move the stick to select a message. Recommended: 8000.", s.radial.enterDeadzone, 1000, 30000, 500, L"");
  rows.Number(Hash("settings.radial.exitdz"), L"Release deadzone", L"How close to center to clear the selection. Recommended: 5200.", s.radial.exitDeadzone, 500, 29750, 500, L"");
  rows.Number(Hash("settings.radial.hysteresis"), L"Switching angle", L"Increase hysteresis for a steadier selection. Recommended: 7°.", s.radial.hysteresisDeg, 0, 20, 1, L"°");
  rows.Number(Hash("settings.radial.snap"), L"Snap assist", L"Snap to a nearby message. Recommended: 12°. Set to 0 to turn off.", s.radial.snapDeg, 0, 22, 1, L"°");
  if (!rows.pending) {
    const auto* profile = ctx.config.activeProfile();
    if (profile && profile->radial.overrideTuning)
      rows.Paragraph(L"Your active profile uses its own stick settings. Edit them in My wheels under Profiles.", theme::kWarning);
  }

  rows.Group(L"Sending limits", L"safety spam cooldowns queue wait");
  const auto locked = rows.Field(L"Only send when Rocket League is in front", L"Always on. Switching windows stops typing.", 48, L"foreground focus");
  if (!locked.empty()) {
    bool always = true;
    ui.Toggle(Hash("settings.foreground"), locked, &always, false);
  }
  rows.Number(Hash("settings.global"), L"Global cooldown", L"Wait between any two messages. Recommended: 600 ms.", s.globalCooldownMs, 250, 60000, 50);
  rows.Number(Hash("settings.permessage"), L"Repeat cooldown", L"Wait before using the same message again. Recommended: 1500 ms.", s.perMessageCooldownMs, 500, 300000, 100);
  rows.Toggle(Hash("settings.queue"), L"Queue messages while busy", L"Leave off to ignore new requests while typing.", s.queueMessages, L"maximum queue length busy limit");
  if (s.queueMessages)
    rows.Number(Hash("settings.queue.length"), L"Maximum queue length", L"How many messages can wait. Recommended: 3.", s.maxQueueLength, 1, 20, 1, L"");
  rows.Number(Hash("settings.length"), L"Maximum message length", L"Reject longer messages. Recommended: 180 characters.", s.maxMessageLength, 1, 500, 10, L"");

  DrawHelp(rows);

  rows.Group(L"Diagnostics", L"technical troubleshooting");
  rows.Number(Hash("settings.detect"), L"Game detection frequency", L"Check for Rocket League this often. Recommended: 1000 ms.", s.detectIntervalMs, 100, 10000, 100);
  rows.Toggle(Hash("settings.logging"), L"Keep a local log", L"Record information about shortcuts and typing on this PC.", s.logToFile,
              L"logging file level trace debug info warning error severity");
  if (s.logToFile) {
    static const std::vector<std::wstring> levels{L"Trace", L"Debug", L"Info", L"Warning", L"Error"};
    if (ui.Dropdown(Hash("settings.loglevel"), rows.Field(L"Log level", L"Record events at this level and above. Recommended: Info.", 180, L"trace debug warning error severity"),
                    &s.logLevel, levels)) ctx.host.ConfigChanged(false);
  }
  if (rows.Button(Hash("settings.diag.copy"), L"Diagnostics report", L"Includes file paths, profile name and game window title. Review before sharing.", L"Copy diagnostics", L"clipboard system report"))
    ctx.host.CopyToClipboard(BuildDiagnosticsReport(ctx));
  if (rows.Button(Hash("settings.files"), L"Logs and backups", L"View local files, export a backup or restore your configuration.", L"Open About", L"import profile folder"))
    ctx.host.NavigateTo(PageId::About);
}

void ResetSection(PageContext& ctx, int section) {
  auto& s = ctx.config.settings();
  const Settings d;
  const bool all = section == All;
  if (all || section == General) {
    s.startMinimized = d.startMinimized;
    s.minimizeToTray = d.minimizeToTray;
    s.closeToTray = d.closeToTray;
    s.notifyOnSend = d.notifyOnSend;
    s.autoCheckUpdates = d.autoCheckUpdates;
  }
  if (all || section == Chat) {
    s.enableRadialMenu = d.enableRadialMenu;
    s.radialHotkey = d.radialHotkey;
    s.favoritesWheel = d.favoritesWheel;
    s.radial = d.radial;
    s.allChatKey = d.allChatKey;
    s.teamChatKey = d.teamChatKey;
    s.partyChatKey = d.partyChatKey;
    s.cancelHotkey = d.cancelHotkey;
    s.autoQueue = d.autoQueue;
    s.autoQueueKey = d.autoQueueKey;
    s.autoQueueDelayMs = d.autoQueueDelayMs;
    s.nextProfileHotkey = d.nextProfileHotkey;
    s.prevProfileHotkey = d.prevProfileHotkey;
    s.radialNextWheelButtons = d.radialNextWheelButtons;
    s.radialPrevWheelButtons = d.radialPrevWheelButtons;
    s.radialConfirmButtons = d.radialConfirmButtons;
    s.variantMode = d.variantMode;
    s.rumbleEnabled = d.rumbleEnabled;
    s.rumbleStrengthPercent = d.rumbleStrengthPercent;
    s.controllerNamingStyle = d.controllerNamingStyle;
    s.preferredController = d.preferredController;
    ctx.hotkeys.SetPreferredController(s.preferredController);
  }
  if (all || section == Appearance) {
    s.radialScalePercent = d.radialScalePercent;
    s.radialPositionMode = d.radialPositionMode;
    s.radialOffsetX = d.radialOffsetX;
    s.radialOffsetY = d.radialOffsetY;
    s.radialShowCooldowns = d.radialShowCooldowns;
    ResetAppearanceOptions(ctx);
    if (!all) return;
  }
  if (all || section == Privacy) {
    s.compareOwnMmr = false;
    // Restoring defaults must never opt someone back into sharing data.
    if (!all && UsageAnalytics::Get().Enabled()) ctx.host.SetUsageConsent(false);
  }
  if (all || section == Advanced) {
    const auto stick = s.radial.stick;
    s.radial = d.radial;
    s.radial.stick = stick;
    SetTiming(s, d.timingPreset);
    s.typingMode = d.typingMode;
    s.randomizeTyping = d.randomizeTyping;
    s.adaptiveTyping = d.adaptiveTyping;
    s.focusStabilityMs = d.focusStabilityMs;
    s.retryFailedKeystroke = d.retryFailedKeystroke;
    s.globalCooldownMs = d.globalCooldownMs;
    s.perMessageCooldownMs = d.perMessageCooldownMs;
    s.queueMessages = d.queueMessages;
    s.maxQueueLength = d.maxQueueLength;
    s.maxMessageLength = d.maxMessageLength;
    s.detectIntervalMs = d.detectIntervalMs;
    s.logToFile = d.logToFile;
    s.logLevel = d.logLevel;
  }
  if (all || section == General) {
    if (ctx.host.startWithWindowsActive()) {
      ctx.host.ApplyStartWithWindows(false);
      return;
    }
    s.startWithWindows = false;
  }
  ctx.host.ConfigChanged(all || section == Chat);
}

constexpr const wchar_t* resetNotes[] = {
    L"Restore the default startup, tray, notification and update settings. Bindly will no longer start with Windows.",
    L"Reset wheel buttons, chat keys, shortcuts, stick tuning, message order and vibration, and turn off auto-queue. Bindly will choose a controller automatically. Your profiles and messages stay the same.",
    L"Restore the app theme and wheel style, size and position. Keep your saved looks, controller skins and profile settings.",
    L"Turn off usage reports and comparisons using your player ID. This won't delete past reports or stop opponent rank lookups.",
    L"Restore the default typing speed, stick sensitivity, sending limits, game detection and logging settings. Keep your selected stick and shortcuts.",
    L"Reset all five sections, including shortcuts, wheel style and timing. Turn off Windows startup, MMR comparison and auto-queue. Keep your profiles, messages, saved looks, controller mappings and usage reporting choice."
};

}  // namespace

bool SettingsPage::modalOpen() const {
  return resetSection_ >= 0 || AccentPickerOpen();
}

void SettingsPage::Show(Context& ui, int section, std::wstring_view query) {
  section_ = section;
  query_ = query;
  contentHeight_ = 0;
  ui.ScrollTo(scrollId, 0);
  ui.ClearFocus();
}

void SettingsPage::OpenControls(Context& ui) {
  Show(ui, Chat);
}

void SettingsPage::FocusSearch(Context& ui) {
  ui.SetFocus(searchId, true);
}

void SettingsPage::OpenTroubleshooting(Context& ui) {
  Show(ui, Advanced, L"Fix a problem");
}

void SettingsPage::OpenUpdates(Context& ui) {
  Show(ui, General, L"Updates");
}

void SettingsPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const bool accent = AccentPickerOpen();
  const bool modal = accent || resetSection_ >= 0;
  if (modal) ui.BeginInert();
  Rect area = body.inset(theme::kPagePadding);
  area.w = std::min(area.w, 1000.0f);
  Rect bar = area.CutTop(38);
  if (ui.Button(Hash("settings.help"), bar.CutRight(158), L"Fix a problem", {.icon = icon::kInfo}))
    OpenTroubleshooting(ui);
  bar.CutRight(10);
  if (!query_.empty()) {
    if (ui.Button(Hash("settings.clear"), bar.CutRight(70), L"Clear")) {
      Show(ui, section_);
      FocusSearch(ui);
    }
    bar.CutRight(8);
  }
  if (ui.TextBox(searchId, bar, &query_, {.placeholder = L"Search all settings", .maxLength = 80,
                                         .tooltip = L"Search settings (Ctrl+F)", .icon = icon::kSearch})) {
    contentHeight_ = 0;
    ui.ScrollTo(scrollId, 0);
  }
  if (!query_.empty() && ui.ConsumeKey(VK_ESCAPE)) Show(ui, section_);
  area.CutTop(10);
  auto query = Trim(query_);
  int selected = query.empty() ? section_ : -1;
  if (ui.Segmented(Hash("settings.tabs"), area.CutTop(40), &selected, sections)) {
    Show(ui, selected);
    query.clear();
  }
  area.CutTop(12);
  const float scroll = ui.BeginScroll(scrollId, area, contentHeight_);
  Rows rows{ui, ctx, area.withW(area.w - 14).offset(0, -scroll), query};
  for (int section = General; section < All; ++section) {
    if (query.empty() && section != section_) continue;
    rows.section = section;
    switch (section) {
      case General: DrawGeneral(rows); break;
      case Chat: DrawChat(rows); break;
      case Appearance: DrawAppearance(rows); break;
      case Privacy: DrawPrivacy(rows); break;
      case Advanced: DrawAdvanced(rows); break;
    }

    rows.Group(L"Reset", L"defaults restore settings");
    if (rows.Matches(section == Advanced ? L"Reset section or all settings" : L"Reset section")) {
      rows.height += 16;
      Rect actions = rows.Take(38);
      if (ui.Button(Id2("settings.section.reset", section), actions.CutLeft(222), L"Reset " + sections[section] + L"...",
                    {.variant = ButtonVariant::Outline, .tooltip = resetNotes[section]}))
        resetSection_ = section;
      if (section == Advanced &&
          ui.Button(Hash("settings.reset"), actions.CutRight(182), L"Reset all settings...", {.variant = ButtonVariant::Danger}))
        resetSection_ = All;
    }
  }
  ui.EndScroll();
  if (!rows.height) ui.EmptyState(area, icon::kSearch, L"No matching settings", L"Try a word like button, vibration or lag.");
  if (rows.height != contentHeight_) {
    contentHeight_ = rows.height;
    ui.RequestRepaint();
  }
  if (rows.jump) Show(ui, rows.jumpSection, rows.jump);

  if (!modal) {
    if (modalOpen()) {
      ui.ClearFocus();
      ui.RequestRepaint();
    }
    return;
  }
  ui.EndInert();
  if (accent) {
    ui.Defer([&ui, ctx]() mutable { DrawAccentDialog(ui, ctx); });
    return;
  }

  const bool all = resetSection_ == All;
  const std::wstring title = all ? L"Reset all settings?" : L"Reset " + sections[resetSection_] + L"?";
  Rect dialog = ui.Modal(body, 510, 252, title);
  Rect buttons = dialog.CutBottom(38);
  ui.Text(dialog, resetNotes[resetSection_], {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
  const bool cancel = ui.Button(Hash("settings.reset.cancel"), buttons.CutLeft(112), L"Cancel") || ui.ConsumeKey(VK_ESCAPE);
  const bool confirm = ui.Button(Hash("settings.reset.confirm"), buttons.CutRight(158),
                                 all ? L"Reset all settings" : L"Reset section", {.variant = ButtonVariant::Danger});
  if (confirm && !cancel) ResetSection(ctx, resetSection_);
  if (confirm || cancel) {
    resetSection_ = -1;
    ui.ClearFocus();
    ui.RequestRepaint();
  }
}

}  // namespace chatter::ui
