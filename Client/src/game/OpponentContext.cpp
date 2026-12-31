#include <winsock2.h>
#include <ws2tcpip.h>
#include <wininet.h>

#include "game/OpponentContext.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cwctype>
#include <iterator>
#include <string_view>
#include <utility>

#include "app/Messages.h"
#include "app/Version.h"
#include "core/Json.h"
#include "core/Logger.h"
#include "core/StringUtil.h"
#include "game/Playlists.h"
#include "game/StatsApiPayload.h"
#include "net/OpponentRankConfig.h"

namespace chatter::game {
namespace {

constexpr uintptr_t kInvalidSocketValue = static_cast<uintptr_t>(INVALID_SOCKET);
constexpr size_t kMaxStatsBuffer = 2 * 1024 * 1024;
constexpr size_t kMaxRankResponse = 256 * 1024;
// A rank changes at most once per match; failures are retried sooner so a transient
// outage does not blank a whole session.
constexpr auto kSkillCacheTtl = std::chrono::minutes(10);
constexpr auto kSkillRetryAfter = std::chrono::minutes(1);

std::wstring Environment(std::wstring_view name) {
  std::wstring key(name);
  const DWORD needed = GetEnvironmentVariableW(key.c_str(), nullptr, 0);
  if (!needed) return {};
  std::wstring value(needed, L'\0');
  const DWORD written = GetEnvironmentVariableW(key.c_str(), value.data(), needed);
  if (!written || written >= needed) return {};
  value.resize(written);
  return Trim(value);
}

int StatsPort() {
  const std::wstring raw = Environment(L"CHATTER_STATS_API_PORT");
  if (raw.empty()) return 49123;
  try {
    const int value = std::stoi(raw);
    return value > 0 && value <= 65535 ? value : 49123;
  } catch (...) {
    return 49123;
  }
}

std::vector<std::string> ExtractJsonObjects(std::string& buffer) {
  std::vector<std::string> out;
  size_t scan = 0;
  while (scan < buffer.size()) {
    const size_t start = buffer.find('{', scan);
    if (start == std::string::npos) {
      buffer.clear();
      break;
    }
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    bool complete = false;
    for (size_t i = start; i < buffer.size(); ++i) {
      const char c = buffer[i];
      if (inString) {
        if (escaped) escaped = false;
        else if (c == '\\') escaped = true;
        else if (c == '"') inString = false;
        continue;
      }
      if (c == '"') {
        inString = true;
      } else if (c == '{') {
        ++depth;
      } else if (c == '}') {
        if (--depth == 0) {
          out.emplace_back(buffer.substr(start, i - start + 1));
          scan = i + 1;
          complete = true;
          break;
        }
      }
    }
    if (!complete) {
      if (start > 0) buffer.erase(0, start);
      return out;
    }
  }
  if (scan > 0 && scan <= buffer.size()) buffer.erase(0, scan);
  if (buffer.size() > kMaxStatsBuffer) buffer.clear();
  return out;
}

template <typename T>
bool Assign(T& field, T value) {
  if (field == value) return false;
  field = std::move(value);
  return true;
}

int Count(const json::Value& value) {
  const int n = value.asInt(-1);
  return n >= 0 && value.asDouble() == n ? n : -1;
}

std::wstring CarName(const json::Value& loadout) {
  // Loadout is ordered by product slot. A missing body isn't a license to use the decal.
  auto body = Trim(loadout[0].asString());
  if (body.empty()) return {};
  const auto lower = ToLower(body);
  std::wstring_view key(lower);
  if (key.starts_with(L"body_")) {
    key.remove_prefix(5);
    body.erase(0, 5);
  }
  if (key.empty() || key == L"none" || key == L"unknown") return {};
  // Several common bodies ship under internal codenames, including the API's body_grain.
  static constexpr struct { std::wstring_view asset, name; } aliases[] = {
      {L"grain", L"Fennec"}, {L"musclecar", L"Dominus"}, {L"musclecar2", L"Dominus GT"},
      {L"force", L"Breakout"}, {L"vanquish", L"Merc"}, {L"orion", L"Paladin"},
      {L"torch", L"X-Devil"}, {L"rhino", L"Road Hog"}, {L"spark", L"Gizmo"},
      {L"torment", L"Hotshot"}, {L"import", L"Takumi"}, {L"o2", L"Octane ZSR"},
      {L"melonpan", L"Nissan Skyline"}, {L"sourdough", L"Jäger 619"}};
  for (const auto& alias : aliases)
    if (key == alias.asset) return std::wstring(alias.name);
  bool capitalize = true;
  for (auto& c : body) {
    if (c == L'_') c = L' ';
    if (capitalize) c = static_cast<wchar_t>(std::towupper(c));
    capitalize = c == L' ';
  }
  return body;
}

std::wstring PercentEncode(std::wstring_view text) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::wstring out;
  for (unsigned char c : WideToUtf8(text)) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<wchar_t>(c));
    } else {
      out.push_back(L'%');
      out.push_back(static_cast<wchar_t>(kHex[c >> 4]));
      out.push_back(static_cast<wchar_t>(kHex[c & 15]));
    }
  }
  return out;
}

