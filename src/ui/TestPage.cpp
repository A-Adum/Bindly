#include "ui/Pages.h"

#include <algorithm>
#include "input/KeyNames.h"

namespace chatter::ui {
void TestPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32), L"Internal test bench", {FontRole::Title});
  ui.Text(area.CutTop(44), L"A deliberate, local rehearsal. Test mode writes to Chatter’s internal buffer only — no game window, clipboard or synthetic keyboard output.",
          {FontRole::Body, theme::kTextDim, Align::Left, true, true});
  area.CutTop(12);
  Rect modeCard = area.CutTop(82);
  Rect toggle = ui.SettingRow(modeCard, L"Enable internal test mode", L"While on, registered slot hotkeys also route here. Turn off before using game hotkeys.", 44);
  bool enabled = ctx.chat.testMode();
  if (ui.Toggle(Hash("test.mode"), toggle.centeredV(28), &enabled)) {
    ctx.chat.SetTestMode(enabled);
    ctx.host.ConfigChanged(true);
    ctx.host.Toast(enabled ? L"Test mode enabled: output stays inside Chatter." : L"Test mode off: hotkeys require Rocket League foreground.", ToastKind::Info);
  }
  area.CutTop(12);
  Rect toolbar = area.CutTop(34);
  ui.Badge(toolbar.CutLeft(enabled ? 142 : 120), enabled ? L"INTERNAL ONLY" : L"TEST MODE OFF",
           enabled ? theme::kSuccessSoft : theme::kWarningSoft, enabled ? theme::kSuccess : theme::kWarning);
  toolbar.CutLeft(12);
  if (ui.Button(Hash("test.cancel"), toolbar.CutRight(96), L"Cancel test", {.enabled = enabled})) ctx.chat.CancelCurrent(false);
  toolbar.CutRight(8);
  if (ui.Button(Hash("test.clear"), toolbar.CutRight(106), L"Clear buffer", {.enabled = enabled})) ctx.chat.ClearTest();
  area.CutTop(14);
  const auto snapshot = ctx.chat.TestState();
  const auto status = ctx.chat.Status();
  const auto* profile = ctx.config.activeProfile();
  const float innerWidth = std::max(1.0f, area.w - 42);
  const float outputHeight = std::max(110.0f, ui.Measure(snapshot.text, FontRole::Mono, innerWidth, true).height + 32);
  std::vector<float> noteHeights;
  float notesHeight = 0;
  for (const auto& note : snapshot.notes) {
    const float h = std::max(24.0f, ui.Measure(note, FontRole::Small, innerWidth, true).height + 10);
    noteHeights.push_back(h);
    notesHeight += h;
  }
  const size_t count = profile ? profile->slots.size() : 0;
  const float contentHeight = outputHeight + 168 + std::max(32.0f, notesHeight) + static_cast<float>(count) * 68 + 48;
  const float scroll = ui.BeginScroll(Hash("test.scroll"), area, contentHeight);
  float y = area.y - scroll;
  Rect output{area.x, y, area.w - 10, outputHeight + 70};
  ui.Card(Hash("test.output.card"), output, false);
  Rect inner = output.inset(16);
  ui.Text(inner.CutTop(26), snapshot.header.empty() ? L"Simulated chat output" : snapshot.header, {FontRole::Heading});
  ui.Text(inner.CutTop(24), snapshot.aborted ? L"Cancelled — no external output" : snapshot.active ? L"Simulating typing…" : L"Waiting for a test activation",
          {FontRole::Small, snapshot.aborted ? theme::kWarning : theme::kTextDim});
  ui.Text(inner, snapshot.text.empty() ? L"Your simulated message will appear here." : snapshot.text,
          {FontRole::Mono, snapshot.text.empty() ? theme::kTextMuted : theme::kText, Align::Left, false, true, false});
  y = output.bottom() + 12;
  ui.Text({area.x, y, area.w - 10, 28}, L"Cooldown: " + std::to_wstring(status.globalCooldownRemainingMs) + L" ms  ·  Queue: " + std::to_wstring(status.queueDepth) +
          (ctx.chat.lastBlockText().empty() ? L"" : L"  ·  " + ctx.chat.lastBlockText()), {FontRole::Small, theme::kTextDim});
  y += 34;
  ui.SectionLabel({area.x, y, area.w - 10, 28}, L"TEST NOTES"); y += 30;
  if (snapshot.notes.empty()) {
    ui.Text({area.x, y, area.w - 10, 32}, L"Enable test mode, then press a configured hotkey or choose Simulate below.", {FontRole::Small, theme::kTextDim}); y += 32;
  } else {
    for (size_t i = 0; i < snapshot.notes.size(); ++i) {
      ui.Text({area.x + 8, y, innerWidth, noteHeights[i]}, snapshot.notes[i], {FontRole::Small, theme::kTextDim, Align::Left, true, true});
      y += noteHeights[i];
    }
  }
  y += 12;
  ui.SectionLabel({area.x, y, area.w - 10, 30}, L"SIMULATE AN ACTIVE-PROFILE SLOT"); y += 36;
  if (profile) {
    for (const auto& slot : profile->slots) {
      Rect card{area.x, y, area.w - 10, 58}; y += 68;
      ui.Card(Id2("test.slot", slot.id), card, false);
      Rect row = card.inset(12);
      Rect simulate = row.CutRight(110);
      row.CutRight(12);
      ui.Text(row, slot.name + L"  ·  " + HotkeyDisplay(slot.bind) + L"  ·  " + ChannelShortName(slot.channel), {FontRole::Body});
      if (ui.Button(Id2("test.simulate", slot.id), simulate, L"Simulate", {.enabled = enabled && slot.enabled})) {
        // Recheck the service at the action boundary. UI buttons must never enter the
        // real sender, even if test mode changes while rendering.
        if (ctx.chat.testMode()) {
          const auto result = ctx.chat.Trigger(slot.id, TriggerSource::Ui);
          if (!result.accepted) ctx.host.Toast(BlockReasonText(result.reason), ToastKind::Warning);
          ctx.host.RequestRepaint();
        }
      }
    }
  }
  ui.EndScroll();
}
}  // namespace chatter::ui
