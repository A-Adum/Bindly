#include "ui/Pages.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <span>
#include <utility>
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "game/Playlists.h"

namespace chatter::ui {
namespace {
std::wstring_view FirstRuleMessage(const QuickChatSlot& slot) {
  for (const auto& rule : slot.smartRules)
    for (const auto& message : rule.messages)
      if (!message.empty()) return message;
  return {};
}

// Match the target and the displayed stats against the same roster update.
void DrawLiveTarget(Context& ui, Rect area, PageContext& ctx, OpponentTarget choice) {
  if (choice == OpponentTarget::None) {
    ui.Text(area, L"Choose a target for player stats, rank rules or opponent placeholders. Match fields work without one.",
            {FontRole::Small, theme::kTextDim});
    return;
  }
  const bool compare = ctx.config.settings().compareOwnMmr;
  const bool gap = choice == OpponentTarget::BiggestRankGap;
  const auto warn = [&](std::wstring_view text) {
    ui.Text(area, text, {FontRole::Small, theme::kWarning, Align::Left, true, true});
  };
  if (gap && !compare) {
    warn(L"Turn on Compare my MMR in Settings → Privacy to use this rule.");
    return;
  }
  const auto snapshot = ctx.opponents.Snapshot();
  if (gap && !snapshot.rankLookupConfigured) {
    warn(L"MMR comparison requires a configured rank provider.");
    return;
  }
  if (snapshot.opponents.empty()) {
    if (gap) warn(L"Waiting for live opponents. The gap needs both your MMR and an opponent’s MMR.");
    else if (snapshot.status.empty()) warn(L"Waiting for live opponents from the Rocket League Stats API.");
    else warn(snapshot.status);
    return;
  }
  if (choice == OpponentTarget::Random) {
    ui.Text(area, L"Live: picks one of " + std::to_wstring(snapshot.opponents.size()) + L" opponents each time",
            {FontRole::Small, theme::kAccent});
    return;
  }
  if (gap && !game::RankPlaylist(snapshot.playlistId)) {
    warn(L"MMR comparison requires a playlist with ranks.");
    return;
  }
  if (gap && snapshot.localMmr < 0) {
    warn(L"Waiting for your MMR. The gap needs both your MMR and an opponent’s MMR.");
    return;
  }
  const auto target = game::OpponentContext::ResolveFromSnapshot(snapshot, choice);
  if (!target) {
    switch (choice) {
      case OpponentTarget::BiggestRankGap: warn(L"Your MMR is known. Waiting for an opponent’s MMR."); break;
      case OpponentTarget::LastScorer: warn(L"Waiting for an opponent to score."); break;
      case OpponentTarget::LastCrossbar: warn(L"Waiting for an opponent to hit the crossbar."); break;
      case OpponentTarget::MostShotsNoGoals: warn(L"No opponent with shots and no goals yet."); break;
      case OpponentTarget::WorstAccuracy: warn(L"Waiting for an opponent with at least one shot."); break;
      default: warn(L"No opponent matches this target yet."); break;
    }
    return;
  }

  std::wstring live = L"Live: " + target->name;
  if (!target->car.empty()) live += L" · " + target->car;
  if (!target->rank.empty()) live += L" · " + target->rank;
  if (target->division >= 0 && target->division <= 3) live += L" Div " + std::to_wstring(target->division + 1);
  if (target->mmr >= 0) {
    live += L" · " + std::to_wstring(target->mmr) + L" MMR";
    if (compare && snapshot.localMmr >= 0)
      live += L" · gap " + std::to_wstring(std::abs(target->mmr - snapshot.localMmr)) + L" MMR";
  } else {
    live += snapshot.rankLookupConfigured ? L" · rank pending" : L" · rank provider not configured";
  }
  ui.Text(area.CutTop(22), live, {FontRole::Small, theme::kAccent});
  std::wstring stats;
  auto stat = [&](int value, const wchar_t* unit) {
    if (value < 0) return;
    if (!stats.empty()) stats += L"  ·  ";
    stats += std::to_wstring(value);
    stats += unit;
  };
  stat(target->score, L" pts");
  stat(target->goals, L" goals");
  stat(target->shots, L" shots");
  stat(target->accuracy(), L"% accuracy");
  stat(target->saves, L" saves");
  stat(target->assists, L" assists");
  stat(target->touches, L" touches");
  stat(target->demos, L" demos");
  stat(target->crossbarHits, L" crossbar hits");
  ui.Text(area, stats.empty() ? L"Waiting for player stats." : std::wstring_view(stats), {FontRole::Small, theme::kTextDim});
}

const std::vector<std::wstring> kChannels{L"Everyone", L"Team", L"Party"};

QuickChatSlot* SelectedSlot(PageContext& ctx, const WheelSelection& selection) {
  auto* wheel = ctx.profiles.FindWheel(selection.wheel);
  return wheel && selection.sector < wheel->slots.size() ? &wheel->slots[selection.sector] : nullptr;
}

std::wstring_view MessageAt(const QuickChatSlot& slot, size_t variant = 0) {
  if (variant < slot.messages.size() && !slot.messages[variant].empty()) return slot.messages[variant];
  if (!slot.primaryMessage().empty()) return slot.primaryMessage();
  return FirstRuleMessage(slot);
}

Id MessageField(size_t wheel, size_t sector, size_t variant) {
  return Id2("qc.message", (wheel * kRadialSectorCount + sector) * kMaxMessageVariants + variant);
}

void SetLabel(QuickChatSlot& slot, std::wstring_view line) {
  if (line.empty()) {
    slot.name = L"Message " + std::to_wstring(slot.id);
    return;
  }
  size_t end = std::min<size_t>(line.size(), 80);
  if (IsHighSurrogate(line[end - 1])) --end;
  slot.name.assign(line.substr(0, end));
}
}  // namespace

void QuickChatsPage::OpenEditor(uint32_t slotId) {
  open_ = slotId;
  editing_ = 0;
  listView_ = false;
  modal_ = Modal::None;
  menu_ = Menu::None;
}

void QuickChatsPage::Select(Context& ui, WheelSelection selection) {
  selection_ = selection;
  textGroup_ = 0;
  ui.ClearFocus();
  ui.RequestRepaint();
}

void QuickChatsPage::Prepare(PageContext& ctx, Id text, const Profile* destination) {
  if (text && text == textGroup_) return;
  textGroup_ = 0;
  history_.Prepare(*ctx.config.activeProfile(), selection_, destination);
}

void QuickChatsPage::Changed(PageContext& ctx, Id text) {
  history_.Commit();
  textGroup_ = text;
  ctx.chat.ReleaseAllPreviews();
  ctx.host.ConfigChanged(true);
  revision_ = ctx.config.revision();
}

// TextBox mutates its string in place. Keep the old value available until an
// actual edit, and group consecutive keystrokes in the same field as one undo.
bool QuickChatsPage::TextField(Context& ui, PageContext& ctx, Id id, Rect box,
                               std::wstring& text, const TextBoxOpts& opts) {
  const auto& in = ui.input();
  if ((in.keys.empty() && in.chars.empty()) || (!ui.HasFocus(id) && !in.leftPressed && !in.leftDoubleClick)) {
    ui.TextBox(id, box, &text, opts);
    return false;
  }
  // The large field wraps for readability, but a game message has one line.
  // Enter can also arrive as WM_CHAR in the same frame that opened the field.
  const bool enter = opts.multiline && (in.chars == L"\r" || in.chars == L"\n");
  std::wstring draft = text;
  if (!ui.TextBox(id, box, &draft, opts) || enter) return false;
  if (opts.multiline) std::replace(draft.begin(), draft.end(), L'\n', L' ');
  draft = SanitizeMessage(draft);
  if (draft == text) return false;
  Prepare(ctx, id);
  text = std::move(draft);
  return true;
}

bool QuickChatsPage::HistoryControls(Context& ui, Rect& bar, PageContext& ctx) {
  const bool textEdit = ui.interactive() && ui.wantsCaretTimer() && !ui.HasFocus(Hash("slots.filter"));
  const auto shortcut = [&](uint32_t key, uint32_t mods) {
    if (!textEdit) return ui.ConsumeKey(key, mods);
    for (const auto& input : ui.input().keys)
      if (input.mods == mods && input.vk == key) return true;
    return false;
  };
  const auto redoButton = bar.CutRight(38);
  const auto undoButton = bar.CutRight(38);
  bool undo = ui.IconButton(Hash("qc.undo"), undoButton, L"\uE7A7",
                            {.variant = ButtonVariant::Ghost, .enabled = history_.canUndo(),
                             .tooltip = L"Undo (Ctrl+Z)"}) || shortcut('Z', Mod::Ctrl);
  bool redo = ui.IconButton(Hash("qc.redo"), redoButton, L"\uE7A6",
                            {.variant = ButtonVariant::Ghost, .enabled = history_.canRedo(),
                             .tooltip = L"Redo (Ctrl+Y)"}) || shortcut('Y', Mod::Ctrl) ||
              shortcut('Z', Mod::Ctrl | Mod::Shift);
  if ((!undo && !redo) || !history_.Step(!undo, ctx.config.config(), selection_)) return false;
  drag_.Clear();
  const auto* restored = SelectedSlot(ctx, selection_);
  if (!restored || restored->id != editing_) editing_ = 0;
  Changed(ctx);
  ui.ClearFocus();
  ui.RequestRepaint();
  return true;
}

void QuickChatsPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const auto* profile = ctx.config.activeProfile();
  if (!profile || profile->id != profileId_ || ctx.config.revision() != revision_) {
    // Profile switches and backup restores may reuse the same numeric slot ids.
    history_ = {};
    textGroup_ = 0;
    drag_.Clear();
    modal_ = Modal::None;
    menu_ = Menu::None;
    editing_ = 0;
    if (!profile || profile->id != profileId_) {
      selection_ = {};
      if (profile) selection_.wheel = static_cast<size_t>(std::max(0, ResolveRadialStartWheel(ctx.config.settings(), profile)));
      filter_.clear();
      profileId_ = profile ? profile->id : L"";
    }
    revision_ = ctx.config.revision();
  }
  Rect area = body.inset(theme::kPagePadding);
  if (!profile) {
    if (ui.Button(Hash("qc.profiles"), area.CutTop(40).withW(200), L"Choose a profile"))
      ctx.host.NavigateTo(PageId::Profiles);
    return;
  }
  if (profile->wheels.empty()) {
    auto bar = area.CutTop(40);
    if (HistoryControls(ui, bar, ctx)) return;
    ui.EmptyState(area, icon::kChat, L"No wheels yet", L"Add your first wheel to start writing quick chats.");
    if (ui.Button(Hash("qc.first"), {area.cx() - 80, area.cy() + 54, 160, 40}, L"Add wheel",
                  {.variant = ButtonVariant::Primary, .icon = icon::kAdd})) {
      Prepare(ctx);
      AddWheel(ui, ctx, ctx.profiles.AddWheel());
    }
    return;
  }
  if (open_) {
    const auto at = ctx.profiles.LocateSlot(std::exchange(open_, 0u));
    if (at.found) Select(ui, {at.wheel, at.sector});
  }
  selection_.wheel = std::min(selection_.wheel, profile->wheels.size() - 1);
  if (textGroup_ && !ui.HasFocus(textGroup_)) textGroup_ = 0;
  const bool overlay = modalOpen();
  if (overlay) ui.BeginInert();
  if (editing_) DrawEditor(ui, body, ctx);
  else if (listView_) DrawList(ui, area, ctx);
  else DrawWheel(ui, area, ctx);
  if (overlay) {
    ui.EndInert();
    if (menu_ != Menu::None) DrawMenu(ui, body, ctx);
    else if (modal_ != Modal::None) DrawModal(ui, body, ctx);
  }
}