// Bots and split-screen guests report ids such as "Unknown|0|0"; PsyNet has no skills for them.
bool IsRankableId(std::wstring_view primaryId) {
  const size_t separator = primaryId.find(L'|');
  return separator != std::wstring_view::npos && separator > 0 &&
         ToLower(primaryId.substr(0, separator)) != L"unknown";
}

// Both Target and event references normally carry only Name, TeamNum and Shortcut.
// Never guess among duplicate display names or match someone on the other team.
bool MatchesReference(const json::Value& ref, int team, std::wstring_view name, int shortcut) {
  if (team != Count(ref[L"TeamNum"]) || name.empty() || name != ref[L"Name"].asString()) return false;
  const int wanted = Count(ref[L"Shortcut"]);
  return wanted < 0 || shortcut < 0 || wanted == shortcut;
}

// Car telemetry can be present for teammates too. Only the live camera identifies
// the account; after that, follow its roster entry rather than a different POV.
struct LocalView {
  int team = -1;
  bool viewingAccount = false;
};

LocalView ResolveLocalView(const json::Value& game, const json::Value& players,
                           std::wstring& account, int previousTeam) {
  if (game[L"bSpectator"].asBool() || game[L"bIsSpectator"].asBool() ||
      game[L"bSpectating"].asBool()) return {};

  const auto& target = game[L"Target"];
  const bool active = target.isObject() && game[L"bHasTarget"].asBool(true);
  const int team = Count(target[L"TeamNum"]);
  const int shortcut = Count(target[L"Shortcut"]);
  const auto name = target[L"Name"].asString();
  const auto id = target[L"PrimaryId"].asString();
  const bool byId = IsRankableId(id);
  const bool canMatch = active && (!target.has(L"TeamNum") || team == 0 || team == 1) &&
                        (byId || !name.empty() || shortcut > 0);
  const json::Value* viewed = nullptr;
  const json::Value* owner = nullptr;
  bool ambiguous = false;
  for (const auto& p : players.items()) {
    const int side = Count(p[L"TeamNum"]);
    if (side != 0 && side != 1) continue;
    if (!account.empty() && p[L"PrimaryId"].asString() == account) {
      if (owner) return {};
      owner = &p;
    }
    if (!canMatch || (team >= 0 && side != team)) continue;
    if (byId && p[L"PrimaryId"].asString() != id) continue;
    if (!name.empty() && p[L"Name"].asString() != name) continue;
    if (shortcut > 0 && Count(p[L"Shortcut"]) != shortcut &&
        (p.has(L"Shortcut") || (name.empty() && !byId))) continue;
    if (viewed) ambiguous = true;
    viewed = &p;
  }
  if (ambiguous) viewed = nullptr;
  if (!account.empty()) {
    if (!owner) return {};
    return {Count((*owner)[L"TeamNum"]), owner == viewed};
  }
  if (!viewed) {
    // Some packets provide only an explicit camera team. Never interpret the
    // default empty player reference (empty name, zero shortcut) as Blue.
    if (game[L"bHasTarget"].asBool() && (team == 0 || team == 1) &&
        !target.has(L"Name") && !target.has(L"Shortcut") && !target.has(L"PrimaryId"))
      return {team, false};
    return {};
  }
  const int side = Count((*viewed)[L"TeamNum"]);
  if (previousTeam >= 0 && previousTeam != side) return {};
  auto primary = (*viewed)[L"PrimaryId"].asString();
  if (IsRankableId(primary)) account = std::move(primary);
  return {side, !account.empty()};
}

OpponentPlayer* EventPlayer(std::vector<OpponentPlayer>& roster, const json::Value& ref) {
  OpponentPlayer* match = nullptr;
  for (auto& p : roster) {
    if (!MatchesReference(ref, p.teamNum, p.name, p.shortcut)) continue;
    if (match) return nullptr;
    match = &p;
  }
  return match;
}

std::wstring WinInetError(DWORD error) {
  wchar_t* text = nullptr;
  const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                      FORMAT_MESSAGE_IGNORE_INSERTS;
  const DWORD n = FormatMessageW(flags, nullptr, error, 0,
                                 reinterpret_cast<wchar_t*>(&text), 0, nullptr);
  std::wstring result = n && text ? Trim(text) : (L"WinINet error " + std::to_wstring(error));
  if (text) LocalFree(text);
  return result;
}

bool SplitHttpsUrl(const std::wstring& url, std::wstring* host, INTERNET_PORT* port,
                   std::wstring* path) {
  URL_COMPONENTSW parts{};
  parts.dwStructSize = sizeof(parts);
  parts.dwHostNameLength = static_cast<DWORD>(-1);
  parts.dwUrlPathLength = static_cast<DWORD>(-1);
  parts.dwExtraInfoLength = static_cast<DWORD>(-1);
  if (!InternetCrackUrlW(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS)
    return false;
  host->assign(parts.lpszHostName, parts.dwHostNameLength);
  path->assign(parts.lpszUrlPath, parts.dwUrlPathLength);
  if (parts.dwExtraInfoLength) path->append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  if (path->empty()) *path = L"/";
  *port = parts.nPort ? parts.nPort : INTERNET_DEFAULT_HTTPS_PORT;
  return !host->empty();
}

}  // namespace

