#include "ui/Pages.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <unordered_map>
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
    warn(L"MMR comparison is off. Turn on “Compare my MMR” in Settings → Live stats & privacy.");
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

// Second line of a sector card. Deliberately short: a card has room for two lines.
std::wstring SectorSubtitle(const QuickChatSlot& slot) {
  std::wstring text = ChannelShortName(slot.channel);
  if (slot.variantCount() > 1) text += L" · " + std::to_wstring(slot.variantCount()) + L" variants";
  if (slot.opponentTarget != OpponentTarget::None) text += L" · live";
  if (!slot.smartRules.empty()) text += L" · " + std::to_wstring(slot.smartRules.size()) + L" rules";
  if (!slot.enabled) text += L" · off";
  return text;
}
}  // namespace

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
    if (editingProfile_.empty()) ui.ScrollTo(Hash("editor.scroll"), 0);
    if (profile) editingProfile_ = profile->id;
    DrawEditor(ui, body, ctx);
    return;
  }
  const bool modal = wheelModal_ != WheelModal::None;
  if (modal) ui.BeginInert();
  // The page body returns early after a mutation, so it runs as a lambda: an unbalanced
  // BeginInert() would deaden every widget in the window for the rest of the session.
  [&] {
    Rect area = body.inset(theme::kPagePadding);
    Rect tools = area.CutTop(32);
    int view = listView_ ? 1 : 0;
    static const std::vector<std::wstring> views{L"Wheel", L"List"};
    if (ui.Segmented(Hash("slots.view"), tools.CutLeft(162), &view, views)) {
      listView_ = view == 1;
      drag_.Clear();
      ui.ClearFocus();
    }
    tools.CutLeft(12);
    Rect addWheel{};
    if (listView_) {
      addWheel = tools.CutRight(110);
      tools.CutRight(8);
    }
    Rect resetCdBtn = tools.CutRight(140);
    if (ui.Button(Hash("slots.resetcd"), resetCdBtn, L"Reset cooldowns", {.variant = ButtonVariant::Outline})) {
      ctx.chat.ClearCooldowns();
      ctx.host.Toast(L"Cooldowns reset to zero.", ToastKind::Info);
    }
    if (listView_) {
      tools.CutRight(10);
      ui.TextBox(Hash("slots.filter"), tools, &filter_, {.placeholder = L"Filter by name or message", .icon = icon::kSearch});
      if (ui.Button(Hash("slots.addwheel"), addWheel, L"Add wheel", {.variant = ButtonVariant::Primary})) {
        ctx.profiles.AddWheel();
        ctx.host.ConfigChanged(true);
        return;
      }
    }
    area.CutTop(14);
    if (!profile) return;
    if (!listView_) {
      tools.CutRight(8);
      const bool ranks = ui.Button(Hash("qc.wheel.rankroasts"), tools.CutRight(152), L"Add rank roasts",
                                   {.variant = ButtonVariant::Outline,
                                    .tooltip = L"Add an all-chat wheel using live opponent ranks. Requires the Rocket League Stats API."});
      tools.CutRight(8);
      const bool stats = ui.Button(Hash("qc.wheel.livestats"), tools.CutRight(152), L"Add live stats",
                                   {.variant = ButtonVariant::Outline,
                                    .tooltip = L"Add an all-chat roast wheel gated by live Rocket League stats. You choose when to send."});
      if (ranks || stats) {
        visibleWheel_ = stats ? ctx.profiles.AddLiveStatsRoastWheel() : ctx.profiles.AddRankRoastsWheel();
        drag_.Clear();
        ui.ClearFocus();
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(stats ? L"Live stats added. Select a sector to edit its rules or opponent."
                             : L"Rank roasts added. Select a sector to edit its lines or opponent.", ToastKind::Success);
        return;
      }
      DrawWheel(ui, area, ctx);
      return;
    }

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
      Rect line{area.x, y, area.w - 10, kSlotH};
      y += kSlotH;
      if (line.intersect(area).empty()) continue;
      ui.HLine(line.x, line.right(), line.bottom() - .5f);
      if (ui.input().mouseInside && line.contains(ui.input().mouseX, ui.input().mouseY)) ui.FillRect(line, theme::kHover);
      ui.FillCircle(line.x + 6, line.cy(), 3, theme::ChannelColor(slot.channel));
      Rect content = line.insetLTRB(20, 6, 0, 6);
      Rect actions = content.CutRight(230);
      Rect toggle = actions.CutLeft(44);
      if (ui.Toggle(Id2("slots.enabled", slot.id), toggle.centeredV(28), &slot.enabled)) ctx.host.ConfigChanged(true);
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

      std::wstring label = slot.name + L"  ·  " + ChannelShortName(slot.channel) +
                           L"  ·  " + RadialSectorName(r.sector);
      if (slot.variantCount() > 1) label += L"  ·  " + std::to_wstring(slot.variantCount()) + L" variants";
      ui.Text(content.CutTop(26), label, {FontRole::BodyStrong, slot.enabled ? theme::kText : theme::kTextMuted});
      std::wstring_view summary = slot.primaryMessage();
      if (summary.empty()) {
        summary = FirstRuleMessage(slot);
        if (!summary.empty()) ui.Text(content.CutLeft(30), L"Rule:", {FontRole::Small, theme::kTextDim});
      }
      ui.Text(content, !summary.empty() ? summary : L"No message yet — edit to add one.",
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
  }();
  if (modal) ui.EndInert();
  if (!modal) return;

  // ---- wheel-level modals ----
  Rect inner = ui.Modal(body, 500, 280);
  const wchar_t* title = wheelModal_ == WheelModal::Rename ? L"Rename wheel"
                       : wheelModal_ == WheelModal::Delete ? L"Delete wheel?"
                       : wheelModal_ == WheelModal::CopyToProfile ? L"Copy wheel to profile"
                       : wheelModal_ == WheelModal::SaveTemplate ? L"Save wheel as template"
                       : L"Use a wheel template";
  ui.Text(inner.CutTop(36), title, {FontRole::Heading});
  inner.CutTop(10);
  std::vector<std::wstring> otherNames, otherIds, templates;
  switch (wheelModal_) {
    case WheelModal::Rename:
      ui.Text(inner.CutTop(48),
              L"The wheel name labels this page in the overlay and in the radial position of every message on it.",
              {FontRole::Small, theme::kTextDim, Align::Left, true, true});
      ui.TextBox(Hash("qc.wheel.modal.name"), inner.CutTop(38), &wheelNameBuffer_,
                 {.placeholder = L"Wheel name", .maxLength = 40, .selectAllOnFocus = true});
      break;
    case WheelModal::Delete:
      ui.Text(inner.CutTop(86), L"“" + wheelNameBuffer_ + L"” and every message on it will be removed from this profile. This cannot be undone.",
              {FontRole::Body, theme::kTextDim, Align::Left, true, true});
      break;
    case WheelModal::CopyToProfile:
      for (const auto& p : ctx.config.config().profiles)
        if (p.id != ctx.config.config().activeProfileId) { otherNames.push_back(p.name); otherIds.push_back(p.id); }
      ui.Text(inner.CutTop(48),
              L"Appends a copy of this page to another profile with fresh message ids. The original stays where it is.",
              {FontRole::Small, theme::kTextDim, Align::Left, true, true});
      if (copyTargetProfile_ < 0 || copyTargetProfile_ >= static_cast<int>(otherNames.size())) copyTargetProfile_ = 0;
      if (otherNames.empty())
        ui.Text(inner.CutTop(36), L"There is no other profile to copy into.", {FontRole::Small, theme::kTextDim});
      else
        ui.Dropdown(Hash("qc.wheel.modal.profile"), inner.CutTop(36), &copyTargetProfile_, otherNames);
      break;
    case WheelModal::SaveTemplate:
      ui.Text(inner.CutTop(48),
              L"Writes this page, its sectors and its message variants to the templates folder so any profile can reuse it.",
              {FontRole::Small, theme::kTextDim, Align::Left, true, true});
      ui.TextBox(Hash("qc.wheel.modal.name"), inner.CutTop(38), &wheelNameBuffer_,
                 {.placeholder = L"Template name", .maxLength = 80, .selectAllOnFocus = true});
      break;
    case WheelModal::ImportTemplate:
      templates = ListWheelTemplates();
      ui.Text(inner.CutTop(48), L"Adds a saved template to this profile as a new wheel with fresh message ids.",
              {FontRole::Small, theme::kTextDim, Align::Left, true, true});
      if (templateChoice_ < 0 || templateChoice_ >= static_cast<int>(templates.size())) templateChoice_ = 0;
      if (templates.empty())
        ui.Text(inner.CutTop(36), L"No templates have been saved yet.", {FontRole::Small, theme::kTextDim});
      else
        ui.Dropdown(Hash("qc.wheel.modal.template"), inner.CutTop(36), &templateChoice_, templates);
      break;
    case WheelModal::None:
      break;
  }
  Rect buttons = inner.CutBottom(36);
  ui.Text(inner, wheelModalError_, {FontRole::Small, theme::kDanger, Align::Left, true, true});
  const auto close = [&] {
    wheelModal_ = WheelModal::None;
    wheelModalError_.clear();
    ui.ClearFocus();
  };
  if (ui.Button(Hash("qc.wheel.modal.cancel"), buttons.CutLeft(112), L"Cancel")) close();
  const wchar_t* confirm = wheelModal_ == WheelModal::Delete ? L"Delete wheel"
                         : wheelModal_ == WheelModal::CopyToProfile ? L"Copy wheel"
                         : wheelModal_ == WheelModal::ImportTemplate ? L"Use template"
                         : L"Save";
  if (ui.Button(Hash("qc.wheel.modal.confirm"), buttons.CutRight(136), confirm,
                {.variant = wheelModal_ == WheelModal::Delete ? ButtonVariant::Danger : ButtonVariant::Primary})) {
    wheelModalError_.clear();
    std::wstring error;
    switch (wheelModal_) {
      case WheelModal::Rename: {
        const auto name = Trim(wheelNameBuffer_);
        if (name.empty()) wheelModalError_ = L"Enter a name that is not empty.";
        else if (!ctx.profiles.RenameWheel(wheelModalTarget_, name)) wheelModalError_ = L"That wheel no longer exists.";
        else { ctx.host.ConfigChanged(false); close(); }
        break;
      }
      case WheelModal::Delete:
        if (!ctx.profiles.RemoveWheel(wheelModalTarget_)) {
          wheelModalError_ = L"A profile keeps at least one wheel.";
        } else {
          visibleWheel_ = wheelModalTarget_ ? wheelModalTarget_ - 1 : 0;
          drag_.Clear();
          ctx.host.ConfigChanged(true);
          ctx.host.Toast(L"Wheel removed.", ToastKind::Success);
          close();
        }
        break;
      case WheelModal::CopyToProfile: {
        const size_t choice = static_cast<size_t>(copyTargetProfile_);
        if (choice >= otherIds.size()) wheelModalError_ = L"There is no other profile to copy into.";
        else if (!ctx.profiles.CopyWheelToProfile(wheelModalTarget_, otherIds[choice]))
          wheelModalError_ = L"That wheel could not be copied.";
        else {
          ctx.host.ConfigChanged(false);
          ctx.host.Toast(L"Wheel copied to " + otherNames[choice], ToastKind::Success);
          close();
        }
        break;
      }
      case WheelModal::SaveTemplate:
        if (Trim(wheelNameBuffer_).empty()) wheelModalError_ = L"Enter a name for this template.";
        else if (!ctx.profiles.SaveWheelTemplate(wheelModalTarget_, wheelNameBuffer_, &error))
          wheelModalError_ = error.empty() ? L"The template could not be saved." : error;
        else {
          ctx.host.Toast(L"Wheel saved as a template.", ToastKind::Success);
          close();
        }
        break;
      case WheelModal::ImportTemplate: {
        const size_t choice = static_cast<size_t>(templateChoice_);
        if (choice >= templates.size()) {
          wheelModalError_ = L"No templates have been saved yet.";
          break;
        }
        const size_t index = ctx.profiles.ImportWheelTemplate(templates[choice], &error);
        if (index == SIZE_MAX) {
          wheelModalError_ = error.empty() ? L"The template could not be used." : error;
        } else {
          visibleWheel_ = index;
          listView_ = false;
          ctx.host.ConfigChanged(true);
          ctx.host.Toast(L"Wheel added from “" + templates[choice] + L"”.", ToastKind::Success);
          close();
        }
        break;
      }
      case WheelModal::None:
        close();
        break;
    }
  }
}