void QuickChatsPage::DrawList(Context& ui, Rect area, PageContext& ctx) {
    const auto* profile = ctx.config.activeProfile();
    Rect tools = area.CutTop(40);
    if (HistoryControls(ui, tools, ctx)) return;
    if (ui.Button(Hash("slots.back"), tools.CutLeft(140), L"Back to wheel",
                  {.variant = ButtonVariant::Ghost, .icon = icon::kLeft}) || ui.ConsumeKey(VK_ESCAPE)) {
      listView_ = false;
      Select(ui, selection_);
      return;
    }
    const Rect addWheel = tools.CutRight(132);
    tools.CutRight(10);
    ui.TextBox(Hash("slots.filter"), tools, &filter_, {.placeholder = L"Find a name or message", .icon = icon::kSearch});
    if (ui.Button(Hash("slots.addwheel"), addWheel, L"New wheel", {.variant = ButtonVariant::Primary, .icon = icon::kAdd}))
      OpenMenu(ui, Menu::NewWheel, addWheel);
    area.CutTop(12);
    const std::wstring filter = ToLower(Trim(filter_));
    auto matches = [&](const QuickChatSlot& slot) {
      if (filter.empty()) return true;
      if (ToLower(slot.name).find(filter) != std::wstring::npos) return true;
      for (const auto& message : slot.messages)
        if (ToLower(message).find(filter) != std::wstring::npos) return true;
      for (const auto& rule : slot.smartRules)
        for (const auto& message : rule.messages)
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
            std::to_wstring(profile->wheels.size()) + L" wheels · " +
            std::to_wstring(shownSlots) + L" shown",
            {FontRole::Small, theme::kTextDim});

    constexpr float kHeaderH = 52.0f;
    constexpr float kSlotH = 58.0f;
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
                          {.variant = ButtonVariant::Ghost, .enabled = r.wheel > 0, .tooltip = L"Move wheel earlier"})) { moveWheel = r.wheel; wheelDelta = -1; }
        wheelActions.CutLeft(4);
        if (ui.IconButton(Id2("wheel.down", r.wheel), wheelActions.CutLeft(30).centeredV(30), icon::kDown,
                          {.variant = ButtonVariant::Ghost, .enabled = r.wheel + 1 < active->wheels.size(), .tooltip = L"Move wheel later"})) { moveWheel = r.wheel; wheelDelta = 1; }
        wheelActions.CutLeft(4);
        if (ui.IconButton(Id2("wheel.del", r.wheel), wheelActions.CutLeft(30).centeredV(30), icon::kDelete,
                          {.variant = ButtonVariant::Ghost, .enabled = active->wheels.size() > 1, .tooltip = L"Delete this wheel and its slots"}))
          removeWheel = r.wheel;

        ui.Text(inner.CutLeft(70).centeredV(24), L"Wheel " + std::to_wstring(r.wheel + 1),
                {FontRole::Caption, theme::kTextMuted});
        Rect nameBox = inner.CutLeft(std::min(240.0f, inner.w)).centeredV(30);
        const auto nameId = Id2("wheel.name", r.wheel);
        if (TextField(ui, ctx, nameId, nameBox, wheel.name, {.placeholder = L"Name this wheel", .maxLength = 40}))
          Changed(ctx, nameId);
        ui.Text(inner.centeredV(24),
                L"  " + std::to_wstring(wheel.slots.size()) + L" / " + std::to_wstring(kRadialSectorCount) + L" sectors",
                {FontRole::Small, theme::kTextDim});
        continue;
      }

      if (r.sector >= wheel.slots.size()) continue;
      auto& slot = wheel.slots[r.sector];
      Rect line{area.x, y, area.w - 10, kSlotH};
      y += kSlotH;
      if (line.intersect(area).empty()) continue;
      ui.HLine(line.x, line.right(), line.bottom() - .5f);
      if (ui.input().mouseInside && line.contains(ui.input().mouseX, ui.input().mouseY)) ui.FillRect(line, theme::kHover);
      ui.FillCircle(line.x + 6, line.cy(), 3, theme::ChannelColor(slot.channel));
      Rect content = line.insetLTRB(20, 6, 0, 6);
      Rect actions = content.CutRight(230);
      Rect toggle = actions.CutLeft(44);
      bool enabled = slot.enabled;
      if (ui.Toggle(Id2("slots.enabled", slot.id), toggle.centeredV(28), &enabled)) {
        Prepare(ctx);
        slot.enabled = enabled;
        Changed(ctx);
      }
      actions.CutLeft(6);
      if (ui.IconButton(Id2("slots.up", slot.id), actions.CutLeft(30).centeredV(30), icon::kUp,
                        {.variant = ButtonVariant::Ghost, .enabled = r.sector > 0, .tooltip = L"Earlier sector"})) { move = slot.id; delta = -1; }
      actions.CutLeft(4);
      if (ui.IconButton(Id2("slots.down", slot.id), actions.CutLeft(30).centeredV(30), icon::kDown,
                        {.variant = ButtonVariant::Ghost, .enabled = r.sector + 1 < wheel.slots.size(), .tooltip = L"Later sector"})) { move = slot.id; delta = 1; }
      actions.CutLeft(4);
      if (ui.IconButton(Id2("slots.dup", slot.id), actions.CutLeft(30).centeredV(30), icon::kCopy,
                        {.variant = ButtonVariant::Ghost, .tooltip = L"Duplicate slot"})) { duplicateSlotId = slot.id; }
      actions.CutLeft(4);
      if (ui.Button(Id2("slots.edit", slot.id), actions.centeredV(32), L"Edit")) edit = slot.id;

      std::wstring label = slot.name + L"  ·  " + kChannels[static_cast<int>(slot.channel)] +
                           L"  ·  " + RadialSectorName(r.sector);
      if (slot.variantCount() > 1) label += L"  ·  " + std::to_wstring(slot.variantCount()) + L" variants";
      ui.Text(content.CutTop(26), label, {FontRole::BodyStrong, slot.enabled ? theme::kText : theme::kTextMuted});
      std::wstring_view summary = slot.primaryMessage();
      if (summary.empty()) {
        summary = FirstRuleMessage(slot);
        if (!summary.empty()) ui.Text(content.CutLeft(30), L"Rule:", {FontRole::Small, theme::kTextDim});
      }
      ui.Text(content, !summary.empty() ? summary : L"Choose Edit to add a message.",
              {FontRole::Small, theme::kTextDim});
    }
    ui.EndScroll();
    if (rows.empty()) ui.Text(area.withH(60), L"No matching slots. Clear the filter or add a wheel.", {FontRole::Body, theme::kTextDim});

    if (addToWheel != SIZE_MAX) {
      listView_ = false;
      Select(ui, {addToWheel, profile->wheels[addToWheel].slots.size()});
      ui.SetFocus(MessageField(selection_.wheel, selection_.sector, 0), true);
    } else if (moveWheel != SIZE_MAX) {
      Prepare(ctx);
      if (ctx.profiles.MoveWheel(moveWheel, wheelDelta)) Changed(ctx);
    } else if (removeWheel != SIZE_MAX) {
      Select(ui, {removeWheel});
      OpenModal(ui, Modal::Delete, ctx);
    } else if (move) {
      Prepare(ctx);
      if (ctx.profiles.MoveSlot(move, delta)) Changed(ctx);
    } else if (duplicateSlotId) {
      const auto at = ctx.profiles.LocateSlot(duplicateSlotId);
      Select(ui, {at.wheel, at.sector});
      Duplicate(ui, ctx);
    } else if (edit) {
      OpenEditor(edit);
      ui.ClearFocus();
    }
}

void QuickChatsPage::OpenModal(Context& ui, Modal modal, PageContext& ctx) {
  menu_ = Menu::None;
  modal_ = modal;
  wheelNameBuffer_ = ctx.profiles.FindWheel(selection_.wheel)->name;
  wheelModalError_.clear();
  if (modal == Modal::ImportTemplate) templates_ = ListWheelTemplates();
  if (modal == Modal::Preview) {
    const auto* slot = SelectedSlot(ctx, selection_);
    ui.ScrollTo(Hash("qc.preview"), 0);
    preview_ = ctx.chat.PreviewSlot(slot->id);
    ctx.chat.ReleasePreview(slot->id);
  }
  drag_.Clear();
  ui.ClearFocus();
  ui.RequestRepaint();
}

