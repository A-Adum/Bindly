#include "ui/CommunityPage.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "core/PathUtil.h"
#include "core/StringUtil.h"

namespace chatter::ui {
namespace {
using BV = ButtonVariant;
using FR = FontRole;
constexpr Id kList = Hash("market.list");
constexpr Id kInstalled = Hash("market.installed");
constexpr float kRow = 66;

// Stable IDs keep favorites independent of translations, display order and community IDs.
struct Official { int64_t id; const wchar_t* slug; const wchar_t* title; };
constexpr Official kOfficial[] = {
  {-1, L"Callouts", L"Callouts"}, {-2, L"GoodVibes", L"Good Vibes"}, {-3, L"RankedTherapy", L"Ranked Therapy"},
  {-4, L"Kickoffs", L"Kickoffs"}, {-5, L"BackPost", L"Back Post"}, {-6, L"PassingPlays", L"Passing Plays"},
  {-7, L"BoostCheck", L"Boost Check"}, {-8, L"Doubles", L"Doubles"}, {-9, L"Threes", L"Threes"},
  {-10, L"Whiffs", L"Whiffs"}, {-11, L"PostMagnet", L"Post Magnet"}, {-12, L"OwnGoals", L"Own Goals"},
  {-13, L"BadPing", L"Bad Ping"}, {-14, L"CarTrouble", L"Car Trouble"}, {-15, L"ReplayReview", L"Replay Review"},
  {-16, L"RuleOne", L"Rule One"}, {-17, L"Respect", L"Respect"}, {-18, L"Keeper", L"Keeper"},
  {-19, L"Freestyle", L"Freestyle"}, {-20, L"Overtime", L"Overtime"}, {-21, L"Rematch", L"Rematch"},
  {-22, L"OneVOne", L"One v One"}, {-23, L"FirstNames", L"First Names"}, {-24, L"Hoops", L"Hoops"},
  {-25, L"Rumble", L"Rumble"}, {-26, L"Dropshot", L"Dropshot"}, {-27, L"SnowDay", L"Snow Day"}
};
const std::vector<std::wstring> kStyles{L"Xbox", L"PlayStation"};

void Gap(Rect& bar) { bar.CutRight(8); }
void Note(Context& ui, Rect area, std::wstring_view message, D2D1_COLOR_F color = theme::kTextDim) {
  ui.Text(area, message, {FR::Body, color, Align::Left, true, true});
}
void ItemLabel(Context& ui, Rect row, bool skin, std::wstring_view title, std::wstring_view subtitle) {
  const auto color = skin ? theme::kParty : theme::kTeam;
  Rect glyph = row.CutLeft(36).centeredV(36);
  ui.FillRound(glyph, 9, WithAlpha(color, .12f));
  ui.Icon(glyph, skin ? icon::kGame : icon::kChat, color);
  row.CutLeft(12);
  row = row.centeredV(42);
  ui.Text(row.CutTop(23), title, {FR::Heading});
  ui.Text(row, subtitle, {FR::Small, theme::kTextDim});
}
bool FavoriteButton(Context& ui, Rect r, int64_t id, bool saved) {
  return ui.IconButton(Id2("market.favorite", id), r, saved ? L"\uE735" : L"\uE734",
      {.variant = BV::Ghost, .active = saved, .tooltip = saved ? L"Remove from favorites" : L"Add to favorites"});
}
}  // namespace

// One operation at a time. Workers own their input and never touch a live profile,
// Direct2D device or window. The shell polls only while this page is visible.
template<class Work> void CommunityPage::Start(Job job, Work work) {
  job_ = job;
  error_.clear();
  worker_ = std::async(std::launch::async, std::move(work));
}

void CommunityPage::Go(Context& ui, Screen screen) {
  screen_ = screen;
  error_.clear();
  replace_ = consent_ = false;
  removeId_ = 0;
  ui.ClearFocus();
  ui.RequestRepaint();
  if (screen == Screen::Library) {
    preview_.Reset();
    pack_ = {};
    image_ = {};
    upload_.clear();
    code_.clear();
    reason_.clear();
  }
}

void CommunityPage::Leave() {
  // Do not activate a stale profile or replace an image on an unrelated later visit.
  discardDownload_ = busy() && (job_ == Job::Install || job_ == Job::Preview);
  replace_ = false;
  removeId_ = 0;
}
void CommunityPage::Browse(bool skins) {
  if (busy() && !discardDownload_ && job_ != Job::Catalog) return;
  kind_ = skins ? 2 : 1;
  tab_ = 0;
  query_.clear();
  dirty_ = true;
  removeId_ = 0;
  screen_ = Screen::Library;
  error_.clear();
}

void CommunityPage::Refresh() {
  initialized_ = true;
  Start(Job::Catalog, [] {
    Result result;
    result.response = net::FetchMarket();
    for (const auto& pack : kOfficial)
      result.response.items.push_back({pack.id, false, pack.title, 0});
    return result;
  });
}

void CommunityPage::Fetch(const Item& item, bool preview, PageContext& ctx) {
  selected_ = item;
  if (item.skin) targetRevision_ = ctx.host.controllerTextures().Get(style_).revision;
  Start(preview ? Job::Preview : Job::Install, [id = item.id, skin = item.skin, preview] {
    Result result;
    auto& r = result.response;
    if (id > 0) r = net::FetchItem(id, skin, preview);
    else for (const auto& pack : kOfficial) if (pack.id == id) { r = net::FetchOfficial(pack.slug); break; }
    if (r.error.empty()) {
      if (!skin) ProfileManager::PreviewPack(r.bytes, result.pack, r.error);
      else if (preview && !ControllerTextures::Preview(r.bytes, result.image))
        r.error = L"The download is not a supported controller skin.";
    }
    return result;
  });
}

void CommunityPage::Poll(Context& ui, PageContext& ctx) {
  if (!busy() || worker_.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return;
  Result result;
  try { result = worker_.get(); }
  catch (const std::exception&) { error_ = L"Couldn't finish this operation. Please try again."; return; }
  if (std::exchange(discardDownload_, false)) return;
  auto& r = result.response;
  if (job_ == Job::Catalog) {
    catalog_ = std::move(r.items);
    catalogError_ = std::move(r.error);
    dirty_ = true;
    return;
  }
  if (job_ == Job::Publish && !r.error.empty()) upload_ = std::move(r.bytes);
  if (r.expired && job_ == Job::Publish) {
    cookie_.clear(); codeSent_ = false; Go(ui, Screen::SignIn);
  }
  if (!r.error.empty()) { error_ = std::move(r.error); return; }
  switch (job_) {
    case Job::Preview:
      Go(ui, Screen::Detail);
      preview_.Reset();
      pack_ = std::move(result.pack);
      image_ = std::move(result.image);
      break;
    case Job::Install: {
      if (selected_.skin) {
        auto& textures = ctx.host.controllerTextures();
        if (textures.busy() || textures.Get(style_).revision != targetRevision_) {
          error_ = L"The controller image changed. Check the current skin before installing.";
          replace_ = false;
          return;
        }
        textures.ImportBytes(style_, std::move(r.bytes), selected_.id);
      } else {
        auto& installed = ctx.config.config().communityProfiles;
        if (installed.contains(selected_.id)) { error_ = L"This pack is already installed."; return; }
        auto profile = ctx.profiles.InstallPack(std::move(result.pack));
        if (profile.empty()) { error_ = L"Could not install this pack."; return; }
        installed.emplace(selected_.id, std::move(profile));
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"Installed as a new active profile. Try it in Test mode.", ToastKind::Success);
      }
      if (selected_.id > 0) {
        for (auto& item : catalog_) if (item.id == selected_.id) { ++item.downloads; break; }
        dirty_ = true;
      }
      Go(ui, Screen::Library);
      break;
    }
    case Job::Request: codeSent_ = true; code_.clear(); ui.SetFocus(Hash("market.code"), true); break;
    case Job::Verify:
      cookie_ = std::move(r.cookie);
      code_.clear(); codeSent_ = false;
      Go(ui, Screen::Publish);
      break;
    case Job::Logout: ctx.host.Toast(L"Signed out of Community."); break;
    case Job::ReadSkin:
      preview_.Reset();
      image_ = std::move(result.image);
      upload_ = std::move(r.bytes);
      consent_ = false;
      break;
    case Job::Publish:
      Go(ui, Screen::Library);
      ctx.host.Toast(L"Submission #" + std::to_wstring(r.id) + L" is awaiting moderator review.", ToastKind::Success);
      break;
    case Job::Report:
      Go(ui, Screen::Library);
      ctx.host.Toast(L"Report sent to the moderators.", ToastKind::Success);
      break;
    case Job::Catalog: break;
  }
}

void CommunityPage::Filter(const Config& config) {
  matches_.clear();
  const auto term = ToLower(Trim(query_));
  for (size_t i = 0; i < catalog_.size(); ++i) {
    const auto& item = catalog_[i];
    if ((tab_ == 1 && !config.communityFavorites.contains(item.id)) ||
        (kind_ == 1 && item.skin) || (kind_ == 2 && !item.skin) ||
        (kind_ == 3 && item.id < 0) || (kind_ == 4 && item.id > 0)) continue;
    if (!term.empty() && ToLower(item.title).find(term) == std::wstring::npos &&
        !(item.id > 0 && (term == std::to_wstring(item.id) || term == L"#" + std::to_wstring(item.id)))) continue;
    matches_.push_back(i);
  }
  std::sort(matches_.begin(), matches_.end(), [&](size_t a, size_t b) {
    const auto& x = catalog_[a]; const auto& y = catalog_[b];
    if (order_ == 1 && x.downloads != y.downloads) return x.downloads > y.downloads;
    if (order_ == 2) {
      const int comparison = CompareStringOrdinal(x.title.c_str(), -1, y.title.c_str(), -1, TRUE);
      if (comparison != CSTR_EQUAL) return comparison == CSTR_LESS_THAN;
    }
    return x.id > y.id;
  });
  dirty_ = false;
}

void CommunityPage::Favorite(const Item& item, PageContext& ctx) {
  auto& favorites = ctx.config.config().communityFavorites;
  if (!favorites.erase(item.id)) favorites.insert(item.id);
  ctx.host.AppearanceChanged();
}

void CommunityPage::Draw(Context& ui, Rect body, PageContext& ctx) {
  if (!initialized_) Refresh();
  Poll(ui, ctx);
  Rect area = body.inset(theme::kPagePadding);
  const bool waiting = busy();
  if (waiting || !error_.empty()) {
    static constexpr const wchar_t* progress[] = {L"Refreshing library…", L"Loading preview…", L"Downloading…",
      L"Sending code…", L"Verifying code…", L"Signing out…", L"Reading skin…", L"Submitting for review…", L"Sending report…"};
    Rect notice = area.CutBottom(46);
    if (waiting) Note(ui, notice, progress[static_cast<size_t>(job_)]);
    else {
      if (ui.IconButton(Hash("market.dismiss"), notice.CutRight(32).centeredV(30), icon::kClose)) error_.clear();
      Note(ui, notice, error_, theme::kWarning);
    }
  }
  if (waiting) ui.BeginInert();
  if (screen_ != Screen::Library) {
    Rect header = area.CutTop(32);
    if (ui.Button(Hash("market.back"), header.CutLeft(96), L"Library", {.variant = BV::Outline, .icon = icon::kLeft}))
      Go(ui, Screen::Library);
    header.CutLeft(16);
    const std::wstring_view title = screen_ == Screen::Detail ? std::wstring_view(selected_.title) :
        screen_ == Screen::SignIn ? L"Sign in to publish" : screen_ == Screen::Publish ? L"Submit for review" : L"Report an item";
    ui.Text(header, title, {FR::Heading});
    area.CutTop(14);
  }
  switch (screen_) {
    case Screen::Library: DrawLibrary(ui, area, ctx); break;
    case Screen::Detail: DrawDetail(ui, area, ctx); break;
    case Screen::SignIn: DrawSignIn(ui, area); break;
    case Screen::Publish: DrawSubmission(ui, area, ctx); break;
    case Screen::Report: DrawReport(ui, area); break;
  }
  if (waiting) ui.EndInert();
}

void CommunityPage::DrawLibrary(Context& ui, Rect area, PageContext& ctx) {
  static const std::vector<std::wstring> tabs{L"Discover", L"Favorites", L"Installed"};
  static const std::vector<std::wstring> types{L"All items", L"Chat packs", L"Controller skins", L"Community only", L"Official only"};
  static const std::vector<std::wstring> sort{L"Newest first", L"Most popular", L"Title A–Z"};
  auto& config = ctx.config.config();
  auto& textures = ctx.host.controllerTextures();
  Rect bar = area.CutTop(32);
  if (ui.Segmented(Hash("market.tabs"), bar.CutLeft(330), &tab_, tabs)) {
    dirty_ = true; removeId_ = 0; error_.clear(); ui.ClearFocus();
  }
  if (ui.Button(Hash("market.publish"), bar.CutRight(116), L"Publish", {.variant = BV::Primary, .icon = icon::kExport})) {
    upload_.clear(); image_ = {}; pack_ = {}; title_.clear(); uploadSkin_ = false;
    preview_.Reset();
    Go(ui, cookie_.empty() ? Screen::SignIn : Screen::Publish);
    return;
  }
  Gap(bar);
  if (!cookie_.empty() && ui.Button(Hash("market.logout"), bar.CutRight(90), L"Sign out", {.variant = BV::Ghost})) {
    email_.clear();
    Start(Job::Logout, [token = std::exchange(cookie_, {})] { Result r; r.response = net::LogoutMarket(token); return r; });
    return;
  }
  area.CutTop(16);
  if (tab_ == 2) { DrawInstalled(ui, area, ctx); return; }
  Rect filters = area.CutTop(30);
  if (ui.IconButton(Hash("market.refresh"), filters.CutRight(34), icon::kRefresh, {.tooltip = L"Refresh library"})) {
    Refresh(); return;
  }
  Gap(filters);
  if (ui.Dropdown(Hash("market.order"), filters.CutRight(148), &order_, sort)) dirty_ = true;
  Gap(filters);
  if (ui.Dropdown(Hash("market.type"), filters.CutRight(172), &kind_, types)) dirty_ = true;
  Gap(filters);
  if (ui.TextBox(Hash("market.query"), filters, &query_, {.placeholder = L"Search by title or item ID", .maxLength = 80, .icon = icon::kSearch})) dirty_ = true;
  if (dirty_) ui.ScrollTo(kList, 0);
  if (dirty_ || configRevision_ != ctx.config.revision()) {
    configRevision_ = ctx.config.revision();
    Filter(config);
  }
  Rect status = area.CutTop(36);
  ui.SectionLabel(status.CutLeft(130), std::to_wstring(matches_.size()) + (matches_.size() == 1 ? L" item" : L" items"));
  if (!catalogError_.empty()) Note(ui, status, L"Community unavailable. Refresh to retry. Official packs are listed separately.", theme::kWarning);
  else ui.Text(status, L"Popularity counts community downloads, not previews.", {FR::Small, theme::kTextDim, Align::Right});
  if (matches_.empty()) {
    if (!busy()) ui.EmptyState(area, icon::kSearch, tab_ == 1 ? L"No matching favorites" : L"No matches",
        tab_ == 1 ? L"Star an item in Discover or change the filters." : L"Try a different title or item type.");
    return;
  }
  const float offset = ui.BeginScroll(kList, area, matches_.size() * kRow);
  for (size_t i = static_cast<size_t>(offset / kRow); i < matches_.size(); ++i) {
    Rect row{area.x, area.y + i * kRow - offset, area.w - 12, kRow};
    if (row.y >= area.bottom()) break;
    const auto& item = catalog_[matches_[i]];
    const bool installed = item.skin ? textures.Get(0).marketId == item.id || textures.Get(1).marketId == item.id
                                     : config.communityProfiles.contains(item.id);
    ui.HLine(row.x, row.right(), row.y);
    const bool skinReady = !textures.busy();
    if (ui.Button(Id2("market.install", item.id), row.CutRight(108).centeredV(31), installed ? L"Installed" : L"Install",
        {.variant = installed ? BV::Success : BV::Secondary, .enabled = !item.skin || skinReady,
         .icon = installed ? icon::kCheck : icon::kImport, .tooltip = installed ? L"Manage installed items" :
          item.skin ? L"Install for your current controller layout" : L"Create and activate a new profile"})) {
      if (installed) { tab_ = 2; dirty_ = true; removeId_ = 0; }
      else {
        style_ = config.settings.controllerNamingStyle;
        const auto& target = textures.Get(style_);
        Fetch(item, item.skin && (target.pixels || target.unreadable), ctx);
      }
      break;
    }
    Gap(row);
    if (ui.Button(Id2("market.preview", item.id), row.CutRight(90).centeredV(31), L"Preview", {.variant = BV::Outline})) {
      style_ = config.settings.controllerNamingStyle;
      Fetch(item, true, ctx); break;
    }
    Gap(row);
    if (FavoriteButton(ui, row.CutRight(36).centeredV(32), item.id, config.communityFavorites.contains(item.id))) Favorite(item, ctx);
    Gap(row);
    std::wstring description = item.id < 0 ? L"Official  ·  Chat pack" :
        (item.skin ? L"Controller skin  ·  #" : L"Chat pack  ·  #") + std::to_wstring(item.id) + L"  ·  " +
        std::to_wstring(item.downloads) + (item.downloads == 1 ? L" download" : L" downloads");
    ItemLabel(ui, row, item.skin, item.title, description);
  }
  ui.EndScroll();
}

void CommunityPage::DrawInstalled(Context& ui, Rect area, PageContext& ctx) {
  auto& config = ctx.config.config();
  auto& textures = ctx.host.controllerTextures();
  const auto count = config.communityProfiles.size() + (textures.Get(0).marketId != 0) + (textures.Get(1).marketId != 0);
  if (!count) {
    ui.EmptyState(area, icon::kImport, L"No community installs yet", L"Choose Install in Discover to add your first pack or skin.");
    return;
  }
  Note(ui, area.CutTop(36), L"Removing a pack deletes its local profile, including your edits. Duplicate it in Profiles to keep a copy.");
  float y = area.y - ui.BeginScroll(kInstalled, area, count * kRow);
  auto draw = [&](int64_t id, int style, const Profile* profile) {
    Rect row{area.x, y, area.w - 12, kRow};
    y += kRow;
    if (row.bottom() <= area.y || row.y >= area.bottom()) return false;
    const auto key = profile ? static_cast<uint64_t>(id) : static_cast<uint64_t>(style);
    const bool confirm = removeId_ == id && removeStyle_ == style;
    ui.HLine(row.x, row.right(), row.y);
    if (ui.Button(Id2(profile ? "market.rmPack" : "market.rmSkin", key), row.CutRight(120).centeredV(30),
        confirm ? L"Yes, remove" : L"Remove", {.variant = BV::Danger, .enabled = profile ? config.profiles.size() > 1 : !textures.busy(),
        .tooltip = profile && config.profiles.size() == 1 ? L"Create another profile first." : nullptr})) {
      if (!confirm) { removeId_ = id; removeStyle_ = style; }
      else {
        removeId_ = 0;
        if (profile) {
          const auto profileId = profile->id;
          if (ctx.profiles.Remove(profileId)) ctx.host.ConfigChanged(true);
        } else textures.Remove(style);
        return true;
      }
    }
    Gap(row);
    const bool active = profile && config.activeProfileId == profile->id;
    if (ui.Button(Id2(profile ? "market.activate" : "market.openSkin", key), row.CutRight(110).centeredV(30),
        confirm ? L"Cancel" : !profile ? L"Controller" : active ? L"Edit chats" : L"Activate")) {
      if (confirm) removeId_ = 0;
      else if (!profile) { config.settings.controllerNamingStyle = style; ctx.host.AppearanceChanged(); ctx.host.NavigateTo(PageId::Calibration); }
      else if (active) ctx.host.NavigateTo(PageId::QuickChats);
      else if (ctx.config.SetActiveProfile(profile->id)) ctx.host.ConfigChanged(true);
    }
    Gap(row);
    if (profile) ItemLabel(ui, row, false, profile->name, active ? L"Active profile" : L"Chat pack");
    else {
      auto item = std::find_if(catalog_.begin(), catalog_.end(), [id](const Item& it) { return it.id == id; });
      ItemLabel(ui, row, true, item == catalog_.end() ? L"Skin #" + std::to_wstring(id) : item->title, kStyles[style]);
    }
    return false;
  };
  for (int style : {0, 1}) {
    auto id = textures.Get(style).marketId;
    if (id && draw(id, style, nullptr)) { ui.EndScroll(); return; }
  }
  for (const auto& [id, profileId] : config.communityProfiles) {
    if (auto* profile = ctx.profiles.Find(profileId); profile && draw(id, -1, profile)) break;
    if (y >= area.bottom()) break;
  }
  ui.EndScroll();
}

void CommunityPage::DrawDetail(Context& ui, Rect area, PageContext& ctx) {
  auto& textures = ctx.host.controllerTextures();
  auto& config = ctx.config.config();
  Rect actions = area.CutBottom(34);
  area.CutBottom(12);
  if (FavoriteButton(ui, actions.CutLeft(36), selected_.id, config.communityFavorites.contains(selected_.id))) Favorite(selected_, ctx);
  if (selected_.id > 0 && ui.Button(Hash("market.report"), actions.CutLeft(88), L"Report", {.variant = BV::Ghost})) {
    Go(ui, Screen::Report); return;
  }
  actions.CutLeft(10);
  if (selected_.skin) {
    if (ui.Segmented(Hash("market.style"), actions.CutLeft(208), &style_, kStyles)) replace_ = false;
    actions.CutLeft(14);
    preview_.DrawSkin(ui, area, image_, style_);
  } else preview_.DrawPack(ui, area, pack_);
  const auto& target = textures.Get(style_);
  const bool installed = selected_.skin ? target.marketId == selected_.id : config.communityProfiles.contains(selected_.id);
  const bool replacing = selected_.skin && !installed && (target.pixels || target.unreadable);
  const bool confirmed = replace_ && target.revision == targetRevision_;
  if (ui.Button(Hash("market.detailInstall"), actions.CutRight(142), installed ? L"Manage" : replacing ?
      (confirmed ? L"Confirm replace" : L"Replace skin") : L"Install", {.variant = confirmed ? BV::Danger : BV::Primary,
      .enabled = !selected_.skin || !textures.busy()})) {
    if (installed) { tab_ = 2; Go(ui, Screen::Library); }
    else if (replacing && !confirmed) { replace_ = true; targetRevision_ = target.revision; }
    else Fetch(selected_, false, ctx);
  }
  Gap(actions);
  if (replacing) Note(ui, actions, L"Replaces this layout’s saved image.", theme::kWarning);
  else if (!selected_.skin && !installed) Note(ui, actions, L"Creates a new active profile. Your current profile stays saved.");
}

void CommunityPage::DrawSignIn(Context& ui, Rect area) {
  const float width = std::min(area.w, 480.f);
  Rect panel{area.cx() - width / 2, area.cy() - 130, width, 260};
  ui.Panel(panel);
  Rect form = panel.inset(24);
  ui.Text(form.CutTop(30), codeSent_ ? L"Check your email" : L"Bindly account", {FR::Heading});
  Note(ui, form.CutTop(56), codeSent_ ? L"Enter the 8-digit code sent to " + email_ + L". It expires in 10 minutes." :
      L"Enter your email to sign in or create a bindly.org account. Your sign-in is kept only while Bindly is running.");
  form.CutTop(10);
  if (codeSent_) ui.TextBox(Hash("market.code"), form.CutTop(34), &code_, {.placeholder = L"8-digit code", .maxLength = 8, .password = true});
  else ui.TextBox(Hash("market.email"), form.CutTop(34), &email_, {.placeholder = L"Email address", .maxLength = 254});
  form.CutTop(18);
  Rect buttons = form.CutTop(32);
  if (codeSent_ && ui.Button(Hash("market.verify"), buttons.CutRight(110), L"Sign in", {.variant = BV::Primary, .enabled = code_.size() == 8})) {
    Start(Job::Verify, [email = email_, code = code_] { Result r; r.response = net::VerifyCode(email, code); return r; });
    return;
  }
  Gap(buttons);
  if (ui.Button(Hash("market.request"), buttons.CutRight(130), codeSent_ ? L"Resend code" : L"Send code",
      {.variant = codeSent_ ? BV::Secondary : BV::Primary, .enabled = !email_.empty()})) {
    email_ = Trim(email_);
    Start(Job::Request, [email = email_] { Result r; r.response = net::RequestCode(email); return r; });
  }
  if (codeSent_ && ui.Button(Hash("market.change"), buttons.CutLeft(120), L"Change email", {.variant = BV::Ghost})) {
    codeSent_ = false; code_.clear(); error_.clear();
  }
}

void CommunityPage::DrawSubmission(Context& ui, Rect area, PageContext& ctx) {
  Rect fields = area.CutTop(32);
  if (ui.Button(Hash("market.useProfile"), fields.CutLeft(162), L"Use active profile", {.icon = icon::kChat})) {
    if (const Profile* active = ctx.config.activeProfile()) {
      consent_ = false;
      upload_.clear();
      error_.clear();
      if (ProfileManager::EncodePack(*active, upload_, error_) && ProfileManager::PreviewPack(upload_, pack_, error_)) {
        image_ = {}; uploadSkin_ = false;
        title_ = active->name; preview_.Reset();
      } else upload_.clear();
    }
  }
  fields.CutLeft(8);
  if (ui.Button(Hash("market.useImage"), fields.CutLeft(140), L"Choose PNG", {.icon = icon::kGame})) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Choose your original controller skin", L"", &path, FileKind::SkinPng)) {
      Start(Job::ReadSkin, [path = std::move(path)] {
        Result r;
        if (!ReadBinaryFile(path, r.response.bytes, 4 * 1024 * 1024) || !ControllerTextures::Preview(r.response.bytes, r.image))
          r.response.error = L"Choose a still PNG up to 2048 × 2048 pixels and 4 MiB.";
        return r;
      });
      upload_.clear(); title_.clear(); uploadSkin_ = true; pack_ = {};
    }
  }
  fields.CutLeft(12);
  ui.TextBox(Hash("market.title"), fields, &title_, {.placeholder = L"Public title", .maxLength = 80});
  Note(ui, area.CutTop(48), L"Check every wheel, message and rule or your entire image. Approved content is public. No personal details, abuse, ads or links.");
  Rect buttons = area.CutBottom(36);
  area.CutBottom(10);
  if (upload_.empty()) ui.EmptyState(area, icon::kExport, L"Choose what to share", L"Select a profile in the footer, then use it above, or choose an original PNG.");
  else if (uploadSkin_) preview_.DrawSkin(ui, area, image_);
  else preview_.DrawPack(ui, area, pack_);
  Rect submit = buttons.CutRight(168);
  ui.Checkbox(Hash("market.consent"), buttons, &consent_, L"This is my work and I agree to share it publicly.", !upload_.empty());
  if (ui.Button(Hash("market.submit"), submit, L"Submit for review", {.variant = BV::Primary,
      .enabled = consent_ && !upload_.empty() && !Trim(title_).empty()})) {
    Start(Job::Publish, [token = cookie_, title = Trim(title_), skin = uploadSkin_, bytes = std::move(upload_)]() mutable {
      Result r;
      r.response = net::PublishItem(token, title, skin, bytes);
      if (!r.response.error.empty()) r.response.bytes = std::move(bytes);
      return r;
    });
  }
}