int OpponentPlayer::accuracy() const {
  if (goals < 0 || shots <= 0) return -1;
  const auto percent = (100LL * goals + shots / 2) / shots;
  return percent <= INT_MAX ? static_cast<int>(percent) : -1;
}

OpponentContext::OpponentContext() : rankConfig_(LoadRankConfig()) {
  state_.rankLookupConfigured = !rankConfig_.endpoint.empty();
  state_.rankSource = rankConfig_.host;
  state_.status = L"Waiting for Rocket League Stats API";
}

OpponentContext::~OpponentContext() { Stop(); }

OpponentContext::RankConfig OpponentContext::LoadRankConfig() {
  RankConfig out;
  out.endpoint = Environment(L"CHATTER_RANK_API_URL");
  if (out.endpoint.empty()) out.endpoint = Trim(net::kOpponentRankApiEndpoint);
  out.apiKey = Environment(L"CHATTER_RANK_API_KEY");
  std::wstring path;
  INTERNET_PORT port = 0;
  if (!SplitHttpsUrl(out.endpoint, &out.host, &port, &path)) {
    LogWarn(L"game", L"Rank API URL must be a valid HTTPS URL; rank lookup disabled");
    return {};
  }
  return out;
}

void OpponentContext::Start(HWND notifyWindow) {
  if (worker_.joinable()) return;
  notifyWindow_ = notifyWindow;
  stopping_ = false;
  worker_ = std::thread(&OpponentContext::WorkerMain, this);
  if (!rankConfig_.endpoint.empty()) rankWorker_ = std::thread(&OpponentContext::RankWorkerMain, this);
}

void OpponentContext::Stop() {
  {
    std::lock_guard lock(mutex_);
    stopping_ = true;
    rankPending_ = false;
  }
  rankCv_.notify_all();
  // Closing the WinINet session is the documented way to abort a blocking request.
  if (void* session = rankSession_.exchange(nullptr)) InternetCloseHandle(static_cast<HINTERNET>(session));
  const uintptr_t raw = activeSocket_.exchange(kInvalidSocketValue, std::memory_order_acq_rel);
  if (raw != kInvalidSocketValue) shutdown(static_cast<SOCKET>(raw), SD_BOTH);
  if (worker_.joinable()) worker_.join();
  if (rankWorker_.joinable()) rankWorker_.join();
  notifyWindow_ = nullptr;
  SetConnected(false, L"Waiting for Rocket League Stats API");
}

void OpponentContext::SetCompareOwnMmr(bool enabled) {
  std::lock_guard lock(mutex_);
  if (!Assign(compareOwnMmr_, enabled)) return;
  if (!enabled && Assign(state_.localMmr, -1)) PublishLocked();
  if (localTargetKnown_ && !state_.opponents.empty()) RequestRankRefreshLocked();
}

OpponentSnapshot OpponentContext::Snapshot() const {
  std::lock_guard lock(mutex_);
  return state_;
}

std::optional<OpponentPlayer> OpponentContext::Resolve(OpponentTarget target) const {
  std::lock_guard lock(mutex_);
  return ResolveFromSnapshot(state_, target);
}

std::optional<OpponentPlayer> OpponentContext::ResolveFromSnapshot(
    const OpponentSnapshot& snap, OpponentTarget target) {
  if (target == OpponentTarget::None || snap.opponents.empty()) return std::nullopt;
  const auto byIndex = [&](size_t index) -> std::optional<OpponentPlayer> {
    return index < snap.opponents.size() ? std::optional<OpponentPlayer>(snap.opponents[index])
                                         : std::nullopt;
  };
  // Unknown is never zero. Strict comparisons keep the first roster entry on ties.
  const auto best = [&](auto metric, bool highest) -> std::optional<OpponentPlayer> {
    const OpponentPlayer* selected = nullptr;
    decltype(metric(snap.opponents.front())) value{};
    for (const auto& p : snap.opponents) {
      const auto candidate = metric(p);
      if (candidate < 0) continue;
      if (!selected || (highest ? candidate > value : candidate < value)) {
        selected = &p;
        value = candidate;
      }
    }
    if (selected) return *selected;
    return std::nullopt;
  };
  switch (target) {
    case OpponentTarget::Opponent1: return byIndex(0);
    case OpponentTarget::Opponent2: return byIndex(1);
    case OpponentTarget::Opponent3: return byIndex(2);
    case OpponentTarget::LowestRanked:
    case OpponentTarget::HighestRanked:
      return best([](const auto& p) { return p.mmr; }, target == OpponentTarget::HighestRanked);
    case OpponentTarget::LowestScore:
    case OpponentTarget::HighestScore:
      return best([](const auto& p) { return p.score; }, target == OpponentTarget::HighestScore);
    case OpponentTarget::MostShotsNoGoals:
      return best([](const auto& p) { return p.goals == 0 && p.shots > 0 ? p.shots : -1; }, true);
    case OpponentTarget::FewestTouches:
      return best([](const auto& p) { return p.touches; }, false);
    case OpponentTarget::MostDemos:
      return best([](const auto& p) { return p.demos; }, true);
    case OpponentTarget::LastScorer:
    case OpponentTarget::LastCrossbar:
      for (const auto& p : snap.opponents)
        if (target == OpponentTarget::LastScorer ? p.lastScorer : p.lastCrossbar) return p;
      break;
    case OpponentTarget::BiggestRankGap:
      if (snap.localMmr < 0) break;
      return best([&](const auto& p) {
        return p.mmr >= 0 ? std::abs(p.mmr - snap.localMmr) : -1;
      }, true);
    case OpponentTarget::WorstAccuracy:
      // Compare the ratios, not the rounded display percentages.
      return best([](const auto& p) {
        return p.goals >= 0 && p.shots > 0 ? static_cast<double>(p.goals) / p.shots : -1.0;
      }, false);
    case OpponentTarget::Random:
    case OpponentTarget::None:
    case OpponentTarget::Count: break;
  }
  return std::nullopt;
}