void QuickChatsPage::DrawModal(Context& ui, const Rect& body, PageContext& ctx) {
  const auto close = [&] {
    modal_ = Modal::None;
    wheelModalError_.clear();
    ui.ClearFocus();
    ui.RequestRepaint();
  };
  if (ui.ConsumeKey(VK_ESCAPE)) { close(); return; }
  auto* slot = SelectedSlot(ctx, selection_);
  if (modal_ == Modal::Shortcuts) {
    Rect inner = ui.Modal(body, 506, 428, L"Wheel shortcuts", L"Press Esc to leave a text field before using shortcuts.");
    const auto shortcut = [&](const wchar_t* label, const wchar_t* key) {
      auto row = inner.CutTop(34);
      ui.Text(row.CutRight(188), key, {FontRole::BodyStrong, theme::kText, Align::Right});
      ui.Text(row, label, {FontRole::Body, theme::kTextDim});
    };
    shortcut(L"Select a position", L"Arrows or 1 to 8");
    shortcut(L"Switch wheels", L"Page Up / Page Down");
    shortcut(L"Edit the selected message", L"Enter");
    shortcut(L"Open message options", L"Shift+F10");
    shortcut(L"Copy / paste a message", L"Ctrl+C / Ctrl+V");
    shortcut(L"Duplicate a message", L"Ctrl+D");
    shortcut(L"Delete a message", L"Delete");
    shortcut(L"Undo / redo", L"Ctrl+Z / Ctrl+Y");
    if (ui.Button(Hash("qc.keys.close"), inner.CutBottom(38).CutRight(112), L"Done",
                  {.variant = ButtonVariant::Primary})) close();
    return;
  }
  if (modal_ == Modal::Preview) {
    Rect inner = ui.Modal(body, 540, 336, L"Message preview", L"Nothing was sent. The next message may vary.");
    Rect done = inner.CutBottom(38);
    if (slot) {
      ui.Text(inner.CutTop(30), kChannels[static_cast<int>(slot->channel)],
              {FontRole::BodyStrong, theme::ChannelColor(slot->channel)});
      const auto unavailable = !slot->enabled ? L"This message is turned off." :
          preview_.unavailableReason.empty() ? L"No message is available right now." : preview_.unavailableReason.c_str();
      const auto& text = preview_.text;
      const bool available = slot->enabled && preview_.valid;
      std::wstring_view line = available ? std::wstring_view(text) : std::wstring_view(unavailable);
      const float h = ui.Measure(line, FontRole::Heading, inner.w - 14, true).height + 8;
      const float offset = ui.BeginScroll(Hash("qc.preview"), inner, h);
      ui.Text({inner.x, inner.y - offset, inner.w - 14, h}, line,
              {FontRole::Heading, available ? theme::kText : theme::kTextDim, Align::Left, false, true});
      ui.EndScroll();
    }
    if (ui.Button(Hash("qc.preview.close"), done.CutRight(112), L"Done", {.variant = ButtonVariant::Primary}))
      close();
    return;
  }

  Rect inner = ui.Modal(body, 500, 288);
  Rect heading = inner.CutTop(38);
  Rect buttons = inner.CutBottom(40);
  const auto explain = [&](std::wstring_view text) {
    ui.Text(inner.CutTop(60), text, {FontRole::Body, theme::kTextDim, Align::Left, true, true});
  };
  const size_t index = selection_.wheel;
  const wchar_t* confirm = L"Save";
  bool danger = false, enabled = true;
  std::vector<std::wstring> otherNames, otherIds;
  switch (modal_) {
    case Modal::Rename:
    case Modal::SaveTemplate:
      ui.SectionHeading(heading, modal_ == Modal::Rename ? L"Rename wheel" : L"Save as template");
      explain(modal_ == Modal::Rename ? L"This name also appears on the in-game wheel."
                                      : L"Save these messages and rules for use in any profile.");
      ui.TextBox(Hash("qc.wheel.name"), inner.CutTop(40), &wheelNameBuffer_,
                 {.placeholder = L"Name", .maxLength = modal_ == Modal::Rename ? 40u : 80u, .selectAllOnFocus = true});
      break;
    case Modal::ReplaceTemplate:
      ui.SectionHeading(heading, L"Replace saved template?");
      explain(L"A template named \"" + SanitizeFileName(wheelNameBuffer_) + L"\" already exists. This replaces its messages and rules.");
      danger = true;
      confirm = L"Replace";
      break;
    case Modal::Delete:
      ui.SectionHeading(heading, L"Delete wheel?");
      explain(L"This removes \"" + wheelNameBuffer_ + L"\" and all its messages from this profile.");
      danger = true;
      confirm = L"Delete wheel";
      break;
    case Modal::RemoveRule:
    case Modal::RemoveRuleVariant:
      ui.SectionHeading(heading, modal_ == Modal::RemoveRule ? L"Delete this rule?" : L"Remove this version?");
      explain(modal_ == Modal::RemoveRule ? L"This removes the condition and all its messages."
                                         : L"The other versions for this rule will stay available.");
      confirm = modal_ == Modal::RemoveRule ? L"Delete rule" : L"Remove";
      danger = true;
      break;
    case Modal::RemoveSlot:
    case Modal::RemoveVariant:
    case Modal::ReplaceSlot:
      if (!slot) { close(); return; }
      danger = true;
      if (modal_ == Modal::ReplaceSlot) {
        ui.SectionHeading(heading, L"Replace this message?");
        explain(L"Pasting here will replace the message, its alternatives and its rules.");
        confirm = L"Replace";
      } else if (modal_ == Modal::RemoveVariant) {
        ui.SectionHeading(heading, L"Remove this version?");
        explain(L"The other versions will stay on the wheel.");
        confirm = L"Remove";
      } else {
        ui.SectionHeading(heading, L"Delete message?");
        explain(L"This removes all versions and rules for this position. Later messages move up one place.");
        confirm = L"Delete message";
      }
      ui.Text(inner.CutTop(52), MessageAt(*slot, selection_.variant),
              {FontRole::BodyStrong, theme::kText, Align::Left, true, true});
      break;
    case Modal::CopyToProfile:
      ui.SectionHeading(heading, L"Copy wheel to another profile");
      explain(L"Choose a profile. The original wheel stays here.");
      for (const auto& p : ctx.config.config().profiles) {
        if (p.id == profileId_) continue;
        otherNames.push_back(p.name);
        otherIds.push_back(p.id);
      }
      enabled = !otherNames.empty();
      if (static_cast<size_t>(copyTargetProfile_) >= otherNames.size()) copyTargetProfile_ = 0;
      if (enabled) ui.Dropdown(Hash("qc.wheel.profile"), inner.CutTop(38), &copyTargetProfile_, otherNames);
      else ui.Text(inner.CutTop(38), L"Create another profile first.", {FontRole::Body, theme::kTextDim});
      confirm = L"Copy wheel";
      break;
    case Modal::ImportTemplate:
      ui.SectionHeading(heading, L"Use a saved template");
      explain(L"This adds a new wheel. Your other wheels stay the same.");
      enabled = !templates_.empty();
      if (static_cast<size_t>(templateChoice_) >= templates_.size()) templateChoice_ = 0;
      if (enabled) ui.Dropdown(Hash("qc.wheel.template"), inner.CutTop(38), &templateChoice_, templates_);
      else ui.Text(inner.CutTop(38), L"Save a wheel as a template first.", {FontRole::Body, theme::kTextDim});
      confirm = L"Add wheel";
      break;
    default: return;
  }
  ui.Text(inner, wheelModalError_, {FontRole::Small, theme::kDanger, Align::Left, true, true});
  if (ui.Button(Hash("qc.wheel.cancel"), buttons.CutLeft(112), L"Cancel")) { close(); return; }
  if (!ui.Button(Hash("qc.wheel.confirm"), buttons.CutRight(158), confirm,
                 {.variant = danger ? ButtonVariant::Danger : ButtonVariant::Primary, .enabled = enabled})) return;

  wheelModalError_.clear();
  switch (modal_) {
    case Modal::Rename:
      if (Trim(wheelNameBuffer_).empty()) { wheelModalError_ = L"Enter a wheel name."; return; }
      Prepare(ctx);
      if (ctx.profiles.RenameWheel(index, wheelNameBuffer_)) Changed(ctx);
      break;
    case Modal::Delete:
      Prepare(ctx);
      if (!ctx.profiles.RemoveWheel(index)) { wheelModalError_ = L"Keep at least one wheel in this profile."; return; }
      Select(ui, {index ? index - 1 : 0});
      Changed(ctx);
      ctx.host.Toast(L"Wheel deleted. Press Ctrl+Z to undo.");
      break;
    case Modal::RemoveRule:
    case Modal::RemoveRuleVariant:
      if (slot && ruleIndex_ < slot->smartRules.size()) {
        Prepare(ctx);
        if (modal_ == Modal::RemoveRule) {
          slot->smartRules.erase(slot->smartRules.begin() + static_cast<ptrdiff_t>(ruleIndex_));
        } else {
          auto& versions = slot->smartRules[ruleIndex_].messages;
          versions.erase(versions.begin() + static_cast<ptrdiff_t>(ruleVersion_));
        }
        Changed(ctx);
        ctx.host.Toast(L"Removed. Press Ctrl+Z to undo.");
      }
      break;
    case Modal::RemoveSlot:
      Prepare(ctx);
      if (ctx.profiles.RemoveSlot(slot->id)) {
        editing_ = 0;
        selection_.variant = 0;
        Changed(ctx);
        ctx.host.Toast(L"Message deleted. Press Ctrl+Z to undo.");
      }
      break;
    case Modal::RemoveVariant:
      if (slot->messages.size() > 1 && selection_.variant < slot->messages.size()) {
        Prepare(ctx);
        slot->messages.erase(slot->messages.begin() + static_cast<ptrdiff_t>(selection_.variant));
        selection_.variant = std::min(selection_.variant, slot->messages.size() - 1);
        Changed(ctx);
        ctx.host.Toast(L"Version removed. Press Ctrl+Z to undo.");
      }
      break;
    case Modal::ReplaceSlot:
      Paste(ui, ctx, true);
      break;
    case Modal::CopyToProfile: {
      const auto& target = otherIds[copyTargetProfile_];
      Prepare(ctx, 0, ctx.profiles.Find(target));
      if (!ctx.profiles.CopyWheelToProfile(index, target)) { wheelModalError_ = L"Could not copy this wheel."; return; }
      Changed(ctx);
      ctx.host.Toast(L"Wheel copied to " + otherNames[copyTargetProfile_], ToastKind::Success);
      break;
    }
    case Modal::SaveTemplate:
    case Modal::ReplaceTemplate:
      if (Trim(wheelNameBuffer_).empty()) { wheelModalError_ = L"Enter a template name."; return; }
      if (modal_ == Modal::SaveTemplate &&
          FileExists(WheelTemplateDir() + L"\\" + SanitizeFileName(wheelNameBuffer_) + L".json")) {
        modal_ = Modal::ReplaceTemplate;
        ui.ClearFocus();
        ui.RequestRepaint();
        return;
      }
      if (!ctx.profiles.SaveWheelTemplate(index, wheelNameBuffer_, &wheelModalError_)) {
        if (wheelModalError_.empty()) wheelModalError_ = L"Could not save this template.";
        return;
      }
      ctx.host.Toast(L"Template saved.", ToastKind::Success);
      break;
    case Modal::ImportTemplate: {
      Prepare(ctx);
      const size_t added = ctx.profiles.ImportWheelTemplate(templates_[templateChoice_], &wheelModalError_);
      if (added == SIZE_MAX) {
        if (wheelModalError_.empty()) wheelModalError_ = L"Could not load this template.";
        return;
      }
      AddWheel(ui, ctx, added);
      break;
    }
    default: break;
  }
  close();
}

void QuickChatsPage::AddWheel(Context& ui, PageContext& ctx, size_t index) {
  if (index == SIZE_MAX) {
    ctx.host.Toast(L"Could not add the wheel.", ToastKind::Error);
    return;
  }
  listView_ = false;
  Select(ui, {index});
  Changed(ctx);
}

// The file format uses the slot's array index as its direction. Create empty
// positions only when the user actually writes past the last existing slot.
QuickChatSlot* QuickChatsPage::EnsureSector(PageContext& ctx, size_t sector) {
  auto* wheel = ctx.profiles.FindWheel(selection_.wheel);
  const auto initial = wheel->slots.size();
  while (wheel->slots.size() <= sector) {
    if (!ctx.profiles.AddSlot(selection_.wheel)) {
      wheel->slots.resize(initial);
      ctx.host.Toast(L"Could not create this message.", ToastKind::Error);
      return nullptr;
    }
  }
  return &wheel->slots[sector];
}

