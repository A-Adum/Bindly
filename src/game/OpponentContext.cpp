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
#include "core/Json.h"
#include "core/Logger.h"
#include "core/StringUtil.h"
#include "game/StatsApiPayload.h"
#include "net/OpponentRankConfig.h"

namespace chatter::game {
namespace {

constexpr uintptr_t kInvalidSocketValue = static_cast<uintptr_t>(INVALID_SOCKET);
constexpr size_t kMaxStatsBuffer = 2 * 1024 * 1024;
constexpr size_t kMaxRankResponse = 2 * 1024 * 1024;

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

std::wstring FirstString(const json::Value& value,
                         std::initializer_list<std::wstring_view> keys) {
  for (auto key : keys) {
    if (value[key].isString()) {
      auto text = Trim(value[key].asString());
      if (!text.empty()) return text;
    }
  }
  return {};
}

int FirstInt(const json::Value& value, std::initializer_list<std::wstring_view> keys,
             int fallback = -1) {
  for (auto key : keys) if (value[key].isNumber()) return value[key].asInt(fallback);
  return fallback;
}

const json::Value* PlayerArray(const json::Value& root) {
  if (root.isArray()) return &root;
  if (root[L"players"].isArray()) return &root[L"players"];
  if (root[L"data"].isArray()) return &root[L"data"];
  if (root[L"data"][L"players"].isArray()) return &root[L"data"][L"players"];
  return nullptr;
}

const json::Value* PlaylistEntry(const json::Value& player, int playlistId) {
  const json::Value* arrays[] = {&player[L"playlists"], &player[L"skills"], &player[L"ranks"]};
  for (const auto* list : arrays) {
    if (!list->isArray()) continue;
    for (const auto& entry : list->items()) {
      const int id = FirstInt(entry, {L"playlistId", L"playlist_id", L"playlist", L"id"});
      if (id == playlistId) return &entry;
    }
  }
  return nullptr;
}

void ApplyRankObject(OpponentPlayer& out, const json::Value& value) {
  out.mmr = FirstInt(value, {L"mmr", L"rating", L"skill", L"skillRating"}, out.mmr);
  out.tier = FirstInt(value, {L"tier", L"tierId", L"tier_id"}, out.tier);
  out.division = FirstInt(value, {L"division", L"divisionId", L"division_id"}, out.division);
  auto rank = FirstString(value, {L"rank", L"rankName", L"rank_name", L"tierName", L"tier_name"});
  if (!rank.empty()) out.rank = std::move(rank);
  auto shortRank = FirstString(value, {L"rankShort", L"rank_short", L"shortRank", L"short_rank"});
  if (!shortRank.empty()) out.rankShort = std::move(shortRank);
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
  state_.status = L"Waiting for Rocket League Stats API";
}

OpponentContext::~OpponentContext() { Stop(); }

OpponentContext::RankConfig OpponentContext::LoadRankConfig() {
  RankConfig out;
  out.endpoint = Environment(L"CHATTER_RANK_API_URL");
  if (out.endpoint.empty()) out.endpoint = Trim(net::kOpponentRankApiEndpoint);
  out.apiKey = Environment(L"CHATTER_RANK_API_KEY");
  if (!out.endpoint.empty() && !StartsWith(ToLower(out.endpoint), L"https://")) {
    LogWarn(L"game", L"CHATTER_RANK_API_URL must use HTTPS; rank lookup disabled");
    out.endpoint.clear();
    out.apiKey.clear();
  }
  return out;
}

void OpponentContext::Start(HWND notifyWindow) {
  if (worker_.joinable()) return;
  notifyWindow_ = notifyWindow;
  stopping_ = false;
  worker_ = std::thread(&OpponentContext::WorkerMain, this);
}

void OpponentContext::Stop() {
  stopping_ = true;
  const uintptr_t raw = activeSocket_.exchange(kInvalidSocketValue, std::memory_order_acq_rel);
  if (raw != kInvalidSocketValue) shutdown(static_cast<SOCKET>(raw), SD_BOTH);
  if (worker_.joinable()) worker_.join();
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
    case OpponentTarget::None: break;
  }
  return std::nullopt;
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

std::wstring OpponentContext::PlaylistName(int playlistId) {
  switch (playlistId) {
    case 10: return L"1v1";
    case 11: return L"2v2";
    case 13: return L"3v3";
    case 27: return L"Hoops";
    case 28: return L"Rumble";
    case 29: return L"Dropshot";
    case 30: return L"Snow Day";
    default: return playlistId > 0 ? (L"Playlist " + std::to_wstring(playlistId)) : L"Unknown playlist";
  }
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
    const std::wstring newStatus = teamKnown
        ? (roster.empty() ? L"No opponents in the live roster" : L"Live opponent roster ready")
        : L"Waiting to identify your team";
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
  if (rosterChanged) MaybeRefreshRanks();
}

void OpponentContext::MaybeRefreshRanks() {
  if (rankConfig_.endpoint.empty()) return;
  std::vector<OpponentPlayer> players;
  int playlistId = 0;
  {
    std::lock_guard lock(mutex_);
    players = state_.opponents;
    playlistId = state_.playlistId;
  }
  if (players.empty() || playlistId <= 0) return;

  std::wstring error;
  if (!FetchRanks(&players, playlistId, &error)) {
    {
      std::lock_guard lock(mutex_);
      state_.status = error.empty() ? L"Rank lookup failed" : (L"Roster ready · " + error);
    }
    Publish();
    return;
  }
  {
    std::lock_guard lock(mutex_);
    // A slow request must never apply ranks to a new match / playlist.
    if (state_.playlistId != playlistId || state_.opponents.size() != players.size()) return;
    for (size_t i = 0; i < players.size(); ++i) {
      if (state_.opponents[i].primaryId != players[i].primaryId) return;
    }
    state_.opponents = std::move(players);
    state_.status = L"Live opponent ranks ready";
  }
  Publish();
}

bool OpponentContext::FetchRanks(std::vector<OpponentPlayer>* players, int playlistId,
                                 std::wstring* error) const {
  if (!players || players->empty() || rankConfig_.endpoint.empty()) return false;
  std::wstring host, path;
  INTERNET_PORT port = 0;
  if (!SplitHttpsUrl(rankConfig_.endpoint, &host, &port, &path)) {
    if (error) *error = L"rank API URL is invalid";
    return false;
  }

  auto requestBody = json::Value::Object();
  requestBody.set(L"playlistId", json::Value(playlistId));
  auto list = json::Value::Array();
  for (const auto& player : *players) {
    auto item = json::Value::Object();
    item.set(L"primaryId", json::Value(player.primaryId));
    item.set(L"name", json::Value(player.name));
    list.push(std::move(item));
  }
  requestBody.set(L"players", std::move(list));
  const std::string body = json::serialize(requestBody, false);

  HINTERNET internet = InternetOpenW(L"Chatter/1.1", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
  if (!internet) {
    if (error) *error = WinInetError(GetLastError());
    return false;
  }
  DWORD timeout = 3500;
  InternetSetOptionW(internet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(internet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
  InternetSetOptionW(internet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
  HINTERNET connection = InternetConnectW(internet, host.c_str(), port, nullptr, nullptr,
                                           INTERNET_SERVICE_HTTP, 0, 0);
  if (!connection) {
    if (error) *error = WinInetError(GetLastError());
    InternetCloseHandle(internet);
    return false;
  }
  HINTERNET request = HttpOpenRequestW(connection, L"POST", path.c_str(), nullptr, nullptr, nullptr,
                                       INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD |
                                           INTERNET_FLAG_NO_CACHE_WRITE,
                                       0);
  if (!request) {
    if (error) *error = WinInetError(GetLastError());
    InternetCloseHandle(connection); InternetCloseHandle(internet);
    return false;
  }
  std::wstring headers = L"Content-Type: application/json\r\nAccept: application/json\r\n";
  if (!rankConfig_.apiKey.empty()) {
    headers += L"Authorization: Bearer " + rankConfig_.apiKey + L"\r\n";
    headers += L"X-API-Key: " + rankConfig_.apiKey + L"\r\n";
  }
  const BOOL sent = HttpSendRequestW(request, headers.c_str(), static_cast<DWORD>(headers.size()),
                                     const_cast<char*>(body.data()), static_cast<DWORD>(body.size()));
  if (!sent) {
    if (error) *error = WinInetError(GetLastError());
    InternetCloseHandle(request); InternetCloseHandle(connection); InternetCloseHandle(internet);
    return false;
  }
  DWORD status = 0, statusSize = sizeof(status);
  HttpQueryInfoW(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &statusSize, nullptr);
  std::string response;
  std::array<char, 8192> buffer{};
  for (;;) {
    DWORD got = 0;
    if (!InternetReadFile(request, buffer.data(), static_cast<DWORD>(buffer.size()), &got)) {
      if (error) *error = WinInetError(GetLastError());
      InternetCloseHandle(request); InternetCloseHandle(connection); InternetCloseHandle(internet);
      return false;
    }
    if (!got) break;
    if (response.size() + got > kMaxRankResponse) {
      if (error) *error = L"rank API response is too large";
      InternetCloseHandle(request); InternetCloseHandle(connection); InternetCloseHandle(internet);
      return false;
    }
    response.append(buffer.data(), got);
  }
  InternetCloseHandle(request); InternetCloseHandle(connection); InternetCloseHandle(internet);
  if (status < 200 || status >= 300) {
    if (error) *error = L"rank API returned HTTP " + std::to_wstring(status);
    return false;
  }

  std::wstring parseError;
  const auto root = json::parse(response, &parseError);
  const auto* array = PlayerArray(root);
  if (!parseError.empty() || !array) {
    if (error) *error = L"rank API returned unexpected JSON";
    return false;
  }

  std::unordered_map<std::wstring, const json::Value*> returned;
  for (const auto& item : array->items()) {
    if (!item.isObject()) continue;
    const std::wstring id = FirstString(item, {L"primaryId", L"playerId", L"player_id", L"id"});
    if (!id.empty()) returned[id] = &item;
  }
  for (auto& player : *players) {
    const auto it = returned.find(player.primaryId);
    if (it == returned.end()) continue;
    ApplyRankObject(player, *it->second);
    if (const auto* playlist = PlaylistEntry(*it->second, playlistId)) ApplyRankObject(player, *playlist);
    if (player.rank.empty() && player.tier >= 0) player.rank = RankNameFromTier(player.tier);
    if (player.rankShort.empty()) player.rankShort = RankShortName(player.rank);
  }
  return true;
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