void QuickChatsPage::DrawWheel(Context& ui, const Rect& box, PageContext& ctx) {
  auto* profile = ctx.config.activeProfile();
  if (!profile || profile->wheels.empty()) return;
  // Profiles are switched, imported and deleted under this view, so the visible page and
  // any live drag are validated every frame rather than trusted.
  const size_t wheelCount = profile->wheels.size();
  if (visibleWheel_ >= wheelCount) visibleWheel_ = wheelCount - 1;
  if (drag_.dragSector != kWheelNoSector && drag_.dragWheel >= wheelCount) drag_.Clear();

  Rect area = box;
  // ---- page strip ----
  Rect strip = area.CutTop(38);
  const Rect prevRect = strip.CutLeft(34).centeredV(32);
  strip.CutLeft(6);
  const Rect nextRect = strip.CutLeft(34).centeredV(32);
  strip.CutLeft(12);
  const Rect pageCaption = strip.CutRight(150);
  const Rect pageName = strip.centeredV(26);
  const bool canFlip = wheelCount > 1;
  int flip = 0;
  if (ui.IconButton(Hash("qc.wheel.prev"), prevRect, icon::kLeft,
                    {.enabled = canFlip, .tooltip = L"Previous wheel"})) flip = -1;
  if (ui.IconButton(Hash("qc.wheel.next"), nextRect, icon::kRight,
                    {.enabled = canFlip, .tooltip = L"Next wheel"})) flip = 1;
  area.CutTop(10);

  // ---- pointer ----
  const auto& in = ui.input();
  // A modal dims the page: the wheel keeps painting but must not react to the pointer.
  const bool interactive = wheelModal_ == WheelModal::None;
  const bool pointerInside = interactive && in.mouseInside;
  const float px = in.mouseX;
  const float py = in.mouseY;
  if (drag_.dragging && canFlip && pointerInside) {
    // A drag holds the button down, so the page buttons cannot be clicked. Carrying a card
    // onto one flips the page instead, which is how a message crosses to another wheel.
    // The previous pointer position is still in drag_, so entering counts once.
    if (prevRect.contains(px, py) && !prevRect.contains(drag_.pointerX, drag_.pointerY)) flip = -1;
    else if (nextRect.contains(px, py) && !nextRect.contains(drag_.pointerX, drag_.pointerY)) flip = 1;
  }
  if (drag_.dragSector != kWheelNoSector && pointerInside) drag_.Update(px, py);
  if (flip && canFlip) {
    if (flip < 0) visibleWheel_ = visibleWheel_ ? visibleWheel_ - 1 : wheelCount - 1;
    else visibleWheel_ = (visibleWheel_ + 1) % wheelCount;
    ui.RequestRepaint();
  }
  // Painted after the flip so the label and the cards never disagree for a frame.
  ui.Text(pageName, profile->wheels[visibleWheel_].name, {FontRole::Heading});
  ui.Text(pageCaption.centeredV(22),
          L"Wheel " + std::to_wstring(visibleWheel_ + 1) + L" of " + std::to_wstring(wheelCount),
          {FontRole::Caption, theme::kTextMuted, Align::Right});

  Rect panel = area.CutRight(std::min(240.0f, std::max(180.0f, area.w * 0.36f)));
  area.CutRight(16);

  // ---- wheel actions ----
  enum class Act { None, Add, Duplicate, MoveUp, MoveDown, Export, Import };
  Act act = Act::None;
  ui.VLine(panel.x - 8, panel.y, panel.bottom());
  panel.CutLeft(8);
  ui.SectionHeading(panel.CutTop(32), L"Wheel actions");
  {
    const std::wstring& wheelName = profile->wheels[visibleWheel_].name;
    const float colW = (panel.w - 8.0f) * 0.5f;
    int cell = 0;
    const auto action = [&](const char* id, const wchar_t* label, const ButtonOpts& opts = {}) {
      if (cell == 6 || cell == 10) {
        ui.HLine(panel.x, panel.right(), panel.y + static_cast<float>(cell / 2) * 38 + 3);
        panel.CutTop(14);
      }
      const Rect r{panel.x + (cell % 2 ? colW + 8.0f : 0.0f),
                   panel.y + static_cast<float>(cell / 2) * 38.0f,
                   opts.variant == ButtonVariant::Danger ? panel.w : colW, 30.0f};
      ++cell;
      ButtonOpts style = opts;
      if (style.variant == ButtonVariant::Secondary) style.variant = ButtonVariant::Outline;
      return ui.Button(Hash(id), r, label, style);
    };
    const auto openModal = [&](WheelModal which) {
      wheelModal_ = which;
      wheelModalTarget_ = visibleWheel_;
      wheelNameBuffer_ = wheelName;
      wheelModalError_.clear();
      drag_.Clear();
      ui.ClearFocus();
    };
    if (action("qc.wheel.add", L"Add wheel",
               {.variant = ButtonVariant::Primary, .tooltip = L"Create another radial page"})) act = Act::Add;
    if (action("qc.wheel.dup", L"Duplicate", {.tooltip = L"Copy this page and its messages"})) act = Act::Duplicate;
    if (action("qc.wheel.rename", L"Rename", {.tooltip = L"Rename this page"})) openModal(WheelModal::Rename);
    if (action("qc.wheel.copyprof", L"Copy to…", {.tooltip = L"Copy this page into another profile"})) {
      if (ctx.config.config().profiles.size() <= 1)
        ctx.host.Toast(L"Create another profile first.", ToastKind::Warning);
      else openModal(WheelModal::CopyToProfile);
    }
    if (action("qc.wheel.moveup", L"Move up",
               {.enabled = visibleWheel_ > 0, .tooltip = L"Show this page earlier in the overlay"})) act = Act::MoveUp;
    if (action("qc.wheel.movedown", L"Move down",
               {.enabled = visibleWheel_ + 1 < wheelCount, .tooltip = L"Show this page later in the overlay"})) act = Act::MoveDown;
    if (action("qc.wheel.import", L"Import", {.tooltip = L"Add a page from a .json wheel file"})) act = Act::Import;
    if (action("qc.wheel.export", L"Export", {.tooltip = L"Write this page to a .json wheel file"})) act = Act::Export;
    if (action("qc.wheel.usetpl", L"Use template", {.tooltip = L"Add a saved page to this profile"})) {
      if (ListWheelTemplates().empty()) ctx.host.Toast(L"No wheel templates have been saved yet.", ToastKind::Info);
      else openModal(WheelModal::ImportTemplate);
    }
    if (action("qc.wheel.savetpl", L"Save template", {.tooltip = L"Keep this page for reuse in any profile"}))
      openModal(WheelModal::SaveTemplate);
    if (action("qc.wheel.del", L"Delete wheel",
               {.variant = ButtonVariant::Danger, .tooltip = L"Delete this page and its messages"})) {
      if (wheelCount <= 1) ctx.host.Toast(L"A profile keeps at least one wheel.", ToastKind::Warning);
      else openModal(WheelModal::Delete);
    }
    panel.CutTop(static_cast<float>((cell + 1) / 2) * 38.0f + 8.0f);
    ui.Text(panel.CutTop(74),
            L"Click to edit. Drag to move or swap messages. "
            L"Drag over an arrow to switch wheels.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  }

  // ---- geometry and hit testing ----
  const float extent = std::min({area.w - 6, area.h - 6, 520.0f});
  const Rect wheelArea{area.x + (area.w - extent) * 0.5f,
                       area.y + std::max(0.0f, (area.h - extent) * 0.5f), extent, extent};
  const WheelGeometry g = ComputeWheelGeometry({wheelArea.x, wheelArea.y, wheelArea.w, wheelArea.h});
  const auto& slots = profile->wheels[visibleWheel_].slots;
  const int pointerSector = pointerInside ? SectorAtPoint(g, px, py) : kWheelNoSector;
  hoverSector_ = pointerSector;

  uint32_t openSlot = 0;              // a click that landed on an occupied sector
  int addAtSector = kWheelNoSector;   // a click that landed on an empty one
  uint32_t dropSlot = 0;
  WheelDrop drop;
  if (in.leftPressed && !ui.mouseConsumed() && pointerInside && pointerSector != kWheelNoSector &&
      drag_.dragSector == kWheelNoSector) {
    const uint32_t id = static_cast<size_t>(pointerSector) < slots.size()
                            ? slots[static_cast<size_t>(pointerSector)].id : 0;
    drag_.Begin(visibleWheel_, pointerSector, id, px, py);
    ui.RequestRepaint();
  }
  // A press that never passed the drag threshold is a click; losing the button outside the
  // window counts as a release so a drag can never get stuck.
  if (drag_.dragSector != kWheelNoSector && (in.leftReleased || !in.leftDown)) {
    if (drag_.dragging) {
      const bool occupied = pointerSector != kWheelNoSector &&
                            static_cast<size_t>(pointerSector) < slots.size();
      drop = ResolveWheelDrop(drag_.dragWheel, drag_.dragSector, visibleWheel_, pointerSector, occupied);
      dropSlot = drag_.dragSlotId;
    } else if (drag_.dragSlotId) {
      openSlot = drag_.dragSlotId;
    } else if (drag_.dragWheel == visibleWheel_) {
      addAtSector = drag_.dragSector;
    }
    drag_.Clear();
  }

  WheelArt::Sectors sectors{};
  for (size_t i = 0; i < sectors.size(); ++i) {
    const bool occupied = i < slots.size();
    const bool source = drag_.dragging && visibleWheel_ == drag_.dragWheel && drag_.dragSector == int(i);
    sectors[i] = {occupied, occupied && slots[i].enabled && !source, hoverSector_ == int(i), false};
  }
  const size_t fx = ui.Enter(Id2("qc.wheel.page", visibleWheel_), 24, 0);
  ui.Wheel(g.cx, g.cy, g.outerRadius, sectors);
  for (size_t i = 0; i < sectors.size(); ++i) {
    const auto b = SectorCardBox(g, static_cast<int>(i));
    Rect label{b.x, b.y + b.h * .5f - 28, b.w, 54};
    if (i < slots.size()) {
      const auto& slot = slots[i];
      ui.Text(label.CutTop(36), slot.name,
              {FontRole::BodyStrong, sectors[i].available ? theme::kText : theme::kTextDim, Align::Center, true, true});
      std::wstring detail = slot.enabled ? ChannelShortName(slot.channel) : L"Disabled";
      if (slot.enabled && slot.variantCount() > 1) detail += L"  ·  " + std::to_wstring(slot.variantCount());
      ui.Text(label, detail, {FontRole::Small, slot.enabled ? theme::ChannelColor(slot.channel) : theme::kTextDim, Align::Center});
    } else {
      ui.Icon(label, icon::kAdd, sectors[i].selected ? theme::kText : theme::kTextDim);
    }
  }
  const float hubWidth = g.hubRadius * 1.65f;
  Rect hub{g.cx - hubWidth/2, g.cy - 34, hubWidth, 68};
  if (hoverSector_ == kWheelNoSector) {
    ui.Text(hub.CutTop(40), profile->wheels[visibleWheel_].name, {FontRole::Heading, theme::kText, Align::Center});
    ui.Text(hub.CutTop(18), std::to_wstring(slots.size()) + L" / 8 slots", {FontRole::Small, theme::kTextDim, Align::Center});
  } else {
    const size_t index = static_cast<size_t>(hoverSector_);
    const bool occupied = index < slots.size();
    ui.Text(hub.CutTop(22), RadialSectorName(index), {FontRole::SmallStrong, theme::kAccentText, Align::Center});
    std::wstring_view preview = drag_.dragging ? (occupied ? L"Swap messages" : L"Move here") :
        !occupied ? L"Add a message" : std::wstring_view(slots[index].primaryMessage());
    if (occupied && preview.empty()) preview = FirstRuleMessage(slots[index]);
    ui.Text(hub, preview, {FontRole::BodyStrong, theme::kText, Align::Center, true, true});
  }
  ui.EndFx(fx);
  if (drag_.dragging) {
    // The card under the pointer, painted last so it floats above the panel.
    const auto* dragged = ctx.profiles.FindSlot(drag_.dragSlotId);
    const Rect ghost{drag_.pointerX - g.cardW * 0.5f, drag_.pointerY - g.cardH * 0.5f, g.cardW, g.cardH};
    ui.FillRound(ghost, theme::kRadiusCard, theme::kCardActive);
    ui.StrokeRound(ghost, theme::kRadiusCard, theme::kAccent, 2.0f);
    Rect ghostInner = ghost.inset(10.0f, 7.0f);
    ui.Text(ghostInner.CutTop(ghostInner.h * 0.55f), dragged ? dragged->name : std::wstring{},
            {FontRole::SmallStrong, theme::kText, Align::Center});
    if (dragged) ui.Text(ghostInner, SectorSubtitle(*dragged), {FontRole::Small, theme::kTextDim, Align::Center});
  }

  // ---- mutations, after every read of the wheel vector ----
  if (openSlot) {
    OpenEditor(openSlot);
    ui.ClearFocus();
    ui.RequestRepaint();  // the click that opened the editor is the last input of the frame
    return;
  }
  if (addAtSector != kWheelNoSector) {
    const size_t appendAt = slots.size();
    const uint32_t id = ctx.profiles.AddSlot(visibleWheel_);
    if (!id) {
      ctx.host.Toast(L"That wheel is full. Add another wheel.", ToastKind::Warning);
      return;
    }
    // Sectors are dense, so a click past the last card fills the first free one.
    ctx.profiles.MoveSlotToSector(id, visibleWheel_, std::min(static_cast<size_t>(addAtSector), appendAt));
    ctx.host.ConfigChanged(true);
    OpenEditor(id);
    ui.ClearFocus();
    return;
  }
  if (drop.action == WheelDropAction::Swap) {
    if (ctx.profiles.SwapSlots(drop.fromWheel, drop.fromSector, drop.toWheel, drop.toSector)) {
      ctx.host.ConfigChanged(false);
      ui.RequestRepaint();
    }
    return;
  }
  if (drop.action == WheelDropAction::Move) {
    const size_t count = profile->wheels[drop.toWheel].slots.size();
    const size_t appendAt = drop.fromWheel == drop.toWheel ? (count ? count - 1 : 0) : count;
    if (ctx.profiles.MoveSlotToSector(dropSlot, drop.toWheel, std::min(drop.toSector, appendAt))) {
      ctx.host.ConfigChanged(false);
      ui.RequestRepaint();
    } else {
      ctx.host.Toast(L"That wheel is full. Add another wheel.", ToastKind::Warning);
    }
    return;
  }
  switch (act) {
    case Act::Add: {
      visibleWheel_ = ctx.profiles.AddWheel();
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Wheel added.", ToastKind::Success);
      break;
    }
    case Act::Duplicate: {
      const size_t index = ctx.profiles.DuplicateWheel(visibleWheel_);
      if (index == SIZE_MAX) {
        ctx.host.Toast(L"That wheel could not be duplicated.", ToastKind::Error);
      } else {
        visibleWheel_ = index;
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Wheel duplicated.", ToastKind::Success);
      }
      break;
    }
    case Act::MoveUp:
      if (ctx.profiles.MoveWheel(visibleWheel_, -1)) { --visibleWheel_; ctx.host.ConfigChanged(false); }
      break;
    case Act::MoveDown:
      if (ctx.profiles.MoveWheel(visibleWheel_, 1)) { ++visibleWheel_; ctx.host.ConfigChanged(false); }
      break;
    case Act::Export: {
      std::wstring path;
      if (!ctx.host.PickFile(true, L"Export wheel",
                             SanitizeFileName(profile->wheels[visibleWheel_].name) + L".json", &path))
        break;
      std::wstring error;
      if (ctx.profiles.ExportWheel(visibleWheel_, path, &error))
        ctx.host.Toast(L"Wheel exported.", ToastKind::Success);
      else
        ctx.host.Toast(error.empty() ? L"The wheel could not be exported." : error, ToastKind::Error);
      break;
    }
    case Act::Import: {
      std::wstring path;
      if (!ctx.host.PickFile(false, L"Import wheel", ProfilesDir(), &path)) break;
      std::wstring error;
      const size_t index = ctx.profiles.ImportWheel(path, &error);
      if (index == SIZE_MAX) {
        ctx.host.Toast(error.empty() ? L"The wheel could not be imported." : error, ToastKind::Error);
      } else {
        visibleWheel_ = index;
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Wheel imported.", ToastKind::Success);
      }
      break;
    }
    case Act::None:
      break;
  }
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
  ui.SectionHeading(heading, L"Edit quick chat");
  area.CutTop(12);
  const float scroll = ui.BeginScroll(Hash("editor.scroll"), area, editorHeight_);
  const float start = area.y - scroll;
  Rect form{area.x, start, std::min(900.0f, area.w - 10), 1e6f};
  ui.SectionHeading(form.CutTop(26), L"Slot name");
  if (ui.TextBox(Id2("editor.name", slot->id), form.CutTop(36), &slot->name, {.placeholder = L"Give this slot a name", .maxLength = 120})) ctx.host.ConfigChanged(false);
  form.CutTop(16);

  ui.SectionHeading(form.CutTop(26), L"Message variants");
  ui.Text(form.CutTop(34),
          L"Used when no smart rule matches (or its data is unavailable).\n"
          L"The chosen variant follows the selected Random, Shuffle bag, or Ordered cycle mode.",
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
                      {.variant = ButtonVariant::Ghost, .enabled = slot->messages.size() > 1, .tooltip = L"Remove this variant"}))
      removeVariant = i;
    form.CutTop(6);
  }
  if (!slot->smartRules.empty() && slot->primaryMessage().empty()) {
    ui.Text(form.CutTop(30), L"No fallback. This slot is available only when a rule matches.",
            {FontRole::Small, theme::kAccentText});
  } else if (slot->messages.empty()) {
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

  // How this slot picks between its variants. Inheriting is the common case, so the
  // effective mode is spelled out rather than left for the user to work out.
  form.CutTop(10);
  Rect variantModeRow = form.CutTop(36);
  ui.Text(variantModeRow.CutLeft(116), L"Variant mode", {FontRole::BodyStrong});
  static const std::vector<std::wstring> variantModes{
      L"Inherit (profile / global)", VariantModeName(VariantMode::Random),
      VariantModeName(VariantMode::ShuffleBag), VariantModeName(VariantMode::OrderedCycle)};
  int variantChoice = slot->variantMode == kInheritVariantMode ? 0 : slot->variantMode + 1;
  if (ui.Dropdown(Id2("editor.variantmode", slot->id), variantModeRow.CutLeft(220), &variantChoice, variantModes)) {
    slot->variantMode = variantChoice <= 0 ? kInheritVariantMode : variantChoice - 1;
    ctx.host.ConfigChanged(false);
  }
  if (slot->variantMode == kInheritVariantMode) {
    variantModeRow.CutLeft(10);
    ui.Text(variantModeRow,
            L"Effective: " + std::wstring(VariantModeName(
                ResolveVariantMode(ctx.config.settings(), ctx.config.activeProfile(), slot))),
            {FontRole::Small, theme::kTextDim});
  }

  form.CutTop(18);
  ui.SectionHeading(form.CutTop(26), L"Smart rules · first match wins");
  ui.Text(form.CutTop(42),
          L"Rules choose a different message pool when you activate this slot. They never\n"
          L"send automatically. The variants above are used if no rule matches.",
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
      const auto next = static_cast<SmartRuleCondition>(selectedCondition);
      if (ruleControls[static_cast<int>(rule.condition)].field != ruleControls[selectedCondition].field)
        rule.value = next == SmartRuleCondition::Playlist ? playlistIds[1] : 0;
      rule.condition = next;
      ctx.chat.ReleasePreview(slot->id);
      ctx.host.ConfigChanged(false);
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
      rule.playlistId = playlistIds[static_cast<size_t>(std::clamp(selectedPlaylist, 0, lastPlaylist))];
      ctx.chat.ReleasePreview(slot->id);
      ctx.host.ConfigChanged(false);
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
          rule.value = playlistIds[static_cast<size_t>(std::clamp(which, 0, lastPlaylist))];
          ctx.chat.ReleasePreview(slot->id);
          ctx.host.ConfigChanged(false);
        }
      } else {
        const int limit = SmartRuleValueMax(rule.condition);
        const int before = rule.value;
        ui.Stepper(Id2("editor.rule.value", slot->id * 128 + i), thresholdRow.CutLeft(180),
                   &rule.value, 0, limit, control.step, control.suffix);
        if (rule.condition == SmartRuleCondition::ScoreAtMost) {
          thresholdRow.CutLeft(10);
          if (ui.Button(Id2("editor.rule.score.down", slot->id * 128 + i), thresholdRow.CutLeft(64), L"−100",
                        {.enabled = rule.value > 0})) rule.value = std::max(0, rule.value - 100);
          thresholdRow.CutLeft(6);
          if (ui.Button(Id2("editor.rule.score.up", slot->id * 128 + i), thresholdRow.CutLeft(64), L"+100",
                        {.enabled = rule.value < limit})) rule.value = std::min(limit, rule.value + 100);
        }
        if (rule.value != before) {
          ctx.chat.ReleasePreview(slot->id);
          ctx.host.ConfigChanged(false);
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
      if (ui.TextBox(Id2("editor.rule.message", slot->id * 1024 + i * 16 + m),
                     messageRow.CutTop(36), &rule.messages[m],
                     {.placeholder = L"Message if this rule matches", .maxLength = maxLen * 2})) {
        rule.messages[m] = SanitizeMessage(rule.messages[m]);
        ctx.chat.ReleasePreview(slot->id);
        ctx.host.ConfigChanged(false);
      }
      const size_t length = CodePointCount(rule.messages[m]);
      ui.Text(messageRow, std::to_wstring(length) + L" / " + std::to_wstring(maxLen) + L" characters",
              {FontRole::Small, length > maxLen ? theme::kWarning : theme::kTextDim});
      if (ui.IconButton(Id2("editor.rule.message.del", slot->id * 1024 + i * 16 + m),
                        del.withH(36).centeredV(32), icon::kDelete,
                        {.enabled = rule.messages.size() > 1, .tooltip = L"Remove rule variant"}))
        removeRuleVariant = m;
    }
    if (removeRuleVariant != SIZE_MAX && rule.messages.size() > 1) {
      rule.messages.erase(rule.messages.begin() + static_cast<ptrdiff_t>(removeRuleVariant));
      ctx.chat.ReleasePreview(slot->id);
      ctx.host.ConfigChanged(true);
    }
    Rect addVariant = form.CutTop(36);
    if (ui.Button(Id2("editor.rule.message.add", slot->id * 128 + i),
                  addVariant.CutLeft(145).centeredV(30), L"Add rule variant",
                  {.enabled = rule.messages.size() < kMaxSmartRuleVariants})) {
      rule.messages.emplace_back();
      ctx.chat.ReleasePreview(slot->id);
      ctx.host.ConfigChanged(true);
    }
    form.CutTop(12);
  }
  if (moveRule != SIZE_MAX) {
    std::swap(slot->smartRules[moveRule],
              slot->smartRules[static_cast<size_t>(static_cast<ptrdiff_t>(moveRule) + moveRuleBy)]);
    ctx.chat.ReleasePreview(slot->id);
    ctx.host.ConfigChanged(true);
  }
  if (deleteRule != SIZE_MAX) {
    slot->smartRules.erase(slot->smartRules.begin() + static_cast<ptrdiff_t>(deleteRule));
    ctx.chat.ReleasePreview(slot->id);
    ctx.host.ConfigChanged(true);
  }
  Rect addRuleRow = form.CutTop(34);
  if (ui.Button(Id2("editor.rule.add", slot->id), addRuleRow.CutLeft(145).centeredV(30), L"Add smart rule",
                {.enabled = slot->smartRules.size() < kMaxSmartChatRules,
                 .tooltip = L"Rules are evaluated in order; unmatched slots use fallback variants"})) {
    SmartChatRule rule;
    rule.condition = SmartRuleCondition::RankAvailable;
    rule.messages.emplace_back();
    slot->smartRules.push_back(std::move(rule));
    ctx.chat.ReleasePreview(slot->id);
    ctx.host.ConfigChanged(true);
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
    slot->opponentTarget = static_cast<OpponentTarget>(opponentChoice);
    ctx.chat.ReleasePreview(slot->id);
    ctx.host.ConfigChanged(false);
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
  const auto at = ctx.profiles.LocateSlot(slot->id);
  const auto* activeProfile = ctx.config.activeProfile();
  std::wstring positionText = L"Unplaced";
  if (at.found && activeProfile && at.wheel < activeProfile->wheels.size())
    positionText = RadialPositionLabel(activeProfile->wheels[at.wheel], at.sector);
  ui.Text(form.CutTop(30), positionText, {FontRole::Mono, theme::kAccentText});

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
        ui.EndScroll();
        return;
      }
    }
  }
  form.CutTop(8);
  Rect channelRow = ui.FieldRow(form.CutTop(44), L"Chat channel", L"", 240);
  int channel = static_cast<int>(slot->channel);
  static const std::vector<std::wstring> channels{L"All chat", L"Team chat", L"Party chat"};
  if (ui.Dropdown(Id2("editor.channel", slot->id), channelRow.withW(std::min(240.0f, channelRow.w)), &channel, channels)) {
    slot->channel = static_cast<ChatChannel>(channel);
    ctx.host.ConfigChanged(false);
  }
  if (ui.Toggle(Id2("editor.enabled", slot->id), ui.FieldRow(form.CutTop(44), L"Enable this slot", L"", 44),
                &slot->enabled)) ctx.host.ConfigChanged(true);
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
    if (ui.Button(Hash("editor.trans.copy"), transRow.CutLeft(110), L"Copy to profile")) {
      if (ctx.profiles.CopySlotToProfile(slot->id, otherProfileIds[targetMoveProfile_])) {
        ctx.host.ConfigChanged(false);
        ctx.host.Toast(L"Slot copied to " + otherProfileNames[targetMoveProfile_], ToastKind::Success);
      }
    }
    transRow.CutLeft(8);
    if (ui.Button(Hash("editor.trans.move"), transRow.CutLeft(110), L"Move to profile")) {
      std::wstring targetName = otherProfileNames[targetMoveProfile_];
      if (ctx.profiles.MoveSlotToProfile(slot->id, otherProfileIds[targetMoveProfile_])) {
        editing_ = 0;
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Slot moved to " + targetName, ToastKind::Success);
        ui.EndScroll();
        return;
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
  if (ui.Button(Hash("editor.duplicate"), actions.CutLeft(120), L"Duplicate slot")) {
    uint32_t newId = ctx.profiles.DuplicateSlot(slot->id);
    if (newId) {
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Slot duplicated.", ToastKind::Success);
      editing_ = newId;
    }
  }
  actions.CutLeft(14);
  ui.Text(actions, L"Editing never sends a message.", {FontRole::Small, theme::kTextDim});
  if (editorHeight_ != form.y - start + 8) {
    editorHeight_ = form.y - start + 8;
    ui.RequestRepaint();
  }
  ui.EndScroll();
  if (modal) ui.EndInert();
  if (!modal) return;
  Rect inner = ui.Modal(body, 450, 232, L"Delete this slot?");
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