std::wstring OpponentContext::OpponentKey(const OpponentPlayer& player) {
  // Bots can share a PrimaryId, so the display name is part of the identity.
  return player.primaryId + L'\n' + player.name;
}

std::optional<size_t> OpponentContext::PickRandomOpponent(const OpponentSnapshot& snapshot,
                                                          std::wstring_view current,
                                                          std::wstring_view previous,
                                                          int (*draw)(int count)) {
  const auto& roster = snapshot.opponents;
  if (roster.empty()) return std::nullopt;
  std::vector<size_t> pool;
  for (size_t i = 0; i < roster.size(); ++i) {
    const auto key = OpponentKey(roster[i]);
    if (!current.empty() && key == current) return i;
    if (key != previous) pool.push_back(i);
  }
  if (pool.empty()) return 0;  // the only opponent is the previous one
  const int picked = draw(static_cast<int>(pool.size()));
  return pool[static_cast<size_t>(std::clamp(picked, 0, static_cast<int>(pool.size()) - 1))];
}

std::wstring OpponentContext::RankNameFromTier(int tier) {
  static constexpr const wchar_t* kRanks[] = {
      L"Unranked", L"Bronze I", L"Bronze II", L"Bronze III", L"Silver I", L"Silver II",
      L"Silver III", L"Gold I", L"Gold II", L"Gold III", L"Platinum I", L"Platinum II",
      L"Platinum III", L"Diamond I", L"Diamond II", L"Diamond III", L"Champion I",
      L"Champion II", L"Champion III", L"Grand Champion I", L"Grand Champion II",
      L"Grand Champion III", L"Supersonic Legend"};
  if (tier < 0 || tier >= static_cast<int>(std::size(kRanks))) return {};
  return kRanks[tier];
}

std::wstring OpponentContext::RankShortName(std::wstring_view rankName) {
  if (rankName.empty()) return {};
  const auto lower = ToLower(rankName);
  if (lower == L"unranked") return L"Unranked";
  if (lower.find(L"supersonic legend") != std::wstring::npos) return L"SSL";
  struct Prefix { const wchar_t* longName; const wchar_t* shortName; };
  static constexpr Prefix kPrefixes[] = {
      {L"grand champion", L"GC"}, {L"champion", L"C"}, {L"diamond", L"D"},
      {L"platinum", L"P"}, {L"gold", L"G"}, {L"silver", L"S"}, {L"bronze", L"B"}};
  for (const auto& p : kPrefixes) {
    const std::wstring prefix = p.longName;
    if (!StartsWith(lower, prefix)) continue;
    std::wstring suffix = Trim(std::wstring(rankName.substr(prefix.size())));
    return std::wstring(p.shortName) + (suffix.empty() ? L"" : suffix);
  }
  return std::wstring(rankName);
}

void OpponentContext::PublishLocked() {
  ++state_.revision;
  if (notifyWindow_) PostMessageW(notifyWindow_, WM_CHATTER_EVENT,
                                 static_cast<WPARAM>(ChatterEvent::OpponentContextChanged), 0);
}

void OpponentContext::SetConnected(bool connected, std::wstring status) {
  std::lock_guard lock(mutex_);
  bool changed = Assign(state_.statsConnected, connected);
  if (!connected && (changed || state_.localTeamKnown || !state_.matchGuid.empty() ||
                     state_.playlistId || replay_ || state_.timeSeconds >= 0)) {
    ResetMatchLocked();
    changed = true;
  }
  if (!status.empty()) changed |= Assign(state_.status, std::move(status));
  if (changed) PublishLocked();
}