void QuickChatsPage::Advanced(Context& ui, PageContext& ctx) {
  auto* slot = SelectedSlot(ctx, selection_);
  if (!slot) {
    Prepare(ctx);
    slot = EnsureSector(ctx, selection_.sector);
    if (!slot) return;
    Changed(ctx);
  }
  editing_ = slot->id;
  targetMoveWheel_ = targetMoveProfile_ = 0;
  ui.ScrollTo(Hash("editor.scroll"), 0);
  ui.ClearFocus();
  ui.RequestRepaint();
}

void QuickChatsPage::Copy(Context& ui, PageContext& ctx) {
  if (auto* slot = SelectedSlot(ctx, selection_); slot && slot->hasMessage()) {
    clipboard_ = *slot;
    ui.ClearFocus();
    ctx.host.Toast(L"Message copied. Select a position and press Ctrl+V.");
  }
}

void QuickChatsPage::Paste(Context& ui, PageContext& ctx, bool confirmed) {
  if (!clipboard_.id) { ctx.host.Toast(L"Copy a message from a wheel first."); return; }
  const auto* current = SelectedSlot(ctx, selection_);
  if (current && !confirmed && (current->hasMessage() || !current->smartRules.empty())) {
    OpenModal(ui, Modal::ReplaceSlot, ctx);
    return;
  }
  Prepare(ctx);
  auto* slot = EnsureSector(ctx, selection_.sector);
  if (!slot) return;
  const auto id = slot->id;
  *slot = clipboard_;
  slot->id = id;
  Select(ui, {selection_.wheel, selection_.sector});
  Changed(ctx);
}

void QuickChatsPage::Duplicate(Context& ui, PageContext& ctx) {
  const auto* slot = SelectedSlot(ctx, selection_);
  if (!slot) return;
  Prepare(ctx);
  const auto id = ctx.profiles.DuplicateSlot(slot->id);
  if (!id) { ctx.host.Toast(L"Could not duplicate this message.", ToastKind::Error); return; }
  const auto at = ctx.profiles.LocateSlot(id);
  Select(ui, {at.wheel, at.sector});
  if (editing_) editing_ = id;
  listView_ = false;
  Changed(ctx);
  ctx.host.Toast(L"Message duplicated on " + ctx.profiles.FindWheel(at.wheel)->name, ToastKind::Success);
}

void QuickChatsPage::OpenMenu(Context& ui, Menu menu, const Rect& anchor) {
  menu_ = menu;
  menuAnchor_ = anchor;
  drag_.Clear();
  ui.ClearFocus();
  ui.RequestRepaint();
}

void QuickChatsPage::DrawMenu(Context& ui, const Rect& body, PageContext& ctx) {
  auto* profile = ctx.config.activeProfile();
  const size_t wheel = selection_.wheel;
  const auto* slot = SelectedSlot(ctx, selection_);
  const bool filled = slot && slot->hasMessage();
  const auto close = [&] {
    menu_ = Menu::None;
    ui.ClearFocus();
    ui.RequestRepaint();
  };
  enum class Command { Blank, Compliments, Team, Tournament, Party, Saved, Rename, Duplicate, CopyTo,
                       Earlier, Later, Import, Export, Save, Delete, List, Stats, Ranks, Cooldowns, Keys,
                       Edit, Rules, Copy, Paste, Clone, Toggle, Remove };
  struct Item {
    Command cmd;
    const wchar_t* label;
    const wchar_t* glyph;
    bool enabled = true;
    const wchar_t* hint = nullptr;
  };
  const Item create[] = {
    {Command::Blank, L"Blank wheel", icon::kAdd},
    {Command::Compliments, L"Compliments", icon::kChat},
    {Command::Team, L"Team tactics", icon::kPeople},
    {Command::Tournament, L"Tournament callouts", icon::kGame},
    {Command::Party, L"Party chat", icon::kPerson},
    {Command::Saved, L"Use saved template…", icon::kOpen}
  };
  const Item manage[] = {
    {Command::Rename, L"Rename wheel…", icon::kEdit},
    {Command::Duplicate, L"Duplicate wheel", icon::kCopy},
    {Command::CopyTo, L"Copy to profile…", icon::kPeople},
    {Command::Earlier, L"Move earlier", icon::kUp, wheel != 0},
    {Command::Later, L"Move later", icon::kDown, wheel + 1 < profile->wheels.size()},
    {Command::Import, L"Import wheel…", icon::kImport},
    {Command::Export, L"Export wheel…", icon::kExport},
    {Command::Save, L"Save as template…", icon::kSave},
    {Command::Delete, L"Delete wheel…", icon::kDelete, profile->wheels.size() > 1}
  };
  const Item advanced[] = {
    {Command::List, L"View all messages as a list", icon::kList},
    {Command::Rules, L"Message rules and live targets", icon::kSettings},
    {Command::Stats, L"Add live stats wheel", icon::kAdd},
    {Command::Ranks, L"Add rank roasts wheel", icon::kAdd},
    {Command::Cooldowns, L"Reset cooldowns", icon::kRefresh},
    {Command::Keys, L"Keyboard shortcuts", icon::kKeyboard}
  };
  const Item message[] = {
    {Command::Edit, filled ? L"Edit message" : L"Add message", icon::kEdit, true, L"Enter"},
    {Command::Copy, L"Copy message", icon::kCopy, filled, L"Ctrl+C"},
    {Command::Paste, L"Paste message", L"\uE77F", clipboard_.id != 0, L"Ctrl+V"},
    {Command::Clone, L"Duplicate message", icon::kAdd, filled, L"Ctrl+D"},
    {Command::Toggle, slot && slot->enabled ? L"Turn off" : L"Turn on", icon::kCheck, slot != nullptr},
    {Command::Rules, L"Advanced options", icon::kSettings},
    {Command::Remove, L"Delete message…", icon::kDelete, slot != nullptr, L"Del"}
  };
  const auto items = menu_ == Menu::NewWheel ? std::span<const Item>(create) :
                     menu_ == Menu::Manage ? std::span<const Item>(manage) :
                     menu_ == Menu::Advanced ? std::span<const Item>(advanced) : std::span<const Item>(message);
  constexpr float width = 288, rowHeight = 40;
  const float height = static_cast<float>(items.size()) * rowHeight + 12;
  Rect popup{std::clamp(menuAnchor_.right() - width, body.x + 8, body.right() - width - 8),
             std::clamp(menuAnchor_.bottom() + 6, body.y + 8, body.bottom() - height - 8), width, height};
  const auto& in = ui.input();
  if (ui.ConsumeKey(VK_ESCAPE) || (ui.interactive() && (in.leftPressed || in.rightPressed) &&
                                   !popup.contains(in.mouseX, in.mouseY))) {
    close();
    return;
  }
  ui.Shadow(popup, theme::kRadiusCard, 8);
  ui.Panel(popup, true);
  Rect content = popup.inset(6);
  const auto itemId = [](Command cmd) { return Id2("qc.action", static_cast<size_t>(cmd)); };
  if (ui.interactive()) {
    const int direction = ui.ConsumeKey(VK_DOWN) ? 1 : ui.ConsumeKey(VK_UP) ? -1 : 0;
    if (direction) {
      int count = static_cast<int>(items.size());
      int i = 0;
      while (i < count && !ui.HasFocus(itemId(items[i].cmd))) ++i;
      if (i == count) i = direction > 0 ? count - 1 : 0;
      do { i = (i + count + direction) % count; } while (!items[i].enabled);
      ui.SetFocus(itemId(items[i].cmd), false);
    }
  }
  for (const auto& action : items) {
    auto row = content.CutTop(rowHeight);
    const bool destructive = action.cmd == Command::Delete || action.cmd == Command::Remove;
    const bool chosen = ui.Button(itemId(action.cmd), row, action.label,
        {.variant = destructive ? ButtonVariant::Danger : ButtonVariant::Ghost, .enabled = action.enabled,
         .active = ui.HasFocus(itemId(action.cmd)), .icon = action.glyph, .align = Align::Left,
         .tooltip = action.cmd == Command::Stats ? L"All chat. Needs live match data. Only sends when you choose it." :
                    action.cmd == Command::Ranks ? L"All chat. Needs live opponent ranks." : nullptr});
    if (action.hint) ui.Text(row.inset(10, 0), action.hint, {FontRole::Small, theme::kTextDim, Align::Right});
    if (!chosen) continue;
    close();
    switch (action.cmd) {
      case Command::Blank:
      case Command::Compliments:
      case Command::Team:
      case Command::Tournament:
      case Command::Party: {
        Prepare(ctx);
        const size_t index = ctx.profiles.AddWheel();
        if (action.cmd != Command::Blank) {
          auto stock = MakeDefaultConfig();
          size_t source = action.cmd == Command::Team ? 1 : action.cmd == Command::Tournament ? 3 : 0;
          auto& preset = stock.profiles[source].wheels.front();
          if (action.cmd == Command::Party) {
            for (auto& line : preset.slots) line.channel = ChatChannel::Party;
          }
          ctx.profiles.RenameWheel(index, action.label);
          for (auto& line : preset.slots) {
            line.id = ctx.profiles.AddSlot(index);
            if (!line.id) {
              ctx.profiles.RemoveWheel(index);
              ctx.host.Toast(L"Could not add this template.", ToastKind::Error);
              return;
            }
            profile->wheels[index].slots.back() = std::move(line);
          }
        }
        AddWheel(ui, ctx, index);
        break;
      }
      case Command::Saved: OpenModal(ui, Modal::ImportTemplate, ctx); break;
      case Command::Rename: OpenModal(ui, Modal::Rename, ctx); break;
      case Command::Duplicate: Prepare(ctx); AddWheel(ui, ctx, ctx.profiles.DuplicateWheel(wheel)); break;
      case Command::CopyTo: OpenModal(ui, Modal::CopyToProfile, ctx); break;
      case Command::Earlier:
      case Command::Later: {
        const int delta = action.cmd == Command::Earlier ? -1 : 1;
        Prepare(ctx);
        if (ctx.profiles.MoveWheel(wheel, delta)) {
          selection_.wheel = delta < 0 ? wheel - 1 : wheel + 1;
          Changed(ctx);
        }
        break;
      }
      case Command::Import:
      case Command::Export: {
        const bool save = action.cmd == Command::Export;
        std::wstring path, error;
        const auto suggested = save ? SanitizeFileName(profile->wheels[wheel].name) + L".json" : ProfilesDir();
        if (!ctx.host.PickFile(save, save ? L"Export wheel" : L"Import wheel", suggested, &path)) break;
        if (ctx.config.revision() != revision_) {
          ctx.host.Toast(L"Your profile changed. Choose the wheel again.", ToastKind::Warning);
          break;
        }
        if (save) {
          if (ctx.profiles.ExportWheel(wheel, path, &error)) ctx.host.Toast(L"Wheel exported.", ToastKind::Success);
          else ctx.host.Toast(error.empty() ? L"Could not export this wheel." : error, ToastKind::Error);
        } else {
          Prepare(ctx);
          const size_t index = ctx.profiles.ImportWheel(path, &error);
          if (index == SIZE_MAX) ctx.host.Toast(error.empty() ? L"Could not import this wheel." : error, ToastKind::Error);
          else AddWheel(ui, ctx, index);
        }
        break;
      }
      case Command::Save: OpenModal(ui, Modal::SaveTemplate, ctx); break;
      case Command::Delete: OpenModal(ui, Modal::Delete, ctx); break;
      case Command::List: listView_ = true; break;
      case Command::Stats: Prepare(ctx); AddWheel(ui, ctx, ctx.profiles.AddLiveStatsRoastWheel()); break;
      case Command::Ranks: Prepare(ctx); AddWheel(ui, ctx, ctx.profiles.AddRankRoastsWheel()); break;
      case Command::Cooldowns:
        ctx.chat.ClearCooldowns();
        ctx.host.Toast(L"Cooldowns reset.");
        break;
      case Command::Keys: OpenModal(ui, Modal::Shortcuts, ctx); break;
      case Command::Edit: ui.SetFocus(MessageField(wheel, selection_.sector, selection_.variant), true); break;
      case Command::Rules: Advanced(ui, ctx); break;
      case Command::Copy: Copy(ui, ctx); break;
      case Command::Paste: Paste(ui, ctx); break;
      case Command::Clone: Duplicate(ui, ctx); break;
      case Command::Toggle:
        Prepare(ctx);
        SelectedSlot(ctx, selection_)->enabled = !slot->enabled;
        Changed(ctx);
        break;
      case Command::Remove: OpenModal(ui, Modal::RemoveSlot, ctx); break;
    }
    return;
  }
}

