#include "ui/Pages.h"

#include <algorithm>
#include <vector>

#include "app/App.h"
#include "game/Playlists.h"

namespace chatter::ui {

void TestPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  Rect toggle = ui.FieldRow(area.CutTop(50), L"Test mode",
                            L"Simulate messages here instead of sending keystrokes to Rocket League.", 44);
  bool enabled = ctx.chat.testMode();
  if (ui.Toggle(Hash("test.mode"), toggle.centeredV(28), &enabled)) {
    ctx.chat.SetTestMode(enabled);
    ctx.host.ConfigChanged(true);
    ctx.host.Toast(enabled ? L"Test mode enabled: keystrokes stay inside Chatter."
                           : L"Test mode off: hotkeys require Rocket League foreground.", ToastKind::Info);
  }
  area.CutTop(10.0f);

  Rect toolbar = area.CutTop(28);
  ui.Badge(toolbar.CutLeft(enabled ? 140 : 120), enabled ? L"Internal only" : L"Test mode off",
           enabled ? theme::kSuccessSoft : theme::kWarningSoft, enabled ? theme::kSuccess : theme::kWarning);
  toolbar.CutLeft(12.0f);

  if (ui.Button(Hash("test.cancel"), toolbar.CutRight(96.0f), L"Cancel test", {.enabled = enabled})) {
    ctx.chat.CancelCurrent(false);
  }
  toolbar.CutRight(8.0f);
  if (ui.Button(Hash("test.clear"), toolbar.CutRight(106.0f), L"Clear buffer", {.enabled = enabled})) {
    ctx.chat.ClearTest();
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
  const float contentHeight = outputHeight + 702.0f + std::max(28.0f, notesHeight) + static_cast<float>(slotCount) * 46.0f;
  const float scroll = ui.BeginScroll(Hash("test.scroll"), area, contentHeight);
  float y = area.y - scroll;

  // Output card
  Rect output{area.x, y, area.w - 10.0f, outputHeight + 64.0f};
  ui.Card(Hash("test.output.card"), output, false);
  Rect inner = output.inset(14.0f);
  ui.Text(inner.CutTop(24.0f), snapshot.header.empty() ? L"Simulated output" : snapshot.header, {FontRole::Heading});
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
  ui.SectionHeading({area.x, y, area.w - 10.0f, 24.0f}, L"Live opponent data");
  y += 26.0f;
  ui.Text({area.x, y, innerWidth, 24.0f},
          L"Stats API: " + std::wstring(live.statsConnected ? L"connected" : L"offline") +
          L"  ·  Team: " + (live.localTeamKnown ? std::to_wstring(live.localTeam) : L"unknown") +
          L"  ·  Opponents: " + std::to_wstring(live.opponents.size()),
          {FontRole::Small, live.localTeamKnown ? theme::kSuccess : theme::kWarning});
  y += 24.0f;
  ui.Text({area.x, y, innerWidth, 24.0f},
          L"Rank API: " + (live.rankLookupConfigured ? live.rankSource : std::wstring(L"disabled (invalid URL)")) +
          L"  ·  Playlist: " + game::PlaylistName(live.playlistId),
          {FontRole::Small, live.rankLookupConfigured ? theme::kSuccess : theme::kWarning});
  y += 24.0f;
  ui.Text({area.x, y, innerWidth, 28.0f},
          (live.status.empty() ? std::wstring(L"No live status yet") : live.status) +
              (live.rankStatus.empty() ? L"" : L"  ·  " + live.rankStatus),
          {FontRole::Small, theme::kTextDim});
  y += 28.0f;
  ui.Text({area.x, y, innerWidth, 55.0f},
          L"If offline: enable PacketSendRate=10 and Port=49123 in Rocket League's TAGame\\Config\\TAStatsAPI.ini, then restart the game. Ranks/MMR are looked up by player ID once a match with opponents starts.",
          {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  y += 60.0f;

  // Test notes / event history
  ui.SectionHeading({area.x, y, area.w - 10.0f, 26.0f}, L"Test execution log");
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
  ui.SectionHeading({area.x, y, area.w - 10.0f, 26.0f}, L"Timing guidance & troubleshooting");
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

  for (const auto& g : guides) {
    Rect line{area.x, y, area.w - 10, 64};
    y += line.h;
    ui.HLine(line.x, line.right(), line.bottom());
    ui.Text(line.CutTop(24), g.symptom, {FontRole::BodyStrong});
    ui.Text(line, g.solution, {FontRole::Small, theme::kTextDim, Align::Left, false, true});
  }
  y += 12.0f;

  // Active Profile Slots Simulation
  ui.SectionHeading({area.x, y, area.w - 10.0f, 28.0f}, L"Simulate active-profile slots");
  y += 32.0f;

  if (profile) {
    for (size_t w = 0; w < profile->wheels.size(); ++w) {
      const auto& wheel = profile->wheels[w];
      for (size_t i = 0; i < wheel.slots.size(); ++i) {
        const auto& slot = wheel.slots[i];
        std::wstring detail = RadialPositionLabel(wheel, i) + L"  ·  " + ChannelShortName(slot.channel);
        if (slot.variantCount() > 1) detail += L"  ·  " + std::to_wstring(slot.variantCount()) + L" variants";
        Rect simulate = ui.FieldRow({area.x, y, area.w - 10, 46}, slot.name, detail, 104);
        y += 46;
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
