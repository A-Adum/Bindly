#include "ui/Pages.h"

#include <algorithm>

#include "input/KeyNames.h"
#include "input/RadialControls.h"

namespace chatter::ui {
namespace {

bool HasMessages(const Profile& profile) {
  for (const auto& wheel : profile.wheels)
    for (const auto& slot : wheel.slots)
      if (slot.enabled && slot.hasMessage()) return true;
  return false;
}

void DrawExecution(Context& ui, Rect bar, PageContext& ctx, bool practice) {
  const auto status = ctx.chat.Status();
  if (status.busy && ui.Button(Hash("home.cancel"), bar.CutRight(84).centeredV(40), L"Cancel",
                               {.variant = ButtonVariant::Outline})) ctx.chat.CancelCurrent(true);
  std::wstring text;
  float progress = 0;
  switch (status.phase) {
    case ExecPhase::OpeningChat:
      text = std::wstring(L"Opening ") + ChannelDisplayName(status.channel);
      progress = .1f;
      break;
    case ExecPhase::Typing:
      text = L"Typing " + std::to_wstring(status.typedChars) + L" of " + std::to_wstring(status.totalChars) + L" characters";
      if (status.totalChars > 0) progress = .1f + .75f * status.typedChars / status.totalChars;
      break;
    case ExecPhase::WaitingBeforeSend: text = L"Finishing the message…"; progress = .9f; break;
    case ExecPhase::Sending: text = practice ? L"Finishing practice…" : L"Sending…"; progress = .98f; break;
    case ExecPhase::Complete: text = L"Message complete"; progress = 1; break;
    case ExecPhase::Cancelled: text = L"Message cancelled"; break;
    case ExecPhase::Cooldown:
      text = L"Cooldown: " + std::to_wstring(status.globalCooldownRemainingMs) + L" ms";
      if (status.globalCooldownTotalMs > 0)
        progress = static_cast<float>(status.globalCooldownRemainingMs) / status.globalCooldownTotalMs;
      break;
    case ExecPhase::Idle:
      text = std::to_wstring(practice ? ctx.chat.testSentCount() : ctx.chat.sentCount()) +
             (practice ? L" practiced" : L" sent") + L"   ·   " +
             std::to_wstring(practice ? ctx.chat.testAbortedCount() : ctx.chat.abortedCount()) + L" cancelled";
      break;
  }
  bar = bar.inset(10, 0);
  if (progress > 0) ui.ProgressBar(bar.CutBottom(3), progress, theme::kAccent);
  ui.Text(bar, text, {FontRole::Body, theme::kTextDim});
}

void DrawActivity(Context& ui, Rect area, PageContext& ctx) {
  Rect heading = area.CutTop(40);
  ui.SectionHeading(heading.CutLeft(180), L"Recent activity");
  const auto& bindings = ctx.hotkeys.status();
  const auto count = std::count_if(bindings.begin(), bindings.end(), [](const HotkeyStatus& s) { return s.registered; });
  ui.Text(heading, std::to_wstring(count) + L" of " + std::to_wstring(bindings.size()) + L" shortcuts active",
          {FontRole::Body, theme::kTextDim, Align::Right});
  const auto history = ctx.chat.GetActivityHistory();
  if (history.empty()) {
    ui.EmptyState(area, icon::kClock, L"No activity yet", L"Messages and practice attempts from this session will appear here.");
    return;
  }
  constexpr float pitch = 62;
  float y = area.y - ui.BeginScroll(Hash("home.events"), area, pitch * history.size());
  for (const auto& entry : history) {
    Rect row{area.x, y, area.w - 16, pitch};
    y += pitch;
    if (row.intersect(area).empty()) continue;
    ui.HLine(row.x, row.right(), row.bottom());
    ui.Text(row.CutLeft(92), entry.time, {FontRole::Mono, theme::kTextDim});
    const auto color = entry.kind == ActivityKind::Sent ? theme::kSuccess :
                       entry.kind == ActivityKind::Simulated ? theme::kAccentText : theme::kWarning;
    ui.Text(row.CutRight(row.w * .49f), entry.status, {FontRole::BodyStrong, color, Align::Right, true, true});
    row.CutRight(16);
    ui.Text(row.CutTop(31), entry.slotName, {FontRole::BodyStrong});
    ui.Text(row, entry.profileName + L"   ·   " + entry.channel + L"   ·   " + entry.source,
            {FontRole::Small, theme::kTextDim, Align::Left, false});
  }
  ui.EndScroll();
}

}  // namespace

void DashboardPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  auto& settings = ctx.config.settings();
  const auto* profile = ctx.config.activeProfile();
  const bool practice = ctx.chat.testMode();
  const auto game = ctx.game.Snapshot();
  const bool gamepad = settings.radialHotkey.isGamepad();
  const bool connected = ctx.hotkeys.ConnectedGamepadCount() > 0;
  bool missingPreferred = false;
  if (connected && !settings.preferredController.empty() && settings.preferredController != L"auto") {
    const auto devices = ctx.hotkeys.ConnectedControllers();
    missingPreferred = std::none_of(devices.begin(), devices.end(), [&](const ControllerDeviceInfo& device) {
      return device.name == settings.preferredController;
    });
  }
  const bool padReady = connected && !missingPreferred;
  const bool hasMessages = profile && HasMessages(*profile);
  const auto button = HotkeyDisplay(settings.radialHotkey, settings.controllerNamingStyle);
  const auto& bindings = ctx.hotkeys.status();
  const bool bound = std::any_of(bindings.begin(), bindings.end(), [](const HotkeyStatus& s) {
    return s.kind == HotkeyKind::RadialMenu && s.registered;
  });
  const auto conflict = std::find_if(bindings.begin(), bindings.end(), [](const HotkeyStatus& s) { return !s.registered; });
  const auto nav = ValidateRadialControls({gamepad, settings.radialHotkey.gamepadButtons,
      ResolveRadialNextButtons(settings, profile), ResolveRadialPrevButtons(settings, profile),
      settings.radialConfirmButtons, profile && profile->wheels.size() > 1});
  const bool wheelReady = settings.enableRadialMenu && bound && nav == RadialControlIssue::None;

