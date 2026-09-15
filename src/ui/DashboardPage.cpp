#include "ui/Pages.h"

#include <algorithm>
#include <vector>

#include "app/App.h"
#include "core/StringUtil.h"

namespace chatter::ui {

void DashboardPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);

  // Title
  Rect head = area.CutTop(32.0f);
  ui.Text(head, L"Dashboard", {FontRole::Title});
  ui.Text(area.CutTop(24.0f), L"Live companion status, quick chats, and session activity.",
          {FontRole::Body, theme::kTextDim});
  area.CutTop(10.0f);

  auto& config = ctx.config.config();
  std::vector<std::wstring> names;
  int active = 0;
  for (size_t i = 0; i < config.profiles.size(); ++i) {
    names.push_back(config.profiles[i].name);
    if (config.profiles[i].id == config.activeProfileId) active = static_cast<int>(i);
  }

  // Top Controls Bar
  Rect controls = area.CutTop(36.0f);
  Rect padEditorBtn = controls.CutRight(150.0f);
  controls.CutRight(12.0f);

  if (ui.Button(Hash("dashboard.pad.editor"), padEditorBtn, L"Controller Binds")) {
    ctx.host.BeginControllerEditor([](bool, Hotkey) {});
  }

  Rect profileDrop = controls.CutLeft(std::min(240.0f, controls.w * 0.45f));
  if (ui.Dropdown(Hash("dashboard.profile"), profileDrop, &active, names)) {
    ctx.chat.CancelCurrent(false);
    ctx.config.SetActiveProfile(config.profiles[static_cast<size_t>(active)].id);
    ctx.host.ConfigChanged(true);
  }
  controls.CutLeft(16.0f);

  if (ui.Checkbox(Hash("dashboard.enabled"), controls, &config.settings.quickChatEnabled, L"Quick chats enabled")) {
    if (!config.settings.quickChatEnabled) ctx.chat.CancelCurrent(false);
    ctx.host.ConfigChanged(true);
  }
  area.CutTop(14.0f);

  // 4 Metrics Cards
  const float cardGap = 12.0f;
  const float cardW = (area.w - cardGap * 3.0f) / 4.0f;
  Rect metricsRow = area.CutTop(86.0f);

  const auto game = ctx.game.Snapshot();
  const auto execution = ctx.chat.Status();
  const bool test = ctx.chat.testMode();
  int padCount = ctx.hotkeys.ConnectedGamepadCount();
  std::wstring padName = ctx.hotkeys.ConnectedGamepadName();

  // Card 1: Game Status
  Rect c1 = metricsRow.CutLeft(cardW);
  metricsRow.CutLeft(cardGap);
  ui.Card(Hash("dash.m1"), c1, false);
  Rect c1In = c1.inset(12.0f);
  ui.Text(c1In.CutTop(18.0f), L"ROCKET LEAGUE", {FontRole::Caption, theme::kTextMuted});
  std::wstring gBadge = test ? L"Test Mode" : game.foreground ? L"Focused" : game.running ? L"Standby" : L"Not Running";
  D2D1_COLOR_F gColor = test ? theme::kAccent : game.foreground ? theme::kSuccess : game.running ? theme::kWarning : theme::kTextDim;
  ui.Text(c1In.CutTop(24.0f), gBadge, {FontRole::Heading, gColor});
  ui.Text(c1In, game.running ? L"RocketLeague.exe (Active)" : L"Waiting for game launch", {FontRole::Small, theme::kTextDim});

  // Card 2: Controller Status
  Rect c2 = metricsRow.CutLeft(cardW);
  metricsRow.CutLeft(cardGap);
  ui.Card(Hash("dash.m2"), c2, false);
  Rect c2In = c2.inset(12.0f);
  ui.Text(c2In.CutTop(18.0f), L"CONTROLLER", {FontRole::Caption, theme::kTextMuted});
  ui.Text(c2In.CutTop(24.0f), padCount > 0 ? L"Connected" : L"Standby",
          {FontRole::Heading, padCount > 0 ? theme::kSuccess : theme::kTextDim});
  std::wstring pSub = padCount > 0 ? (!padName.empty() ? padName : L"1 Gamepad active") : L"Plug in Xbox/PS controller";
  if (pSub.size() > 24) pSub = pSub.substr(0, 22) + L"…";
  ui.Text(c2In, pSub, {FontRole::Small, theme::kTextDim});

  // Card 3: Active Bindings
  Rect c3 = metricsRow.CutLeft(cardW);
  metricsRow.CutLeft(cardGap);
  ui.Card(Hash("dash.m3"), c3, false);
  Rect c3In = c3.inset(12.0f);
  ui.Text(c3In.CutTop(18.0f), L"CONTROL BINDS", {FontRole::Caption, theme::kTextMuted});
  int failCount = ctx.hotkeys.failureCount();
  ui.Text(c3In.CutTop(24.0f), std::to_wstring(ctx.hotkeys.status().size()) + L" registered",
          {FontRole::Heading, failCount > 0 ? theme::kWarning : theme::kText});
  ui.Text(c3In, failCount > 0 ? std::to_wstring(failCount) + L" conflicts disabled" : L"Radial, profiles, cancel",
          {FontRole::Small, failCount > 0 ? theme::kWarning : theme::kTextDim});

  // Card 4: Session Activity
  Rect c4 = metricsRow;
  ui.Card(Hash("dash.m4"), c4, false);
  Rect c4In = c4.inset(12.0f);
  ui.Text(c4In.CutTop(18.0f), L"SESSION ACTIVITY", {FontRole::Caption, theme::kTextMuted});
  uint64_t sCount = test ? ctx.chat.testSentCount() : ctx.chat.sentCount();
  uint64_t aCount = test ? ctx.chat.testAbortedCount() : ctx.chat.abortedCount();
  ui.Text(c4In.CutTop(24.0f), std::to_wstring(sCount) + L" sent", {FontRole::Heading, theme::kText});
  std::wstring statsText = std::to_wstring(aCount) + L" cancelled  ·  v1.1.0";
  ui.Text(c4In, statsText, {FontRole::Small, theme::kTextDim});

  area.CutTop(12.0f);

  // Detailed Typing & State Progression Card
  Rect progCard = area.CutTop(78.0f);
  ui.Card(Hash("dash.prog"), progCard, false);
  Rect pInner = progCard.inset(14.0f);

  std::wstring phaseLabel;
  D2D1_COLOR_F phaseColor = theme::kText;
  float progressVal = 0.0f;

  switch (execution.phase) {
    case ExecPhase::OpeningChat:
      phaseLabel = L"Opening chat channel (" + std::wstring(ChannelDisplayName(execution.channel)) + L")…";
      phaseColor = theme::kAccent;
      progressVal = 0.15f;
      break;
    case ExecPhase::Typing: {
      phaseLabel = L"Typing: " + execution.slotName + L" (" +
                   std::to_wstring(execution.typedChars) + L" / " +
                   std::to_wstring(execution.totalChars) + L" characters)";
      phaseColor = theme::kAccent;
      progressVal = execution.totalChars > 0 ? (static_cast<float>(execution.typedChars) / execution.totalChars * 0.70f + 0.15f) : 0.5f;
      break;
    }
    case ExecPhase::WaitingBeforeSend:
      phaseLabel = L"Waiting pre-send delay for " + execution.slotName + L"…";
      phaseColor = theme::kAccent;
      progressVal = 0.88f;
      break;
    case ExecPhase::Sending:
      phaseLabel = L"Sending message: " + execution.slotName + L" (Pressing Enter)";
      phaseColor = theme::kAccent;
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
      if (test) {
        phaseLabel = L"Internal Test Mode active — output simulated locally";
        phaseColor = theme::kAccent;
      } else if (!game.foreground) {
        phaseLabel = game.running ? L"Waiting for Rocket League focus to activate the radial menu" : L"Launch Rocket League to send quick chats";
        phaseColor = theme::kTextDim;
      } else {
        phaseLabel = L"Ready for hotkey activation";
        phaseColor = theme::kSuccess;
      }
      break;
  }

  Rect pHead = pInner.CutTop(24.0f);
  ui.Text(pHead.CutLeft(pHead.w - 70.0f), phaseLabel, {FontRole::BodyStrong, phaseColor});
  if (execution.busy || execution.globalCooldownRemainingMs > 0) {
    ui.ProgressBar(pInner.CutTop(8.0f), std::clamp(progressVal, 0.0f, 1.0f), phaseColor);
  } else {
    pInner.CutTop(8.0f);
  }
  ui.Text(pInner, L"Deliberate input only · Synthetic keystrokes sent via Windows SendInput with foreground verification.",
          {FontRole::Small, theme::kTextMuted});

  area.CutTop(14.0f);

  // Recent Session Activity & Quick Chats
  const auto* profile = ctx.config.activeProfile();
  const auto activities = ctx.chat.GetActivityHistory();

  // We split remaining vertical area: 130px for Recent Activity, remainder for Slots
  float actHeight = activities.empty() ? 50.0f : std::min(140.0f, static_cast<float>(activities.size()) * 28.0f + 36.0f);
  ui.SectionLabel(area.CutTop(22.0f), L"RECENT SESSION ACTIVITY");
  Rect actCard = area.CutTop(actHeight);
  ui.Card(Hash("dash.act.card"), actCard, false);
  Rect actInner = actCard.inset(10.0f);

  if (activities.empty()) {
    ui.Text(actInner, L"No messages sent yet this session. Hold the radial chord in-game.",
            {FontRole::Small, theme::kTextDim, Align::Center});
  } else {
    const float aScroll = ui.BeginScroll(Hash("dash.act.scroll"), actInner, static_cast<float>(activities.size()) * 26.0f);
    float ay = actInner.y - aScroll;
    for (size_t i = 0; i < activities.size(); ++i) {
      const auto& a = activities[i];
      Rect aRow{actInner.x, ay, actInner.w - 8.0f, 24.0f};
      ay += 26.0f;

      ui.Text(aRow.CutLeft(65.0f), a.time, {FontRole::MonoSmall, theme::kTextDim});
      aRow.CutLeft(8.0f);

      D2D1_COLOR_F stColor = (a.kind == ActivityKind::Sent) ? theme::kSuccess :
                             (a.kind == ActivityKind::Simulated) ? theme::kAccent : theme::kWarning;
      Rect stBadge = aRow.CutLeft(78.0f);
      ui.Badge(stBadge.centeredV(20.0f), a.status,
               (a.kind == ActivityKind::Sent) ? theme::kSuccessSoft : theme::kWarningSoft,
               stColor, FontRole::Small);
      aRow.CutLeft(8.0f);

      Rect srcBadge = aRow.CutLeft(72.0f);
      ui.Badge(srcBadge.centeredV(20.0f), a.source, theme::kSurface, theme::kTextDim, FontRole::Small);
      aRow.CutLeft(10.0f);

      std::wstring label = a.profileName + L" → " + a.slotName;
      if (!a.channel.empty()) label += L" (" + a.channel + L")";
      ui.Text(aRow, label, {FontRole::Small, theme::kText});
    }
    ui.EndScroll();
  }

  area.CutTop(14.0f);

  // Quick Chat Slots Section
  if (!profile) {
    ui.Text(area, L"Create a profile to get started.", {FontRole::Body, theme::kTextDim});
    return;
  }

  ui.SectionLabel(area.CutTop(24.0f), profile->name + L"  /  " +
                  std::to_wstring(ProfileSlotCount(*profile)) + L" SLOTS  /  " +
                  std::to_wstring(profile->wheels.size()) + L" WHEELS");
  const int columns = std::max(1, static_cast<int>((area.w + 12) / 250));
  const float width = (area.w - (columns - 1) * 12 - 10) / columns;

  // Each wheel gets a labelled band of cards, so the page layout mirrors the overlay.
  constexpr float kWheelLabelH = 28.0f;
  constexpr float kCardPitch = 144.0f;
  float contentH = 0.0f;
  for (const auto& wheel : profile->wheels) {
    const size_t rows = (wheel.slots.size() + columns - 1) / columns;
    contentH += kWheelLabelH + static_cast<float>(std::max<size_t>(rows, 1)) * kCardPitch;
  }
  const float scroll = ui.BeginScroll(Hash("dashboard.slots"), area, contentH);
  uint32_t edit = 0;
  float y = area.y - scroll;

  for (size_t w = 0; w < profile->wheels.size(); ++w) {
    const auto& wheel = profile->wheels[w];
    ui.SectionLabel({area.x, y, area.w - 10, kWheelLabelH - 4},
                    ToUpper(wheel.name) + L"  ·  WHEEL " + std::to_wstring(w + 1));
    y += kWheelLabelH;
    for (size_t i = 0; i < wheel.slots.size(); ++i) {
      const auto& slot = wheel.slots[i];
      Rect card{area.x + static_cast<float>(i % columns) * (width + 12),
                y + static_cast<float>(i / columns) * kCardPitch, width, 132};
      if (ui.Card(Id2("dashboard.slot", slot.id), card, true)) edit = slot.id;
      Rect content = card.inset(14);
      ui.Text(content.CutTop(25), slot.name, {FontRole::Heading});
      ui.Text(content.CutTop(36), slot.hasMessage() ? slot.primaryMessage() : L"Add your message…",
              {FontRole::Body, slot.enabled ? theme::kTextDim : theme::kTextMuted});
      std::wstring badge = slot.enabled ? RadialSectorName(i) : L"Disabled";
      if (slot.enabled && slot.variantCount() > 1)
        badge += L" · " + std::to_wstring(slot.variantCount()) + L"x";
      ui.Badge({content.x, content.y + 8, std::min(content.w * 0.65f, ui.BadgeWidth(badge)), 23},
               badge, theme::kAccentSoft, theme::kAccent);
      ui.Text({content.x + content.w * 0.65f, content.y + 8, content.w * 0.35f, 23}, ChannelShortName(slot.channel),
              {FontRole::Small, theme::kTextDim, Align::Right});
    }
    const size_t rows = (wheel.slots.size() + columns - 1) / columns;
    y += static_cast<float>(std::max<size_t>(rows, 1)) * kCardPitch;
  }
  ui.EndScroll();

  if (edit) ctx.host.EditSlot(edit);
}

}  // namespace chatter::ui