void CommunityPage::DrawReport(Context& ui, Rect area) {
  area = area.withW(std::min(area.w, 640.f));
  ui.Text(area.CutTop(32), selected_.title + L"  ·  #" + std::to_wstring(selected_.id), {FR::Heading});
  Note(ui, area.CutTop(54), L"Tell moderators what to check. Do not include personal information. Sending a report does not automatically remove the item.");
  ui.TextBox(Hash("market.reason"), area.CutTop(142), &reason_, {.placeholder = L"Reason for reporting (up to 500 characters)", .multiline = true, .maxLength = 500});
  area.CutTop(16);
  Rect buttons = area.CutTop(32);
  if (ui.Button(Hash("market.reportCancel"), buttons.CutLeft(104), L"Cancel")) Go(ui, Screen::Detail);
  if (ui.Button(Hash("market.reportSend"), buttons.CutRight(140), L"Send report", {.variant = BV::Primary, .enabled = !Trim(reason_).empty()})) {
    auto reason = Trim(reason_);
    std::replace_if(reason.begin(), reason.end(), [](wchar_t c) { return c == L'\r' || c == L'\n'; }, L' ');
    Start(Job::Report, [id = selected_.id, text = std::move(reason)] { Result r; r.response = net::ReportItem(id, text); return r; });
  }
}
}  // namespace chatter::ui
