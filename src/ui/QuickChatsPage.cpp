#include "ui/Pages.h"

#include <algorithm>
#include <unordered_map>
#include "core/StringUtil.h"
#include "input/KeyNames.h"

namespace chatter::ui {

void QuickChatsPage::OpenEditor(uint32_t slotId) {
  editing_ = slotId;
  editingProfile_.clear();
  confirmDelete_ = 0;
}

void QuickChatsPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const auto* profile = ctx.config.activeProfile();
  if (editing_ && !editingProfile_.empty() && (!profile || profile->id != editingProfile_)) {
    editing_ = 0;
    confirmDelete_ = 0;
  }
  if (editing_) {
    if (profile) editingProfile_ = profile->id;
    DrawEditor(ui, body, ctx);
    return;
  }
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32), L"Quick chats", {FontRole::Title});
  ui.Text(area.CutTop(30), L"Edit messages, channels and hotkeys. Changes save automatically.", {FontRole::Body, theme::kTextDim});
  area.CutTop(12);
  Rect tools = area.CutTop(36);
  Rect add = tools.CutRight(110);
  tools.CutRight(8);
  Rect resetCdBtn = tools.CutRight(140);
  tools.CutRight(10);
  ui.TextBox(Hash("slots.filter"), tools, &filter_, {.placeholder = L"Filter by name or message", .maxLength = 256});
  if (ui.Button(Hash("slots.resetcd"), resetCdBtn, L"Reset Cooldowns")) {
    ctx.chat.ClearCooldowns();
    ctx.host.Toast(L"Cooldowns reset to zero.", ToastKind::Info);
  }
  if (ui.Button(Hash("slots.add"), add, L"Add slot", {.variant = ButtonVariant::Primary})) {
    const uint32_t id = ctx.profiles.AddSlot();
    if (id) { OpenEditor(id); ctx.host.ConfigChanged(true); }
    else ctx.host.Toast(L"Unable to allocate another slot.", ToastKind::Error);
    return;
  }
  area.CutTop(14);
  if (!profile) return;
  std::unordered_map<BindingKey, size_t> bindCounts;
  std::vector<size_t> visible;
  const std::wstring filter = ToLower(Trim(filter_));
  for (size_t i = 0; i < profile->slots.size(); ++i) {
    const auto& slot = profile->slots[i];
    if (slot.bind.valid()) ++bindCounts[slot.bind.bindingKey()];
    if (filter.empty() || ToLower(slot.name).find(filter) != std::wstring::npos || ToLower(slot.message).find(filter) != std::wstring::npos)
      visible.push_back(i);
  }
  ui.Text(area.CutTop(28), std::to_wstring(visible.size()) + L" slots · Duplicate warnings include disabled slots; only the active profile registers binds.",
          {FontRole::Small, theme::kTextDim});
  const float scroll = ui.BeginScroll(Hash("slots.list"), area, static_cast<float>(visible.size()) * 92);
  uint32_t edit = 0;
  uint32_t move = 0;
  uint32_t duplicateSlotId = 0;
  int delta = 0;
  size_t row = 0;
  for (size_t index : visible) {
    auto& slot = ctx.config.activeProfile()->slots[index];
    Rect card{area.x, area.y - scroll + static_cast<float>(row++) * 92, area.w - 10, 80};
    ui.Card(Id2("slots.row", slot.id), card, false);
    Rect content = card.inset(12);
    Rect actions = content.CutRight(264);
    Rect toggle = actions.CutLeft(44);
    if (ui.Toggle(Id2("slots.enabled", slot.id), toggle.centeredV(28), &slot.enabled)) ctx.host.ConfigChanged(true);
    actions.CutLeft(6);
    if (ui.IconButton(Id2("slots.up", slot.id), actions.CutLeft(30).centeredV(30), icon::kUp,
                      {.enabled = index > 0, .tooltip = L"Move up"})) { move = slot.id; delta = -1; }
    actions.CutLeft(4);
    if (ui.IconButton(Id2("slots.down", slot.id), actions.CutLeft(30).centeredV(30), icon::kDown,
                      {.enabled = index + 1 < profile->slots.size(), .tooltip = L"Move down"})) { move = slot.id; delta = 1; }
    actions.CutLeft(4);
    if (ui.IconButton(Id2("slots.dup", slot.id), actions.CutLeft(30).centeredV(30), icon::kCopy,
                      {.tooltip = L"Duplicate slot"})) { duplicateSlotId = slot.id; }
    actions.CutLeft(4);
    if (ui.IconButton(Id2("slots.padbtn", slot.id), actions.CutLeft(30).centeredV(30), icon::kGame,
                      {.tooltip = L"Visual Controller Editor"})) {
      auto* config = &ctx.config;
      auto* host = &ctx.host;
      const auto profId = ctx.config.config().activeProfileId;
      const uint32_t sId = slot.id;
      ctx.host.BeginControllerEditor([config, host, profId, sId](bool captured, Hotkey key) {
        if (!captured) return;
        for (auto& p : config->config().profiles) {
          if (p.id != profId) continue;
          for (auto& item : p.slots) {
            if (item.id != sId) continue;
            item.bind = key;
            host->ConfigChanged(true);
            return;
          }
        }
      }, slot.bind);
    }
    actions.CutLeft(6);
    if (ui.Button(Id2("slots.edit", slot.id), actions.centeredV(32), L"Edit")) edit = slot.id;
    const auto& s = ctx.config.settings();
    const bool duplicate = slot.bind.valid() && (bindCounts[slot.bind.bindingKey()] > 1 ||
                                                 slot.bind == s.cancelHotkey ||
                                                 slot.bind == s.nextProfileHotkey ||
                                                 slot.bind == s.prevProfileHotkey ||
                                                 (s.enableRadialMenu && slot.bind == s.radialHotkey));
    const std::wstring label = slot.name + L"  ·  " + ChannelShortName(slot.channel) + L"  ·  " + HotkeyDisplay(slot.bind);
    ui.Text(content.CutTop(26), label, {FontRole::BodyStrong, duplicate ? theme::kWarning : theme::kText});
    ui.Text(content, duplicate ? L"Duplicate bind — edit to resolve. " + slot.message : slot.message,
            {FontRole::Small, duplicate ? theme::kWarning : theme::kTextDim});
  }
  ui.EndScroll();
  if (visible.empty()) ui.Text(area.withH(60), L"No matching slots. Clear the filter or add a slot.", {FontRole::Body, theme::kTextDim});
  if (move && ctx.profiles.MoveSlot(move, delta)) ctx.host.ConfigChanged(false);
  if (duplicateSlotId) {
    uint32_t newId = ctx.profiles.DuplicateSlot(duplicateSlotId);
    if (newId) {
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Slot duplicated.", ToastKind::Success);
    }
  }
  if (edit) { OpenEditor(edit); ui.ClearFocus(); }
}

