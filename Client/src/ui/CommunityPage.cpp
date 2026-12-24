#include "ui/CommunityPage.h"

#include <bcrypt.h>

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <utility>

#include "core/PathUtil.h"
#include "core/StringUtil.h"

namespace chatter::ui {
namespace {
using BV = ButtonVariant;
using FR = FontRole;
constexpr Id kList = Hash("market.list");
constexpr Id kInstalled = Hash("market.installed");
constexpr float kRow = 76;
constexpr int kFavoritesTab = 1, kRecentTab = 2, kInstalledTab = 3;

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
const std::vector<std::wstring> kStyles(std::begin(kControllerNames), std::end(kControllerNames));

std::wstring HexDigest(const std::array<uint8_t, 32>& digest) {
  constexpr wchar_t digits[] = L"0123456789abcdef";
  std::wstring out(64, L'0');
  for (size_t i = 0; i < digest.size(); ++i) {
    out[2 * i] = digits[digest[i] >> 4];
    out[2 * i + 1] = digits[digest[i] & 15];
  }
  return out;
}

// Titles are hints for filtering, never permission to change the install target.
bool MatchesController(std::wstring_view title, int model) {
  bool xbox = false, playStation = false, ps4 = false, ps5 = false;
  std::wstring_view previous;
  for (size_t pos = 0; pos < title.size();) {
    if (!std::iswalnum(title[pos])) { ++pos; continue; }
    const auto start = pos++;
    while (pos < title.size() && std::iswalnum(title[pos])) ++pos;
    const auto word = title.substr(start, pos - start);
    if (word == L"xbox" || (previous == L"x" && word == L"box")) xbox = true;
    if (word == L"playstation" || word == L"ps" || (previous == L"play" && word == L"station"))
      playStation = true;
    const bool generation = previous == L"ps" || previous == L"playstation" || previous == L"ds";
    if (word == L"ps4" || word == L"ds4" || word == L"playstation4" || word.starts_with(L"dualshock") ||
        (previous == L"dual" && word.starts_with(L"shock")) || (generation && word == L"4")) ps4 = true;
    if (word == L"ps5" || word == L"ds5" || word == L"playstation5" || word.starts_with(L"dualsense") ||
        (previous == L"dual" && word.starts_with(L"sense")) || (generation && word == L"5")) ps5 = true;
    previous = word;
  }
  if (!xbox && !playStation && !ps4 && !ps5) return true;
  if (model == kXbox) return xbox;
  if (!ps4 && !ps5) return playStation;
  return model == kDualShock4 ? ps4 : ps5;
}

void Gap(Rect& bar) { bar.CutRight(8); }
void Note(Context& ui, Rect area, std::wstring_view message, D2D1_COLOR_F color = theme::kTextDim) {
  ui.Text(area, message, {FR::Body, color, Align::Left, true, true});
}
void ItemLabel(Context& ui, Rect row, bool skin, std::wstring_view title, std::wstring_view subtitle,
               PageContext& ctx, int installedStyle) {
  if (installedStyle >= 0) {
    ui.Controller(row.CutLeft(80).centeredV(56), installedStyle, ctx.config.settings().controllerSkins[installedStyle],
                  ctx.host.controllerTextures().Get(installedStyle), {});
  } else {
    const auto color = skin ? theme::kParty : theme::kTeam;
    Rect glyph = row.CutLeft(40).centeredV(40);
    ui.FillRound(glyph, theme::kRadiusCard, WithAlpha(color, .12f));
    ui.Icon(glyph, skin ? icon::kGame : icon::kChat, color);
  }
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
  confirm_ = Confirm::None;
  consent_ = false;
  ui.ClearFocus();
  ui.RequestRepaint();
  if (screen == Screen::Library) ClearPreview();
}

void CommunityPage::ClearPreview() {
  preview_.Reset();
  pack_ = {};
  image_ = {};
  upload_.clear();
  code_.clear();
  reason_.clear();
}

void CommunityPage::Leave() {
  // Do not activate a stale profile or replace an image on an unrelated later visit.
  discardDownload_ = busy() && (job_ == Job::Install || job_ == Job::Preview);
  confirm_ = Confirm::None;
}
void CommunityPage::Browse(bool skins) {
  if (busy() && !discardDownload_ && job_ != Job::Catalog) return;
  kind_ = skins ? 2 : 1;
  tab_ = controller_ = 0;
  query_.clear();
  dirty_ = true;
  confirm_ = Confirm::None;
  screen_ = Screen::Library;
  error_.clear();
  ClearPreview();
}

void CommunityPage::Refresh() {
  initialized_ = true;
  catalogError_.clear();
  Start(Job::Catalog, [] {
    Result result;
    result.response = net::FetchMarket();
    return result;
  });
}

void CommunityPage::Fetch(const Item& item, bool preview, PageContext& ctx) {
  selected_ = item;
  if (item.skin) targetRevision_ = ctx.host.controllerTextures().Get(style_).revision;
  const bool verifySource = !item.skin || preview || screen_ == Screen::Detail;
  Start(preview ? Job::Preview : Job::Install, [id = item.id, skin = item.skin, preview, verifySource] {
    Result result;
    auto& r = result.response;
    if (id > 0) r = net::FetchItem(id, skin, preview);
    else for (const auto& pack : kOfficial) if (pack.id == id) { r = net::FetchOfficial(pack.slug); break; }
    if (!r.error.empty()) return result;
    if (verifySource && BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(r.bytes.data()),
                  static_cast<ULONG>(r.bytes.size()), result.source.data(), static_cast<ULONG>(result.source.size())) != 0)
      r.error = L"Could not verify this download. Nothing was installed.";
    else if (!skin) ProfileManager::PreviewPack(r.bytes, result.pack, r.error);
    else if (preview && !ControllerTextures::Preview(r.bytes, result.image, true))
      r.error = L"The download is not a supported controller skin.";
    return result;
  });
}

void CommunityPage::Poll(Context& ui, PageContext& ctx) {
  if (!busy() || worker_.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return;
  Result result;
  const bool discarded = std::exchange(discardDownload_, false);
  try { result = worker_.get(); }
  catch (const std::exception&) {
    if (!discarded) error_ = L"Couldn't finish this operation. Please try again.";
    return;
  }
  if (discarded) return;
  auto& r = result.response;
  if (job_ == Job::Catalog) {
    if (r.error.empty() || catalog_.empty()) {
      catalog_ = std::move(r.items);
      checkedSkins_.clear();
      checkedPacks_.clear();
      for (const auto& pack : kOfficial)
        catalog_.push_back({pack.id, false, pack.title, 0});
    }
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
      previewSource_ = result.source;
      if (selected_.skin) checkedSkins_[selected_.id] = result.image.marketDigest;
      else checkedPacks_[selected_.id] = HexDigest(result.source);
      pack_ = std::move(result.pack);
      image_ = std::move(result.image);
      break;
    case Job::Install: {
      if (screen_ == Screen::Detail && previewSource_ != result.source) {
        Go(ui, Screen::Library);
        checkedSkins_.erase(selected_.id);
        checkedPacks_.erase(selected_.id);
        error_ = L"This item changed after you previewed it. Preview it again before installing.";
        return;
      }
      if (selected_.skin) {
        auto& textures = ctx.host.controllerTextures();
        if (textures.busy() || textures.Get(style_).revision != targetRevision_) {
          error_ = L"The controller image changed. Check the current skin before installing.";
          return;
        }
        pendingStyle_ = style_;
        textures.ImportBytes(style_, std::move(r.bytes), selected_.id);
      } else {
        auto& config = ctx.config.config();
        const auto state = Status(selected_.id, -1, ctx);
        if (state != State::Available &&
            (screen_ != Screen::Detail || (state != State::Update && state != State::Unversioned))) {
          error_ = L"This pack is already installed.";
          return;
        }
        auto profile = ctx.profiles.InstallPack(std::move(result.pack));
        if (profile.empty()) { error_ = L"Could not install this pack."; return; }
        config.communityProfiles.insert_or_assign(selected_.id, std::move(profile));
        config.communityPackDigests[selected_.id] = HexDigest(result.source);
        checkedPacks_[selected_.id] = config.communityPackDigests.at(selected_.id);
        RecordInstall(selected_.id, config);
        ctx.host.ConfigChanged(true);
        ctx.host.Toast(L"New profile active. Try your wheels in Practice.", ToastKind::Success);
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

void CommunityPage::RecordInstall(int64_t id, Config& config) {
  auto& recent = config.communityRecent;
  std::erase(recent, id);
  recent.insert(recent.begin(), id);
  if (recent.size() > kCommunityRecentLimit) recent.resize(kCommunityRecentLimit);
  if (id > 0) {
    for (auto& item : catalog_) if (item.id == id) { ++item.downloads; break; }
  }
  dirty_ = true;
}

void CommunityPage::SkinSaved(PageContext& ctx, bool success) {
  const int style = std::exchange(pendingStyle_, -1);
  if (style < 0 || !success) return;
  const auto& image = ctx.host.controllerTextures().Get(style);
  checkedSkins_[image.marketId] = image.marketDigest;
  RecordInstall(image.marketId, ctx.config.config());
  ctx.host.AppearanceChanged();
  ctx.host.Toast(kStyles[style] + L" skin installed.", ToastKind::Success);
}

// A catalog has no version numbers. A successful preview checks the actual file
// without counting a download. Local edits never change the original pack digest.
CommunityPage::State CommunityPage::Status(int64_t id, int style, PageContext& ctx) const {
  if (style >= 0) {
    const auto& target = ctx.host.controllerTextures().Get(style);
    if (target.marketId != id) return State::Available;
    const auto checked = checkedSkins_.find(id);
    if (checked == checkedSkins_.end()) return State::Installed;
    return checked->second == target.marketDigest ? State::Current : State::Update;
  }
  const auto& config = ctx.config.config();
  if (!config.communityProfiles.contains(id)) return State::Available;
  const auto checked = checkedPacks_.find(id);
  if (checked == checkedPacks_.end()) return State::Installed;
  const auto original = config.communityPackDigests.find(id);
  if (original == config.communityPackDigests.end()) return State::Unversioned;
  return checked->second == original->second ? State::Current : State::Update;
}

void CommunityPage::Filter(const Config& config) {
  matches_.clear();
  const auto term = ToLower(Trim(query_));
  for (size_t i = 0; i < catalog_.size(); ++i) {
    const auto& item = catalog_[i];
    if ((tab_ == kFavoritesTab && !config.communityFavorites.contains(item.id)) ||
        (kind_ == 1 && item.skin) || (kind_ == 2 && !item.skin) ||
        (kind_ == 3 && item.id < 0) || (kind_ == 4 && item.id > 0) ||
        (controller_ && !item.skin)) continue;
    if (tab_ == kRecentTab && std::find(config.communityRecent.begin(), config.communityRecent.end(), item.id)
                                == config.communityRecent.end()) continue;
    const auto title = controller_ || !term.empty() ? ToLower(item.title) : std::wstring{};
    if (controller_ && !MatchesController(title, controller_ - 1)) continue;
    if (!term.empty() && title.find(term) == std::wstring::npos &&
        !(item.id > 0 && (term == std::to_wstring(item.id) || term == L"#" + std::to_wstring(item.id)))) continue;
    matches_.push_back(i);
  }
  std::sort(matches_.begin(), matches_.end(), [&](size_t a, size_t b) {
    const auto& x = catalog_[a]; const auto& y = catalog_[b];
    if (tab_ == kRecentTab) {
      const auto& recent = config.communityRecent;
      return std::find(recent.begin(), recent.end(), x.id) < std::find(recent.begin(), recent.end(), y.id);
    }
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
  if (tab_ == kFavoritesTab) dirty_ = true;
  ctx.host.AppearanceChanged();
  if (screen_ == Screen::Local && !item.skin) localRevision_ = ctx.config.revision();
}

void CommunityPage::Draw(Context& ui, Rect body, PageContext& ctx) {
  if (!initialized_) Refresh();
  Poll(ui, ctx);
  Rect area = body.inset(theme::kPagePadding);
  const bool waiting = busy() && job_ != Job::Catalog && !discardDownload_;
  const bool modal = modalOpen();
  if (modal) ui.BeginInert();
  if (waiting || !error_.empty()) {
    static constexpr const wchar_t* progress[] = {L"Refreshing library…", L"Loading preview…", L"Downloading…",
      L"Sending code…", L"Verifying code…", L"Signing out…", L"Reading skin…", L"Submitting for review…", L"Sending report…"};
    Rect notice = area.CutBottom(46);
    if (waiting) {
      if ((job_ == Job::Preview || job_ == Job::Install) &&
          (ui.Button(Hash("market.cancelDownload"), notice.CutRight(96).centeredV(40), L"Cancel") ||
           ui.ConsumeKey(VK_ESCAPE))) {
        discardDownload_ = true;
        Go(ui, Screen::Library);
      }
      Note(ui, notice, progress[static_cast<size_t>(job_)]);
    } else {
      if (ui.IconButton(Hash("market.dismiss"), notice.CutRight(32).centeredV(30), icon::kClose)) error_.clear();
      Note(ui, notice, error_, theme::kWarning);
    }
  }
  if (waiting) ui.BeginInert();
  if (screen_ != Screen::Library) {
    Rect header = area.CutTop(40);
    const bool report = screen_ == Screen::Report;
    if (ui.Button(Hash("market.back"), header.CutLeft(112), report ? L"Preview" : L"Library",
                  {.variant = BV::Outline, .icon = icon::kLeft, .tooltip = L"Back (Esc)"}) || ui.ConsumeKey(VK_ESCAPE)) {
      Go(ui, report ? Screen::Detail : Screen::Library);
      return;
    }
    header.CutLeft(16);
    const std::wstring_view title = screen_ == Screen::Detail || screen_ == Screen::Local ? std::wstring_view(selected_.title) :
        screen_ == Screen::SignIn ? L"Sign in to publish" : screen_ == Screen::Publish ? L"Submit for review" : L"Report an item";
    ui.Text(header, title, {FR::Heading, theme::kText, Align::Left, true, true});
    area.CutTop(14);
  }
  switch (screen_) {
    case Screen::Library: DrawLibrary(ui, area, ctx); break;
    case Screen::Detail: DrawDetail(ui, area, ctx); break;
    case Screen::Local: DrawLocal(ui, area, ctx); break;
    case Screen::SignIn: DrawSignIn(ui, area); break;
    case Screen::Publish: DrawSubmission(ui, area, ctx); break;
    case Screen::Report: DrawReport(ui, area); break;
  }
  if (waiting) ui.EndInert();
  if (modal) ui.EndInert();
  if (modalOpen()) ui.Defer([this, &ui, ctx]() mutable { DrawConfirmation(ui, ctx); });
}

void CommunityPage::DrawLibrary(Context& ui, Rect area, PageContext& ctx) {
  static const std::vector<std::wstring> tabs{L"Discover", L"Favorites", L"Recent", L"Installed"};
  static const std::vector<std::wstring> types{L"All items", L"Chat packs", L"Controller skins", L"Community only", L"Official only"};
  static const std::vector<std::wstring> controllers{
      L"All controllers", kControllerNames[kXbox], kControllerNames[kDualSense], kControllerNames[kDualShock4]};
  static const std::vector<std::wstring> sort{L"Newest first", L"Most popular", L"Title A–Z"};
  auto& config = ctx.config.config();
  auto& textures = ctx.host.controllerTextures();
  Rect bar = area.CutTop(40);
  if (ui.Segmented(Hash("market.tabs"), bar.CutLeft(416), &tab_, tabs)) {
    dirty_ = true; error_.clear(); ui.ClearFocus();
    ui.ScrollTo(kInstalled, 0);
  }
  if (ui.Button(Hash("market.publish"), bar.CutRight(120), L"Publish",
                {.variant = BV::Outline, .enabled = !busy(), .icon = icon::kExport})) {
    title_.clear();
    uploadSkin_ = false;
    Go(ui, cookie_.empty() ? Screen::SignIn : Screen::Publish);
    return;
  }
  Gap(bar);
  if (!cookie_.empty() && ui.Button(Hash("market.logout"), bar.CutRight(90), L"Sign out", {.variant = BV::Ghost, .enabled = !busy()})) {
    email_.clear();
    Start(Job::Logout, [token = std::exchange(cookie_, {})] { Result r; r.response = net::LogoutMarket(token); return r; });
    return;
  }
  area.CutTop(16);
  if (tab_ == kInstalledTab) { DrawInstalled(ui, area, ctx); return; }
  Rect filters = area.CutTop(40);
  Rect refresh = filters.CutRight(40);
  Gap(filters);
  Rect order = filters.CutRight(146);
  Gap(filters);
  Rect layouts = filters.CutRight(164);
  Gap(filters);
  Rect type = filters.CutRight(158);
  Gap(filters);
  if (ui.TextBox(Hash("market.query"), filters, &query_, {.placeholder = L"Search title or ID", .maxLength = 80, .icon = icon::kSearch})) dirty_ = true;
  if (ui.Dropdown(Hash("market.type"), type, &kind_, types)) {
    if (kind_ == 1 || kind_ == 4) controller_ = 0;
    dirty_ = true;
  }
  if (ui.Dropdown(Hash("market.controller"), layouts, &controller_, controllers, kind_ != 1 && kind_ != 4)) dirty_ = true;
  if (tab_ == kRecentTab) {
    if (ui.Button(Hash("market.clearRecent"), order, L"Clear history", {.enabled = !config.communityRecent.empty(),
        .tooltip = L"Clear recent installs without removing any items"})) {
      config.communityRecent.clear();
      ctx.host.AppearanceChanged();
      dirty_ = true;
    }
  } else if (ui.Dropdown(Hash("market.order"), order, &order_, sort)) dirty_ = true;
  if (ui.IconButton(Hash("market.refresh"), refresh, icon::kRefresh, {.enabled = !busy(), .tooltip = L"Refresh library"}))
    Refresh();
  if (dirty_) ui.ScrollTo(kList, 0);
  if (dirty_ || configRevision_ != ctx.config.revision()) {
    configRevision_ = ctx.config.revision();
    Filter(config);
  }
  Rect status = area.CutTop(44);
  ui.SectionLabel(status.CutLeft(104), std::to_wstring(matches_.size()) + (matches_.size() == 1 ? L" item" : L" items"));
  if (busy() && job_ == Job::Catalog) Note(ui, status, L"Refreshing library…");
  else if (discardDownload_) Note(ui, status, L"Canceling download…");
  else if (!catalogError_.empty()) Note(ui, status, L"Community is unavailable. Open Installed for local copies or refresh to retry.", theme::kWarning);
  else if (controller_) Note(ui, status, L"Includes skins with no model in the title. Try any controller in Preview.");
  else if (tab_ == kRecentTab) Note(ui, status, L"Your last 24 installs, newest first. Removing a local copy keeps it in this history.");
  else Note(ui, status, L"Packs create a new active profile. Skins change one controller model.");
  if (matches_.empty()) {
    if (busy()) {
      for (float y = area.y; y + kRow <= area.bottom(); y += kRow) {
        ui.FillRound({area.x, y + 16, 44, 44}, theme::kRadiusControl, theme::kSurface);
        ui.FillRound({area.x + 60, y + 18, area.w * .28f, 16}, 4, theme::kSurface);
        ui.FillRound({area.x + 60, y + 43, area.w * .39f, 12}, 4, theme::kSurface);
      }
    } else if (kind_ || controller_ || !query_.empty()) {
      ui.EmptyState(area, icon::kSearch, L"No matches", L"Try another title or clear the filters.");
      if (ui.Button(Hash("market.resetFilters"), {area.cx() - 76, area.cy() + 60, 152, 40}, L"Clear filters")) {
        query_.clear(); kind_ = controller_ = 0; dirty_ = true;
      }
    } else if (tab_ == kFavoritesTab) {
      ui.EmptyState(area, L"\uE734", config.communityFavorites.empty() ? L"No favorites yet" : L"Favorites unavailable",
                    config.communityFavorites.empty() ? L"Use the star beside a pack or skin to save it here." : L"Refresh to check for available items.");
    } else if (tab_ == kRecentTab) {
      ui.EmptyState(area, icon::kClock, config.communityRecent.empty() ? L"No recent installs" : L"Recent items unavailable",
                    L"Available packs and skins appear here after you install them.");
    }
    return;
  }
  const int destination = controller_ ? controller_ - 1 : config.settings.controllerNamingStyle;
  const auto& target = textures.Get(destination);
  const float offset = ui.BeginScroll(kList, area, matches_.size() * kRow);
  for (size_t i = static_cast<size_t>(offset / kRow); i < matches_.size(); ++i) {
    Rect row{area.x, area.y + i * kRow - offset, area.w - 12, kRow};
    if (row.y >= area.bottom()) break;
    const auto& item = catalog_[matches_[i]];
    const auto state = Status(item.id, item.skin ? destination : -1, ctx);
    const bool update = state == State::Update;
    const bool installed = state != State::Available && !update;
    const bool replace = item.skin && (target.pixels || target.unreadable);
    ui.HLine(row.x, row.right(), row.y);
    Rect install = row.CutRight(126).centeredV(40);
    Gap(row);
    Rect preview = row.CutRight(96).centeredV(40);
    Gap(row);
    Rect star = row.CutRight(40).centeredV(40);
    Gap(row);
    std::wstring description = item.id < 0 ? L"Official chat pack" :
        (item.skin ? L"Target: " + kStyles[destination] : std::wstring(L"Chat pack")) +
        L"  ·  #" + std::to_wstring(item.id) + L"  ·  " + std::to_wstring(item.downloads) +
        (item.downloads == 1 ? L" download" : L" downloads");
    const bool open = ui.Button(Id2("market.open", item.id), row.centeredV(64), L"",
        {.variant = BV::Ghost, .enabled = !busy(), .tooltip = item.title.c_str()});
    ItemLabel(ui, row.inset(6, 0), item.skin, item.title, description, ctx,
              item.skin && target.marketId == item.id ? destination : -1);
    if (FavoriteButton(ui, star, item.id, config.communityFavorites.contains(item.id))) Favorite(item, ctx);
    if (ui.Button(Id2("market.preview", item.id), preview, L"Preview", {.variant = BV::Outline, .enabled = !busy(),
        .tooltip = L"Preview without installing or adding to downloads"}) || open) {
      style_ = destination;
      Fetch(item, true, ctx);
      break;
    }
    const auto label = installed ? L"Installed" : update ? L"Update…" : replace ? L"Replace…" : L"Install";
    if (ui.Button(Id2("market.install", item.id), install, label,
        {.variant = installed ? BV::Success : BV::Secondary, .enabled = !busy() && (!item.skin || !textures.busy()),
         .icon = installed ? icon::kCheck : update ? icon::kRefresh : icon::kImport,
         .tooltip = installed ? L"Manage installed items" : update ? L"Review the update" :
          item.skin ? L"Save a skin for the model shown" : L"Create and activate a new profile without changing your other profiles"})) {
      style_ = destination;
      Install(ui, item, ctx);
      break;
    }
  }
  ui.EndScroll();
}

void CommunityPage::DrawInstalled(Context& ui, Rect area, PageContext& ctx) {
  auto& config = ctx.config.config();
  auto& textures = ctx.host.controllerTextures();
  auto count = config.communityProfiles.size();
  for (int style = 0; style < kControllerModelCount; ++style)
    if (textures.Get(style).marketId) ++count;
  if (!count) {
    ui.EmptyState(area, icon::kImport, L"No community installs yet", L"Choose Install in Discover to add your first pack or skin.");
    return;
  }
  Note(ui, area.CutTop(40), L"Preview your local copy offline. Check for updates to compare it with the published file.");
  float y = area.y - ui.BeginScroll(kInstalled, area, count * kRow);
  auto draw = [&](int64_t id, int style, const Profile* profile) {
    Rect row{area.x, y, area.w - 12, kRow};
    y += kRow;
    if (row.bottom() <= area.y || row.y >= area.bottom()) return false;
    const auto key = profile ? static_cast<uint64_t>(id) : static_cast<uint64_t>(style);
    const bool active = profile && config.activeProfileId == profile->id;
    const auto state = Status(id, style, ctx);
    const auto published = std::find_if(catalog_.begin(), catalog_.end(), [&](const Item& item) {
      return item.id == id && item.skin == !profile;
    });
    const auto title = profile ? profile->name : published != catalog_.end() ? published->title : L"Skin #" + std::to_wstring(id);
    std::wstring subtitle = profile ? (active ? L"Active profile" : L"Chat pack") : kStyles[style];
    if (state == State::Current) subtitle += L"  ·  Up to date";
    if (state == State::Update) subtitle += L"  ·  Update available";
    if (state == State::Unversioned) subtitle += L"  ·  Version unknown";
    ui.HLine(row.x, row.right(), row.y);
    Rect remove = row.CutRight(40).centeredV(40);
    Gap(row);
    Rect manage = row.CutRight(112).centeredV(40);
    Gap(row);
    Rect check = row.CutRight(140).centeredV(40);
    Gap(row);
    Rect preview = row.CutRight(94).centeredV(40);
    Gap(row);
    ItemLabel(ui, row, !profile, title, subtitle, ctx, style);
    if (ui.Button(Id2(profile ? "market.localPack" : "market.localSkin", key), preview, L"Preview", {.variant = BV::Outline})) {
      selected_ = {id, !profile, title, 0};
      localProfile_ = profile ? profile->id : L"";
      style_ = profile ? config.settings.controllerNamingStyle : style;
      preview_.Reset();
      localRevision_ = profile ? ctx.config.revision() : textures.Get(style).revision;
      Go(ui, Screen::Local);
      return true;
    }
    if (ui.Button(Id2(profile ? "market.checkPack" : "market.checkSkin", key), check,
        state == State::Update ? L"View update" : L"Check update",
        {.variant = state == State::Update ? BV::Primary : BV::Secondary, .enabled = !busy() && published != catalog_.end(),
         .tooltip = published == catalog_.end() ? L"Not listed in the current catalog" : L"Compare with the latest published file"})) {
      style_ = profile ? config.settings.controllerNamingStyle : style;
      Fetch(*published, true, ctx);
      return true;
    }
    if (ui.Button(Id2(profile ? "market.activate" : "market.openSkin", key), manage,
                  !profile ? L"Controller" : active ? L"Edit wheels" : L"Activate")) {
      if (!profile) {
        config.settings.controllerNamingStyle = style;
        ctx.host.AppearanceChanged();
        ctx.host.OpenController(ControllerTab::Appearance);
      } else if (active) ctx.host.NavigateTo(PageId::QuickChats);
      else if (ctx.config.SetActiveProfile(profile->id)) ctx.host.ConfigChanged(true);
      return true;
    }
    if (ui.IconButton(Id2(profile ? "market.rmPack" : "market.rmSkin", key), remove, icon::kDelete,
        {.variant = BV::Danger, .enabled = profile ? config.profiles.size() > 1 : !textures.busy(),
         .tooltip = profile && config.profiles.size() == 1 ? L"Create another profile first" : L"Remove local copy"})) {
      selected_ = {id, !profile, title, 0};
      localProfile_ = profile ? profile->id : L"";
      if (!profile) {
        style_ = style;
        targetRevision_ = textures.Get(style).revision;
      }
      confirm_ = Confirm::Remove;
      ui.SetFocus(Hash("market.confirm.cancel"), false);
      return true;
    }
    return false;
  };
  bool done = false;
  for (int style = 0; style < kControllerModelCount; ++style) {
    const auto id = textures.Get(style).marketId;
    if (id && draw(id, style, nullptr)) { done = true; break; }
  }
  if (!done) {
    for (const auto& [id, profileId] : config.communityProfiles) {
      if (y >= area.bottom()) break;
      if (y + kRow <= area.y) { y += kRow; continue; }
      if (const auto* profile = ctx.profiles.Find(profileId); profile && draw(id, -1, profile)) break;
    }
  }
  ui.EndScroll();
}

void CommunityPage::DrawLocal(Context& ui, Rect area, PageContext& ctx) {
  auto& textures = ctx.host.controllerTextures();
  const auto* profile = selected_.skin ? nullptr : ctx.profiles.Find(localProfile_);
  if (selected_.skin ? textures.Get(style_).marketId != selected_.id : !profile) {
    Go(ui, Screen::Library);
    return;
  }
  const auto revision = profile ? ctx.config.revision() : textures.Get(style_).revision;
  if (localRevision_ != revision) {
    preview_.Reset();
    localRevision_ = revision;
  }
  Rect actions = area.CutBottom(40);
  area.CutBottom(12);
  if (profile) preview_.DrawPack(ui, area, *profile);
  else preview_.DrawSkin(ui, area, textures.Get(style_), style_);
  const auto published = std::find_if(catalog_.begin(), catalog_.end(), [&](const Item& item) {
    return item.id == selected_.id && item.skin == selected_.skin;
  });
  if (ui.Button(Hash("market.local.check"), actions.CutRight(160), L"Check for updates",
                {.enabled = !busy() && published != catalog_.end()})) Fetch(*published, true, ctx);
  if (FavoriteButton(ui, actions.CutLeft(40), selected_.id, ctx.config.config().communityFavorites.contains(selected_.id)))
    Favorite(selected_, ctx);
  actions.CutLeft(12);
  Note(ui, actions, profile ? L"Local profile, including your edits." : L"Installed on " + kStyles[style_] + L".");
}

void CommunityPage::Install(Context& ui, const Item& item, PageContext& ctx) {
  const State state = Status(item.id, item.skin ? style_ : -1, ctx);
  if (state == State::Update && screen_ != Screen::Detail) {
    Fetch(item, true, ctx);
    return;
  }
  if (state == State::Installed || state == State::Current ||
      (state == State::Unversioned && screen_ != Screen::Detail)) {
    tab_ = kInstalledTab;
    dirty_ = true;
    Go(ui, Screen::Library);
    ui.ScrollTo(kInstalled, 0);
    return;
  }
  if (item.skin) {
    const auto& target = ctx.host.controllerTextures().Get(style_);
    if (target.pixels || target.unreadable) {
      selected_ = item;
      targetRevision_ = target.revision;
      confirm_ = Confirm::ReplaceSkin;
      ui.SetFocus(Hash("market.confirm.cancel"), false);
      return;
    }
  }
  Fetch(item, false, ctx);
}

void CommunityPage::DrawConfirmation(Context& ui, PageContext& ctx) {
  const bool replace = confirm_ == Confirm::ReplaceSkin;
  const auto title = replace ? L"Replace the " + kStyles[style_] + L" skin?" :
                     selected_.skin ? L"Remove the " + kStyles[style_] + L" skin?" : std::wstring(L"Remove this profile?");
  Rect content = ui.Modal(ui.bounds(), 510, 254, title);
  ui.Text(content.CutTop(48), selected_.title, {FR::BodyStrong, theme::kText, Align::Left, true, true});
  Rect actions = content.CutBottom(40);
  Rect accept = actions.CutRight(156);
  Gap(actions);
  Note(ui, content, replace ? L"This overwrites the saved image for this model only. You can't undo it." :
      selected_.skin ? L"This deletes the downloaded image for this model only. Your other skins stay saved." :
      L"This deletes the local profile and your edits. To keep a copy, cancel and duplicate it in Profiles first.", theme::kWarning);
  if (ui.Button(Hash("market.confirm.cancel"), actions.CutRight(104), L"Cancel") || ui.ConsumeKey(VK_ESCAPE)) {
    confirm_ = Confirm::None;
    ui.ClearFocus();
    ui.RequestRepaint();
    return;
  }
  if (!ui.Button(Hash("market.confirm.accept"), accept, replace ? L"Replace skin" : selected_.skin ? L"Remove skin" : L"Remove profile",
                 {.variant = BV::Danger})) return;
  confirm_ = Confirm::None;
  ui.ClearFocus();
  ui.RequestRepaint();
  if (selected_.skin) {
    auto& textures = ctx.host.controllerTextures();
    if (textures.busy() || textures.Get(style_).revision != targetRevision_) {
      error_ = L"The saved skin changed. Check your current skin and try again.";
      return;
    }
    if (replace) Fetch(selected_, false, ctx);
    else textures.Remove(style_);
  } else {
    auto& config = ctx.config.config();
    const auto it = config.communityProfiles.find(selected_.id);
    if (it == config.communityProfiles.end() || it->second != localProfile_ || !ctx.profiles.Remove(localProfile_)) {
      error_ = L"Couldn't remove this profile. Check that another profile exists.";
      return;
    }
    config.communityPackDigests.erase(selected_.id);
    ctx.host.ConfigChanged(true);
  }
}

void CommunityPage::DrawDetail(Context& ui, Rect area, PageContext& ctx) {
  auto& textures = ctx.host.controllerTextures();
  auto& config = ctx.config.config();
  Rect actions = area.CutBottom(40);
  Rect description = area.CutBottom(52);
  if (selected_.skin) {
    if (actions.w >= 760) ui.Segmented(Hash("market.style"), actions.CutLeft(420), &style_, kStyles);
    else ui.Dropdown(Hash("market.style"), actions.CutLeft(204), &style_, kStyles);
    actions.CutLeft(14);
    preview_.DrawSkin(ui, area, image_, style_);
  } else preview_.DrawPack(ui, area, pack_);
  if (FavoriteButton(ui, actions.CutLeft(40), selected_.id, config.communityFavorites.contains(selected_.id))) Favorite(selected_, ctx);
  if (selected_.id > 0 && ui.Button(Hash("market.report"), actions.CutLeft(88), L"Report", {.variant = BV::Ghost})) {
    Go(ui, Screen::Report); return;
  }
  const auto state = Status(selected_.id, selected_.skin ? style_ : -1, ctx);
  const auto& target = textures.Get(style_);
  const bool update = state == State::Update;
  const bool current = state == State::Current || state == State::Installed;
  const bool copy = state == State::Unversioned || (update && !selected_.skin);
  const bool replacing = selected_.skin && !current && (target.pixels || target.unreadable);
  if (current) Note(ui, description, L"Installed and up to date.", theme::kSuccess);
  else if (copy) Note(ui, description, update ?
      L"Update available. Install a new active profile and keep your edited copy in Profiles." :
      L"Original version unknown. Install a new active profile and keep the old one in Profiles.");
  else if (replacing) Note(ui, description, (update ? L"Update available. " : std::wstring{}) +
      L"Replacing the " + kStyles[style_] + L" skin overwrites its saved image.", theme::kWarning);
  else if (selected_.skin) Note(ui, description, L"Installs on " + kStyles[style_] + L" only. Your other skins stay saved.");
  else Note(ui, description, L"Creates a new active profile. Your current profile stays saved.");
  const auto label = current ? L"Manage installed" : copy ? L"Install new copy" :
                     replacing ? L"Replace skin…" : selected_.skin ? L"Install skin" : L"Install pack";
  if (ui.Button(Hash("market.detailInstall"), actions.CutRight(180), label,
                {.variant = current ? BV::Success : BV::Primary, .enabled = !selected_.skin || !textures.busy(),
                 .icon = current ? icon::kCheck : icon::kImport})) Install(ui, selected_, ctx);
}

void CommunityPage::DrawSignIn(Context& ui, Rect area) {
  const float width = std::min(area.w, 480.f);
  Rect panel{area.cx() - width / 2, area.cy() - 152, width, 304};
  ui.Panel(panel);
  Rect form = panel.inset(24);
  ui.Text(form.CutTop(30), codeSent_ ? L"Check your email" : L"Bindly account", {FR::Heading});
  if (codeSent_) {
    Note(ui, form.CutTop(40), L"Enter the code within 10 minutes. We sent it to:");
    ui.Text(form.CutTop(26), email_, {FR::BodyStrong});
  } else Note(ui, form.CutTop(66), L"Use your email to sign in or create a bindly.org account. Closing Bindly ends this session.");
  form.CutTop(8);
  ui.Text(form.CutTop(26), codeSent_ ? L"8-digit code" : L"Email address", {FR::BodyStrong});
  if (codeSent_) ui.TextBox(Hash("market.code"), form.CutTop(40), &code_, {.placeholder = L"", .maxLength = 8, .password = true});
  else ui.TextBox(Hash("market.email"), form.CutTop(40), &email_, {.placeholder = L"name@example.com", .maxLength = 254});
  form.CutTop(24);
  Rect buttons = form.CutTop(40);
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
  Rect fields = area.CutTop(40);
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
  ui.TextBox(Hash("market.title"), fields, &title_,
             {.placeholder = uploadSkin_ ? L"Public title (include Xbox, PS5 or PS4)" : L"Public title", .maxLength = 80});
  Note(ui, area.CutTop(48), uploadSkin_ ?
      L"Review the full PNG, including areas hidden by the controller. Approved images are public. No personal details, abuse, ads or links." :
      L"Review every wheel, message and rule. Approved packs are public. No personal details, abuse, ads or links.");
  Rect buttons = area.CutBottom(40);
  area.CutBottom(10);
  if (upload_.empty()) ui.EmptyState(area, icon::kExport, L"Choose what to share", L"Use the active profile or choose an original PNG.");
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
