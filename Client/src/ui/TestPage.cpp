#include "ui/Pages.h"

#include <algorithm>
#include <string_view>
#include <vector>

#include "game/Playlists.h"
#include "input/KeyNames.h"

namespace chatter::ui {
namespace {

void DrawDiagnostics(Context& ui, Rect area, PageContext& ctx, const TestSnapshot& output,
                     const ExecStatus& status) {
  const auto live = ctx.opponents.Snapshot();
  const auto timing = L"Game cooldown: " + std::to_wstring(status.globalCooldownRemainingMs) +
                      L" ms   ·   Queued: " + std::to_wstring(status.queueDepth);
  const auto stats = std::wstring(L"Stats API: ") + (live.statsConnected ? L"connected" : L"offline") +
                     L"   ·   Team: " + (live.localTeamKnown ? std::to_wstring(live.localTeam) : L"unknown") +
                     L"   ·   Opponents: " + std::to_wstring(live.opponents.size());
  const auto rank = L"Rank API: " + (live.rankLookupConfigured ? live.rankSource : std::wstring(L"off")) +
                    L"   ·   Playlist: " + game::PlaylistName(live.playlistId);
  const float width = std::min(area.w - 18, 810.0f);
  struct Line {
    std::wstring_view text;
    FontRole font;
    D2D1_COLOR_F color;
    float top, height;
  };
  std::vector<Line> lines;
  lines.reserve(22 + output.notes.size());
  float height = 0;
  auto add = [&](std::wstring_view text, FontRole font = FontRole::Body,
                 D2D1_COLOR_F color = theme::kTextDim) {
    if (text.empty()) return;
    if (height && font == FontRole::Heading) height += 14;
    if (font == FontRole::BodyStrong) height += 6;
    const float h = ui.Measure(text, font, width, true).height + 2;
    lines.push_back({text, font, color, height, h});
    height += h + 6;
  };
  add(L"Practice log", FontRole::Heading, theme::kText);
  add(timing);
  add(ctx.chat.lastBlockText(), FontRole::Body, theme::kWarning);
  if (output.notes.empty()) add(L"Choose a message on the wheel to see how Bindly handles it.");
  for (auto it = output.notes.rbegin(); it != output.notes.rend(); ++it) add(*it, FontRole::Small);

  // A connected socket alone does not mean the game is reporting a roster.
  add(L"Live opponent data", FontRole::Heading, theme::kText);
  add(stats, FontRole::Body, live.statsConnected && live.localTeamKnown ? theme::kSuccess : theme::kTextDim);
  add(rank);
  add(live.status);
  add(live.rankStatus);
  add(L"Only messages that use match data need this connection. If the Stats API is offline, set PacketSendRate=5 and Port=49123 in Rocket League's TAGame\\Config\\TAStatsAPI.ini, then restart the game. Rank lookups use player IDs once opponents join a match.");

  add(L"Typing and timing", FontRole::Heading, theme::kText);
  add(L"Missing the first letters?", FontRole::BodyStrong, theme::kText);
  add(L"In Settings, increase the delay after opening chat so the text box has time to appear.");
  add(L"Letters missing or out of order?", FontRole::BodyStrong, theme::kText);
  add(L"Increase the delay between characters. Try 20 ms to start.");
  add(L"The message appears but never sends?", FontRole::BodyStrong, theme::kText);
  add(L"Increase the delay before Bindly presses Enter.");
  add(L"Repeated letters or unexpected shortcuts?", FontRole::BodyStrong, theme::kText);
  add(L"Release any held keys while Bindly types. Try less variation in the typing delay.");
  add(L"Can't see the wheel in a match?", FontRole::BodyStrong, theme::kText);
  add(L"Switch back to Rocket League. If the wheel is still hidden, try borderless or windowed mode.");

  const float y = area.y - ui.BeginScroll(Hash("practice.diagnostics"), area, height);
  for (const auto& line : lines) {
    ui.Text({area.x, y + line.top, width, line.height}, line.text,
            {line.font, line.color, Align::Left, false, true, false});
  }
  ui.EndScroll();
}

uint32_t DrawMessages(Context& ui, Rect area, const QuickChatWheel& wheel) {
  constexpr float pitch = 60;
  float y = area.y - ui.BeginScroll(Hash("practice.messages"), area, pitch * wheel.slots.size());
  uint32_t chosen = 0;
  for (size_t i = 0; i < wheel.slots.size(); ++i) {
    const auto& slot = wheel.slots[i];
    Rect row{area.x, y, area.w - 14, pitch};
    y += pitch;
    const auto& message = slot.primaryMessage();
    const std::wstring description = RadialSectorName(i) + L"   ·   " + ChannelShortName(slot.channel) +
        (slot.variantCount() > 1 ? L"   ·   " + std::to_wstring(slot.variantCount()) + L" versions" : L"");
    Rect control = ui.FieldRow(row, message.empty() ? slot.name : message, description, 78);
    if (ui.Button(Id2("practice.try", slot.id), control.centeredV(40),
                  !slot.enabled ? L"Off" : !slot.hasMessage() ? L"Empty" : L"Try",
                  {.enabled = slot.enabled && slot.hasMessage(),
                   .tooltip = message.empty() ? slot.name.c_str() : message.c_str()})) chosen = slot.id;
  }
  ui.EndScroll();
  return chosen;
}

void DrawOutput(Context& ui, Rect area, PageContext& ctx, const TestSnapshot& output,
                const ExecStatus& status) {
  ui.Panel(area);
  area = area.inset(16);
  Rect toolbar = area.CutBottom(40);
  if (ui.Button(Hash("practice.cancel"), toolbar.CutLeft(94), L"Cancel",
                {.enabled = status.busy, .tooltip = L"Cancel the current message and clear the queue"}))
    ctx.chat.CancelCurrent(true);
  if (ui.Button(Hash("practice.clear"), toolbar.CutRight(88), L"Clear",
                {.variant = ButtonVariant::Ghost, .enabled = !status.busy && !output.active &&
                    (!output.header.empty() || !output.notes.empty()), .tooltip = L"Clear the practice message and log"}))
    ctx.chat.ClearTest();
  area.CutBottom(8);
  const bool complete = !status.busy && !output.active && !output.aborted && !output.text.empty();
  const auto color = complete ? theme::kSuccess : output.aborted ? theme::kWarning : theme::kText;
  ui.Text(area.CutTop(26), status.busy ? L"Trying your message…" : output.aborted ? L"Practice cancelled" :
            complete ? L"That worked!" : L"Practice message", {FontRole::Heading, color});
  if (!output.header.empty()) ui.Text(area.CutTop(24), output.header, {FontRole::Small, theme::kTextDim});
  if (status.busy && status.totalChars > 0) {
    ui.ProgressBar(area.CutBottom(3), static_cast<float>(status.typedChars) / status.totalChars, theme::kAccent);
    area.CutBottom(6);
  }
  if (output.text.empty()) {
    ui.Text(area, status.busy ? L"Waiting to type…" : L"Your message will appear here.",
            {FontRole::Body, theme::kTextDim, Align::Left, true, true});
    return;
  }
  const float width = area.w - 14;
  const float height = ui.Measure(output.text, FontRole::BodyStrong, width, true).height + 4;
  const auto scroll = Hash("practice.output");
  if (output.active && height > area.h) ui.ScrollTo(scroll, height - area.h);
  const float y = area.y - ui.BeginScroll(scroll, area, height);
  ui.Text({area.x, y, width, height}, output.text, {FontRole::BodyStrong, theme::kText, Align::Left, false, true, false});
  ui.EndScroll();
}

}  // namespace

const QuickChatWheel& TestPage::PickWheel(Context& ui, Rect bar, const Profile& profile,
                                         size_t& index, Id widgetId) {
  const size_t count = profile.wheels.size();
  index = std::min(index, count - 1);
  if (count > 1) {
    if (ui.IconButton(Id2("picker.previous", widgetId), bar.CutLeft(40), icon::kLeft,
                      {.variant = ButtonVariant::Ghost, .tooltip = L"Previous wheel"}) || ui.ConsumeKey(VK_LEFT))
      index = index ? index - 1 : count - 1;
    if (ui.IconButton(Id2("picker.next", widgetId), bar.CutRight(40), icon::kRight,
                      {.variant = ButtonVariant::Ghost, .tooltip = L"Next wheel"}) || ui.ConsumeKey(VK_RIGHT))
      index = (index + 1) % count;
    ui.Text(bar.CutBottom(18), std::to_wstring(index + 1) + L" of " + std::to_wstring(count),
            {FontRole::Small, theme::kTextDim, Align::Center});
  }
  const auto& wheel = profile.wheels[index];
  ui.Text(bar, wheel.name, {FontRole::Heading, theme::kText, Align::Center});
  return wheel;
}

uint32_t TestPage::DrawWheel(Context& ui, const Rect& box, const QuickChatWheel& wheel,
                             Id widgetId, int selected, bool editing) {
  const auto& in = ui.input();
  // Button consumes pointer transitions. Preserve the original press for the whole wedge.
  const bool pointerPress = in.leftPressed;
  const bool pointerRelease = in.leftReleased;
  const float radius = std::min(box.w, box.h) * .48f;
  const WheelGeometry g{box.cx(), box.cy(), radius * .4f, radius, radius * .71f, radius * .46f, radius * .24f};
  const bool interactive = selected < 0 && ui.interactive();
  const int hover = interactive && in.mouseInside ? SectorAtPoint(g, in.mouseX, in.mouseY) : kWheelNoSector;
  const auto count = std::min(wheel.slots.size(), kRadialSectorCount);
  int current = selected >= 0 ? selected : hover;
  WheelArt::Sectors sectors{};
  for (size_t i = 0; i < count; ++i) {
    const auto& slot = wheel.slots[i];
    sectors[i].occupied = true;
    sectors[i].available = slot.enabled && slot.hasMessage();
    if (interactive && hover < 0 && ui.HasFocus(Id2("practice.sector", widgetId + i))) current = static_cast<int>(i);
  }
  if (current >= 0 && static_cast<size_t>(current) < sectors.size()) sectors[current].selected = true;
  ui.Wheel(g.cx, g.cy, radius, sectors);
  uint32_t clicked = 0;
  for (size_t i = 0; i < sectors.size(); ++i) {
    const auto label = SectorCardBox(g, static_cast<int>(i));
    const Rect rect{label.x, label.y, label.w, label.h};
    if (i >= count) {
      ui.Text(rect, L"Empty", {FontRole::Small, theme::kTextDim, Align::Center});
      continue;
    }
    const auto& slot = wheel.slots[i];
    const auto& text = slot.primaryMessage();
    if (interactive && (editing || sectors[i].available)) {
      // The label is a normal tab stop. The rest of the wedge uses angular hit testing.
      const bool pressed = ui.Button(Id2("practice.sector", widgetId + i), rect, L"",
                                     {.variant = ButtonVariant::Ghost, .tooltip = text.empty() ? slot.name.c_str() : text.c_str()});
      if ((pressed && !pointerRelease) || (hover == static_cast<int>(i) && pointerPress)) clicked = slot.id;
    }
    ui.Text(rect, !slot.enabled ? L"Off" : !sectors[i].available ? L"Empty" : slot.name,
            {radius < 205 ? FontRole::SmallStrong : FontRole::BodyStrong,
             sectors[i].available ? theme::kText : theme::kTextDim, Align::Center, true, true});
  }
  Rect hub{g.cx - radius * .33f, g.cy - radius * .22f, radius * .66f, radius * .44f};
  if (current >= 0 && static_cast<size_t>(current) < count) {
    const auto& slot = wheel.slots[current];
    const auto& text = slot.primaryMessage();
    ui.Text(hub.CutBottom(19), slot.enabled ? ChannelDisplayName(slot.channel) : L"Disabled",
            {FontRole::Small, theme::kTextDim, Align::Center});
    ui.Text(hub, text.empty() ? slot.name : text,
            {FontRole::BodyStrong, theme::kText, Align::Center, true, true});
  } else {
    ui.Text(hub, editing ? L"Click to edit" : L"Pick a message",
            {FontRole::BodyStrong, theme::kText, Align::Center, true, true});
  }
  return clicked;
}

void TestPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  const bool enabled = ctx.chat.testMode();
  Rect top = area.CutTop(62);
  const bool escape = ui.ConsumeKey(VK_ESCAPE);
  if (ui.Button(Hash("practice.exit"), top.CutRight(148).centeredV(40),
                enabled ? L"Exit practice" : L"Start practice",
                {.variant = ButtonVariant::Primary, .icon = enabled ? icon::kClose : icon::kPlay,
                 .tooltip = enabled ? L"Stop practice and return home. Esc" : L"Keep all messages inside Bindly"}) ||
      (escape && !advanced_)) {
    advanced_ = false;
    if (enabled) {
      ctx.chat.SetTestMode(false);
      ctx.host.ConfigChanged(true);
      ctx.host.NavigateTo(PageId::Dashboard);
    } else if (escape) {
      ctx.host.NavigateTo(PageId::Dashboard);
    } else {
      ctx.chat.SetTestMode(true);
      ctx.host.ConfigChanged(true);
    }
    return;
  }
  top.CutRight(10);
  if (ui.Button(Hash("practice.advanced"), top.CutRight(140).centeredV(40),
                advanced_ ? L"Back to wheel" : L"Advanced",
                {.variant = ButtonVariant::Outline, .icon = advanced_ ? icon::kLeft : icon::kSettings}) || escape) {
    advanced_ = !advanced_;
    ui.ClearFocus();
    ui.RequestRepaint();
  }
  top.CutRight(12);
  ui.Icon(top.CutLeft(36), icon::kShield, enabled ? theme::kSuccess : theme::kWarning, FontRole::IconLarge);
  top.CutLeft(8);
  ui.Text(top.CutTop(28), enabled ? L"Practice is on" : L"Practice is off", {FontRole::Title});
  ui.Text(top, enabled ? L"Messages stay in Bindly until you exit practice." : L"Start practice before trying any controls.",
          {FontRole::Body, theme::kTextDim, Align::Left, true, true});
  area.CutTop(10);
  ui.HLine(area.x, area.right(), area.y);
  area.CutTop(16);
  const auto status = ctx.chat.Status();
  const auto output = ctx.chat.TestState();
  if (advanced_) {
    DrawDiagnostics(ui, area, ctx, output, status);
    return;
  }
  auto& settings = ctx.config.settings();
  const auto* profile = ctx.config.activeProfile();
  if (!profile || profile->wheels.empty()) {
    ui.EmptyState(area, icon::kChat, L"No wheels to try", L"Add a wheel or switch to a profile with messages.");
    if (ui.Button(Hash("practice.create"), {area.cx() - 80, area.cy() + 54, 160, 40}, L"Open my wheels"))
      ctx.host.NavigateTo(PageId::QuickChats);
    return;
  }
  if (profileId_ != profile->id) {
    profileId_ = profile->id;
    wheel_ = static_cast<size_t>(ResolveRadialStartWheel(settings, profile));
  }
  Rect side = area.CutRight(std::clamp(area.w * .39f, 314.0f, 550.0f));
  area.CutRight(theme::kSectionGap);
  const auto& wheel = PickWheel(ui, area.CutTop(44), *profile, wheel_, Hash("practice.wheel"));
  Rect tools = area.CutBottom(44);
  if (ui.Button(Hash("practice.list"), tools.CutLeft(140).centeredV(40), list_ ? L"Show wheel" : L"Message list",
                {.variant = ButtonVariant::Ghost, .icon = list_ ? icon::kGrid : icon::kList})) list_ = !list_;
  if (ui.Button(Hash("practice.edit"), tools.CutRight(130).centeredV(40), L"Edit wheels",
                {.variant = ButtonVariant::Ghost, .icon = icon::kEdit})) ctx.host.NavigateTo(PageId::QuickChats);

