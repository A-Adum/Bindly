#include "ui/Pages.h"

#include <algorithm>
#include "input/KeyNames.h"

namespace chatter::ui {
void DashboardPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32), L"Your quick chats", {FontRole::Title});
  ui.Text(area.CutTop(28), L"One hotkey. Your words. Cards open the editor — they never send chat.",
          {FontRole::Body, theme::kTextDim});
  area.CutTop(12);
  auto& config = ctx.config.config();
  std::vector<std::wstring> names;
  int active = 0;
  for (size_t i = 0; i < config.profiles.size(); ++i) {
    names.push_back(config.profiles[i].name);
    if (config.profiles[i].id == config.activeProfileId) active = static_cast<int>(i);
  }
  Rect controls = area.CutTop(36);
  if (ui.Dropdown(Hash("dashboard.profile"), controls.CutLeft(std::min(300.0f, controls.w * 0.55f)), &active, names)) {
    ctx.chat.CancelCurrent(false);
    ctx.config.SetActiveProfile(config.profiles[static_cast<size_t>(active)].id);
    ctx.host.ConfigChanged(true);
  }
  controls.CutLeft(18);
  if (ui.Checkbox(Hash("dashboard.enabled"), controls, &config.settings.quickChatEnabled, L"Quick chats enabled")) {
    if (!config.settings.quickChatEnabled) ctx.chat.CancelCurrent(false);
    ctx.host.ConfigChanged(true);
  }
  area.CutTop(16);
  Rect status = area.CutTop(98);
  ui.Card(Hash("dashboard.status"), status, false);
  Rect inner = status.inset(16);
  const auto game = ctx.game.Snapshot();
  const auto execution = ctx.chat.Status();
  const bool test = ctx.chat.testMode();
  const wchar_t* state = test ? L"INTERNAL TEST MODE" : game.foreground ? L"ROCKET LEAGUE FOCUSED" : game.running ? L"WAITING FOR GAME FOCUS" : L"ROCKET LEAGUE NOT RUNNING";
  ui.Badge({inner.x, inner.y, ui.BadgeWidth(state), 24}, state,
           test ? theme::kAccentSoft : game.foreground ? theme::kSuccessSoft : theme::kWarningSoft,
           test ? theme::kAccent : game.foreground ? theme::kSuccess : theme::kWarning);
  const std::wstring cooldown = execution.globalCooldownRemainingMs > 0
      ? L"Cooldown: " + std::to_wstring(execution.globalCooldownRemainingMs) + L" ms"
      : execution.busy ? L"Typing: " + execution.slotName : L"Ready for a deliberate hotkey press";
  ui.Text({inner.x, inner.y + 34, inner.w - 54, 28}, cooldown, {FontRole::Body, theme::kTextDim});
  const float progress = execution.globalCooldownTotalMs > 0
      ? static_cast<float>(execution.globalCooldownRemainingMs) / execution.globalCooldownTotalMs : 0.0f;
  ui.Ring(inner.right() - 18, inner.cy(), 18, 3, std::clamp(progress, 0.0f, 1.0f), theme::kBorderStrong, theme::kAccent);
  area.CutTop(16);
  const auto* profile = ctx.config.activeProfile();
  if (!profile) {
    ui.Text(area, L"Create a profile to get started.", {FontRole::Body, theme::kTextDim});
    return;
  }
  ui.SectionLabel(area.CutTop(30), profile->name + L"  /  " + std::to_wstring(profile->slots.size()) + L" slots");
  const int columns = std::max(1, static_cast<int>((area.w + 12) / 250));
  const float width = (area.w - (columns - 1) * 12 - 10) / columns;
  const size_t rows = (profile->slots.size() + columns - 1) / columns;
  const float scroll = ui.BeginScroll(Hash("dashboard.slots"), area, static_cast<float>(rows) * 144);
  uint32_t edit = 0;
  for (size_t i = 0; i < profile->slots.size(); ++i) {
    const auto& slot = profile->slots[i];
    Rect card{area.x + static_cast<float>(i % columns) * (width + 12),
              area.y - scroll + static_cast<float>(i / columns) * 144, width, 132};
    if (ui.Card(Id2("dashboard.slot", slot.id), card, true)) edit = slot.id;
    Rect content = card.inset(14);
    ui.Text(content.CutTop(25), slot.name, {FontRole::Heading});
    ui.Text(content.CutTop(36), slot.message.empty() ? L"Add your message…" : slot.message,
            {FontRole::Body, slot.enabled ? theme::kTextDim : theme::kTextMuted});
    const std::wstring bind = slot.enabled ? HotkeyDisplay(slot.bind) : L"Disabled";
    ui.Badge({content.x, content.y + 8, std::min(content.w * 0.65f, ui.BadgeWidth(bind)), 23},
             bind, theme::kAccentSoft, theme::kAccent);
    ui.Text({content.x + content.w * 0.65f, content.y + 8, content.w * 0.35f, 23}, ChannelShortName(slot.channel),
            {FontRole::Small, theme::kTextDim, Align::Right});
  }
  ui.EndScroll();
  if (edit) ctx.host.EditSlot(edit);
}
}  // namespace chatter::ui