  Rect banner = area.CutTop(std::clamp(area.h * .19f, 98.0f, 126.0f));
  ui.Panel(banner);
  banner = banner.inset(20, 10);
  const wchar_t* title = L"Ready to play";
  std::wstring tip;
  auto color = theme::kWarning;
  auto glyph = icon::kWarning;
  auto action = [&](const wchar_t* name) {
    Rect control = banner.CutRight(166).centeredV(40);
    banner.CutRight(16);
    return ui.Button(Hash("home.resolve"), control, name, {.variant = ButtonVariant::Outline});
  };
  if (practice) {
    title = L"Practice is on";
    tip = L"Messages stay in Bindly. Exit practice when you're ready to play.";
    color = theme::kAccentText;
    glyph = icon::kShield;
    if (action(L"Exit practice")) {
      ctx.chat.SetTestMode(false);
      ctx.host.ConfigChanged(true);
    }
  } else if (!settings.quickChatEnabled) {
    title = L"Quick chat is paused";
    tip = L"Your wheels are saved. Turn quick chat on to use them again.";
    if (action(L"Turn on quick chat")) {
      settings.quickChatEnabled = true;
      ctx.host.ConfigChanged(true);
    }
  } else if (!profile) {
    title = L"Choose a profile";
    tip = L"Each profile has its own wheels and messages.";
    if (action(L"Choose profile")) ctx.host.NavigateTo(PageId::Profiles);
  } else if (!hasMessages) {
    title = L"Add a message to play";
    tip = L"This profile has no enabled messages. Add one or choose another profile.";
    if (action(L"Add a message")) ctx.host.NavigateTo(PageId::QuickChats);
  } else if (!settings.enableRadialMenu) {
    title = L"The wheel is off";
    tip = L"Turn it on to open your messages in Rocket League.";
    if (action(L"Turn on wheel")) {
      settings.enableRadialMenu = true;
      ctx.host.ConfigChanged(true);
    }
  } else if (!bound) {
    title = L"Choose another wheel button";
    tip = button.empty() ? L"Choose a button or key to open your wheel." : button + L" isn't available. It may already open another action.";
    if (action(L"Change button")) {
      if (gamepad) ctx.host.EditRadialBinding(settings);
      else ctx.host.OpenControls();
    }
  } else if (conflict != bindings.end()) {
    title = L"A shortcut needs attention";
    tip = HotkeyDisplay(conflict->key, settings.controllerNamingStyle) + L" isn't available. Choose a different shortcut in Settings.";
    if (action(L"Check shortcuts")) ctx.host.OpenControls();
  } else if (nav != RadialControlIssue::None) {
    title = L"Check your wheel controls";
    tip = RadialControlIssueText(nav);
    const bool local = profile->radial.overrideNav && nav != RadialControlIssue::ConfirmIsActivation;
    if (action(local ? L"Profile controls" : L"Check controls")) {
      if (local) ctx.host.NavigateTo(PageId::Profiles);
      else ctx.host.OpenControls();
    }
  } else if (gamepad && !padReady) {
    title = missingPreferred ? L"Your selected controller is offline" : L"Connect a controller";
    tip = missingPreferred ? L"Reconnect it or let Bindly use any connected controller." :
                             L"Plug it in or pair it with Windows. You can practice with a mouse in the meantime.";
    glyph = icon::kGame;
    if (missingPreferred && action(L"Use any controller")) {
      settings.preferredController = L"auto";
      ctx.host.ConfigChanged(true);
    }
  } else if (!game.running) {
    title = L"You're set up";
    tip = L"Launch Rocket League to play. Keep Bindly running in the background.";
    color = theme::kSuccess;
    glyph = icon::kCheckCircle;
  } else if (!game.foreground) {
    title = L"Switch back to Rocket League";
    tip = L"Bindly only sends messages while you're in the game.";
    color = theme::kAccentText;
    glyph = icon::kGame;
  } else {
    const auto stick = ResolveRadialTuning(settings, profile).stick == RadialStick::Left ? L"left" : L"right";
    tip = gamepad ? L"Hold " + button + L", aim with the " + stick + L" stick, then release to send." :
                    L"Press " + button + L" and click a message to send it.";
    color = theme::kSuccess;
    glyph = icon::kCheckCircle;
  }
  Rect mark = banner.CutLeft(44);
  ui.FillCircle(mark.cx(), mark.cy(), 22, WithAlpha(color, .12f));
  ui.Icon(mark, glyph, color, FontRole::IconLarge);
  banner.CutLeft(16);
  banner = banner.centeredV(74);
  ui.Text(banner.CutTop(32), title, {FontRole::Title});
  ui.Text(banner, tip, {FontRole::Body, theme::kTextDim, Align::Left, true, true});