void QuickChatsPage::DrawEditor(Context& ui, const Rect& body, PageContext& ctx) {
  auto* slot = ctx.profiles.FindSlot(editing_);
  if (!slot) { editing_ = 0; confirmDelete_ = 0; return; }
  const bool modal = confirmDelete_ != 0;
  if (modal) ui.BeginInert();
  Rect area = body.inset(theme::kPagePadding);
  Rect heading = area.CutTop(36);
  if (ui.Button(Hash("editor.back"), heading.CutRight(116), L"Back to slots", {.variant = ButtonVariant::Ghost})) {
    editing_ = 0;
    ui.ClearFocus();
  }
  ui.Text(heading, L"Edit quick chat", {FontRole::Title});
  area.CutTop(12);
  const float scroll = ui.BeginScroll(Hash("editor.scroll"), area, 650);
  Rect content{area.x, area.y - scroll, area.w - 10, 650};
  Rect card = content.CutTop(624);
  ui.Card(Hash("editor.card"), card, false);
  Rect form = card.inset(20);
  ui.SectionLabel(form.CutTop(26), L"SLOT NAME");
  if (ui.TextBox(Id2("editor.name", slot->id), form.CutTop(36), &slot->name, {.placeholder = L"Give this slot a name", .maxLength = 120})) ctx.host.ConfigChanged(false);
  form.CutTop(16);
  ui.SectionLabel(form.CutTop(26), L"MESSAGE · UNICODE SUPPORTED");
  if (ui.TextBox(Id2("editor.message", slot->id), form.CutTop(88), &slot->message,
                 {.placeholder = L"What would you like to say?", .multiline = true,
                  .maxLength = static_cast<size_t>(std::max(1, ctx.config.settings().maxMessageLength)) * 2})) {
    slot->message = SanitizeMessage(slot->message);
    ctx.host.ConfigChanged(false);
  }
  const size_t length = CodePointCount(slot->message);
  ui.Text(form.CutTop(26), std::to_wstring(length) + L" / " + std::to_wstring(ctx.config.settings().maxMessageLength) + L" characters · Single-line chat; line breaks are removed.",
          {FontRole::Small, length > static_cast<size_t>(ctx.config.settings().maxMessageLength) ? theme::kWarning : theme::kTextDim});
  form.CutTop(12);
  ui.SectionLabel(form.CutTop(26), L"HOTKEY");
  Rect bindRow = form.CutTop(36);
  Rect clear = bindRow.CutRight(72);
  bindRow.CutRight(6);
  Rect padBtn = bindRow.CutRight(40);
  bindRow.CutRight(6);
  Rect capture = bindRow.CutRight(136);
  bindRow.CutRight(10);
  ui.Text(bindRow, HotkeyDisplay(slot->bind, ctx.config.settings().controllerNamingStyle), {FontRole::Mono});

  if (ui.IconButton(Id2("editor.padbtn", slot->id), padBtn, icon::kGame,
                    {.tooltip = L"Visual Controller Binding Editor"})) {
    const auto profileId = ctx.config.config().activeProfileId;
    const uint32_t slotId = slot->id;
    auto* config = &ctx.config;
    auto* host = &ctx.host;
    ctx.host.BeginControllerEditor([config, host, profileId, slotId](bool captured, Hotkey key) {
      if (!captured) return;
      for (auto& profile : config->config().profiles) {
        if (profile.id != profileId) continue;
        for (auto& item : profile.slots) {
          if (item.id != slotId) continue;
          item.bind = key;
          host->ConfigChanged(true);
          return;
        }
      }
    }, slot->bind);
  }
  if (ui.Button(Id2("editor.capture", slot->id), capture, ctx.host.capturingBind() ? L"Press a key…" : L"Set bind",
                {.enabled = !ctx.host.capturingBind()})) {
    const auto profileId = ctx.config.config().activeProfileId;
    const uint32_t slotId = slot->id;
    auto* config = &ctx.config;
    auto* host = &ctx.host;
    ctx.host.BeginBindCapture([config, host, profileId, slotId](bool captured, Hotkey key) {
      if (!captured) return;
      for (auto& profile : config->config().profiles) {
        if (profile.id != profileId) continue;
        for (auto& item : profile.slots) {
          if (item.id != slotId) continue;
          item.bind = key;
          host->ConfigChanged(true);
          return;
        }
      }
    });
  }
  if (ui.Button(Id2("editor.clear", slot->id), clear, L"Clear", {.enabled = slot->bind.valid() && !ctx.host.capturingBind()})) {
    slot->bind = {};
    ctx.host.ConfigChanged(true);
  }
  std::wstring warning;
  if (slot->bind.valid()) {
    for (const auto& other : ctx.config.activeProfile()->slots) {
      if (other.id != slot->id && other.bind == slot->bind) {
        if (!warning.empty()) warning += L", ";
        warning += other.name.empty() ? L"Slot " + std::to_wstring(other.id) : other.name;
      }
    }
    if (slot->bind == ctx.config.settings().cancelHotkey) {
      if (!warning.empty()) warning += L", ";
      warning += L"emergency cancel";
    }
  }
  if (!warning.empty()) warning = L"Duplicate bind (including disabled slots): " + warning;
  else if (const auto* registration = ctx.hotkeys.StatusFor(slot->id); registration && !registration->registered && slot->enabled)
    warning = registration->error;
  ui.Text(form.CutTop(44), warning.empty() ? L"Capture supports keyboard keys, mouse side buttons, and controller chords.\nEscape cancels; capture times out after 8 seconds." : warning,
          {FontRole::Small, warning.empty() ? theme::kTextDim : theme::kWarning, Align::Left, true, true});
  form.CutTop(8);
  Rect channelRow = form.CutTop(36);
  ui.Text(channelRow.CutLeft(116), L"Chat channel", {FontRole::BodyStrong});
  int channel = static_cast<int>(slot->channel);
  static const std::vector<std::wstring> channels{L"All chat", L"Team chat", L"Party chat"};
  if (ui.Dropdown(Id2("editor.channel", slot->id), channelRow.withW(std::min(240.0f, channelRow.w)), &channel, channels)) {
    slot->channel = static_cast<ChatChannel>(channel);
    ctx.host.ConfigChanged(false);
  }
  form.CutTop(16);
  if (ui.Checkbox(Id2("editor.enabled", slot->id), form.CutTop(32), &slot->enabled, L"Enable this slot")) ctx.host.ConfigChanged(true);
  form.CutTop(22);
  form.CutTop(14);
  ui.SectionLabel(form.CutTop(24), L"TRANSFER TO ANOTHER PROFILE");
  Rect transRow = form.CutTop(34);
  std::vector<std::wstring> otherProfileNames;
  std::vector<std::wstring> otherProfileIds;
  for (const auto& p : ctx.config.config().profiles) {
    if (p.id != ctx.config.config().activeProfileId) {
      otherProfileNames.push_back(p.name);
      otherProfileIds.push_back(p.id);
    }
  }
  if (!otherProfileNames.empty()) {
    if (targetMoveProfile_ >= static_cast<int>(otherProfileNames.size())) targetMoveProfile_ = 0;
    ui.Dropdown(Hash("editor.trans.prof"), transRow.CutLeft(180), &targetMoveProfile_, otherProfileNames);
    transRow.CutLeft(8);
    if (ui.Button(Hash("editor.trans.copy"), transRow.CutLeft(110), L"Copy to Profile")) {
      if (ctx.profiles.CopySlotToProfile(slot->id, otherProfileIds[targetMoveProfile_])) {
        ctx.host.ConfigChanged(false);
        ctx.host.Toast(L"Slot copied to " + otherProfileNames[targetMoveProfile_], ToastKind::Success);
      }
    }
    transRow.CutLeft(8);
    if (ui.Button(Hash("editor.trans.move"), transRow.CutLeft(110), L"Move to Profile")) {
      std::wstring targetName = otherProfileNames[targetMoveProfile_];
      if (ctx.profiles.MoveSlotToProfile(slot->id, otherProfileIds[targetMoveProfile_])) {
        editing_ = 0;
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Slot moved to " + targetName, ToastKind::Success);
      }
    }
  } else {
    ui.Text(transRow, L"Create another profile in the Profiles tab to transfer slots.", {FontRole::Small, theme::kTextDim});
  }

  form.CutTop(18);
  Rect actions = form.CutTop(34);
  if (ui.Button(Hash("editor.delete"), actions.CutLeft(120), L"Delete slot", {.variant = ButtonVariant::Danger})) {
    confirmDelete_ = slot->id;
    ui.ClearFocus();
  }
  actions.CutLeft(8);
  if (ui.Button(Hash("editor.duplicate"), actions.CutLeft(120), L"Duplicate Slot")) {
    uint32_t newId = ctx.profiles.DuplicateSlot(slot->id);
    if (newId) {
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Slot duplicated.", ToastKind::Success);
      editing_ = newId;
    }
  }
  actions.CutLeft(14);
  ui.Text(actions, L"This editor never sends messages to the game.", {FontRole::Small, theme::kTextDim});
  ui.EndScroll();
  if (modal) ui.EndInert();
  if (!modal) return;
  ui.DimBackground();
  Rect dialog{body.cx() - std::min(450.0f, body.w - 40) / 2, body.cy() - 116, std::min(450.0f, body.w - 40), 232};
  ui.Card(Hash("editor.delete.modal"), dialog, false);
  Rect inner = dialog.inset(24);
  ui.Text(inner.CutTop(34), L"Delete this slot?", {FontRole::Heading});
  ui.Text(inner.CutTop(76), L"“" + slot->name + L"” will be removed from this profile. This cannot be undone.",
          {FontRole::Body, theme::kTextDim, Align::Left, true, true});
  inner.CutTop(24);
  Rect buttons = inner.CutTop(34);
  if (ui.Button(Hash("editor.delete.cancel"), buttons.CutLeft(112), L"Keep slot")) confirmDelete_ = 0;
  if (ui.Button(Hash("editor.delete.confirm"), buttons.CutRight(132), L"Delete slot", {.variant = ButtonVariant::Danger})) {
    if (ctx.profiles.RemoveSlot(confirmDelete_)) { editing_ = 0; ctx.host.ConfigChanged(true); }
    confirmDelete_ = 0;
    ui.ClearFocus();
  }
}
}  // namespace chatter::ui