  const bool canTry = enabled && settings.quickChatEnabled;
  uint32_t chosen = 0;
  if (!canTry) {
    ui.EmptyState(area, icon::kShield, L"Wheel paused",
                  enabled ? L"Turn on quick chat to try this wheel." : L"Start practice to try this wheel.");
  } else if (wheel.slots.empty()) {
    ui.EmptyState(area, icon::kChat, L"This wheel is empty", L"Choose another wheel or add a message in My wheels.");
  } else if (list_) {
    chosen = DrawMessages(ui, area, wheel);
  } else {
    chosen = DrawWheel(ui, area, wheel, Hash("practice.canvas"));
  }
  if (chosen && ctx.chat.testMode()) {
    const auto result = ctx.chat.Trigger(chosen, TriggerSource::Ui);
    if (!result.accepted) ctx.host.Toast(BlockReasonText(result.reason), ToastKind::Warning);
    ctx.host.RequestRepaint();
  }

  if (!canTry) {
    ui.SectionHeading(side.CutTop(30), enabled ? L"Quick chat is paused" : L"Start practice first");
    if (enabled) {
      ui.Text(side.CutTop(50), L"Turning it on also enables quick chat in the game after you exit practice.",
              {FontRole::Body, theme::kTextDim, Align::Left, true, true});
      if (ui.Button(Hash("practice.enable"), side.CutTop(40).withW(170), L"Turn on quick chat")) {
        settings.quickChatEnabled = true;
        ctx.host.ConfigChanged(true);
      }
    }
    return;
  }
  ui.SectionHeading(side.CutTop(28), list_ ? L"Choose Try next to a message" : L"Click a message on the wheel");
  const bool gamepad = settings.radialHotkey.isGamepad();
  const auto key = HotkeyDisplay(settings.radialHotkey, settings.controllerNamingStyle);
  const auto stick = ResolveRadialTuning(settings, profile).stick == RadialStick::Left ? L"left" : L"right";
  const auto& shortcuts = ctx.hotkeys.status();
  const bool bound = std::any_of(shortcuts.begin(), shortcuts.end(), [](const HotkeyStatus& s) {
    return s.kind == HotkeyKind::RadialMenu && s.registered;
  });
  std::wstring instructions;
  if (!settings.enableRadialMenu || !bound)
    instructions = L"To use your shortcut too, turn on the wheel and check its button in Settings.";
  else if (gamepad && !ctx.hotkeys.ConnectedGamepadCount())
    instructions = L"You can also connect a controller and hold " + key + L" to open the wheel.";
  else if (gamepad)
    instructions = L"Or hold " + key + L", aim with the " + stick + L" stick, then release the button. Center the stick first to cancel.";
  else
    instructions = L"Or press " + key + L" to open the wheel and click a message. Right-click to cancel.";
  ui.Text(side.CutTop(std::clamp(side.h * .20f, 76.0f, 98.0f)), instructions,
          {FontRole::Body, theme::kTextDim, Align::Left, false, true});
  side.CutTop(6);
  DrawOutput(ui, side, ctx, output, status);
}

}  // namespace chatter::ui