void QuickChatsPage::DrawWheel(Context& ui, Rect area, PageContext& ctx) {
  auto* profile = ctx.config.activeProfile();
  const size_t count = profile->wheels.size();
  Rect bar = area.CutTop(40);
  const Rect manage = bar.CutRight(40);
  bar.CutRight(6);
  const Rect create = bar.CutRight(126);
  bar.CutRight(8);
  const Rect practice = bar.CutRight(110);
  bar.CutRight(6);
  const Rect advanced = bar.CutRight(106);
  bar.CutRight(6);
  if (HistoryControls(ui, bar, ctx)) return;
  bar.CutRight(12);
  const Rect prev = bar.CutLeft(40);
  bar.CutLeft(4);
  const Rect picker = bar.CutLeft(std::min(320.0f, bar.w - 44));
  bar.CutLeft(4);
  const Rect next = bar.CutLeft(40);
  const auto& in = ui.input();
  const float x = in.mouseX, y = in.mouseY;
  auto overArrow = [&](Rect arrow) {
    return drag_.dragging && ui.interactive() && in.mouseInside && arrow.contains(x, y) &&
           !arrow.contains(drag_.pointerX, drag_.pointerY);
  };
  if (ui.IconButton(Hash("qc.prev"), prev, icon::kLeft,
                    {.variant = ButtonVariant::Ghost, .enabled = count > 1, .tooltip = L"Previous wheel (Page Up)"}) ||
      overArrow(prev) || ui.ConsumeKey(VK_PRIOR))
    Select(ui, {(selection_.wheel + count - 1) % count, selection_.sector});
  if (ui.IconButton(Hash("qc.next"), next, icon::kRight,
                    {.variant = ButtonVariant::Ghost, .enabled = count > 1, .tooltip = L"Next wheel (Page Down)"}) ||
      overArrow(next) || ui.ConsumeKey(VK_NEXT))
    Select(ui, {(selection_.wheel + 1) % count, selection_.sector});

  wheelNames_.resize(count);
  for (size_t i = 0; i < count; ++i) {
    const auto& name = profile->wheels[i].name;
    auto& label = wheelNames_[i];
    const auto separator = label.find(L". ");
    if (separator == std::wstring::npos || std::wstring_view(label).substr(separator + 2) != name)
      label = std::to_wstring(i + 1) + L". " + name;
  }
  int wheel = static_cast<int>(selection_.wheel);
  if (ui.Dropdown(Hash("qc.wheel"), picker, &wheel, wheelNames_)) {
    selection_ = {static_cast<size_t>(wheel)};
    drag_.Clear();
  }
  if (bar.w > 78)
    ui.Text(bar.inset(6, 0), std::to_wstring(wheel + 1) + L" of " + std::to_wstring(count),
            {FontRole::Small, theme::kTextDim});
  if (ui.Button(Hash("qc.advanced"), advanced, L"Advanced",
                {.variant = ButtonVariant::Ghost, .active = menu_ == Menu::Advanced,
                 .tooltip = L"Message list, rules, live stats and shortcuts"}))
    OpenMenu(ui, Menu::Advanced, advanced);
  if (ui.Button(Hash("qc.practice"), practice, L"Practice", {.icon = icon::kPlay, .tooltip = L"Try your messages without sending them"})) {
    drag_.Clear();
    ctx.host.NavigateTo(PageId::TestMode);
    return;
  }
  if (ui.Button(Hash("qc.add"), create, L"New wheel", {.variant = ButtonVariant::Primary, .icon = icon::kAdd}))
    OpenMenu(ui, Menu::NewWheel, create);
  if (ui.IconButton(Hash("qc.manage"), manage, icon::kMore,
                    {.active = menu_ == Menu::Manage, .tooltip = L"Manage this wheel"}))
    OpenMenu(ui, Menu::Manage, manage);

  area.CutTop(16);
  auto panel = area.CutRight(std::clamp(area.w * .38f, 312.0f, 464.0f));
  area.CutRight(20);
  const Rect help = area.CutBottom(32);
  const auto g = ComputeWheelGeometry({area.x + 4, area.y + 4, area.w - 8, area.h - 8});
  const auto& slots = profile->wheels[selection_.wheel].slots;
  const bool interactive = !modalOpen() && ui.interactive();
  const int hover = interactive && in.mouseInside ? SectorAtPoint(g, x, y) : kWheelNoSector;
  if (!interactive || (drag_.held() && !ctx.profiles.FindSlot(drag_.dragSlotId))) drag_.Clear();
  if (interactive && drag_.dragSector != kWheelNoSector && ui.ConsumeKey(VK_ESCAPE)) drag_.Clear();
  if (interactive && drag_.dragSector == kWheelNoSector) {
    if (!ui.keyboardFocus()) {
      if (ui.ConsumeKey(VK_LEFT) || ui.ConsumeKey(VK_UP))
        Select(ui, {selection_.wheel, (selection_.sector + 7) % kRadialSectorCount});
      if (ui.ConsumeKey(VK_RIGHT) || ui.ConsumeKey(VK_DOWN))
        Select(ui, {selection_.wheel, (selection_.sector + 1) % kRadialSectorCount});
    }
    for (size_t i = 0; i < kRadialSectorCount; ++i)
      if (ui.ConsumeKey('1' + static_cast<uint32_t>(i)) || ui.ConsumeKey(VK_NUMPAD1 + static_cast<uint32_t>(i)))
        Select(ui, {selection_.wheel, i});
    if (!ui.focus() && ui.ConsumeKey(VK_RETURN))
      ui.SetFocus(MessageField(selection_.wheel, selection_.sector, selection_.variant), true);
    if (ui.ConsumeKey('C', Mod::Ctrl)) Copy(ui, ctx);
    if (ui.ConsumeKey('V', Mod::Ctrl)) { Paste(ui, ctx); return; }
    if (ui.ConsumeKey('D', Mod::Ctrl)) { Duplicate(ui, ctx); return; }
    if (ui.ConsumeKey(VK_DELETE) && selection_.sector < slots.size()) {
      OpenModal(ui, Modal::RemoveSlot, ctx);
    } else if (ui.ConsumeKey(VK_F10, Mod::Shift) || ui.ConsumeKey(VK_APPS)) {
      const auto b = SectorCardBox(g, static_cast<int>(selection_.sector));
      OpenMenu(ui, Menu::Slot, {b.x, b.y, b.w, b.h});
    } else if (hover != kWheelNoSector && !ui.mouseConsumed()) {
      const auto pos = static_cast<size_t>(hover);
      if (in.rightPressed) {
        Select(ui, {selection_.wheel, pos});
        OpenMenu(ui, Menu::Slot, {x, y, 0, 0});
      } else if (in.leftPressed) {
        ui.ClearFocus();
        const auto id = pos < slots.size() && slots[pos].hasMessage() ? slots[pos].id : 0;
        drag_.Begin(selection_.wheel, hover, id, x, y);
      }
    }
  }
  if (drag_.dragSector != kWheelNoSector) {
    drag_.Update(x, y);
    if (in.leftReleased || !in.leftDown) {
      const auto held = drag_;
      drag_.Clear();
      if (in.leftReleased && hover != kWheelNoSector) {
        const auto dest = static_cast<size_t>(hover);
        if (held.dragging) {
          const auto drop = ResolveWheelDrop(held.dragWheel, held.dragSector, selection_.wheel, hover,
                                              dest < slots.size());
          const auto origin = ctx.profiles.LocateSlot(held.dragSlotId);
          if (drop.action != WheelDropAction::None && origin.found && origin.wheel == drop.fromWheel &&
              origin.sector == drop.fromSector) {
            Prepare(ctx);
            auto* target = EnsureSector(ctx, dest);
            if (!target) return;
            const auto blank = target->id;
            if (ctx.profiles.SwapSlots(drop.fromWheel, drop.fromSector, drop.toWheel, dest)) {
              if (drop.action == WheelDropAction::Move &&
                  drop.fromSector + 1 == profile->wheels[drop.fromWheel].slots.size())
                ctx.profiles.RemoveSlot(blank);
              Select(ui, {drop.toWheel, dest});
              Changed(ctx);
            }
            return;
          }
        } else if (held.dragWheel == selection_.wheel && held.dragSector == hover) {
          Select(ui, {selection_.wheel, dest});
          if (!held.dragSlotId) ui.SetFocus(MessageField(selection_.wheel, dest, 0), true);
        }
      }
    }
  }

  const size_t shown = hover == kWheelNoSector ? selection_.sector : static_cast<size_t>(hover);
  WheelArt::Sectors sectors{};
  for (size_t i = 0; i < sectors.size(); ++i) {
    const bool occupied = i < slots.size() && slots[i].hasMessage();
    const bool source = drag_.dragging && selection_.wheel == drag_.dragWheel && drag_.dragSector == int(i);
    const bool selected = i == (drag_.dragging ? shown : selection_.sector);
    sectors[i] = {occupied, occupied && slots[i].enabled && !source, selected, false};
    if (!selected && i == shown) sectors[i].flash = .17f;
  }
  ui.Wheel(g.cx, g.cy, g.outerRadius, sectors);
  const auto font = g.outerRadius > 290 ? FontRole::Heading : FontRole::BodyStrong;
  for (size_t i = 0; i < sectors.size(); ++i) {
    const auto b = SectorCardBox(g, static_cast<int>(i));
    const float block = g.outerRadius > 290 ? 70.0f : 56.0f;
    Rect label{b.x, b.y + (b.h - block) * .5f, b.w, block};
    if (!sectors[i].occupied) {
      ui.Icon(label.CutTop(block - 21), icon::kAdd, i == shown ? theme::kAccentText : theme::kTextDim);
      ui.Text(label, L"Add", {FontRole::SmallStrong, theme::kTextDim, Align::Center});
      continue;
    }
    const auto& slot = slots[i];
    ui.Text(label.CutTop(block - 19), MessageAt(slot, i == selection_.sector ? selection_.variant : 0),
            {font, sectors[i].available ? theme::kText : theme::kTextDim, Align::Center, true, true});
    ui.Text(label, slot.enabled ? kChannels[static_cast<int>(slot.channel)] : L"Off",
            {FontRole::SmallStrong, slot.enabled ? theme::ChannelColor(slot.channel) : theme::kTextDim, Align::Center});
  }
  const float hubW = g.hubRadius * 1.62f, hubH = g.hubRadius;
  Rect hub{g.cx - hubW * .5f, g.cy - hubH * .5f, hubW, hubH};
  ui.Text(hub.CutTop(22), RadialSectorName(shown), {FontRole::SmallStrong, theme::kAccentText, Align::Center});
  const auto* slot = sectors[shown].occupied ? &slots[shown] : nullptr;
  std::wstring_view line;
  if (drag_.dragging)
    line = hover == kWheelNoSector ? L"Drop on a position" : slot ? L"Swap messages" : L"Move here";
  else if (!slot)
    line = L"Add a message";
  else {
    ui.Text(hub.CutBottom(20), slot->enabled ? kChannels[static_cast<int>(slot->channel)] : L"Off",
            {FontRole::Small, theme::kTextDim, Align::Center});
    line = MessageAt(*slot, shown == selection_.sector ? selection_.variant : 0);
  }
  ui.Text(hub, line, {g.outerRadius > 290 ? FontRole::Title : FontRole::Heading,
                      theme::kText, Align::Center, true, true});
  ui.Text(help, drag_.dragging ? L"Drag over an arrow to switch wheels." :
                L"Click to edit. Drag to move. Right-click for options.",
          {FontRole::Small, theme::kTextDim, Align::Center});
  DrawPanel(ui, panel, ctx);
  if (drag_.dragging) {
    const auto* source = ctx.profiles.FindSlot(drag_.dragSlotId);
    const Rect ghost{x - 86, y - 26, 172, 52};
    ui.FillRound(ghost, theme::kRadiusCard, theme::kCardActive);
    ui.StrokeRound(ghost, theme::kRadiusCard, theme::kAccent, 2);
    if (source) ui.Text(ghost.inset(8, 4), MessageAt(*source),
                        {FontRole::BodyStrong, theme::kText, Align::Center, true, true});
  }
}

