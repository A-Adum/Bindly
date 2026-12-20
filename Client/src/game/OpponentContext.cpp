#include <winsock2.h>
#include <ws2tcpip.h>
#include <wininet.h>

#include "game/OpponentContext.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <string_view>
#include <unordered_map>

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

uint64_t HashRoster(int playlistId, int localTeam, const std::vector<OpponentPlayer>& players) {
  uint64_t hash = 1469598103934665603ull;
  auto add = [&](std::wstring_view text) {
    for (wchar_t c : text) {
      hash ^= static_cast<uint64_t>(c);
      hash *= 1099511628211ull;
    }
  };
  hash ^= static_cast<uint64_t>(playlistId + 257); hash *= 1099511628211ull;
  hash ^= static_cast<uint64_t>(localTeam + 7); hash *= 1099511628211ull;
  for (const auto& player : players) {
    add(player.primaryId); add(player.name);
    hash ^= static_cast<uint64_t>(player.teamNum + 3); hash *= 1099511628211ull;
  }
  return hash;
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
    std::lock_guard lock(rankMutex_);
    stopping_ = true;
  }
  rankCv_.notify_all();
  // Closing the WinINet session is the documented way to abort a blocking request.
  if (void* session = rankSession_.exchange(nullptr)) InternetCloseHandle(static_cast<HINTERNET>(session));
  const uintptr_t raw = activeSocket_.exchange(kInvalidSocketValue, std::memory_order_acq_rel);
  if (raw != kInvalidSocketValue) shutdown(static_cast<SOCKET>(raw), SD_BOTH);
  if (worker_.joinable()) worker_.join();
  if (rankWorker_.joinable()) rankWorker_.join();
  notifyWindow_ = nullptr;
}

OpponentSnapshot OpponentContext::Snapshot() const {
  std::lock_guard lock(mutex_);
  return state_;
}

std::optional<OpponentPlayer> OpponentContext::Resolve(OpponentTarget target) const {
  return ResolveFromSnapshot(Snapshot(), target);
}

