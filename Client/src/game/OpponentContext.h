// Chatter - live Rocket League opponent context.
//
// Names / platform ids come only from Rocket League's documented local Stats API.
// Ranks come from an HTTPS PsyNet skill proxy (mmr-api-v2 contract), queried per player id
// on a dedicated thread so a slow lookup never stalls the Stats API stream or quick chats.
#pragma once

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "config/Model.h"

namespace chatter::game {

struct OpponentPlayer {
  std::wstring name;
  std::wstring primaryId;
  int teamNum = -1;
  int mmr = -1;
  int tier = -1;
  int division = -1;  // 0..3 when known
  std::wstring rank;
  std::wstring rankShort;

  bool hasRank() const { return mmr >= 0 || tier >= 0 || !rank.empty(); }
};

struct OpponentSnapshot {
  bool statsConnected = false;
  bool localTeamKnown = false;
  bool rankLookupConfigured = false;
  int localTeam = -1;
  int playlistId = 0;
  std::wstring matchGuid;
  std::vector<OpponentPlayer> opponents;
  std::wstring status;
  std::wstring rankSource;  // rank provider host, empty when lookups are disabled
  std::wstring rankStatus;  // latest rank lookup outcome for the current roster
  uint64_t revision = 0;
};

class OpponentContext {
 public:
  OpponentContext();
  ~OpponentContext();

  OpponentContext(const OpponentContext&) = delete;
  OpponentContext& operator=(const OpponentContext&) = delete;

  void Start(HWND notifyWindow);
  void Stop();

  OpponentSnapshot Snapshot() const;
  bool StatsConnected() const {
    std::lock_guard lock(mutex_);
    return state_.statsConnected;
  }
  // Random has no fixed answer here (nullopt): callers draw it with PickRandomOpponent.
  std::optional<OpponentPlayer> Resolve(OpponentTarget target) const;
  static std::optional<OpponentPlayer> ResolveFromSnapshot(const OpponentSnapshot& snapshot,
                                                           OpponentTarget target);
  // Index of the opponent for a Random target. Keeps `current` while that player is still in
  // the roster, otherwise draws uniformly (draw(n) -> 0..n-1) and avoids `previous` whenever
  // another opponent exists. Players are identified by OpponentKey.
  static std::optional<size_t> PickRandomOpponent(const OpponentSnapshot& snapshot,
                                                  std::wstring_view current, std::wstring_view previous,
                                                  int (*draw)(int count));
  static std::wstring OpponentKey(const OpponentPlayer& player);

  // Pure helpers kept public for smoke tests and template/UI formatting.
  static std::wstring RankNameFromTier(int tier);
  static std::wstring RankShortName(std::wstring_view rankName);
  // Applies a skill-proxy response ({"playlists":[{id,mmr,tier,division}]}) for the rank
  // playlist matching playlistId. False when the playlist has no rank or no entry exists.
  static bool ApplySkills(std::string_view responseJson, int playlistId, OpponentPlayer* player);

 private:
  struct RankConfig {
    std::wstring endpoint;
    std::wstring host;
    std::wstring apiKey;
  };
  struct CachedSkills {
    std::string body;  // last successful response; empty when the player was never found
    std::chrono::steady_clock::time_point fetched{};
    bool ok = false;
  };

  void WorkerMain();
  void RankWorkerMain();
  void SetConnected(bool connected, std::wstring status = {});
  void ProcessPacket(std::string_view jsonText);
  void Publish();
  void ClearMatch(std::wstring status);
  void RequestRankRefresh();
  void RefreshRanks();
  void ApplyCachedRanks(int playlistId);
  bool FetchSkills(const std::wstring& primaryId, std::string* body, std::wstring* error) const;

  static RankConfig LoadRankConfig();

  RankConfig rankConfig_;
  mutable std::mutex mutex_;
  OpponentSnapshot state_;
  HWND notifyWindow_ = nullptr;
  std::thread worker_;
  std::thread rankWorker_;
  std::atomic<bool> stopping_{false};
  std::atomic<uintptr_t> activeSocket_{static_cast<uintptr_t>(~uintptr_t{0})};
  uint64_t rosterFingerprint_ = 0;
  std::mutex rankMutex_;
  std::condition_variable rankCv_;
  bool rankPending_ = false;
  std::atomic<void*> rankSession_{nullptr};  // HINTERNET; closed by Stop() to abort a lookup
  std::unordered_map<std::wstring, CachedSkills> skillCache_;  // rank thread only
};

}  // namespace chatter::game
