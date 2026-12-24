#include "ui/Pages.h"

#include <algorithm>
#include <string>
#include <vector>

#include "config/Serialize.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "input/KeyNames.h"
#include "input/RadialControls.h"

namespace chatter::ui {

namespace {

constexpr float kProfileRowPitch = 66.0f;
constexpr Id kProfileScroll = Hash("profiles.list");
constexpr float kPanelGap = 8.0f;

constexpr float kPanelPad = 14.0f;
constexpr float kPanelRowH = theme::kRowHeight;
constexpr float kPanelRowPitch = kPanelRowH;
constexpr float kPanelNoteH = 38.0f;
constexpr float kPanelWarnH = 52.0f;
constexpr float kPanelFooterH = 44.0f;

// Only the rows that are actually laid out count, so the panel never reserves space for a
// collapsed group and nothing clips when a group opens.
float RadialPanelHeight(const Profile& p, bool warning) {
  int rows = 6;  // the six override toggles are always present
  if (p.radial.overrideTuning) rows += 5;
  if (p.radial.overrideScale) rows += 1;
  if (p.radial.overridePosition) rows += 3;
  if (p.radial.overrideStartWheel) rows += 1;
  if (p.radial.overrideNav) rows += 2;
  if (p.radial.overrideVariantMode) rows += 1;
  return kPanelPad * 2 + kPanelNoteH + static_cast<float>(rows) * kPanelRowPitch +
         (warning ? kPanelWarnH + 8.0f : 0.0f) + kPanelFooterH;
}

// Navigation can only be wrong while the profile actually overrides it.
RadialControlIssue ProfileNavIssue(const Settings& s, const Profile& p) {
  if (!p.radial.overrideNav) return RadialControlIssue::None;
  RadialControlSet set{};
  set.activationIsGamepad = s.radialHotkey.isGamepad();
  set.activation = s.radialHotkey.gamepadButtons;
  set.nextWheel = p.radial.nextWheelButtons;
  set.prevWheel = p.radial.prevWheelButtons;
  set.confirm = s.radialConfirmButtons;
  set.multiplePages = p.wheels.size() > 1;
  return ValidateRadialControls(set);
}

// The inset override editor for one profile. Every control writes straight into the
// profile, and a group's values are only reachable while its override toggle is on.
bool DrawRadialPanel(Context& ui, const Rect& panel, PageContext& ctx, Profile& p, size_t index,
                     RadialControlIssue navIssue) {
  ui.Panel(panel);
  // Keep the controls in sync with the height measured at the start of this frame.
  const auto groups = p.radial;

  const int namingStyle = ctx.config.settings().controllerNamingStyle;
  const float rowX = panel.x + kPanelPad;
  const float rowW = panel.w - kPanelPad * 2;
  float py = panel.y + kPanelPad;

  ui.Text({rowX, py, rowW, kPanelNoteH},
          L"Turn on only the controls you want to change for this profile. The rest follow Settings.",
          {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  py += kPanelNoteH;

  auto row = [&](const wchar_t* title, const wchar_t* description, float controlWidth) {
    Rect control = ui.FieldRow({rowX, py, rowW, kPanelRowH}, title, description, controlWidth);
    py += kPanelRowPitch;
    return control;
  };
  auto groupToggle = [&](const char* id, const wchar_t* title, const wchar_t* description,
                         bool& value, bool rebind = false) {
    if (ui.Toggle(Id2(id, index), row(title, description, 44.0f), &value)) ctx.host.ConfigChanged(rebind);
  };
  auto number = [&](const char* id, const wchar_t* title, const wchar_t* description, int& value,
                    int low, int high, int step, const wchar_t* suffix) {
    if (ui.Stepper(Id2(id, index), row(title, description, 174.0f), &value, low, high, step, suffix))
      ctx.host.ConfigChanged(false);
  };
  auto tuned = [&](const char* id, const wchar_t* title, const wchar_t* description, int& value,
                   int low, int high, int step, const wchar_t* suffix) {
    if (ui.Stepper(Id2(id, index), row(title, description, 174.0f), &value, low, high, step, suffix)) {
      ClampRadialTuning(p.radial.tuning);
      ctx.host.ConfigChanged(false);
    }
  };

  // --- selection tuning ---
  groupToggle("profiles.radial.tuning", L"Custom stick controls",
              L"Choose which stick to use and how far to move it.", p.radial.overrideTuning);
  if (groups.overrideTuning) {
    tuned("profiles.radial.enter", L"Select a message", L"How far the stick must move before a message lights up.",
          p.radial.tuning.enterDeadzone, 1000, 30000, 500, L"");
    tuned("profiles.radial.exit", L"Clear the selection", L"How close the stick must get to the center to cancel.",
          p.radial.tuning.exitDeadzone, 500, 29750, 500, L"");
    tuned("profiles.radial.hyst", L"Switching between messages",
          L"Increase this if the highlight jumps between neighbors.", p.radial.tuning.hysteresisDeg,
          0, 20, 1, L" °");
    tuned("profiles.radial.snap", L"Aim assist",
          L"How close to the middle of a message the stick snaps to it.", p.radial.tuning.snapDeg,
          0, 22, 1, L" °");
    static const std::vector<std::wstring> stickNames{RadialStickName(RadialStick::Right),
                                                      RadialStickName(RadialStick::Left)};
    int stick = static_cast<int>(p.radial.tuning.stick);
    if (ui.Dropdown(Id2("profiles.radial.stick", index),
                    row(L"Selection stick", L"Which analog stick steers the wheel.", 190.0f),
                    &stick, stickNames)) {
      p.radial.tuning.stick = static_cast<RadialStick>(stick);
      ClampRadialTuning(p.radial.tuning);
      ctx.host.ConfigChanged(false);
    }
  }

  // --- size ---
  groupToggle("profiles.radial.scaleopt", L"Custom wheel size",
              L"Make the wheel bigger or smaller in the game.", p.radial.overrideScale);
  if (groups.overrideScale)
    number("profiles.radial.scale", L"Wheel size", L"100% is the standard size.",
           p.radial.scalePercent, 60, 200, 5, L" %");

  // --- position ---
  groupToggle("profiles.radial.posopt", L"Custom wheel position",
              L"Choose where the wheel appears in the game.", p.radial.overridePosition);
  if (groups.overridePosition) {
    static const std::vector<std::wstring> posModes{
      L"Center", L"Top center", L"Bottom center", L"Left edge", L"Right edge", L"Custom"
    };
    int posMode = p.radial.positionMode;
    if (ui.Dropdown(Id2("profiles.radial.pos", index),
                    row(L"Wheel position", L"Fine-tune this position below.", 190.0f),
                    &posMode, posModes)) {
      p.radial.positionMode = posMode;
      ctx.host.ConfigChanged(false);
    }
    number("profiles.radial.offx", L"Move sideways", L"Negative moves left, positive moves right.",
           p.radial.offsetX, -2000, 2000, 10, L" px");
    number("profiles.radial.offy", L"Move vertically", L"Negative moves up, positive moves down.",
           p.radial.offsetY, -2000, 2000, 10, L" px");
  }

  // --- starting wheel ---
  groupToggle("profiles.radial.startopt", L"Custom starting wheel",
              L"Choose which wheel opens first.", p.radial.overrideStartWheel);
  if (groups.overrideStartWheel) {
    std::vector<std::wstring> wheelNames;
    wheelNames.reserve(p.wheels.size());
    for (size_t w = 0; w < p.wheels.size(); ++w)
      wheelNames.push_back(p.wheels[w].name.empty() ? DefaultWheelName(w) : p.wheels[w].name);
    if (wheelNames.empty()) wheelNames.push_back(DefaultWheelName(0));
    int startWheel = std::clamp(p.radial.startWheel, 0, static_cast<int>(wheelNames.size()) - 1);
    if (ui.Dropdown(Id2("profiles.radial.start", index),
                    row(L"Starting wheel", L"Opens first each time you use this profile.", 190.0f),
                    &startWheel, wheelNames)) {
      p.radial.startWheel = startWheel;
      ctx.host.ConfigChanged(false);
    }
  }

  // --- wheel navigation ---
  groupToggle("profiles.radial.navopt", L"Custom wheel buttons",
              L"Use different buttons to switch between wheels.", p.radial.overrideNav, true);
  if (groups.overrideNav) {
    auto navRow = [&](bool next) {
      uint32_t& mask = next ? p.radial.nextWheelButtons : p.radial.prevWheelButtons;
      Rect control = row(next ? L"Next wheel" : L"Previous wheel",
                         L"Press any one of the listed buttons.", 304.0f);
      const std::wstring label = mask == 0 ? std::wstring(L"Unbound")
                                           : GamepadButtonDisplay(mask, namingStyle);
      ui.Text(control.CutLeft(146.0f), label, {FontRole::Small, theme::kTextDim});
      control.CutLeft(8.0f);
      Rect clearBtn = control.CutRight(60.0f);
      control.CutRight(6.0f);
      const bool capturing = ctx.host.capturingBind();
      if (ui.Button(Id2(next ? "profiles.radial.next" : "profiles.radial.prev", index), control,
                    capturing ? L"Waiting…" : L"Set", {.enabled = !capturing})) {
        // The capture outlives this frame, so it must re-find the profile by id: creating
        // or importing a profile in the meantime can move the vector.
        auto* host = &ctx.host;
        auto* manager = &ctx.profiles;
        const std::wstring profileId = p.id;
        ctx.host.BeginBindCapture([host, manager, profileId, next](bool captured, Hotkey key) {
          if (!captured) return;
          if (!key.isGamepad() || key.gamepadButtons == 0) {
            host->Toast(L"Wheel navigation needs controller buttons.", ToastKind::Warning);
            return;
          }
          Profile* target = manager->Find(profileId);
          if (!target) return;
          if (next) target->radial.nextWheelButtons = key.gamepadButtons;
          else target->radial.prevWheelButtons = key.gamepadButtons;
          host->ConfigChanged(true);
        });
      }
      if (ui.Button(Id2(next ? "profiles.radial.nextclear" : "profiles.radial.prevclear", index),
                    clearBtn, L"Clear", {.enabled = mask != 0})) {
        mask = 0;
        ctx.host.ConfigChanged(true);
      }
    };
    navRow(true);
    navRow(false);
  }

  // --- variant mode ---
  groupToggle("profiles.radial.varopt", L"Custom message order",
              L"Choose how to cycle through different versions of a message.", p.radial.overrideVariantMode);
  if (groups.overrideVariantMode) {
    static const std::vector<std::wstring> variantNames{VariantModeName(VariantMode::Random),
                                                        VariantModeName(VariantMode::ShuffleBag),
                                                        VariantModeName(VariantMode::OrderedCycle)};
    int variant = static_cast<int>(p.radial.variantMode);
    if (ui.Dropdown(Id2("profiles.radial.variant", index),
                    row(L"Message order", L"Individual messages can still use their own order.", 190.0f),
                    &variant, variantNames)) {
      p.radial.variantMode = static_cast<VariantMode>(variant);
      ctx.host.ConfigChanged(false);
    }
  }

  // Warn only: a questionable navigation set is still allowed to exist.
  if (navIssue != RadialControlIssue::None) {
    Rect warn{rowX, py, rowW, kPanelWarnH};
    ui.FillRound(warn, theme::kRadiusCard, theme::kWarningSoft);
    ui.StrokeRound(warn.inset(0.5f), theme::kRadiusCard, theme::kWarning);
    Rect warnInner = warn.inset(12.0f, 8.0f);
    ui.Text(warnInner.CutLeft(24.0f), icon::kWarning, {FontRole::IconSmall, theme::kWarning});
    ui.Text(warnInner, RadialControlIssueText(navIssue),
            {FontRole::Small, theme::kWarning, Align::Left, true, true});
    py += kPanelWarnH + 8.0f;
  }

  const bool anyOverride = p.radial.overrideTuning || p.radial.overrideScale ||
                           p.radial.overridePosition || p.radial.overrideStartWheel ||
                           p.radial.overrideNav || p.radial.overrideVariantMode;
  Rect footer{rowX, py, rowW, kPanelFooterH};
  if (ui.Button(Id2("profiles.radial.clear", index), footer.withW(210.0f), L"Use shared settings",
                {.variant = ButtonVariant::Ghost, .enabled = anyOverride,
                 .tooltip = L"Turn off custom controls without losing your choices"})) {
    auto& r = p.radial;
    r.overrideTuning = r.overrideScale = r.overridePosition = false;
    r.overrideStartWheel = r.overrideNav = r.overrideVariantMode = false;
    ctx.host.ConfigChanged(true);
    ctx.host.Toast(L"This profile now follows Settings.", ToastKind::Info);
  }
  return ui.Button(Id2("profiles.radial.reset", index), footer.CutRight(208), L"Reset custom controls",
                   {.variant = ButtonVariant::Ghost, .tooltip = L"Discard the custom controls saved for this profile"});
}
}  // namespace
void ProfilesPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const bool modal = modal_ != Modal::None;
  if (modal) ui.BeginInert();
  Rect area = body.inset(theme::kPagePadding);
  auto& config = ctx.config.config();
  Rect toolbar = area.CutTop(40);
  if (ui.Button(Hash("profiles.create"), toolbar.CutLeft(142), L"New profile",
                {.variant = ButtonVariant::Primary, .icon = icon::kAdd})) {
    nameBuffer_.clear(); error_.clear(); modal_ = Modal::Create; ui.ClearFocus();
  }
  toolbar.CutLeft(10);
  if (ui.Button(Hash("profiles.import"), toolbar.CutLeft(124), L"Import profile",
                {.tooltip = L"Add a profile from a JSON file without replacing your profiles"})) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import Bindly profile", ProfilesDir(), &path)) {
      path_ = std::move(path); error_.clear(); modal_ = Modal::Import; ui.ClearFocus();
    }
  }
  toolbar.CutLeft(10);
  if (ui.Button(Hash("profiles.pack.import"), toolbar.CutLeft(120), L"Import pack",
                {.tooltip = L"Open a shared wheel pack as a new profile"})) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import Bindly share pack", ProfilesDir(), &path)) {
      std::wstring error;
      const auto id = ctx.profiles.ImportPack(path, &error);
      if (id.empty()) ctx.host.Toast(error.empty() ? L"Pack import failed." : error, ToastKind::Error);
      else {
        ctx.chat.CancelCurrent(false);
        ctx.config.SetActiveProfile(id);
        ctx.host.ConfigChanged(true);
        favoritesOnly_ = false;
        radialEditId_.clear();
        ui.ScrollTo(kProfileScroll, config.profiles.size() * kProfileRowPitch);
        ctx.host.Toast(L"Share pack imported as a new profile.", ToastKind::Success);
      }
    }
  }
  toolbar.CutLeft(10);
  if (ui.Button(Hash("profiles.pack.export"), toolbar.CutLeft(120), L"Share pack",
                {.enabled = ctx.config.activeProfile() != nullptr,
                 .tooltip = L"Save the active profile's wheels as a shareable pack"})) {
    const auto* active = ctx.config.activeProfile();
    if (active) {
      std::wstring path;
      const std::wstring suggested = SanitizeFileName(active->name) + L".chatterpack.json";
      if (ctx.host.PickFile(true, L"Export Bindly share pack", suggested, &path)) {
        std::wstring error;
        if (ctx.profiles.ExportPack(active->id, path, &error))
          ctx.host.Toast(L"Share pack exported.", ToastKind::Success);
        else
          ctx.host.Toast(error.empty() ? L"Pack export failed." : error, ToastKind::Error);
      }
    }
  }
  if (ui.Button(Hash("profiles.community"), toolbar.CutRight(158), L"Community",
                {.variant = ButtonVariant::Outline, .icon = icon::kPeople,
                 .tooltip = L"Preview and install chat packs."}))
    ctx.host.BrowseCommunity(false);
  area.CutTop(16);
  Rect filters = area.CutTop(44);
  static const std::vector<std::wstring> views{L"All profiles", L"Favorites"};
  int view = favoritesOnly_ ? 1 : 0;
  if (ui.Segmented(Hash("profiles.filter"), filters.CutLeft(244).centeredV(40), &view, views)) {
    favoritesOnly_ = view == 1;
    radialEditId_.clear();
    ui.ScrollTo(kProfileScroll, 0);
  }
  filters.CutLeft(16);
  // A backup restore or subsequent edit must not reintroduce a different profile
  // with the same ID, or replace a newer Community installation.
  if (!deleted_.id.empty() && deletionRevision_ != ctx.config.revision()) {
    deleted_ = {};
    deletedPacks_.clear();
  }
  if (!deleted_.id.empty()) {
    if (ui.Button(Hash("profiles.undo"), filters.CutRight(134).centeredV(40), L"Undo delete",
                  {.variant = ButtonVariant::Outline, .icon = icon::kRestore})) {
      if (deletedFavorite_) config.favoriteProfileIds.insert(deleted_.id);
      for (auto id : deletedPacks_) config.communityProfiles.emplace(id, deleted_.id);
      if (deletedActive_) config.activeProfileId = deleted_.id;
      config.profiles.insert(config.profiles.begin() + deletedIndex_, std::move(deleted_));
      deleted_ = {};
      deletedPacks_.clear();
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Profile restored.", ToastKind::Success);
    } else {
      ui.Text(filters, L"Deleted " + deleted_.name, {FontRole::Body, theme::kTextDim});
    }
  } else {
    ui.Text(filters, L"Star a profile to show it first in the profile menu.",
            {FontRole::Body, theme::kTextDim, Align::Right, true, true});
  }
  area.CutTop(8);
  ui.HLine(area.x, area.right(), area.y);
  enum class Action { None, Activate, Duplicate, Rename, Delete, Export };
  Action action = Action::None;
  std::wstring selected;
  std::wstring toggleRadial;
  const auto& profiles = config.profiles;
  const auto& favorites = config.favoriteProfileIds;
  // At most one profile expands its override panel, so the content height is the plain
  // row stack plus that single panel. The panel is measured before the layout starts.
  Profile* expanded = radialEditId_.empty() ? nullptr : ctx.profiles.Find(radialEditId_);
  if (!expanded || (favoritesOnly_ && !favorites.contains(radialEditId_))) {
    radialEditId_.clear();
    expanded = nullptr;
  }
  if (expanded && ui.ConsumeKey(VK_ESCAPE)) {
    radialEditId_.clear();
    expanded = nullptr;
    ui.RequestRepaint();
  }
  const RadialControlIssue navIssue =
      expanded ? ProfileNavIssue(ctx.config.settings(), *expanded) : RadialControlIssue::None;
  const float panelH =
      expanded ? RadialPanelHeight(*expanded, navIssue != RadialControlIssue::None) : 0.0f;
  const size_t count = favoritesOnly_ ? favorites.size() : profiles.size();
  const float contentH = static_cast<float>(count) * kProfileRowPitch +
                         (expanded ? panelH + kPanelGap : 0.0f);
  if (!count && favoritesOnly_)
    ui.EmptyState(area, L"\uE734", L"No favorites yet", L"Open All profiles and select the star beside a profile.");
  const float scroll = ui.BeginScroll(kProfileScroll, area, contentH);
  float y = area.y - scroll;
  size_t visibleIndex = 0;
  float expandAt = 0;
  for (size_t i = 0; i < profiles.size(); ++i) {
    const auto& profile = profiles[i];
    const bool favorite = favorites.contains(profile.id);
    if (favoritesOnly_ && !favorite) continue;
    const bool active = profile.id == config.activeProfileId;
    const bool showRadial = expanded == &profile;
    Rect line{area.x, y, area.w - 16, kProfileRowPitch};
    y += kProfileRowPitch;
    ++visibleIndex;
    ui.HLine(line.x, line.right(), line.bottom() - .5f);
    if (ui.IconButton(Id2("profiles.star", i), line.CutLeft(42).centeredV(42), favorite ? L"\uE735" : L"\uE734",
                      {.variant = ButtonVariant::Ghost, .active = favorite,
                       .tooltip = favorite ? L"Remove from favorites" : L"Add to favorites"})) {
      if (favorite) config.favoriteProfileIds.erase(profile.id);
      else config.favoriteProfileIds.insert(profile.id);
      ctx.host.AppearanceChanged();
    }
    line.CutLeft(12);
    Rect buttons = line.CutRight(426).centeredV(40);
    Rect radialBtn = buttons.CutRight(138);
    line.CutRight(12);
    const auto slots = ProfileSlotCount(profile);
    const auto detail = std::to_wstring(profile.wheels.size()) + (profile.wheels.size() == 1 ? L" wheel" : L" wheels") +
                        L"   ·   " + std::to_wstring(slots) + (slots == 1 ? L" slot" : L" slots");
    ui.FieldRow(line, profile.name, detail, 0, false);
    Rect use = buttons.CutLeft(106);
    if (active) ui.Badge(use.inset(12, 7), L"Active", theme::kAccentSoft, theme::kAccentText);
    else if (ui.Button(Id2("profiles.activate", i), use, L"Use profile", {.variant = ButtonVariant::Outline})) {
      selected = profile.id;
      action = Action::Activate;
    }
    buttons.CutLeft(12);
    auto button = [&](const char* id, const wchar_t* glyph, const wchar_t* label, Action wanted, bool enabled = true) {
      if (ui.IconButton(Id2(id, i), buttons.CutLeft(40), glyph,
                        {.variant = ButtonVariant::Ghost, .enabled = enabled, .tooltip = label})) {
        selected = profile.id;
        action = wanted;
      }
    };
    button("profiles.rename", icon::kEdit, L"Rename", Action::Rename);
    button("profiles.copy", icon::kCopy, L"Duplicate and use this profile", Action::Duplicate);
    button("profiles.export", icon::kExport, L"Export this profile as JSON", Action::Export);
    button("profiles.delete", icon::kDelete, profiles.size() > 1 ? L"Delete profile" : L"Keep at least one profile",
           Action::Delete, profiles.size() > 1);
    const auto issue = ProfileNavIssue(ctx.config.settings(), profile);
    const bool invalid = issue != RadialControlIssue::None;
    if (ui.Button(Id2("profiles.radial.toggle", i), radialBtn, invalid ? L"Fix controls" : L"Wheel options",
                  {.variant = ButtonVariant::Ghost,
                   .active = showRadial,
                   .icon = invalid ? icon::kWarning : showRadial ? icon::kUp : icon::kDown,
                   .tooltip = invalid ? RadialControlIssueText(issue) : L"Change wheel controls for this profile only"})) {
      toggleRadial = profile.id;
      expandAt = (visibleIndex - 1) * kProfileRowPitch;
    }
    if (showRadial) {
      y += kPanelGap;
      if (DrawRadialPanel(ui, {area.x, y, area.w - 16, panelH}, ctx, *expanded, i, navIssue)) {
        modal_ = Modal::ResetControls;
        targetId_ = profile.id;
        nameBuffer_ = profile.name;
        error_.clear();
        ui.ClearFocus();
        ui.RequestRepaint();
      }
      y += panelH;
    }
  }
  ui.EndScroll();
  if (!toggleRadial.empty()) {
    radialEditId_ = radialEditId_ == toggleRadial ? std::wstring() : toggleRadial;
    if (!radialEditId_.empty()) ui.ScrollTo(kProfileScroll, expandAt);
    ui.ClearFocus();
    ctx.host.RequestRepaint();
  }
  // Mutations happen only after the iteration: imports, duplicates and removals can
  // relocate the profile vector and invalidate every reference into it.
  if (action == Action::Activate) {
    ctx.chat.CancelCurrent(false);
    if (ctx.config.SetActiveProfile(selected)) ctx.host.ConfigChanged(true);
  } else if (action == Action::Duplicate) {
    const auto id = ctx.profiles.Duplicate(selected);
    if (id.empty()) ctx.host.Toast(L"Could not duplicate this profile.", ToastKind::Error);
    else {
      favoritesOnly_ = false;
      radialEditId_.clear();
      ui.ScrollTo(kProfileScroll, profiles.size() * kProfileRowPitch);
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Your copy is now active.", ToastKind::Success);
    }
  } else if (action != Action::None) {
    if (const auto* profile = ctx.profiles.Find(selected)) {
      targetId_ = selected;
      nameBuffer_ = profile->name;
      error_.clear();
      if (action == Action::Rename) modal_ = Modal::Rename;
      if (action == Action::Delete) modal_ = Modal::Delete;
      if (action == Action::Export) {
        std::wstring path;
        if (ctx.host.PickFile(true, L"Export Bindly profile", SanitizeFileName(profile->name) + L".json", &path)) {
          path_ = std::move(path); modal_ = Modal::Export;
        }
      }
      ui.ClearFocus();
    }
  }
  if (modal) ui.EndInert();
  if (!modal) return;
  if (ui.ConsumeKey(VK_ESCAPE)) {
    modal_ = Modal::None;
    ui.ClearFocus();
    ui.RequestRepaint();
    return;
  }
  Rect inner = ui.Modal(body, 520, 336);
  const bool naming = modal_ == Modal::Create || modal_ == Modal::Rename;
  const wchar_t* title = modal_ == Modal::Create ? L"Create profile" : modal_ == Modal::Rename ? L"Rename profile" :
                         modal_ == Modal::Delete ? L"Delete profile?" : modal_ == Modal::ResetControls ? L"Reset custom controls?" :
                         modal_ == Modal::Import ? L"Import profile?" : L"Export profile?";
  ui.Text(inner.CutTop(36), title, {FontRole::Title});
  inner.CutTop(12);
  if (naming) {
    ui.Text(inner.CutTop(32), L"Give this profile a name you can recognize.", {FontRole::Body, theme::kTextDim});
    ui.TextBox(Hash("profiles.name"), inner.CutTop(38), &nameBuffer_, {.placeholder = L"Profile name", .maxLength = 80, .selectAllOnFocus = true});
    ui.Text(inner.CutTop(56), modal_ == Modal::Create ? L"Your new profile starts with two wheels and becomes active. Your other profiles stay as they are." : L"Renaming keeps all your wheels and messages.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  } else {
    const std::wstring description = modal_ == Modal::Delete
        ? L"Delete \"" + nameBuffer_ + L"\" and all its wheels and messages? You can undo this before your next change."
        : modal_ == Modal::ResetControls ? L"Discard all custom wheel controls for \"" + nameBuffer_ + L"\" and use shared settings? Your wheels and messages won't change."
        : modal_ == Modal::Import ? L"Bindly will add a new profile and make it active. Your existing profiles won't change."
        : L"Save \"" + nameBuffer_ + L"\" as a JSON file? If the file already exists, this will replace it.";
    ui.Text(inner.CutTop(82), description, {FontRole::Body, theme::kTextDim, Align::Left, true, true});
    if (modal_ == Modal::Import || modal_ == Modal::Export)
      ui.Text(inner.CutTop(44), path_, {FontRole::MonoSmall, theme::kTextDim, Align::Left, true, true});
  }
  Rect buttons = inner.CutBottom(40);
  ui.Text(inner, error_, {FontRole::Small, theme::kDanger, Align::Left, true, true});
  if (ui.Button(Hash("profiles.modal.cancel"), buttons.CutLeft(112), L"Cancel")) { modal_ = Modal::None; ui.ClearFocus(); }
  const wchar_t* confirm = modal_ == Modal::Delete ? L"Delete profile" : modal_ == Modal::ResetControls ? L"Reset controls" :
                           modal_ == Modal::Import ? L"Import" : modal_ == Modal::Export ? L"Export" : L"Save";
  const bool destructive = modal_ == Modal::Delete || modal_ == Modal::ResetControls;
  if (ui.Button(Hash("profiles.modal.confirm"), buttons.CutRight(146), confirm,
                {.variant = destructive ? ButtonVariant::Danger : ButtonVariant::Primary, .enabled = modal_ != Modal::None})) {
    bool success = false;
    bool rebind = false;
    bool changed = true;
    error_.clear();
    if (naming) {
      const auto name = Trim(nameBuffer_);
      if (name.empty()) error_ = L"Enter a profile name.";
      else if (ctx.profiles.NameTaken(name, modal_ == Modal::Rename ? targetId_ : L"")) error_ = L"A profile already uses that name.";
      else if (modal_ == Modal::Create) {
        const auto id = ctx.profiles.Create(name, true);
        success = !id.empty();
        if (success) { ctx.config.SetActiveProfile(id); rebind = true; }
      } else success = ctx.profiles.Rename(targetId_, name);
    } else if (modal_ == Modal::ResetControls) {
      if (auto* target = ctx.profiles.Find(targetId_)) {
        target->radial = {};
        success = rebind = true;
      }
    } else if (modal_ == Modal::Delete) {
      Profile* target = ctx.profiles.Find(targetId_);
      if (target && profiles.size() > 1) {
        ctx.chat.CancelCurrent(false);
        deletedIndex_ = static_cast<size_t>(target - profiles.data());
        deletedFavorite_ = favorites.contains(targetId_);
        deletedActive_ = config.activeProfileId == targetId_;
        deletedPacks_.clear();
        for (const auto& [id, profileId] : config.communityProfiles)
          if (profileId == targetId_) deletedPacks_.push_back(id);
        // Keep the wheel data for undo, leaving the identity for Remove to clean up.
        deleted_ = {};
        deleted_.id = targetId_;
        std::swap(*target, deleted_);
        success = ctx.profiles.Remove(targetId_);
        if (!success) {
          std::swap(*target, deleted_);
          deleted_ = {};
        }
        rebind = true;
      }
    } else if (modal_ == Modal::Import) {
      const auto id = ctx.profiles.Import(path_, &error_);
      success = !id.empty();
      if (success) { ctx.config.SetActiveProfile(id); rebind = true; }
    } else if (modal_ == Modal::Export) {
      success = ctx.profiles.Export(targetId_, path_, &error_); changed = false;
    }
    if (success) {
      if (changed) ctx.host.ConfigChanged(rebind);
      if (modal_ == Modal::Delete) {
        deletionRevision_ = ctx.config.revision();
        if (radialEditId_ == targetId_) radialEditId_.clear();
      } else {
        if (modal_ == Modal::Create || modal_ == Modal::Import) {
          favoritesOnly_ = false;
          radialEditId_.clear();
          ui.ScrollTo(kProfileScroll, profiles.size() * kProfileRowPitch);
        }
        ctx.host.Toast(modal_ == Modal::Export ? L"Profile exported." : L"Profile saved.", ToastKind::Success);
      }
      modal_ = Modal::None; ui.ClearFocus();
    } else if (error_.empty()) error_ = L"The operation could not be completed. The profile may no longer exist.";
  }
}
}  // namespace chatter::ui