  Rect footer = area.CutBottom(54);
  ui.HLine(footer.x, footer.right(), footer.y);
  footer.CutTop(10);
  if (ui.Button(Hash("home.activity"), footer.CutLeft(168).centeredV(40), activity_ ? L"Back to Home" : L"Recent activity",
                {.variant = ButtonVariant::Ghost, .active = activity_, .icon = activity_ ? icon::kLeft : icon::kClock}) ||
      (activity_ && ui.ConsumeKey(VK_ESCAPE))) {
    activity_ = !activity_;
    ui.ClearFocus();
    ui.RequestRepaint();
  }
  if (ui.Button(Hash("home.setup"), footer.CutRight(172).centeredV(40), L"Run setup again",
                {.variant = ButtonVariant::Ghost, .icon = icon::kRefresh, .tooltip = L"Review your controls without replacing your profiles"}))
    ctx.host.ShowOnboarding();
  DrawExecution(ui, footer, ctx, practice);
  area.CutTop(12);
  area.CutBottom(12);
  if (activity_) {
    DrawActivity(ui, area, ctx);
    return;
  }

  Rect preview = area.CutRight(std::min(area.w - 408, area.w * .48f));
  area.CutRight(20);
  ui.VLine(preview.x, preview.y, preview.bottom());
  preview.CutLeft(18);
  const float rowH = std::clamp((area.h - 62) / 4, 56.0f, 94.0f);
  area = area.centeredV(rowH * 4 + 62);
  auto row = [&](const wchar_t* name, std::wstring_view value, D2D1_COLOR_F state,
                 Id id, const wchar_t* label, bool divider = true) {
    Rect line = area.CutTop(rowH);
    ui.StatusDot(line.x + 8, line.cy(), state);
    line.CutLeft(26);
    Rect control = ui.FieldRow(line, name, value, 146, divider);
    return ui.Button(id, control.centeredV(40), label, {.variant = ButtonVariant::Ghost, .align = Align::Right});
  };
  const auto padName = padReady ? ctx.hotkeys.ConnectedGamepadName() : missingPreferred ? L"Selected controller offline" :
                       gamepad ? L"Not connected" : L"Optional for keyboard controls";
  if (row(L"Controller", padName, padReady ? theme::kSuccess : gamepad ? theme::kWarning : theme::kTextDim,
          Hash("home.controller"), L"Controller settings")) ctx.host.NavigateTo(PageId::Calibration);
  const auto wheelLabel = !settings.enableRadialMenu ? std::wstring(L"Off") :
      !bound ? std::wstring(L"Shortcut unavailable") : (gamepad ? L"Hold " : L"Press ") + button;
  if (row(L"Open wheel", wheelLabel, wheelReady ? theme::kSuccess : theme::kWarning,
          Hash("home.button"), L"Change button")) ctx.host.OpenControls();
  if (row(L"Rocket League", game.foreground ? L"In focus" : game.running ? L"In the background" : L"Not running",
          game.foreground ? theme::kSuccess : theme::kTextDim, Hash("home.game"),
          game.running && !game.foreground ? L"Switch to game" : L"Check again")) {
    if (game.running && !game.foreground) {
      HWND gameWindow = ctx.game.Window();
      if (gameWindow && IsIconic(gameWindow)) ShowWindowAsync(gameWindow, SW_RESTORE);
      if (!gameWindow || !SetForegroundWindow(gameWindow))
        ctx.host.Toast(L"Use Alt+Tab to switch to Rocket League.");
    } else {
      ctx.game.Invalidate();
      ctx.host.Toast(ctx.game.IsRunning() ? L"Rocket League is running." : L"Rocket League isn't running yet.");
    }
  }
  if (row(L"Active profile", profile ? profile->name : L"None", hasMessages ? theme::kSuccess : theme::kWarning,
          Hash("home.profiles"), L"Manage profiles", false)) ctx.host.NavigateTo(PageId::Profiles);
  area.CutTop(16);
  if (ui.Button(Hash("home.edit"), area.CutLeft(174).centeredV(42), L"Edit my wheels",
                {.variant = ButtonVariant::Primary, .icon = icon::kEdit})) ctx.host.NavigateTo(PageId::QuickChats);
  area.CutLeft(12);
  if (ui.Button(Hash("home.practice"), area.CutLeft(172).centeredV(42), practice ? L"Back to practice" : L"Practice",
                {.variant = ButtonVariant::Outline, .icon = icon::kPlay,
                 .tooltip = L"Try your wheel without sending anything to Rocket League"})) ctx.host.NavigateTo(PageId::TestMode);

  if (!profile || profile->wheels.empty()) {
    ui.EmptyState(preview, icon::kChat, L"No wheels yet", L"Open My wheels to create one.");
    return;
  }
  if (profileId_ != profile->id) {
    profileId_ = profile->id;
    wheel_ = static_cast<size_t>(ResolveRadialStartWheel(settings, profile));
  }
  const auto& wheel = TestPage::PickWheel(ui, preview.CutTop(44), *profile, wheel_, Hash("home.wheel"));
  if (wheel.slots.empty()) {
    ui.EmptyState(preview, icon::kChat, L"Empty wheel", L"Open My wheels to add messages.");
  } else if (const auto slot = TestPage::DrawWheel(ui, preview, wheel, Hash("home.canvas"), -1, true)) {
    ctx.host.EditSlot(slot);
  }
}

}  // namespace chatter::ui
