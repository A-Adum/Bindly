#include "ui/Pages.h"

#include <algorithm>
#include <unordered_map>
#include "core/StringUtil.h"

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
  ui.Text(area.CutTop(30), L"Wheels are radial pages of 8. Name them, reorder them, and fill their sectors. Changes save automatically.",
          {FontRole::Body, theme::kTextDim});
  area.CutTop(12);
  Rect tools = area.CutTop(36);
  Rect addWheel = tools.CutRight(110);
  tools.CutRight(8);
  Rect resetCdBtn = tools.CutRight(140);
  tools.CutRight(10);
  ui.TextBox(Hash("slots.filter"), tools, &filter_, {.placeholder = L"Filter by name or message", .maxLength = 256});
  if (ui.Button(Hash("slots.resetcd"), resetCdBtn, L"Reset Cooldowns")) {
    ctx.chat.ClearCooldowns();
    ctx.host.Toast(L"Cooldowns reset to zero.", ToastKind::Info);
  }
  if (ui.Button(Hash("slots.addwheel"), addWheel, L"Add wheel", {.variant = ButtonVariant::Primary})) {
    ctx.profiles.AddWheel();
    ctx.host.ConfigChanged(true);
    return;
  }
  area.CutTop(14);
  if (!profile) return;

  const std::wstring filter = ToLower(Trim(filter_));
  auto matches = [&](const QuickChatSlot& slot) {
    if (filter.empty()) return true;
    if (ToLower(slot.name).find(filter) != std::wstring::npos) return true;
    for (const auto& message : slot.messages)
      if (ToLower(message).find(filter) != std::wstring::npos) return true;
    return false;
  };

  // Lay the scroll content out first so the visible-row count drives its height.
  struct Row { size_t wheel; size_t sector; bool header; };
  std::vector<Row> rows;
  size_t shownSlots = 0;
  for (size_t w = 0; w < profile->wheels.size(); ++w) {
    std::vector<size_t> sectors;
    for (size_t s = 0; s < profile->wheels[w].slots.size(); ++s)
      if (matches(profile->wheels[w].slots[s])) sectors.push_back(s);
    if (!filter.empty() && sectors.empty()) continue;
    rows.push_back({w, 0, true});
    for (size_t s : sectors) rows.push_back({w, s, false});
    shownSlots += sectors.size();
  }

  ui.Text(area.CutTop(28),
          std::to_wstring(ProfileSlotCount(*profile)) + L" messages across " +
          std::to_wstring(profile->wheels.size()) + L" wheel(s) · " +
          std::to_wstring(shownSlots) + L" shown",
          {FontRole::Small, theme::kTextDim});

  constexpr float kHeaderH = 52.0f;
  constexpr float kSlotH = 92.0f;
  float contentH = 0.0f;
  for (const auto& r : rows) contentH += r.header ? kHeaderH : kSlotH;

  const float scroll = ui.BeginScroll(Hash("slots.list"), area, contentH);
  uint32_t edit = 0;
  uint32_t move = 0;
  uint32_t duplicateSlotId = 0;
  int delta = 0;
  size_t addToWheel = SIZE_MAX;
  size_t moveWheel = SIZE_MAX;
  int wheelDelta = 0;
  size_t removeWheel = SIZE_MAX;
  float y = area.y - scroll;

  for (const auto& r : rows) {
    auto* active = ctx.config.activeProfile();
    if (!active || r.wheel >= active->wheels.size()) break;
    auto& wheel = active->wheels[r.wheel];

    if (r.header) {
      Rect head{area.x, y, area.w - 10, kHeaderH - 10};
      y += kHeaderH;
      Rect inner = head;
      Rect wheelActions = inner.CutRight(216);
      const bool full = wheel.slots.size() >= kRadialSectorCount;
      if (ui.Button(Id2("wheel.add", r.wheel), wheelActions.CutLeft(84).centeredV(30), L"Add slot",
                    {.enabled = !full, .tooltip = full ? L"This wheel already has all 8 sectors" : L"Append a slot to this wheel"}))
        addToWheel = r.wheel;
      wheelActions.CutLeft(6);
      if (ui.IconButton(Id2("wheel.up", r.wheel), wheelActions.CutLeft(30).centeredV(30), icon::kUp,
                        {.enabled = r.wheel > 0, .tooltip = L"Move wheel earlier"})) { moveWheel = r.wheel; wheelDelta = -1; }
      wheelActions.CutLeft(4);
      if (ui.IconButton(Id2("wheel.down", r.wheel), wheelActions.CutLeft(30).centeredV(30), icon::kDown,
                        {.enabled = r.wheel + 1 < active->wheels.size(), .tooltip = L"Move wheel later"})) { moveWheel = r.wheel; wheelDelta = 1; }
      wheelActions.CutLeft(4);
      if (ui.IconButton(Id2("wheel.del", r.wheel), wheelActions.CutLeft(30).centeredV(30), icon::kDelete,
                        {.enabled = active->wheels.size() > 1, .tooltip = L"Delete this wheel and its slots"}))
        removeWheel = r.wheel;

      ui.Text(inner.CutLeft(70).centeredV(24), L"WHEEL " + std::to_wstring(r.wheel + 1),
              {FontRole::Caption, theme::kTextMuted});
      Rect nameBox = inner.CutLeft(std::min(240.0f, inner.w)).centeredV(30);
      if (ui.TextBox(Id2("wheel.name", r.wheel), nameBox, &wheel.name,
                     {.placeholder = L"Name this wheel", .maxLength = 40})) {
        ctx.host.ConfigChanged(false);
      }
      ui.Text(inner.centeredV(24),
              L"  " + std::to_wstring(wheel.slots.size()) + L" / " + std::to_wstring(kRadialSectorCount) + L" sectors",
              {FontRole::Small, theme::kTextDim});
      continue;
    }

    if (r.sector >= wheel.slots.size()) continue;
    auto& slot = wheel.slots[r.sector];
    Rect card{area.x + 16, y, area.w - 26, kSlotH - 12};
    y += kSlotH;
    ui.Card(Id2("slots.row", slot.id), card, false);
    Rect content = card.inset(12);
    Rect actions = content.CutRight(230);
    Rect toggle = actions.CutLeft(44);
    if (ui.Toggle(Id2("slots.enabled", slot.id), toggle.centeredV(28), &slot.enabled)) ctx.host.ConfigChanged(true);
    actions.CutLeft(6);
    if (ui.IconButton(Id2("slots.up", slot.id), actions.CutLeft(30).centeredV(30), icon::kUp,
                      {.enabled = r.sector > 0, .tooltip = L"Earlier sector"})) { move = slot.id; delta = -1; }
    actions.CutLeft(4);
    if (ui.IconButton(Id2("slots.down", slot.id), actions.CutLeft(30).centeredV(30), icon::kDown,
                      {.enabled = r.sector + 1 < wheel.slots.size(), .tooltip = L"Later sector"})) { move = slot.id; delta = 1; }
    actions.CutLeft(4);
    if (ui.IconButton(Id2("slots.dup", slot.id), actions.CutLeft(30).centeredV(30), icon::kCopy,
                      {.tooltip = L"Duplicate slot"})) { duplicateSlotId = slot.id; }
    actions.CutLeft(4);
    if (ui.Button(Id2("slots.edit", slot.id), actions.centeredV(32), L"Edit")) edit = slot.id;

    std::wstring label = slot.name + L"  ·  " + ChannelShortName(slot.channel) +
                         L"  ·  " + RadialSectorName(r.sector);
    if (slot.variantCount() > 1) label += L"  ·  " + std::to_wstring(slot.variantCount()) + L" variants";
    ui.Text(content.CutTop(26), label, {FontRole::BodyStrong, slot.enabled ? theme::kText : theme::kTextMuted});
    ui.Text(content, slot.hasMessage() ? slot.primaryMessage() : L"No message yet — edit to add one.",
            {FontRole::Small, theme::kTextDim});
  }
  ui.EndScroll();
  if (rows.empty()) ui.Text(area.withH(60), L"No matching slots. Clear the filter or add a wheel.", {FontRole::Body, theme::kTextDim});

  if (addToWheel != SIZE_MAX) {
    const uint32_t id = ctx.profiles.AddSlot(addToWheel);
    if (id) { OpenEditor(id); ctx.host.ConfigChanged(true); }
    else ctx.host.Toast(L"That wheel is full. Add another wheel.", ToastKind::Warning);
    return;
  }
  if (moveWheel != SIZE_MAX && ctx.profiles.MoveWheel(moveWheel, wheelDelta)) ctx.host.ConfigChanged(false);
  if (removeWheel != SIZE_MAX) {
    if (ctx.profiles.RemoveWheel(removeWheel)) {
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Wheel removed.", ToastKind::Success);
    } else {
      ctx.host.Toast(L"A profile keeps at least one wheel.", ToastKind::Warning);
    }
    return;
  }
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
  // Height grows with the variant list.
  const size_t variantRows = std::max<size_t>(slot->messages.size(), 1);
  const float cardH = 470.0f + static_cast<float>(variantRows) * 64.0f;
  const float scroll = ui.BeginScroll(Hash("editor.scroll"), area, cardH + 26.0f);
  Rect content{area.x, area.y - scroll, area.w - 10, cardH + 26.0f};
  Rect card = content.CutTop(cardH);
  ui.Card(Hash("editor.card"), card, false);
  Rect form = card.inset(20);
  ui.SectionLabel(form.CutTop(26), L"SLOT NAME");
  if (ui.TextBox(Id2("editor.name", slot->id), form.CutTop(36), &slot->name, {.placeholder = L"Give this slot a name", .maxLength = 120})) ctx.host.ConfigChanged(false);
  form.CutTop(16);

  ui.SectionLabel(form.CutTop(26), L"MESSAGE VARIANTS · ONE IS PICKED AT RANDOM PER SEND");
  ui.Text(form.CutTop(34),
          L"Several phrasings of the same idea. Chatter never sends the same variant twice in a row,\n"
          L"so repeated use does not look scripted. One variant behaves exactly like a fixed message.",
          {FontRole::Small, theme::kTextDim, Align::Left, true, true});

  const auto maxLen = static_cast<size_t>(std::max(1, ctx.config.settings().maxMessageLength));
  size_t removeVariant = SIZE_MAX;
  for (size_t i = 0; i < slot->messages.size(); ++i) {
    Rect row = form.CutTop(58);
    Rect del = row.CutRight(36);
    row.CutRight(8);
    if (ui.TextBox(Id2("editor.variant", slot->id * 100 + i), row.CutTop(36), &slot->messages[i],
                   {.placeholder = L"What would you like to say?", .maxLength = maxLen * 2})) {
      slot->messages[i] = SanitizeMessage(slot->messages[i]);
      ctx.host.ConfigChanged(false);
    }
    const size_t length = CodePointCount(slot->messages[i]);
    ui.Text(row, std::to_wstring(length) + L" / " + std::to_wstring(maxLen) + L" characters",
            {FontRole::Small, length > maxLen ? theme::kWarning : theme::kTextDim});
    if (ui.IconButton(Id2("editor.variant.del", slot->id * 100 + i), del.withH(36).centeredV(32), icon::kDelete,
                      {.enabled = slot->messages.size() > 1, .tooltip = L"Remove this variant"}))
      removeVariant = i;
    form.CutTop(6);
  }
  if (slot->messages.empty()) {
    ui.Text(form.CutTop(30), L"No variants yet — add one below.", {FontRole::Small, theme::kWarning});
  }
  Rect addVariantRow = form.CutTop(34);
  const bool variantsFull = slot->messages.size() >= kMaxMessageVariants;
  if (ui.Button(Id2("editor.variant.add", slot->id), addVariantRow.CutLeft(140).centeredV(30), L"Add variant",
                {.enabled = !variantsFull,
                 .tooltip = variantsFull ? L"Variant limit reached" : L"Another phrasing of the same message"})) {
    slot->messages.emplace_back();
    ctx.host.ConfigChanged(false);
  }
  ui.Text(addVariantRow.centeredV(24),
          L"  " + std::to_wstring(slot->messages.size()) + L" / " + std::to_wstring(kMaxMessageVariants),
          {FontRole::Small, theme::kTextDim});
  if (removeVariant != SIZE_MAX && slot->messages.size() > 1) {
    slot->messages.erase(slot->messages.begin() + static_cast<ptrdiff_t>(removeVariant));
    ctx.host.ConfigChanged(true);
  }

  form.CutTop(12);
  ui.SectionLabel(form.CutTop(26), L"RADIAL POSITION");
  const auto at = ctx.profiles.LocateSlot(slot->id);
  const auto* activeProfile = ctx.config.activeProfile();
  std::wstring positionText = L"Unplaced";
  if (at.found && activeProfile && at.wheel < activeProfile->wheels.size())
    positionText = RadialPositionLabel(activeProfile->wheels[at.wheel], at.sector);
  ui.Text(form.CutTop(30), positionText, {FontRole::Mono, theme::kAccent});

  // Moving between wheels is the only way to change page, so it belongs here.
  Rect wheelRow = form.CutTop(36);
  ui.Text(wheelRow.CutLeft(116), L"Move to wheel", {FontRole::BodyStrong});
  std::vector<std::wstring> wheelNames;
  std::vector<size_t> wheelIndices;
  if (activeProfile) {
    for (size_t w = 0; w < activeProfile->wheels.size(); ++w) {
      if (at.found && w == at.wheel) continue;
      if (activeProfile->wheels[w].slots.size() >= kRadialSectorCount) continue;
      wheelNames.push_back(activeProfile->wheels[w].name);
      wheelIndices.push_back(w);
    }
  }
  if (wheelNames.empty()) {
    ui.Text(wheelRow, L"No other wheel has a free sector.", {FontRole::Small, theme::kTextDim});
  } else {
    if (targetMoveWheel_ >= static_cast<int>(wheelNames.size())) targetMoveWheel_ = 0;
    ui.Dropdown(Hash("editor.wheel.pick"), wheelRow.CutLeft(200), &targetMoveWheel_, wheelNames);
    wheelRow.CutLeft(8);
    if (ui.Button(Hash("editor.wheel.move"), wheelRow.CutLeft(110), L"Move")) {
      if (ctx.profiles.MoveSlotToWheel(slot->id, wheelIndices[targetMoveWheel_])) {
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Moved to " + wheelNames[targetMoveWheel_], ToastKind::Success);
      }
    }
  }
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