void OpponentContext::ResetMatchLocked() {
  OpponentSnapshot clean;
  clean.statsConnected = state_.statsConnected;
  clean.rankLookupConfigured = state_.rankLookupConfigured;
  clean.rankSource = std::move(state_.rankSource);
  clean.revision = state_.revision;
  state_ = std::move(clean);
  localPrimaryId_.clear();
  localTargetKnown_ = false;
  replay_ = false;
  stateAt_ = {};
  kickoffPending_ = false;
  kickoffAt_ = {};
  ++rankGeneration_;
  rankPending_ = false;
}

void OpponentContext::ProcessPacket(std::string_view text) {
  std::wstring parseError;
  const auto root = json::parse(text, &parseError);
  if (!root.isObject()) return;
  const auto event = root[L"Event"].asString();
  if (event != L"UpdateState" && event != L"GoalScored" && event != L"CrossbarHit" &&
      event != L"ClockUpdatedSeconds" && event != L"MatchCreated" && event != L"MatchDestroyed" &&
      event != L"GoalReplayStart" && event != L"GoalReplayEnd" && event != L"PlayerLeft" &&
      event != L"MatchEnded" && event != L"RoundStarted") return;
  // Avoid a deep DOM copy on each telemetry tick; only encoded Data needs decoding.
  const auto& raw = root[L"Data"];
  json::Value decoded;
  if (!raw.isObject() && !(event == L"MatchDestroyed" && raw.isNull())) {
    decoded = DecodeStatsApiPayload(root, &parseError);
    if (!parseError.empty()) {
      LogWarn(L"game", L"Stats API %ls: %ls", event.c_str(), parseError.c_str());
      return;
    }
  }
  const auto& data = raw.isObject() ? raw : decoded;
  std::lock_guard lock(mutex_);
  if (event == L"UpdateState") {
    UpdateStateLocked(data);
    return;
  }

  auto guid = data[L"MatchGuid"].asString();
  if (event != L"MatchCreated" && !guid.empty() && !state_.matchGuid.empty() &&
      guid != state_.matchGuid) return;
  if (event == L"MatchCreated" || event == L"MatchDestroyed") {
    const bool created = event == L"MatchCreated";
    const auto* status = created ? L"Waiting to identify your team" : L"Match ended";
    if (!created) guid.clear();
    if (state_.status == status && state_.matchGuid == guid && !state_.localTeamKnown &&
        !state_.playlistId && state_.timeSeconds < 0 && state_.goalSpeedKph < 0) return;
    ResetMatchLocked();
    state_.matchGuid = std::move(guid);
    state_.status = status;
    PublishLocked();
    return;
  }
  if (event == L"GoalReplayStart" || event == L"GoalReplayEnd") {
    replay_ = event == L"GoalReplayStart";
    return;
  }
  if (event == L"MatchEnded") {
    // Offline matches carry no id, and only the first report for this match counts.
    if (guid.empty() || guid != state_.matchGuid || state_.matchEnded) return;
    state_.matchEnded = true;
    PublishLocked();
    if (notifyWindow_) PostMessageW(notifyWindow_, WM_CHATTER_EVENT,
                                   static_cast<WPARAM>(ChatterEvent::MatchEnded), 0);
    return;
  }
  if (event == L"RoundStarted") {
    // The active state begins after a kickoff countdown; only live online matches count.
    if (guid.empty() || guid != state_.matchGuid || state_.matchEnded || replay_ ||
        !state_.localTeamKnown || state_.playlistId == 0 || state_.playlistId == kOnlineFreePlay)
      return;
    kickoffPending_ = true;
    kickoffAt_ = std::chrono::steady_clock::now();
    return;
  }
  if (!state_.localTeamKnown) return;
  if (event == L"PlayerLeft") {
    const auto id = data[L"PrimaryId"].asString();
    const auto name = data[L"PlayerName"].asString();
    if (!id.empty() && id == localPrimaryId_) {
      ResetMatchLocked();
      state_.status = L"Waiting to identify your team";
    } else {
      if (!std::erase_if(state_.opponents, [&](const auto& p) {
            return p.primaryId == id && (IsRankableId(id) || (!name.empty() && name == p.name));
          })) return;
      if (state_.opponents.empty()) state_.status = L"No opponents in the live roster";
      state_.rankStatus.clear();
      RequestRankRefreshLocked();
    }
    PublishLocked();
    return;
  }
  if (replay_ || data[L"bReplay"].asBool()) return;
  bool changed = false;
  if (event == L"ClockUpdatedSeconds") {
    const int time = Count(data[L"TimeSeconds"]);
    if (time < 0) return;
    changed = Assign(state_.timeSeconds, time);
    changed |= Assign(state_.overtime, data[L"bOvertime"].asBool());
  } else {
    const bool goal = event == L"GoalScored";
    auto* player = EventPlayer(state_.opponents,
                               goal ? data[L"Scorer"] : data[L"BallLastTouch"][L"Player"]);
    // A teammate or an unidentifiable player supersedes the previous opponent, too.
    for (auto& p : state_.opponents)
      changed |= Assign(goal ? p.lastScorer : p.lastCrossbar, &p == player);
    if (goal) {
      const double speed = data[L"GoalSpeed"].asDouble(-1);
      // One Unreal unit is one centimetre. Multiply before dividing to preserve half ties.
      const double kph = std::round(speed * 36.0 / 1000.0);
      changed |= Assign(state_.goalSpeedKph, speed >= 0 && kph <= INT_MAX ? static_cast<int>(kph) : -1);
    } else if (player && player->crossbarHits < INT_MAX) {
      ++player->crossbarHits;
      changed = true;
    }
  }
  if (changed) PublishLocked();
}

