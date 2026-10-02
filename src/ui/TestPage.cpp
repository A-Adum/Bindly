#include "ui/Pages.h"

#include <algorithm>
#include <vector>

#include "app/App.h"

namespace chatter::ui {

void TestPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32.0f), L"Internal Test Bench", {FontRole::Title});
  ui.Text(area.CutTop(40.0f),
          L"A deliberate local rehearsal. Test mode writes only to Chatter’s internal buffer — no game window, clipboard, or keystrokes sent.",
          {FontRole::Body, theme::kTextDim, Align::Left, true, true});
  area.CutTop(10.0f);

  Rect modeCard = area.CutTop(80.0f);
  Rect toggle = ui.SettingRow(modeCard, L"Enable internal test mode",
                              L"While active, radial menu selections route directly here without sending input to the game.", 44);
  bool enabled = ctx.chat.testMode();
  if (ui.Toggle(Hash("test.mode"), toggle.centeredV(28), &enabled)) {
    ctx.chat.SetTestMode(enabled);
    ctx.host.ConfigChanged(true);
    ctx.host.Toast(enabled ? L"Test mode enabled: keystrokes stay inside Chatter."
                           : L"Test mode off: hotkeys require Rocket League foreground.", ToastKind::Info);
  }
  area.CutTop(10.0f);

  Rect toolbar = area.CutTop(36.0f);
  ui.Badge(toolbar.CutLeft(enabled ? 140 : 120), enabled ? L"INTERNAL ONLY" : L"TEST MODE OFF",
           enabled ? theme::kSuccessSoft : theme::kWarningSoft, enabled ? theme::kSuccess : theme::kWarning);
  toolbar.CutLeft(12.0f);

  if (ui.Button(Hash("test.cancel"), toolbar.CutRight(96.0f), L"Cancel Test", {.enabled = enabled})) {
    ctx.chat.CancelCurrent(false);
  }
  toolbar.CutRight(8.0f);
  if (ui.Button(Hash("test.clear"), toolbar.CutRight(106.0f), L"Clear Buffer", {.enabled = enabled})) {
    ctx.chat.ClearTest();
  }
  toolbar.CutRight(8.0f);
  if (ui.Button(Hash("test.radial"), toolbar.CutRight(150.0f), L"Preview Radial Menu")) {
    ctx.host.PreviewRadialMenu();
  }
  area.CutTop(14.0f);

  const auto snapshot = ctx.chat.TestState();
  const auto status = ctx.chat.Status();
  const auto* profile = ctx.config.activeProfile();
  const float innerWidth = std::max(1.0f, area.w - 42.0f);
  const float outputHeight = std::max(100.0f, ui.Measure(snapshot.text, FontRole::Mono, innerWidth, true).height + 28.0f);

  std::vector<float> noteHeights;
  float notesHeight = 0;
  for (const auto& note : snapshot.notes) {
    const float h = std::max(22.0f, ui.Measure(note, FontRole::Small, innerWidth, true).height + 8.0f);
    noteHeights.push_back(h);
    notesHeight += h;
  }

  const size_t slotCount = profile ? ProfileSlotCount(*profile) : 0;
  const float contentHeight = outputHeight + 850.0f + std::max(30.0f, notesHeight) + static_cast<float>(slotCount) * 66.0f;
  const float scroll = ui.BeginScroll(Hash("test.scroll"), area, contentHeight);
  float y = area.y - scroll;

  // Output card
  Rect output{area.x, y, area.w - 10.0f, outputHeight + 64.0f};
  ui.Card(Hash("test.output.card"), output, false);
  Rect inner = output.inset(14.0f);
  ui.Text(inner.CutTop(24.0f), snapshot.header.empty() ? L"Simulated Chat Buffer" : snapshot.header, {FontRole::Heading});
  ui.Text(inner.CutTop(20.0f), snapshot.aborted ? L"Cancelled — no external output" : snapshot.active ? L"Simulating typing…" : L"Ready for test activation",
          {FontRole::Small, snapshot.aborted ? theme::kWarning : theme::kTextDim});
  ui.Text(inner, snapshot.text.empty() ? L"Your simulated message will appear here." : snapshot.text,
          {FontRole::Mono, snapshot.text.empty() ? theme::kTextMuted : theme::kText, Align::Left, false, true, false});

  y = output.bottom() + 10.0f;
  ui.Text({area.x, y, area.w - 10.0f, 24.0f},
          L"Cooldown: " + std::to_wstring(status.globalCooldownRemainingMs) + L" ms  ·  Queue: " + std::to_wstring(status.queueDepth) +
          (ctx.chat.lastBlockText().empty() ? L"" : L"  ·  " + ctx.chat.lastBlockText()),
          {FontRole::Small, theme::kTextDim});
  y += 30.0f;

  // A connected TCP socket is not proof that UpdateState packets are being
  // decoded. Show roster and rank-provider readiness independently so a
  // disabled exporter cannot masquerade as a quick-chat input failure.
  const auto live = ctx.opponents.Snapshot();
  ui.SectionLabel({area.x, y, area.w - 10.0f, 24.0f}, L"LIVE OPPONENT DATA");
  y += 26.0f;
  ui.Text({area.x, y, innerWidth, 24.0f},
          L"Stats API: " + std::wstring(live.statsConnected ? L"connected" : L"offline") +
          L"  ·  Team: " + (live.localTeamKnown ? std::to_wstring(live.localTeam) : L"unknown") +
          L"  ·  Opponents: " + std::to_wstring(live.opponents.size()),
          {FontRole::Small, live.localTeamKnown ? theme::kSuccess : theme::kWarning});
  y += 24.0f;
  ui.Text({area.x, y, innerWidth, 24.0f},
          L"Rank API: " + std::wstring(live.rankLookupConfigured ? L"configured" : L"NOT configured") +
          L"  ·  Playlist: " + game::OpponentContext::PlaylistName(live.playlistId),
          {FontRole::Small, live.rankLookupConfigured ? theme::kSuccess : theme::kWarning});
  y += 24.0f;
  ui.Text({area.x, y, innerWidth, 28.0f},
          live.status.empty() ? L"No live status yet" : live.status,
          {FontRole::Small, theme::kTextDim});
  y += 28.0f;
  ui.Text({area.x, y, innerWidth, 55.0f},
          L"If offline: enable PacketSendRate=10 and Port=49123 in Rocket League's TAGame\\Config\\TAStatsAPI.ini, then restart the game. Names require the roster; ranks/MMR additionally require CHATTER_RANK_API_URL.",
          {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  y += 60.0f;

  // Test notes / event history
  ui.SectionLabel({area.x, y, area.w - 10.0f, 26.0f}, L"TEST EXECUTION LOG");
  y += 28.0f;
  if (snapshot.notes.empty()) {
    ui.Text({area.x, y, area.w - 10.0f, 28.0f},
            L"Enable test mode above, then open the radial menu or click Simulate on any slot below.",
            {FontRole::Small, theme::kTextDim});
    y += 28.0f;
  } else {
    for (size_t i = 0; i < snapshot.notes.size(); ++i) {
      ui.Text({area.x + 8.0f, y, innerWidth, noteHeights[i]}, snapshot.notes[i],
              {FontRole::Small, theme::kTextDim, Align::Left, true, true});
      y += noteHeights[i];
    }
  }
  y += 14.0f;

  // Troubleshooting Guidance Section (Item 9)
  ui.SectionLabel({area.x, y, area.w - 10.0f, 26.0f}, L"TIMING GUIDANCE & TROUBLESHOOTING");
  y += 30.0f;

  struct GuideCard {
    const wchar_t* symptom;
    const wchar_t* solution;
  };
  const GuideCard guides[] = {
    {L"Missing characters at the beginning of a message?",
     L"Increase Chat-Open Delay (Settings → Timing). Rocket League needs a few extra milliseconds to open the chat box before characters can be typed."},
    {L"Characters missing, dropped, or arriving out of order?",
     L"Increase Character Delay (Settings → Timing). Some keyboards and game engines drop keystrokes sent faster than 15–20 ms per character."},
    {L"Message types completely but is never sent / Enter does not submit?",
     L"Increase Pre-Send Delay (Settings → Timing). The game requires a brief pause after the last character before accepting the Enter key."},
    {L"Duplicate characters or unintended triggers?",
     L"Reduce delay randomization (jitter) or ensure you are not physically holding a key down while Chatter types."},
    {L"Rocket League is open but Chatter says 'Waiting for focus'?",
     L"Verify Rocket League is running in Borderless or Windowed mode. Exclusive fullscreen blocks external overlays."}
  };

  size_t gIdx = 0;
  for (const auto& g : guides) {
    Rect gCard{area.x, y, area.w - 10.0f, 62.0f};
    y += 70.0f;
    ui.Card(Id2("test.guide", gIdx++), gCard, false);
    Rect gi = gCard.inset(10.0f);
    ui.Text(gi.CutTop(20.0f), g.symptom, {FontRole::BodyStrong, theme::kWarning});
    ui.Text(gi, g.solution, {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  }
  y += 12.0f;

  // Active Profile Slots Simulation
  ui.SectionLabel({area.x, y, area.w - 10.0f, 28.0f}, L"SIMULATE ACTIVE-PROFILE SLOTS");
  y += 32.0f;

  if (profile) {
    for (size_t w = 0; w < profile->wheels.size(); ++w) {
      const auto& wheel = profile->wheels[w];
      for (size_t i = 0; i < wheel.slots.size(); ++i) {
        const auto& slot = wheel.slots[i];
        Rect card{area.x, y, area.w - 10.0f, 56.0f};
        y += 64.0f;
        ui.Card(Id2("test.slot", slot.id), card, false);
        Rect row = card.inset(12.0f);
        Rect simulate = row.CutRight(110.0f);
        row.CutRight(12.0f);

        std::wstring label = slot.name + L"  ·  " + RadialPositionLabel(wheel, i) +
                             L"  ·  " + ChannelShortName(slot.channel);
        if (slot.variantCount() > 1) label += L"  ·  " + std::to_wstring(slot.variantCount()) + L" variants";
        ui.Text(row, label, {FontRole::Body});

        if (ui.Button(Id2("test.simulate", slot.id), simulate, L"Simulate", {.enabled = enabled && slot.enabled})) {
          if (ctx.chat.testMode()) {
            const auto result = ctx.chat.Trigger(slot.id, TriggerSource::Ui);
            if (!result.accepted) ctx.host.Toast(BlockReasonText(result.reason), ToastKind::Warning);
            ctx.host.RequestRepaint();
          }
        }
      }
    }
  }
  ui.EndScroll();
}

}  // namespace chatter::ui
