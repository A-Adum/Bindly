#include "ui/Pages.h"

#include <algorithm>
#include "core/PathUtil.h"
#include "core/StringUtil.h"

namespace chatter::ui {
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
  area.CutTop(18);
  enum class Action { None, Activate, Duplicate, Rename, Delete, Export };
  Action action = Action::None;
  std::wstring selected;
  const auto& profiles = ctx.config.config().profiles;
  const float scroll = ui.BeginScroll(Hash("profiles.list"), area, static_cast<float>(profiles.size()) * 130);
  for (size_t i = 0; i < profiles.size(); ++i) {
    const auto& profile = profiles[i];
    const bool active = profile.id == ctx.config.config().activeProfileId;
    Rect card{area.x, area.y - scroll + static_cast<float>(i) * 130, area.w - 10, 118};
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
  }
  ui.EndScroll();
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
