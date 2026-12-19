#include "ui/Pages.h"

#include <algorithm>
#include <vector>

#include "app/App.h"
#include "core/StringUtil.h"

namespace chatter::ui {

void DashboardPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);

  const auto game = ctx.game.Snapshot();
  const auto execution = ctx.chat.Status();
  const bool test = ctx.chat.testMode();
  const auto failures = ctx.hotkeys.failureCount();
  const bool connected = ctx.hotkeys.ConnectedGamepadCount() > 0;
  const auto sent = test ? ctx.chat.testSentCount() : ctx.chat.sentCount();
  const auto cancelled = test ? ctx.chat.testAbortedCount() : ctx.chat.abortedCount();

  Rect stats = area.CutTop(58);
  const float pitch = stats.w / 4;
  auto metric = [&](const wchar_t* name, std::wstring_view value, D2D1_COLOR_F color) {
    Rect block = stats.CutLeft(pitch);
    if (block.x > area.x) {
      ui.VLine(block.x, block.y + 6, block.bottom() - 8);
      block.CutLeft(18);
    }
    block.CutRight(10);
    ui.SectionLabel(block.CutTop(20), name);
    ui.Text(block.CutTop(26), value, {FontRole::Heading, color});
  };
  metric(L"Rocket League", test ? L"Test mode" : game.foreground ? L"Focused" : game.running ? L"In background" : L"Not running",
         test ? theme::kWarning : game.foreground ? theme::kSuccess : theme::kText);
  metric(L"Controller", connected ? ctx.hotkeys.ConnectedGamepadName() : L"Not connected", theme::kText);
  metric(L"Bindings", failures ? std::to_wstring(failures) + L" conflicts" :
         std::to_wstring(ctx.hotkeys.status().size()) + L" registered", failures ? theme::kWarning : theme::kText);
  metric(test ? L"Simulation" : L"This session", std::to_wstring(sent) + L" sent  ·  " +
         std::to_wstring(cancelled) + L" cancelled", theme::kText);
  ui.HLine(area.x, area.right(), area.y);
  Rect controls = area.CutTop(54);
  auto& settings = ctx.config.settings();
  if (ui.Button(Hash("dashboard.pad.editor"), controls.CutRight(144).centeredV(28), L"Radial binding",
                {.variant = ButtonVariant::Outline})) {
    ctx.host.EditRadialBinding(settings);
  }
  controls.CutRight(12);
  std::wstring phaseLabel;
  D2D1_COLOR_F phaseColor = theme::kText;
  float progressVal = 0.0f;

  switch (execution.phase) {
    case ExecPhase::OpeningChat:
      phaseLabel = L"Opening chat channel (" + std::wstring(ChannelDisplayName(execution.channel)) + L")…";
      phaseColor = theme::kAccentText;
      progressVal = 0.15f;
      break;
    case ExecPhase::Typing: {
      phaseLabel = L"Typing: " + execution.slotName + L" (" +
                   std::to_wstring(execution.typedChars) + L" / " +
                   std::to_wstring(execution.totalChars) + L" characters)";
      phaseColor = theme::kAccentText;
      progressVal = execution.totalChars > 0 ? (static_cast<float>(execution.typedChars) / execution.totalChars * 0.70f + 0.15f) : 0.5f;
      break;
    }
    case ExecPhase::WaitingBeforeSend:
      phaseLabel = L"Waiting pre-send delay for " + execution.slotName + L"…";
      phaseColor = theme::kAccentText;
      progressVal = 0.88f;
      break;
    case ExecPhase::Sending:
      phaseLabel = L"Sending message: " + execution.slotName + L" (Pressing Enter)";
      phaseColor = theme::kAccentText;
      progressVal = 0.96f;
      break;
    case ExecPhase::Complete:
      phaseLabel = L"Message complete: " + execution.slotName;
      phaseColor = theme::kSuccess;
      progressVal = 1.0f;
      break;
    case ExecPhase::Cancelled:
      phaseLabel = L"Message cancelled.";
      phaseColor = theme::kWarning;
      progressVal = 0.0f;
      break;
    case ExecPhase::Cooldown:
      phaseLabel = L"Cooldown active: " + std::to_wstring(execution.globalCooldownRemainingMs) + L" ms remaining";
      phaseColor = theme::kWarning;
      progressVal = execution.globalCooldownTotalMs > 0
          ? static_cast<float>(execution.globalCooldownRemainingMs) / execution.globalCooldownTotalMs : 0.0f;
      break;
    case ExecPhase::Idle:
    default:
      if (!settings.quickChatEnabled) {
        phaseLabel = L"Quick chat is off";
      } else if (test) {
        phaseLabel = L"Test mode is on. Messages stay in Chatter.";
        phaseColor = theme::kAccentText;
      } else if (!game.foreground) {
        phaseLabel = game.running ? L"Focus Rocket League to use the wheel" : L"Launch Rocket League to send quick chats";
        phaseColor = theme::kTextDim;
      } else {
        phaseLabel = L"Ready for hotkey activation";
        phaseColor = theme::kSuccess;
      }
      break;
  }

  ui.Text(controls, phaseLabel, {FontRole::BodyStrong, phaseColor});
  if (execution.busy || execution.globalCooldownRemainingMs > 0)
    ui.ProgressBar({controls.x, controls.bottom()-6, controls.w, 3}, progressVal, phaseColor);
  ui.HLine(area.x, area.right(), area.y);
  area.CutTop(14);

  Rect history = area.CutRight(std::clamp(area.w * 0.34f, 250.0f, 420.0f));
  area.CutRight(16);
  ui.VLine(area.right(), area.y, area.bottom());
  area.CutRight(14);
  ui.SectionHeading(history.CutTop(30), L"Recent activity");
  const auto activities = ctx.chat.GetActivityHistory();
  if (activities.empty()) {
    ui.Text(history.CutTop(42), L"Messages you send or simulate will appear here.",
            {FontRole::Small, theme::kTextDim, Align::Left, false, true});
  } else {
    float y = history.y - ui.BeginScroll(Hash("dash.act.scroll"), history, activities.size() * 62.0f);
    for (const auto& a : activities) {
      Rect entry{history.x, y, history.w - 10, 62};
      y += 62;
      if (entry.intersect(history).empty()) continue;
      ui.HLine(entry.x, entry.right(), entry.bottom());
      Rect meta = entry.CutTop(30);
      ui.Text(meta.CutRight(64), a.time, {FontRole::MonoSmall, theme::kTextDim, Align::Right});
      auto color = a.kind == ActivityKind::Sent ? theme::kSuccess :
                   a.kind == ActivityKind::Simulated ? theme::kAccentText : theme::kWarning;
      ui.Badge(meta.CutLeft(ui.BadgeWidth(a.status)).centeredV(20), a.status, WithAlpha(color, .13f), color);
      meta.CutLeft(7);
      ui.Text(meta, a.source + L"  ·  " + a.channel, {FontRole::Small, theme::kTextDim});
      ui.Text(entry.CutTop(22), a.profileName + L"  /  " + a.slotName, {FontRole::BodyStrong});
    }
    ui.EndScroll();
  }

  const auto* profile = ctx.config.activeProfile();
  if (!profile) {
    ui.EmptyState(area, icon::kPeople, L"No active profile", L"Create a profile to get started.");
    return;
  }
  Rect heading = area.CutTop(30);
  if (ui.Button(Hash("dashboard.manage"), heading.CutRight(116).centeredV(28), L"Edit wheels",
                {.variant = ButtonVariant::Outline})) ctx.host.NavigateTo(PageId::QuickChats);
  ui.SectionHeading(heading, profile->name + L"  /  " + std::to_wstring(ProfileSlotCount(*profile)) + L" slots");
  area.CutTop(6);
  const int columns = std::max(2, int(area.w / 210));
  const float width = (area.w - 10) / columns;
  constexpr float pitchY = 86;
  float height = 0;
  for (const auto& wheel : profile->wheels)
    height += 30 + std::max<size_t>(1, (wheel.slots.size() + columns - 1) / columns) * pitchY;
  float y = area.y - ui.BeginScroll(Hash("dashboard.slots"), area, height);
  uint32_t edit = 0;
  for (const auto& wheel : profile->wheels) {
    ui.SectionLabel({area.x, y, area.w - 10, 30}, wheel.name);
    y += 30;
    if (wheel.slots.empty()) ui.Text({area.x, y, area.w, 40}, L"No messages on this wheel.", {FontRole::Small, theme::kTextDim});
    for (size_t i = 0; i < wheel.slots.size(); ++i) {
      const auto& slot = wheel.slots[i];
      Rect tile{area.x + (i % columns) * width, y + (i / columns) * pitchY, width - 8, pitchY - 8};
      if (tile.intersect(area).empty()) continue;
      if (ui.Card(Id2("dashboard.slot", slot.id), tile, true)) edit = slot.id;
      Rect text = tile.inset(12, 8);
      Rect meta = text.CutBottom(20);
      const auto& preview = slot.primaryMessage();
      const bool showPreview = preview != slot.name;
      ui.Text(showPreview ? text.CutTop(20) : text, slot.name,
              {FontRole::BodyStrong, slot.enabled ? theme::kText : theme::kTextDim});
      if (showPreview) ui.Text(text, !preview.empty() ? preview : slot.hasMessage() ? L"Smart rules" : L"Add a message",
                               {FontRole::Small, theme::kTextDim});
      const auto channel = meta.CutRight(52);
      ui.FillCircle(channel.x + 5, channel.cy(), 3, theme::ChannelColor(slot.channel));
      ui.Text(channel.insetLTRB(14,0,0,0), ChannelShortName(slot.channel), {FontRole::Small, theme::kTextDim});
      std::wstring label = slot.enabled ? RadialSectorName(i) : L"Disabled";
      if (slot.variantCount() > 1) label += L"  ·  " + std::to_wstring(slot.variantCount()) + L" variants";
      ui.Text(meta, label, {FontRole::Small, theme::kTextDim});
    }
    y += std::max<size_t>(1, (wheel.slots.size() + columns - 1) / columns) * pitchY;
  }
  ui.EndScroll();
  if (edit) ctx.host.EditSlot(edit);
}

}  // namespace chatter::ui