void OpponentContext::UpdateStateLocked(const json::Value& data) {
  const auto& players = data[L"Players"];
  const auto& game = data[L"Game"];
  if (!players.isArray() || !game.isObject()) return;
  auto guid = data[L"MatchGuid"].asString();
  const bool replay = game[L"bReplay"].asBool();
  // Goal replays during a live match keep its id; a replay of another match is not live.
  const int playlistId = replay && guid != state_.matchGuid ? 0 : game[L"PlaylistId"].asInt(0);
  bool changed = state_.matchGuid != guid || state_.playlistId != playlistId;
  if (changed) {
    ResetMatchLocked();
    state_.matchGuid = std::move(guid);
    state_.playlistId = playlistId;
    state_.status = L"Waiting to identify your team";
  }
  stateAt_ = std::chrono::steady_clock::now();
  // Goal replays can rewind the scoreboard and switch POV. Keep the last live frame.
  replay_ = replay;
  if (replay_) {
    if (changed) PublishLocked();
    return;
  }

  const auto [team, identified] = ResolveLocalView(game, players, localPrimaryId_, state_.localTeam);
  const bool teamChanged = Assign(state_.localTeam, team);
  state_.localTeamKnown = team >= 0;
  changed |= teamChanged;
  const bool refresh = Assign(localTargetKnown_, identified) && compareOwnMmr_;
  if (refresh || teamChanged) changed |= Assign(state_.localMmr, -1);
  changed |= Assign(state_.timeSeconds, Count(game[L"TimeSeconds"]));
  changed |= Assign(state_.overtime, game[L"bOvertime"].asBool());
  int ours = -1, theirs = -1;
  if (team >= 0) {
    for (const auto& entry : game[L"Teams"].items()) {
      const int number = Count(entry[L"TeamNum"]);
      if (number == team) ours = Count(entry[L"Score"]);
      if (number == 1 - team) theirs = Count(entry[L"Score"]);
    }
  }
  changed |= Assign(state_.ourScore, ours);
  changed |= Assign(state_.theirScore, theirs);

  // Keep existing records (including event counters and ranks) in roster order. Only
  // additions/removals need rank work, not reordering or changes to live statistics.
  auto& roster = state_.opponents;
  size_t used = 0;
  bool rosterChanged = teamChanged;
  if (team >= 0 && PlaylistHasOpponents(playlistId)) {
    for (const auto& value : players.items()) {
      if (Count(value[L"TeamNum"]) != 1 - team) continue;
      auto name = value[L"Name"].asString();
      if (name.empty()) continue;
      auto id = value[L"PrimaryId"].asString();
      // A team change may arrive before the next POV. Never queue our ID as an opponent.
      if (!id.empty() && id == localPrimaryId_) continue;
      const auto next = roster.begin() + used;
      const auto existing = std::find_if(next, roster.end(), [&](const auto& p) {
        return p.teamNum == 1 - team && p.primaryId == id && p.name == name;
      });
      if (existing == roster.end()) {
        auto& p = *roster.emplace(next);
        p.name = std::move(name);
        p.primaryId = std::move(id);
        p.teamNum = 1 - team;
        p.crossbarHits = 0;
        rosterChanged = true;
      } else if (existing != next) {
        std::iter_swap(next, existing);
        changed = true;
      }
      auto& p = roster[used++];
      p.shortcut = Count(value[L"Shortcut"]);
      changed |= Assign(p.score, Count(value[L"Score"]));
      changed |= Assign(p.goals, Count(value[L"Goals"]));
      changed |= Assign(p.shots, Count(value[L"Shots"]));
      changed |= Assign(p.saves, Count(value[L"Saves"]));
      changed |= Assign(p.assists, Count(value[L"Assists"]));
      changed |= Assign(p.touches, Count(value[L"Touches"]));
      changed |= Assign(p.demos, Count(value[L"Demos"]));
      changed |= Assign(p.car, CarName(value[L"Loadout"]));
    }
  }
  if (used != roster.size()) {
    roster.resize(used);
    rosterChanged = true;
  }
  if (rosterChanged || !state_.localTeamKnown) {
    if (team < 0) {
      if (state_.status != L"Waiting to identify your team") {
        state_.status = L"Waiting to identify your team";
        changed = true;
      }
    } else if (!roster.empty()) {
      state_.status = L"Live opponent roster ready";
    } else if (!PlaylistHasOpponents(playlistId)) {
      state_.status = PlaylistName(playlistId) + L" has no opponents · start a match to load names";
    } else {
      state_.status = L"No opponents in the live roster";
    }
  }
  if (rosterChanged) {
    state_.rankStatus.clear();
    changed = true;
  }
  if (changed) PublishLocked();
  if (rosterChanged || refresh) RequestRankRefreshLocked();
}

