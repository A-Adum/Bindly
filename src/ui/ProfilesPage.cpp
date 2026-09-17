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

// Profile row metrics. The rows keep their original 118 + 12 pitch; an expanded override
// panel is inserted between two rows, so the scroll content height has to account for it.
constexpr float kProfileCardH = 118.0f;
constexpr float kProfileRowGap = 12.0f;
constexpr float kProfileRowPitch = kProfileCardH + kProfileRowGap;
constexpr float kPanelGap = 8.0f;

constexpr float kPanelPad = 14.0f;
constexpr float kPanelRowH = 64.0f;
constexpr float kPanelRowPitch = kPanelRowH + 8.0f;
constexpr float kPanelNoteH = 38.0f;
constexpr float kPanelWarnH = 52.0f;
constexpr float kPanelFooterH = 36.0f;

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
void DrawRadialPanel(Context& ui, const Rect& panel, PageContext& ctx, Profile& p, size_t index,
                     RadialControlIssue navIssue) {
  ui.FillRound(panel, theme::kRadiusCard, theme::kSurface);
  ui.StrokeRound(panel.inset(0.5f), theme::kRadiusCard, theme::kBorder);

  const int namingStyle = ctx.config.settings().controllerNamingStyle;
  const float rowX = panel.x + kPanelPad;
  const float rowW = panel.w - kPanelPad * 2;
  float py = panel.y + kPanelPad;

  ui.Text({rowX, py, rowW, kPanelNoteH},
          L"These overrides apply to this profile only. Anything left off follows the global "
          L"radial settings.",
          {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  py += kPanelNoteH;

  auto row = [&](const wchar_t* title, const wchar_t* description, float controlWidth) {
    Rect control = ui.SettingRow({rowX, py, rowW, kPanelRowH}, title, description, controlWidth);
    py += kPanelRowPitch;
    return control.centeredV(32.0f);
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
  groupToggle("profiles.radial.tuning", L"Override selection tuning",
              L"Deadzones, hysteresis and which stick steers the wheel.", p.radial.overrideTuning);
  if (p.radial.overrideTuning) {
    tuned("profiles.radial.enter", L"Enter deadzone", L"Stick magnitude that arms a selection.",
          p.radial.tuning.enterDeadzone, 1000, 30000, 500, L"");
    tuned("profiles.radial.exit", L"Exit deadzone", L"Magnitude below which the selection releases.",
          p.radial.tuning.exitDeadzone, 500, 29750, 500, L"");
    tuned("profiles.radial.hyst", L"Sector hysteresis",
          L"Extra travel past a boundary before the highlight moves.", p.radial.tuning.hysteresisDeg,
          0, 20, 1, L" °");
    tuned("profiles.radial.snap", L"Centre snap assist",
          L"Angle around a sector centre that overrides hysteresis.", p.radial.tuning.snapDeg,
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
  groupToggle("profiles.radial.scaleopt", L"Override size",
              L"Use a different wheel size for this profile.", p.radial.overrideScale);
  if (p.radial.overrideScale)
    number("profiles.radial.scale", L"Radial menu scale", L"Overall size of the radial selector.",
           p.radial.scalePercent, 60, 200, 5, L" %");

  // --- position ---
  groupToggle("profiles.radial.posopt", L"Override position",
              L"Anchor and offset the wheel differently for this profile.", p.radial.overridePosition);
  if (p.radial.overridePosition) {
    static const std::vector<std::wstring> posModes{
      L"Centered on Game Window",
      L"Top-Center (Above playfield)",
      L"Bottom-Center (Above boost gauge)",
      L"Left Screen Edge",
      L"Right Screen Edge",
      L"Custom X / Y Offsets"
    };
    int posMode = p.radial.positionMode;
    if (ui.Dropdown(Id2("profiles.radial.pos", index),
                    row(L"Screen position anchor", L"Where the wheel anchors inside the game window.", 190.0f),
                    &posMode, posModes)) {
      p.radial.positionMode = posMode;
      ctx.host.ConfigChanged(false);
    }
    number("profiles.radial.offx", L"Horizontal offset (X)", L"Negative moves left, positive moves right.",
           p.radial.offsetX, -1500, 1500, 10, L" px");
    number("profiles.radial.offy", L"Vertical offset (Y)", L"Negative moves up, positive moves down.",
           p.radial.offsetY, -1500, 1500, 10, L" px");
  }

  // --- starting wheel ---
  groupToggle("profiles.radial.startopt", L"Override starting wheel",
              L"Open the radial on a specific wheel of this profile.", p.radial.overrideStartWheel);
  if (p.radial.overrideStartWheel) {
    std::vector<std::wstring> wheelNames;
    wheelNames.reserve(p.wheels.size());
    for (size_t w = 0; w < p.wheels.size(); ++w)
      wheelNames.push_back(p.wheels[w].name.empty() ? DefaultWheelName(w) : p.wheels[w].name);
    if (wheelNames.empty()) wheelNames.push_back(DefaultWheelName(0));
    int startWheel = std::clamp(p.radial.startWheel, 0, static_cast<int>(wheelNames.size()) - 1);
    if (ui.Dropdown(Id2("profiles.radial.start", index),
                    row(L"Starting wheel", L"The wheel shown the moment the radial opens.", 190.0f),
                    &startWheel, wheelNames)) {
      p.radial.startWheel = startWheel;
      ctx.host.ConfigChanged(false);
    }
  }

  // --- wheel navigation ---
  groupToggle("profiles.radial.navopt", L"Override wheel navigation",
              L"Use different buttons to flip between this profile's wheels.", p.radial.overrideNav, true);
  if (p.radial.overrideNav) {
    auto navRow = [&](bool next) {
      uint32_t& mask = next ? p.radial.nextWheelButtons : p.radial.prevWheelButtons;
      Rect control = row(next ? L"Next wheel buttons" : L"Previous wheel buttons",
                         next ? L"Any one of these flips to the next wheel."
                              : L"Any one of these flips to the previous wheel.",
                         268.0f);
      const std::wstring label = mask == 0 ? std::wstring(L"Unbound")
                                           : GamepadButtonDisplay(mask, namingStyle);
      ui.Text(control.CutLeft(132.0f), label, {FontRole::Small, theme::kTextDim});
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
  groupToggle("profiles.radial.varopt", L"Override variant mode",
              L"How this profile's slots pick between message variants.", p.radial.overrideVariantMode);
  if (p.radial.overrideVariantMode) {
    static const std::vector<std::wstring> variantNames{VariantModeName(VariantMode::Random),
                                                        VariantModeName(VariantMode::ShuffleBag),
                                                        VariantModeName(VariantMode::OrderedCycle)};
    int variant = static_cast<int>(p.radial.variantMode);
    if (ui.Dropdown(Id2("profiles.radial.variant", index),
                    row(L"Variant selection", L"Slots that pin their own mode still win.", 190.0f),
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
  if (ui.Button(Id2("profiles.radial.clear", index), footer.withW(180.0f), L"Clear all overrides",
                {.variant = ButtonVariant::Ghost, .enabled = anyOverride})) {
    p.radial = ProfileRadialOverrides{};
    ctx.host.ConfigChanged(true);
    ctx.host.Toast(L"Radial overrides cleared.", ToastKind::Info);
  }
}
}  // namespace
void ProfilesPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const bool modal = modal_ != Modal::None;
  if (modal) ui.BeginInert();
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32), L"Profiles", {FontRole::Title});
  ui.Text(area.CutTop(30), L"Separate your messages and binds for every way you play.", {FontRole::Body, theme::kTextDim});
  area.CutTop(12);
  Rect toolbar = area.CutTop(36);
  if (ui.Button(Hash("profiles.create"), toolbar.CutLeft(148), L"Create profile", {.variant = ButtonVariant::Primary})) {
    nameBuffer_.clear(); error_.clear(); modal_ = Modal::Create; ui.ClearFocus();
  }
  toolbar.CutLeft(10);
  if (ui.Button(Hash("profiles.import"), toolbar.CutLeft(148), L"Import JSON")) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import Chatter profile", ProfilesDir(), &path)) {
      path_ = std::move(path); error_.clear(); modal_ = Modal::Import; ui.ClearFocus();
    }
  }
  toolbar.CutLeft(10);
  if (ui.Button(Hash("profiles.pack.import"), toolbar.CutLeft(148), L"Import Pack")) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import Chatter share pack", ProfilesDir(), &path)) {
      std::wstring error;
      const auto id = ctx.profiles.ImportPack(path, &error);
      if (id.empty()) ctx.host.Toast(error.empty() ? L"Pack import failed." : error, ToastKind::Error);
      else {
        ctx.chat.CancelCurrent(false);
        ctx.config.SetActiveProfile(id);
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Share pack imported as a new profile.", ToastKind::Success);
      }
    }
  }
  toolbar.CutLeft(10);
  if (ui.Button(Hash("profiles.pack.export"), toolbar.CutLeft(148), L"Share Pack")) {
    const auto* active = ctx.config.activeProfile();
    if (active) {
      std::wstring path;
      const std::wstring suggested = SanitizeFileName(active->name) + L".chatterpack.json";
      if (ctx.host.PickFile(true, L"Export Chatter share pack", suggested, &path)) {
        std::wstring error;
        if (ctx.profiles.ExportPack(active->id, path, &error))
          ctx.host.Toast(L"Share pack exported.", ToastKind::Success);
        else
          ctx.host.Toast(error.empty() ? L"Pack export failed." : error, ToastKind::Error);
      }
    }
  }
  area.CutTop(18);
  enum class Action { None, Activate, Duplicate, Rename, Delete, Export };
  Action action = Action::None;
  std::wstring selected;
  std::wstring toggleRadial;
  const auto& profiles = ctx.config.config().profiles;
  // At most one profile expands its override panel, so the content height is the plain
  // row stack plus that single panel. The panel is measured before the layout starts.
  Profile* expanded = radialEditId_.empty() ? nullptr : ctx.profiles.Find(radialEditId_);
  if (!expanded) radialEditId_.clear();
  const RadialControlIssue navIssue =
      expanded ? ProfileNavIssue(ctx.config.settings(), *expanded) : RadialControlIssue::None;
  const float panelH =
      expanded ? RadialPanelHeight(*expanded, navIssue != RadialControlIssue::None) : 0.0f;
  const float contentH = static_cast<float>(profiles.size()) * kProfileRowPitch +
                         (expanded ? panelH + kPanelGap : 0.0f);
  const float scroll = ui.BeginScroll(Hash("profiles.list"), area, contentH);
  float y = area.y - scroll;
  for (size_t i = 0; i < profiles.size(); ++i) {
    const auto& profile = profiles[i];
    const bool active = profile.id == ctx.config.config().activeProfileId;
    const bool showRadial = expanded != nullptr && expanded->id == profile.id;
    Rect card{area.x, y, area.w - 10, kProfileCardH};
    y += kProfileCardH;
    ui.Card(Id2("profiles.card", i), card, false, active);
    Rect inner = card.inset(14);
    Rect title = inner.CutTop(30);
    if (active) {
      Rect badge = title.CutRight(68);
      ui.Badge(badge.centeredV(23), L"ACTIVE", theme::kSuccessSoft, theme::kSuccess);
    }
    ui.Text(title, profile.name + L"  ·  " + std::to_wstring(ProfileSlotCount(profile)) + L" slots  ·  " +
                   std::to_wstring(profile.wheels.size()) + L" wheels", {FontRole::Heading});
    inner.CutTop(17);
    Rect buttons = inner.CutTop(32);
    Rect radialBtn = buttons.CutRight(104);
    buttons.CutRight(10);
    const float width = std::min(105.0f, (buttons.w - 32) / 5);
    auto button = [&](const char* id, const wchar_t* text, Action wanted, ButtonOpts opts = {}) {
      if (ui.Button(Id2(id, i), buttons.CutLeft(width), text, opts)) { selected = profile.id; action = wanted; }
      buttons.CutLeft(8);
    };
    button("profiles.activate", active ? L"Selected" : L"Use profile", Action::Activate, {.enabled = !active});
    button("profiles.rename", L"Rename", Action::Rename);
    button("profiles.copy", L"Duplicate", Action::Duplicate);
    button("profiles.export", L"Export", Action::Export);
    button("profiles.delete", L"Delete", Action::Delete, {.variant = ButtonVariant::Danger, .enabled = profiles.size() > 1});
    if (ui.Button(Id2("profiles.radial.toggle", i), radialBtn, L"Radial",
                  {.variant = ButtonVariant::Ghost,
                   .active = showRadial,
                   .icon = showRadial ? icon::kUp : icon::kDown,
                   .tooltip = L"Per-profile radial overrides"})) {
      toggleRadial = profile.id;
    }
    if (showRadial) {
      y += kPanelGap;
      DrawRadialPanel(ui, {area.x + 18, y, area.w - 46, panelH}, ctx, *expanded, i, navIssue);
      y += panelH;
    }
    y += kProfileRowGap;
  }
  ui.EndScroll();
  if (!toggleRadial.empty()) {
    radialEditId_ = radialEditId_ == toggleRadial ? std::wstring() : toggleRadial;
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
    else { ctx.host.ConfigChanged(false); ctx.host.Toast(L"Profile duplicated.", ToastKind::Success); }
  } else if (action != Action::None) {
    if (const auto* profile = ctx.profiles.Find(selected)) {
      targetId_ = selected;
      nameBuffer_ = profile->name;
      error_.clear();
      if (action == Action::Rename) modal_ = Modal::Rename;
      if (action == Action::Delete) modal_ = Modal::Delete;
      if (action == Action::Export) {
        std::wstring path;
        if (ctx.host.PickFile(true, L"Export Chatter profile", SanitizeFileName(profile->name) + L".json", &path)) {
          path_ = std::move(path); modal_ = Modal::Export;
        }
      }
      ui.ClearFocus();
    }
  }
  if (modal) ui.EndInert();
  if (!modal) return;
  ui.DimBackground();
  const float width = std::min(520.0f, body.w - 40);
  Rect dialog{body.cx() - width / 2, body.cy() - 180, width, 360};
  ui.Card(Hash("profiles.modal"), dialog, false);
  Rect inner = dialog.inset(24);
  const bool naming = modal_ == Modal::Create || modal_ == Modal::Rename;
  const wchar_t* title = modal_ == Modal::Create ? L"Create profile" : modal_ == Modal::Rename ? L"Rename profile" :
                         modal_ == Modal::Delete ? L"Delete profile?" : modal_ == Modal::Import ? L"Import profile?" : L"Export profile?";
  ui.Text(inner.CutTop(36), title, {FontRole::Heading});
  inner.CutTop(12);
  if (naming) {
    ui.Text(inner.CutTop(32), L"Choose a unique, descriptive name.", {FontRole::Body, theme::kTextDim});
    ui.TextBox(Hash("profiles.name"), inner.CutTop(38), &nameBuffer_, {.placeholder = L"Profile name", .maxLength = 80, .selectAllOnFocus = true});
    ui.Text(inner.CutTop(56), modal_ == Modal::Create ? L"The new profile starts with two named wheels of 8 messages and becomes active. You can add wheels and slots at any time." : L"Messages, variants and wheels are preserved.",
            {FontRole::Small, theme::kTextDim, Align::Left, true, true});
  } else {
    const std::wstring description = modal_ == Modal::Delete
        ? L"“" + nameBuffer_ + L"” and all its slots will be permanently removed. The last profile cannot be deleted."
        : modal_ == Modal::Import ? L"Import as a new profile with a fresh identity. Existing profiles are not replaced. The imported profile will become active."
        : L"Export “" + nameBuffer_ + L"” as UTF-8 JSON. If the destination exists, its contents will be replaced.";
    ui.Text(inner.CutTop(82), description, {FontRole::Body, theme::kTextDim, Align::Left, true, true});
    if (modal_ == Modal::Import || modal_ == Modal::Export)
      ui.Text(inner.CutTop(44), path_, {FontRole::MonoSmall, theme::kTextDim, Align::Left, true, true});
  }
  Rect buttons = inner.CutBottom(36);
  ui.Text(inner, error_, {FontRole::Small, theme::kDanger, Align::Left, true, true});
  if (ui.Button(Hash("profiles.modal.cancel"), buttons.CutLeft(112), L"Cancel")) { modal_ = Modal::None; ui.ClearFocus(); }
  const wchar_t* confirm = modal_ == Modal::Delete ? L"Delete profile" : modal_ == Modal::Import ? L"Import" : modal_ == Modal::Export ? L"Export" : L"Save";
  if (ui.Button(Hash("profiles.modal.confirm"), buttons.CutRight(136), confirm,
                {.variant = modal_ == Modal::Delete ? ButtonVariant::Danger : ButtonVariant::Primary, .enabled = modal_ != Modal::None})) {
    bool success = false;
    bool rebind = false;
    bool changed = true;
    error_.clear();
    if (naming) {
      const auto name = Trim(nameBuffer_);
      if (name.empty()) error_ = L"Enter a name that is not empty.";
      else if (ctx.profiles.NameTaken(name, modal_ == Modal::Rename ? targetId_ : L"")) error_ = L"A profile already uses that name.";
      else if (modal_ == Modal::Create) {
        const auto id = ctx.profiles.Create(name, true);
        success = !id.empty();
        if (success) { ctx.config.SetActiveProfile(id); rebind = true; }
      } else success = ctx.profiles.Rename(targetId_, name);
    } else if (modal_ == Modal::Delete) {
      ctx.chat.CancelCurrent(false);
      success = ctx.profiles.Remove(targetId_); rebind = true;
    } else if (modal_ == Modal::Import) {
      const auto id = ctx.profiles.Import(path_, &error_);
      success = !id.empty();
      if (success) { ctx.config.SetActiveProfile(id); rebind = true; }
    } else if (modal_ == Modal::Export) {
      success = ctx.profiles.Export(targetId_, path_, &error_); changed = false;
    }
    if (success) {
      if (changed) ctx.host.ConfigChanged(rebind);
      ctx.host.Toast(modal_ == Modal::Export ? L"Profile exported." : L"Profile saved.", ToastKind::Success);
      modal_ = Modal::None; ui.ClearFocus();
    } else if (error_.empty()) error_ = L"The operation could not be completed. The profile may no longer exist.";
  }
}
}  // namespace chatter::ui