std::optional<OpponentPlayer> OpponentContext::ResolveFromSnapshot(
    const OpponentSnapshot& snap, OpponentTarget target) {
  if (target == OpponentTarget::None || snap.opponents.empty()) return std::nullopt;
  const auto byIndex = [&](size_t index) -> std::optional<OpponentPlayer> {
    return index < snap.opponents.size() ? std::optional<OpponentPlayer>(snap.opponents[index])
                                         : std::nullopt;
  };
  switch (target) {
    case OpponentTarget::Opponent1: return byIndex(0);
    case OpponentTarget::Opponent2: return byIndex(1);
    case OpponentTarget::Opponent3: return byIndex(2);
    case OpponentTarget::LowestRanked:
    case OpponentTarget::HighestRanked: {
      const OpponentPlayer* best = nullptr;
      for (const auto& player : snap.opponents) {
        if (player.mmr < 0) continue;
        if (!best || (target == OpponentTarget::LowestRanked ? player.mmr < best->mmr
                                                             : player.mmr > best->mmr))
          best = &player;
      }
      return best ? std::optional<OpponentPlayer>(*best) : std::nullopt;
    }
    case OpponentTarget::Random:
    case OpponentTarget::None: break;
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

void OpponentContext::Publish() {
  HWND hwnd = nullptr;
  {
    std::lock_guard lock(mutex_);
    ++state_.revision;
    hwnd = notifyWindow_;
  }
  if (hwnd) PostMessageW(hwnd, WM_CHATTER_EVENT,
                         static_cast<WPARAM>(ChatterEvent::OpponentContextChanged), 0);
}

void OpponentContext::SetConnected(bool connected, std::wstring status) {
  bool changed = false;
  {
    std::lock_guard lock(mutex_);
    changed = state_.statsConnected != connected || (!status.empty() && state_.status != status);
    state_.statsConnected = connected;
    if (!status.empty()) state_.status = std::move(status);
  }
  if (changed) Publish();
}

void OpponentContext::ClearMatch(std::wstring status) {
  {
    std::lock_guard lock(mutex_);
    state_.localTeamKnown = false;
    state_.localTeam = -1;
    state_.playlistId = 0;
    state_.matchGuid.clear();
    state_.opponents.clear();
    state_.status = std::move(status);
    state_.rankStatus.clear();
    rosterFingerprint_ = 0;
  }
  Publish();
}

void OpponentContext::ProcessPacket(std::string_view text) {
  std::wstring parseError;
  const auto root = json::parse(text, &parseError);
  if (!parseError.empty() || !root.isObject()) return;
  const std::wstring event = root[L"Event"].asString();
  if (event == L"MatchDestroyed") {
    ClearMatch(L"Match ended");
    return;
  }
  if (event != L"UpdateState") return;
  // The live TCP API may deliver Data as a JSON-encoded string, even though the
  // documentation shows an object. Rejecting that representation left every
  // opponent selector permanently empty while the socket was "connected".
  const auto data = DecodeStatsApiPayload(root, &parseError);
  if (!parseError.empty()) {
    LogWarn(L"game", L"Stats API UpdateState: %ls", parseError.c_str());
    return;
  }
  const auto& playersValue = data[L"Players"];
  const auto& gameValue = data[L"Game"];
  if (!data.isObject() || !playersValue.isArray() || !gameValue.isObject()) {
    LogWarn(L"game", L"Stats API UpdateState: unexpected Data / Players / Game shape");
    return;
  }

  std::wstring matchGuid = data[L"MatchGuid"].asString();
  const int playlistId = gameValue[L"PlaylistId"].asInt(0);
  const bool replay = gameValue[L"bReplay"].asBool(false);

  int currentLocalTeam = -1;
  std::wstring oldMatch;
  {
    std::lock_guard lock(mutex_);
    oldMatch = state_.matchGuid;
    if (oldMatch == matchGuid) currentLocalTeam = state_.localTeam;
  }
  if (oldMatch != matchGuid) currentLocalTeam = -1;

  // In normal play the viewed target is the local car. Do not update this during goal /
  // history replays, where Rocket League deliberately changes the viewed player.
  if (currentLocalTeam < 0 && !replay && gameValue[L"bHasTarget"].asBool(false)) {
    const int team = gameValue[L"Target"][L"TeamNum"].asInt(-1);
    if (team == 0 || team == 1) currentLocalTeam = team;
  }

  std::vector<OpponentPlayer> roster;
  if (currentLocalTeam == 0 || currentLocalTeam == 1) {
    for (const auto& value : playersValue.items()) {
      if (!value.isObject()) continue;
      const int team = value[L"TeamNum"].asInt(-1);
      if (team < 0 || team == currentLocalTeam) continue;
      OpponentPlayer player;
      player.name = value[L"Name"].asString();
      player.primaryId = value[L"PrimaryId"].asString();
      player.teamNum = team;
      if (player.name.empty()) continue;
      roster.push_back(std::move(player));
    }
  }

  const uint64_t fingerprint = HashRoster(playlistId, currentLocalTeam, roster);
  const bool hasOpponents = !roster.empty();
  bool rosterChanged = false;
  bool stateChanged = false;
  {
    std::lock_guard lock(mutex_);
    // Preserve ranks for unchanged ids while UpdateState refreshes names / ordering.
    std::unordered_map<std::wstring, OpponentPlayer> previous;
    for (const auto& player : state_.opponents) previous.emplace(player.primaryId, player);
    for (auto& player : roster) {
      const auto it = previous.find(player.primaryId);
      if (it != previous.end()) {
        player.mmr = it->second.mmr; player.tier = it->second.tier;
        player.division = it->second.division; player.rank = it->second.rank;
        player.rankShort = it->second.rankShort;
      }
    }
    const bool teamKnown = currentLocalTeam == 0 || currentLocalTeam == 1;
    std::wstring newStatus = L"Waiting to identify your team";
    if (teamKnown && !roster.empty()) newStatus = L"Live opponent roster ready";
    else if (teamKnown && !PlaylistHasOpponents(playlistId))
      newStatus = PlaylistName(playlistId) + L" has no opponents · start a match to load names";
    else if (teamKnown) newStatus = L"No opponents in the live roster";
    rosterChanged = fingerprint != rosterFingerprint_;
    stateChanged = rosterChanged || state_.matchGuid != matchGuid || state_.playlistId != playlistId ||
                   state_.localTeam != currentLocalTeam || state_.localTeamKnown != teamKnown ||
                   state_.status != newStatus;
    state_.matchGuid = std::move(matchGuid);
    state_.playlistId = playlistId;
    state_.localTeam = currentLocalTeam;
    state_.localTeamKnown = teamKnown;
    state_.opponents = std::move(roster);
    state_.status = newStatus;
    rosterFingerprint_ = fingerprint;
  }
  // PacketSendRate can be high; do not repaint or invalidate a locked radial preview on
  // every telemetry tick when the roster/context is unchanged.
  if (stateChanged) Publish();
  if (rosterChanged && hasOpponents) RequestRankRefresh();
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
    player->mmr = static_cast<int>(entry[L"mmr"].asDouble(-1.0) + 0.5);
    player->tier = entry[L"tier"].asInt(-1);
    player->division = entry[L"division"].asInt(-1);
    player->rank = RankNameFromTier(player->tier);
    player->rankShort = RankShortName(player->rank);
    return true;
  }
  return false;
}

void OpponentContext::RequestRankRefresh() {
  if (rankConfig_.endpoint.empty()) return;
  {
    std::lock_guard lock(rankMutex_);
    rankPending_ = true;
  }
  rankCv_.notify_one();
}

void OpponentContext::ApplyCachedRanks(int playlistId) {
  {
    std::lock_guard lock(mutex_);
    // A slow lookup must never apply ranks to a different playlist.
    if (state_.playlistId != playlistId) return;
    for (auto& player : state_.opponents) {
      const auto it = skillCache_.find(player.primaryId);
      if (it != skillCache_.end() && it->second.ok) ApplySkills(it->second.body, playlistId, &player);
    }
  }
  Publish();
}

void OpponentContext::RefreshRanks() {
  std::vector<std::wstring> ids;
  int playlistId = 0;
  {
    std::lock_guard lock(mutex_);
    playlistId = state_.playlistId;
    for (const auto& player : state_.opponents) ids.push_back(player.primaryId);
  }
  if (ids.empty()) return;
  if (!RankPlaylist(playlistId)) {
    {
      std::lock_guard lock(mutex_);
      state_.rankStatus = L"Ranks are not tracked in " + PlaylistName(playlistId);
    }
    Publish();
    return;
  }

  size_t found = 0, failed = 0;
  std::wstring lastError;
  for (const auto& id : ids) {
    if (stopping_) return;
    if (!IsRankableId(id)) continue;
    auto& cached = skillCache_[id];
    const auto now = std::chrono::steady_clock::now();
    const bool fresh = cached.fetched != std::chrono::steady_clock::time_point{} &&
                       now - cached.fetched < (cached.ok ? kSkillCacheTtl : kSkillRetryAfter);
    if (!fresh) {
      std::wstring error;
      std::string body;
      cached.ok = FetchSkills(id, &body, &error);
      cached.fetched = now;
      if (cached.ok) {
        cached.body = std::move(body);
        ApplyCachedRanks(playlistId);
      } else {
        lastError = std::move(error);
      }
    }
    if (cached.ok) ++found;
    else ++failed;
  }
  if (stopping_) return;
  {
    std::lock_guard lock(mutex_);
    if (state_.playlistId != playlistId) return;
    state_.rankStatus = failed == 0
        ? L"Ranks loaded for " + std::to_wstring(found) + L" opponent" + (found == 1 ? L"" : L"s")
        : L"Ranks loaded for " + std::to_wstring(found) + L", failed for " + std::to_wstring(failed) +
              (lastError.empty() ? L"" : L" · " + lastError);
  }
  Publish();
}

bool OpponentContext::FetchSkills(const std::wstring& primaryId, std::string* body,
                                  std::wstring* error) const {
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
    }
    Publish();
    return;
  }
  DWORD timeout = 5000;
  InternetSetOptionW(session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(session, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
  rankSession_.store(session);
  for (;;) {
    {
      std::unique_lock lock(rankMutex_);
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
    if (!stopping_) {
      ClearMatch(L"Stats API disconnected");
      SetConnected(false, L"Stats API disconnected; reconnecting");
    }
  }
  const uintptr_t raw = activeSocket_.exchange(kInvalidSocketValue, std::memory_order_acq_rel);
  if (raw != kInvalidSocketValue) closesocket(static_cast<SOCKET>(raw));
  WSACleanup();
}

}  // namespace chatter::game