bool OpponentContext::ApplySkills(std::string_view responseJson, int playlistId,
                                  OpponentPlayer* player) {
  const int rankPlaylist = RankPlaylist(playlistId);
  if (!player || !rankPlaylist) return false;
  std::wstring parseError;
  const auto root = json::parse(responseJson, &parseError);
  const auto& playlists = root[L"playlists"];
  if (!parseError.empty() || !playlists.isArray()) return false;
  // A player with no entry has never played this playlist: clear any rank carried over
  // from a previous playlist rather than show it under the wrong mode.
  player->mmr = player->tier = player->division = -1;
  player->rank.clear();
  player->rankShort.clear();
  for (const auto& entry : playlists.items()) {
    if (!entry.isObject() || entry[L"id"].asInt(-1) != rankPlaylist) continue;
    // Rounding the missing-value sentinel toward zero would make this player the lowest target.
    const double mmr = entry[L"mmr"].asDouble(-1.0);
    if (mmr >= 0 && mmr <= INT_MAX) player->mmr = static_cast<int>(mmr + 0.5);
    player->tier = entry[L"tier"].asInt(-1);
    player->division = entry[L"division"].asInt(-1);
    player->rank = RankNameFromTier(player->tier);
    player->rankShort = RankShortName(player->rank);
    return true;
  }
  return false;
}

void OpponentContext::RequestRankRefreshLocked() {
  ++rankGeneration_;
  rankPending_ = !rankConfig_.endpoint.empty() && !state_.opponents.empty();
  if (rankPending_) rankCv_.notify_one();
}

void OpponentContext::RefreshRanks() {
  std::vector<std::wstring> ids;
  int playlistId;
  uint64_t generation;
  size_t opponentCount;
  {
    std::lock_guard lock(mutex_);
    if (state_.opponents.empty()) return;
    generation = rankGeneration_;
    playlistId = state_.playlistId;
    if (!RankPlaylist(playlistId)) {
      if (Assign(state_.rankStatus, L"Ranks are not tracked in " + PlaylistName(playlistId)))
        PublishLocked();
      return;
    }
    for (const auto& p : state_.opponents)
      if (IsRankableId(p.primaryId)) ids.push_back(p.primaryId);
    opponentCount = ids.size();
    if (compareOwnMmr_ && localTargetKnown_) ids.push_back(localPrimaryId_);
  }

  size_t found = 0, failed = 0;
  std::wstring lastError;
  for (size_t i = 0; i < ids.size(); ++i) {
    const auto& id = ids[i];
    const bool local = i == opponentCount;
    {
      std::lock_guard lock(mutex_);
      // Opting out, disconnecting or changing the roster invalidates queued IDs.
      if (stopping_ || generation != rankGeneration_) return;
    }
    auto& cached = skillCache_[id];
    const auto now = std::chrono::steady_clock::now();
    const bool fresh = cached.fetched != std::chrono::steady_clock::time_point{} &&
                       now - cached.fetched < (cached.ok ? kSkillCacheTtl : kSkillRetryAfter);
    if (!fresh) {
      std::wstring error;
      const bool ok = FetchSkills(id, generation, &cached.body, &error);
      if (!ok) {
        std::lock_guard lock(mutex_);
        if (stopping_ || generation != rankGeneration_) return;
        if (!local) lastError = std::move(error);
      }
      cached.ok = ok;
      cached.fetched = std::chrono::steady_clock::now();
    }
    if (!local) {
      if (cached.ok) ++found;
      else ++failed;
    }
    // Apply hits as well as new responses: a single cached body covers all playlists.
    OpponentPlayer skill;
    if (cached.ok) ApplySkills(cached.body, playlistId, &skill);
    std::lock_guard lock(mutex_);
    if (stopping_ || generation != rankGeneration_) return;
    bool changed = false;
    if (local) {
      changed = Assign(state_.localMmr, skill.mmr);
    } else {
      for (auto& p : state_.opponents) {
        if (p.primaryId != id) continue;
        changed |= Assign(p.mmr, skill.mmr);
        changed |= Assign(p.tier, skill.tier);
        changed |= Assign(p.division, skill.division);
        changed |= Assign(p.rank, skill.rank);
        changed |= Assign(p.rankShort, skill.rankShort);
      }
    }
    if (changed) PublishLocked();
  }
  std::lock_guard lock(mutex_);
  if (stopping_ || generation != rankGeneration_) return;
  auto status = failed == 0
      ? L"Ranks loaded for " + std::to_wstring(found) + L" opponent" + (found == 1 ? L"" : L"s")
      : L"Ranks loaded for " + std::to_wstring(found) + L", failed for " + std::to_wstring(failed) +
            (lastError.empty() ? L"" : L" · " + lastError);
  if (Assign(state_.rankStatus, std::move(status))) PublishLocked();
}