void QuickChatsPage::DrawPanel(Context& ui, Rect area, PageContext& ctx) {
  auto* slot = SelectedSlot(ctx, selection_);
  const size_t count = slot ? slot->messages.size() : 0;
  if (selection_.variant >= count) selection_.variant = 0;
  const size_t variant = selection_.variant;
  const bool filled = slot && slot->hasMessage();
  const bool rules = slot && !slot->smartRules.empty();
  const bool roomy = area.h >= 540;
  const float height = std::min(area.h, 620.0f);
  area = area.centeredV(height);
  ui.Panel(area);
  const float padding = roomy ? 22.0f : 14.0f;
  auto view = area.inset(padding);
  const float contentH = std::max(view.h, 396.0f);
  const float scroll = ui.BeginScroll(Hash("qc.side"), view, contentH);
  Rect form{view.x, view.y - scroll, view.w - (contentH > view.h ? 14 : 0), contentH};
  Rect title = form.CutTop(40);
  const auto more = title.CutRight(40);
  if (ui.IconButton(Hash("qc.position.more"), more, icon::kMore,
                    {.variant = ButtonVariant::Ghost, .active = menu_ == Menu::Slot,
                     .tooltip = L"Message options (Shift+F10)"}))
    OpenMenu(ui, Menu::Slot, more);
  ui.Text(title, filled ? L"Edit message" : L"Add a message", {FontRole::Title});
  ui.Text(form.CutTop(22), RadialSectorName(selection_.sector) +
          (slot && !slot->enabled ? L"  ·  Turned off" : rules ? L"  ·  Uses rules" : L""),
          {FontRole::Small, theme::kTextDim});
  const float gap = std::clamp((contentH - 380) / 6, 5.0f, 20.0f);
  form.CutTop(gap);
  Rect label = form.CutTop(28);
  const std::wstring empty;
  const auto& current = count ? slot->messages[variant] : empty;
  const auto maxLen = static_cast<size_t>(std::max(1, ctx.config.settings().maxMessageLength));
  const size_t length = CodePointCount(current);
  ui.Text(label.CutRight(90), std::to_wstring(length) + L" / " + std::to_wstring(maxLen),
          {FontRole::Small, length > maxLen ? theme::kWarning : theme::kTextDim, Align::Right});
  ui.Text(label, rules ? L"Fallback message" : L"Message", {FontRole::BodyStrong});
  const auto id = MessageField(selection_.wheel, selection_.sector, variant);
  const auto field = form.CutTop(std::clamp(contentH - 328 - gap * 4, 64.0f, 128.0f));
  std::wstring blank;
  const bool autoName = variant == 0 && (!slot || slot->name.empty() || slot->name == current ||
      (slot->name.starts_with(L"Message ") && slot->name == L"Message " + std::to_wstring(slot->id)));
  if (TextField(ui, ctx, id, field, count ? slot->messages[variant] : blank,
                {.placeholder = rules ? L"Optional, if no rule matches" : L"Type a message, like Nice shot!",
                 .multiline = true, .maxLength = std::min<size_t>(500, maxLen * 2), .selectAllOnFocus = true})) {
    if (!slot) slot = EnsureSector(ctx, selection_.sector);
    if (slot) {
      if (!count) slot->messages.push_back(std::move(blank));
      if (autoName) SetLabel(*slot, slot->messages[variant]);
      Changed(ctx, id);
    }
  }
  form.CutTop(6);
  Rect versions = form.CutTop(38);
  if (count > 1) {
    const auto remove = versions.CutRight(38);
    const auto forward = versions.CutRight(38);
    const auto back = versions.CutRight(38);
    ui.Text(versions, L"Version " + std::to_wstring(variant + 1) + L" of " + std::to_wstring(count),
            {FontRole::SmallStrong, theme::kTextDim});
    if (ui.IconButton(Hash("qc.version.prev"), back, icon::kLeft,
                      {.variant = ButtonVariant::Ghost, .tooltip = L"Previous version"}))
      Select(ui, {selection_.wheel, selection_.sector, (variant + count - 1) % count});
    if (ui.IconButton(Hash("qc.version.next"), forward, icon::kRight,
                      {.variant = ButtonVariant::Ghost, .tooltip = L"Next version"}))
      Select(ui, {selection_.wheel, selection_.sector, (variant + 1) % count});
    if (ui.IconButton(Hash("qc.version.remove"), remove, icon::kDelete,
                      {.variant = ButtonVariant::Ghost, .tooltip = L"Remove this version"}))
      OpenModal(ui, Modal::RemoveVariant, ctx);
  } else {
    ui.Text(versions, rules ? L"Edit rules in Advanced options." : L"Add versions to vary what you say.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  }
  if (ui.Button(Hash("qc.version.add"), form.CutTop(38), L"Add another version",
                {.variant = ButtonVariant::Ghost, .enabled = count && count < kMaxMessageVariants && !current.empty(),
                 .icon = icon::kAdd, .align = Align::Left, .tooltip = L"Add another way to say this message"})) {
    Prepare(ctx);
    slot->messages.emplace_back();
    Select(ui, {selection_.wheel, selection_.sector, count});
    ui.SetFocus(MessageField(selection_.wheel, selection_.sector, count), true);
    Changed(ctx);
  }
  form.CutTop(gap);
  ui.Text(form.CutTop(28), L"Who can see it?", {FontRole::BodyStrong});
  int channel = slot ? static_cast<int>(slot->channel) : 0;
  if (ui.Segmented(Hash("qc.audience"), form.CutTop(40), &channel, kChannels)) {
    Prepare(ctx);
    if (!slot) slot = EnsureSector(ctx, selection_.sector);
    if (slot) {
      slot->channel = static_cast<ChatChannel>(channel);
      Changed(ctx);
    }
  }
  auto actions = form.CutBottom(40);
  if (length > maxLen) {
    ui.Text(form, L"Shorten this version before using it in chat.",
            {FontRole::Small, theme::kWarning, Align::Left, true, true});
  } else if (count > 1) {
    const auto mode = ResolveVariantMode(ctx.config.settings(), ctx.config.activeProfile(), slot);
    ui.Text(form, L"Message order: " + std::wstring(VariantModeName(mode)),
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  } else if (roomy) {
    ui.Text(form, L"Editing and previewing never send a message.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  }
  if (ui.Button(Hash("qc.advanced.slot"), actions.CutRight(158), L"Advanced options",
                {.variant = ButtonVariant::Ghost, .tooltip = L"Change the label, order, rules or live opponent"}))
    Advanced(ui, ctx);
  actions.CutRight(4);
  if (ui.Button(Hash("qc.preview.slot"), actions, L"Preview", {.enabled = filled, .tooltip = L"See one possible message without sending it"}))
    OpenModal(ui, Modal::Preview, ctx);
  ui.EndScroll();
}

void QuickChatsPage::DrawEditor(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  Rect heading = area.CutTop(40);
  if (HistoryControls(ui, heading, ctx)) return;
  auto* slot = ctx.profiles.FindSlot(editing_);
  if (!slot) { editing_ = 0; ui.RequestRepaint(); return; }
  const auto at = ctx.profiles.LocateSlot(editing_);
  selection_.wheel = at.wheel;
  selection_.sector = at.sector;
  if (ui.Button(Hash("editor.back"), heading.CutLeft(148), L"Back to wheel",
                {.variant = ButtonVariant::Ghost, .icon = icon::kLeft}) || ui.ConsumeKey(VK_ESCAPE)) {
    editing_ = 0;
    Select(ui, selection_);
    return;
  }
  heading.CutLeft(12);
  ui.SectionHeading(heading, L"Advanced options  ·  " + RadialSectorName(selection_.sector));
  area.CutTop(12);
  const float scroll = ui.BeginScroll(Hash("editor.scroll"), area, editorHeight_);
  const float start = area.y - scroll;
  Rect form{area.x, start, std::min(900.0f, area.w - 10), 1e6f};
  ui.SectionHeading(form.CutTop(26), L"Label on the in-game wheel");
  const Id labelId = Id2("editor.name", slot->id);
  if (TextField(ui, ctx, labelId, form.CutTop(38), slot->name,
                {.placeholder = L"Name this message", .maxLength = 80})) Changed(ctx, labelId);
  form.CutTop(16);

  ui.SectionHeading(form.CutTop(26), L"Message versions");
  ui.Text(form.CutTop(38), L"Bindly picks one version when you use this position. A matching rule takes priority.",
          {FontRole::Small, theme::kTextDim, Align::Left, true, true});

  const auto maxLen = static_cast<size_t>(std::max(1, ctx.config.settings().maxMessageLength));
  size_t removeVariant = SIZE_MAX;
  for (size_t i = 0; i < slot->messages.size(); ++i) {
    Rect row = form.CutTop(58);
    Rect del = row.CutRight(36);
    row.CutRight(8);
    const Id version = Id2("editor.variant", slot->id * 100 + i);
    if (TextField(ui, ctx, version, row.CutTop(36), slot->messages[i],
                  {.placeholder = L"What would you like to say?", .maxLength = std::min<size_t>(500, maxLen * 2)}))
      Changed(ctx, version);
    const size_t length = CodePointCount(slot->messages[i]);
    ui.Text(row, std::to_wstring(length) + L" / " + std::to_wstring(maxLen) + L" characters",
            {FontRole::Small, length > maxLen ? theme::kWarning : theme::kTextDim});
    if (ui.IconButton(Id2("editor.variant.del", slot->id * 100 + i), del.withH(36).centeredV(32), icon::kDelete,
                      {.variant = ButtonVariant::Ghost, .enabled = slot->messages.size() > 1, .tooltip = L"Remove this version"}))
      removeVariant = i;
    form.CutTop(6);
  }
  if (!slot->smartRules.empty() && slot->primaryMessage().empty()) {
    ui.Text(form.CutTop(30), L"No fallback. This slot is available only when a rule matches.",
            {FontRole::Small, theme::kAccentText});
  } else if (slot->messages.empty()) {
    ui.Text(form.CutTop(30), L"Add a version below to get started.", {FontRole::Small, theme::kWarning});
  }
  Rect addVariantRow = form.CutTop(34);
  const bool variantsFull = slot->messages.size() >= kMaxMessageVariants;
  if (ui.Button(Id2("editor.variant.add", slot->id), addVariantRow.CutLeft(140), L"Add version",
                {.enabled = !variantsFull,
                 .tooltip = variantsFull ? L"Version limit reached" : L"Another phrasing of the same message"})) {
    Prepare(ctx);
    slot->messages.emplace_back();
    Changed(ctx);
  }
  ui.Text(addVariantRow.centeredV(24),
          L"  " + std::to_wstring(slot->messages.size()) + L" / " + std::to_wstring(kMaxMessageVariants),
          {FontRole::Small, theme::kTextDim});
  if (removeVariant != SIZE_MAX && slot->messages.size() > 1) {
    selection_.variant = removeVariant;
    OpenModal(ui, Modal::RemoveVariant, ctx);
  }

  // How this slot picks between its variants. Inheriting is the common case, so the
  // effective mode is spelled out rather than left for the user to work out.
  form.CutTop(10);
  Rect variantModeRow = form.CutTop(36);
  ui.Text(variantModeRow.CutLeft(128), L"Message order", {FontRole::BodyStrong});
  static const std::vector<std::wstring> variantModes{
      L"Use profile settings", VariantModeName(VariantMode::Random),
      VariantModeName(VariantMode::ShuffleBag), VariantModeName(VariantMode::OrderedCycle)};
  int variantChoice = slot->variantMode == kInheritVariantMode ? 0 : slot->variantMode + 1;
  if (ui.Dropdown(Id2("editor.variantmode", slot->id), variantModeRow.CutLeft(220), &variantChoice, variantModes)) {
    Prepare(ctx);
    slot->variantMode = variantChoice <= 0 ? kInheritVariantMode : variantChoice - 1;
    Changed(ctx);
  }
  if (slot->variantMode == kInheritVariantMode) {
    variantModeRow.CutLeft(10);
    ui.Text(variantModeRow,
            L"Currently: " + std::wstring(VariantModeName(
                ResolveVariantMode(ctx.config.settings(), ctx.config.activeProfile(), slot))),
            {FontRole::Small, theme::kTextDim});
  }

  form.CutTop(18);
  ui.SectionHeading(form.CutTop(26), L"Smart rules · first match wins");
  ui.Text(form.CutTop(42),
          L"Rules choose a different message based on the match or opponent. They never send automatically.\n"
          L"If no rule matches, Bindly uses the messages above.",
          {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  struct RuleControl {
    const wchar_t* label;
    std::wstring_view field = {};
    int step = 1;
    std::wstring_view suffix = {};
  };
  static constexpr RuleControl ruleControls[] = {
      {L"Always"}, {L"Playlist equals", L"Playlist"}, {L"Rank available"}, {L"Rank unavailable"},
      {L"MMR at least", L"MMR", 50, L" MMR"}, {L"MMR at most", L"MMR", 50, L" MMR"},
      {L"Rank tier at least", L"Rank tier", 1, L" tier"}, {L"Rank tier at most", L"Rank tier", 1, L" tier"},
      {L"Score at most", L"Score", 1, L" pts"}, {L"Shots at least", L"Shots"},
      {L"Saves at most", L"Saves"}, {L"Touches at most", L"Touches"},
      {L"More demos than goals"}, {L"Accuracy at most", L"Accuracy", 1, L"%"},
      {L"Crossbar hits at least", L"Crossbar hits"}, {L"Goals at least", L"Goals"}};
  static_assert(std::size(ruleControls) == static_cast<size_t>(SmartRuleCondition::Count));
  static const std::vector<std::wstring> conditions = [] {
    std::vector<std::wstring> labels;
    labels.reserve(std::size(ruleControls));
    for (const auto& control : ruleControls) labels.emplace_back(control.label);
    return labels;
  }();
  static const std::vector<int> playlistIds = [] {
    std::vector<int> ids{0};
    for (const auto& playlist : game::kPlaylists)
      if (playlist.ruleChoice) ids.push_back(playlist.id);
    return ids;
  }();
  static const std::vector<std::wstring> playlists = [] {
    std::vector<std::wstring> names;
    for (int id : playlistIds) names.push_back(id ? game::PlaylistName(id) : L"Any playlist");
    return names;
  }();
  const int lastPlaylist = static_cast<int>(playlistIds.size()) - 1;
  size_t moveRule = SIZE_MAX, deleteRule = SIZE_MAX;
  int moveRuleBy = 0;
  for (size_t i = 0; i < slot->smartRules.size(); ++i) {
    auto& rule = slot->smartRules[i];
    Rect title = form.CutTop(36);
    ui.Text(title.CutLeft(145).centeredV(26), L"Rule " + std::to_wstring(i + 1) + L"  ·  priority " +
            std::to_wstring(i + 1), {FontRole::BodyStrong, theme::kAccentText});
    const float controlsW = 36.0f * 3 + 12.0f;
    Rect controls = title.CutRight(controlsW);
    if (ui.IconButton(Id2("editor.rule.up", slot->id * 128 + i), controls.CutLeft(36), icon::kUp,
                      {.variant = ButtonVariant::Ghost, .enabled = i > 0, .tooltip = L"Raise rule priority"})) {
      moveRule = i; moveRuleBy = -1;
    }
    controls.CutLeft(6);
    if (ui.IconButton(Id2("editor.rule.down", slot->id * 128 + i), controls.CutLeft(36), icon::kDown,
                      {.variant = ButtonVariant::Ghost, .enabled = i + 1 < slot->smartRules.size(), .tooltip = L"Lower rule priority"})) {
      moveRule = i; moveRuleBy = 1;
    }
    controls.CutLeft(6);
    if (ui.IconButton(Id2("editor.rule.delete", slot->id * 128 + i), controls.CutLeft(36), icon::kDelete,
                      {.variant = ButtonVariant::Ghost, .tooltip = L"Delete this rule"})) deleteRule = i;

    Rect row = form.CutTop(36);
    ui.Text(row.CutLeft(116), L"Condition", {FontRole::BodyStrong});
    int selectedCondition = static_cast<int>(rule.condition);
    if (ui.Dropdown(Id2("editor.rule.condition", slot->id * 128 + i), row.CutLeft(230),
                    &selectedCondition, conditions)) {
      Prepare(ctx);
      const auto next = static_cast<SmartRuleCondition>(selectedCondition);
      if (ruleControls[static_cast<int>(rule.condition)].field != ruleControls[selectedCondition].field)
        rule.value = next == SmartRuleCondition::Playlist ? playlistIds[1] : 0;
      rule.condition = next;
      Changed(ctx);
    }
    row.CutLeft(12);
    ui.Text(row, L"Scroll the list or use ↑ / ↓ for more conditions.", {FontRole::Small, theme::kTextDim});
    Rect playlistRow = form.CutTop(36);
    ui.Text(playlistRow.CutLeft(116), L"Only in", {FontRole::BodyStrong});
    int selectedPlaylist = 0;
    auto playlistIt = std::find(playlistIds.begin(), playlistIds.end(), rule.playlistId);
    if (playlistIt != playlistIds.end()) selectedPlaylist = static_cast<int>(playlistIt - playlistIds.begin());
    if (ui.Dropdown(Id2("editor.rule.playlist", slot->id * 128 + i),
                    playlistRow.CutLeft(230), &selectedPlaylist, playlists)) {
      Prepare(ctx);
      rule.playlistId = playlistIds[static_cast<size_t>(std::clamp(selectedPlaylist, 0, lastPlaylist))];
      Changed(ctx);
    }
    const auto& control = ruleControls[selectedCondition];
    if (!control.field.empty()) {
      Rect thresholdRow = form.CutTop(36);
      const bool isTier = rule.condition == SmartRuleCondition::TierAtLeast ||
                          rule.condition == SmartRuleCondition::TierAtMost;
      ui.Text(thresholdRow.CutLeft(116), control.field, {FontRole::BodyStrong});
      if (rule.condition == SmartRuleCondition::Playlist) {
        int which = 0;
        auto it = std::find(playlistIds.begin(), playlistIds.end(), rule.value);
        if (it != playlistIds.end()) which = static_cast<int>(it - playlistIds.begin());
        if (ui.Dropdown(Id2("editor.rule.value.playlist", slot->id * 128 + i),
                        thresholdRow.CutLeft(230), &which, playlists)) {
          Prepare(ctx);
          rule.value = playlistIds[static_cast<size_t>(std::clamp(which, 0, lastPlaylist))];
          Changed(ctx);
        }
      } else {
        const int limit = SmartRuleValueMax(rule.condition);
        int value = rule.value;
        ui.Stepper(Id2("editor.rule.value", slot->id * 128 + i), thresholdRow.CutLeft(180),
                   &value, 0, limit, control.step, control.suffix);
        if (rule.condition == SmartRuleCondition::ScoreAtMost) {
          thresholdRow.CutLeft(10);
          if (ui.Button(Id2("editor.rule.score.down", slot->id * 128 + i), thresholdRow.CutLeft(64), L"−100",
                        {.enabled = value > 0})) value = std::max(0, value - 100);
          thresholdRow.CutLeft(6);
          if (ui.Button(Id2("editor.rule.score.up", slot->id * 128 + i), thresholdRow.CutLeft(64), L"+100",
                        {.enabled = value < limit})) value = std::min(limit, value + 100);
        }
        if (value != rule.value) {
          Prepare(ctx);
          rule.value = value;
          Changed(ctx);
        }
      }
      if (isTier) {
        thresholdRow.CutLeft(10);
        ui.Text(thresholdRow.centeredV(28), game::OpponentContext::RankNameFromTier(rule.value),
                {FontRole::Small, theme::kTextDim});
      }
    }
    size_t removeRuleVariant = SIZE_MAX;
    for (size_t m = 0; m < rule.messages.size(); ++m) {
      Rect messageRow = form.CutTop(58);
      Rect del = messageRow.CutRight(36);
      messageRow.CutRight(8);
      const Id message = Id2("editor.rule.message", slot->id * 1024 + i * 16 + m);
      if (TextField(ui, ctx, message, messageRow.CutTop(36), rule.messages[m],
                    {.placeholder = L"Message if this rule matches", .maxLength = std::min<size_t>(500, maxLen * 2)}))
        Changed(ctx, message);
      const size_t length = CodePointCount(rule.messages[m]);
      ui.Text(messageRow, std::to_wstring(length) + L" / " + std::to_wstring(maxLen) + L" characters",
              {FontRole::Small, length > maxLen ? theme::kWarning : theme::kTextDim});
      if (ui.IconButton(Id2("editor.rule.message.del", slot->id * 1024 + i * 16 + m),
                        del.withH(36).centeredV(32), icon::kDelete,
                        {.enabled = rule.messages.size() > 1, .tooltip = L"Remove this version"}))
        removeRuleVariant = m;
    }
    if (removeRuleVariant != SIZE_MAX && rule.messages.size() > 1) {
      ruleIndex_ = i;
      ruleVersion_ = removeRuleVariant;
      OpenModal(ui, Modal::RemoveRuleVariant, ctx);
    }
    Rect addVariant = form.CutTop(36);
    if (ui.Button(Id2("editor.rule.message.add", slot->id * 128 + i),
                  addVariant.CutLeft(160), L"Add rule version",
                  {.enabled = rule.messages.size() < kMaxSmartRuleVariants})) {
      Prepare(ctx);
      rule.messages.emplace_back();
      Changed(ctx);
    }
    form.CutTop(12);
  }
  if (moveRule != SIZE_MAX) {
    Prepare(ctx);
    std::swap(slot->smartRules[moveRule],
              slot->smartRules[static_cast<size_t>(static_cast<ptrdiff_t>(moveRule) + moveRuleBy)]);
    Changed(ctx);
  }
  if (deleteRule != SIZE_MAX) {
    ruleIndex_ = deleteRule;
    OpenModal(ui, Modal::RemoveRule, ctx);
  }
  Rect addRuleRow = form.CutTop(36);
  if (ui.Button(Id2("editor.rule.add", slot->id), addRuleRow.CutLeft(145), L"Add smart rule",
                {.enabled = slot->smartRules.size() < kMaxSmartChatRules,
                 .tooltip = L"Rules run in order. The first match picks the message."})) {
    Prepare(ctx);
    SmartChatRule rule;
    rule.condition = SmartRuleCondition::RankAvailable;
    rule.messages.emplace_back();
    slot->smartRules.push_back(std::move(rule));
    Changed(ctx);
  }
  ui.Text(addRuleRow.centeredV(26), L"  " + std::to_wstring(slot->smartRules.size()) + L" / " +
          std::to_wstring(kMaxSmartChatRules) + L" rules", {FontRole::Small, theme::kTextDim});

  form.CutTop(14);
  ui.SectionHeading(form.CutTop(26), L"Live opponent target");
  Rect opponentRow = form.CutTop(36);
  ui.Text(opponentRow.CutLeft(116), L"Target", {FontRole::BodyStrong});
  static const std::vector<std::wstring> opponentTargets = [] {
    std::vector<std::wstring> names;
    names.reserve(static_cast<size_t>(OpponentTarget::Count));
    for (int i = 0; i < static_cast<int>(OpponentTarget::Count); ++i)
      names.emplace_back(OpponentTargetName(static_cast<OpponentTarget>(i)));
    return names;
  }();
  int opponentChoice = static_cast<int>(slot->opponentTarget);
  if (ui.Dropdown(Id2("editor.opponent", slot->id), opponentRow.CutLeft(280), &opponentChoice,
                  opponentTargets)) {
    Prepare(ctx);
    slot->opponentTarget = static_cast<OpponentTarget>(opponentChoice);
    Changed(ctx);
  }
  opponentRow.CutLeft(12);
  ui.Text(opponentRow, L"Scroll the list or use ↑ / ↓ for more targets.", {FontRole::Small, theme::kTextDim});
  Rect feedback = form.CutTop(46);
  if (!feedback.intersect(area).empty()) DrawLiveTarget(ui, feedback, ctx, slot->opponentTarget);

  ui.SectionHeading(form.CutTop(26), L"Message placeholders");
  auto fields = [&](std::wstring_view label, std::wstring_view tokens) {
    Rect line = form.CutTop(21);
    ui.Text(line.CutLeft(116), label, {FontRole::SmallStrong});
    ui.Text(line, tokens, {FontRole::Small, theme::kTextDim});
  };
  fields(L"Player", L"{name} or {player}  ·  {platform}  ·  {car}");
  fields(L"Scoreboard", L"{score} (points)  ·  {goals}  ·  {shots}  ·  {saves}  ·  {assists}  ·  {touches}  ·  {demos}");
  fields(L"Shooting", L"{crossbar_hits}  ·  {accuracy} (rounded goals / shots as a percent; type {accuracy}% to include the sign)");
  fields(L"Rank", L"{rank}  ·  {rank_short}  ·  {rank_full}  ·  {division}  ·  {mmr}");
  fields(L"MMR gap", L"{mmr_gap} (absolute difference from you; requires “Compare my MMR” in Settings)");
  fields(L"Match", L"{playlist}  ·  {team_score} (ours-theirs)  ·  {time_left} (m:ss or OT m:ss)  ·  {goal_speed} (last goal, km/h)");

  form.CutTop(12);
  ui.SectionHeading(form.CutTop(26), L"Wheel position");
  const auto* activeProfile = ctx.config.activeProfile();
  std::wstring positionText = L"Unplaced";
  if (at.found && activeProfile && at.wheel < activeProfile->wheels.size())
    positionText = RadialPositionLabel(activeProfile->wheels[at.wheel], at.sector);
  ui.Text(form.CutTop(30), positionText, {FontRole::Mono, theme::kAccentText});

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
      Prepare(ctx);
      if (ctx.profiles.MoveSlotToWheel(slot->id, wheelIndices[targetMoveWheel_])) {
        const auto moved = ctx.profiles.LocateSlot(editing_);
        Select(ui, {moved.wheel, moved.sector});
        Changed(ctx);
        ctx.host.Toast(L"Moved to " + wheelNames[targetMoveWheel_], ToastKind::Success);
        ui.EndScroll();
        return;
      }
    }
  }
  form.CutTop(8);
  Rect channelRow = ui.FieldRow(form.CutTop(44), L"Chat channel", L"", 240);
  int channel = static_cast<int>(slot->channel);
  if (ui.Dropdown(Id2("editor.channel", slot->id), channelRow, &channel, kChannels)) {
    Prepare(ctx);
    slot->channel = static_cast<ChatChannel>(channel);
    Changed(ctx);
  }
  bool enabled = slot->enabled;
  if (ui.Toggle(Id2("editor.enabled", slot->id), ui.FieldRow(form.CutTop(44), L"Enable this message", L"", 44),
                &enabled)) {
    Prepare(ctx);
    slot->enabled = enabled;
    Changed(ctx);
  }
  form.CutTop(16);
  ui.SectionHeading(form.CutTop(24), L"Transfer to another profile");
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
    if (ui.Button(Hash("editor.trans.copy"), transRow.CutLeft(144), L"Copy to profile")) {
      Prepare(ctx, 0, ctx.profiles.Find(otherProfileIds[targetMoveProfile_]));
      if (ctx.profiles.CopySlotToProfile(slot->id, otherProfileIds[targetMoveProfile_])) {
        Changed(ctx);
        ctx.host.Toast(L"Message copied to " + otherProfileNames[targetMoveProfile_], ToastKind::Success);
      } else {
        ctx.host.Toast(L"Could not copy this message.", ToastKind::Error);
      }
    }
    transRow.CutLeft(8);
    if (ui.Button(Hash("editor.trans.move"), transRow.CutLeft(144), L"Move to profile")) {
      Prepare(ctx, 0, ctx.profiles.Find(otherProfileIds[targetMoveProfile_]));
      if (ctx.profiles.MoveSlotToProfile(slot->id, otherProfileIds[targetMoveProfile_])) {
        editing_ = 0;
        Changed(ctx);
        ctx.host.Toast(L"Message moved to " + otherProfileNames[targetMoveProfile_], ToastKind::Success);
        ui.EndScroll();
        return;
      }
      ctx.host.Toast(L"Could not move this message.", ToastKind::Error);
    }
  } else {
    ui.Text(transRow, L"Create another profile to move or copy messages.", {FontRole::Small, theme::kTextDim});
  }

  form.CutTop(18);
  Rect actions = form.CutTop(34);
  if (ui.Button(Hash("editor.delete"), actions.CutLeft(150), L"Delete message", {.variant = ButtonVariant::Danger}))
    OpenModal(ui, Modal::RemoveSlot, ctx);
  actions.CutLeft(8);
  if (ui.Button(Hash("editor.duplicate"), actions.CutLeft(158), L"Duplicate message"))
    Duplicate(ui, ctx);
  actions.CutLeft(14);
  ui.Text(actions, L"Editing never sends a message.", {FontRole::Small, theme::kTextDim});
  if (editorHeight_ != form.y - start + 8) {
    editorHeight_ = form.y - start + 8;
    ui.RequestRepaint();
  }
  ui.EndScroll();
}
}  // namespace chatter::ui