bool OpponentContext::FetchSkills(const std::wstring& primaryId, uint64_t generation,
                                  std::string* body, std::wstring* error) const {
  const auto session = static_cast<HINTERNET>(rankSession_.load());
  if (!session) {
    *error = L"rank lookup stopped";
    return false;
  }
  const std::wstring url = rankConfig_.endpoint +
                           (rankConfig_.endpoint.find(L'?') == std::wstring::npos ? L"?" : L"&") +
                           L"playerId=" + PercentEncode(primaryId);
  std::wstring headers = L"Accept: application/json\r\n";
  if (!rankConfig_.apiKey.empty()) headers += L"Authorization: Bearer " + rankConfig_.apiKey + L"\r\n";
  {
    // Authorize immediately before dispatch, never holding the UI lock during network I/O.
    std::lock_guard lock(mutex_);
    if (stopping_ || generation != rankGeneration_) return false;
  }
  HINTERNET request = InternetOpenUrlW(session, url.c_str(), headers.c_str(),
                                       static_cast<DWORD>(headers.size()),
                                       INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD |
                                           INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_UI,
                                       0);
  if (!request) {
    *error = WinInetError(GetLastError());
    return false;
  }
  DWORD status = 0, statusSize = sizeof(status);
  HttpQueryInfoW(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &statusSize, nullptr);
  std::string response;
  std::array<char, 8192> buffer{};
  bool ok = true;
  for (;;) {
    DWORD got = 0;
    if (!InternetReadFile(request, buffer.data(), static_cast<DWORD>(buffer.size()), &got)) {
      *error = WinInetError(GetLastError());
      ok = false;
      break;
    }
    if (!got) break;
    if (response.size() + got > kMaxRankResponse) {
      *error = L"rank API response is too large";
      ok = false;
      break;
    }
    response.append(buffer.data(), got);
  }
  InternetCloseHandle(request);
  if (!ok) return false;
  if (status < 200 || status >= 300) {
    *error = L"rank API returned HTTP " + std::to_wstring(status);
    return false;
  }
  *body = std::move(response);
  return true;
}

void OpponentContext::RankWorkerMain() {
  HINTERNET session = InternetOpenW(kUserAgent, INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
  if (!session) {
    {
      std::lock_guard lock(mutex_);
      state_.rankStatus = L"Rank lookup unavailable: " + WinInetError(GetLastError());
      PublishLocked();
    }
    return;
  }
  DWORD timeout = 5000;
  InternetSetOptionW(session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(session, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
  rankSession_.store(session);
  for (;;) {
    {
      std::unique_lock lock(mutex_);
      rankCv_.wait(lock, [&] { return stopping_ || rankPending_; });
      if (stopping_) break;
      rankPending_ = false;
    }
    RefreshRanks();
  }
  // Stop() normally closes the session first; close it here when it has not.
  if (void* open = rankSession_.exchange(nullptr)) InternetCloseHandle(static_cast<HINTERNET>(open));
}

void OpponentContext::WorkerMain() {
  WSADATA wsa{};
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
    SetConnected(false, L"Winsock initialization failed");
    return;
  }
  const int port = StatsPort();
  while (!stopping_) {
    SOCKET socketHandle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socketHandle == INVALID_SOCKET) break;
    activeSocket_.store(static_cast<uintptr_t>(socketHandle), std::memory_order_release);
    DWORD timeout = 500;
    setsockopt(socketHandle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<u_short>(port));
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    if (connect(socketHandle, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
      activeSocket_.store(kInvalidSocketValue, std::memory_order_release);
      closesocket(socketHandle);
      SetConnected(false, L"Waiting for Stats API on 127.0.0.1:" + std::to_wstring(port));
      for (int i = 0; i < 10 && !stopping_; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }
    SetConnected(true, L"Stats API connected · waiting for match data");
    LogInfo(L"game", L"Connected to Rocket League Stats API on port %d", port);
    std::string stream;
    std::array<char, 16384> recvBuffer{};
    while (!stopping_) {
      const int count = recv(socketHandle, recvBuffer.data(), static_cast<int>(recvBuffer.size()), 0);
      if (count > 0) {
        stream.append(recvBuffer.data(), static_cast<size_t>(count));
        for (const auto& packet : ExtractJsonObjects(stream)) ProcessPacket(packet);
        continue;
      }
      if (count == 0) break;
      const int socketError = WSAGetLastError();
      if (socketError == WSAETIMEDOUT || socketError == WSAEWOULDBLOCK) continue;
      break;
    }
    activeSocket_.store(kInvalidSocketValue, std::memory_order_release);
    closesocket(socketHandle);
    if (!stopping_) SetConnected(false, L"Stats API disconnected; reconnecting");
  }
  const uintptr_t raw = activeSocket_.exchange(kInvalidSocketValue, std::memory_order_acq_rel);
  if (raw != kInvalidSocketValue) closesocket(static_cast<SOCKET>(raw));
  WSACleanup();
}

}  // namespace chatter::game
