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

namespace chatter::json { class Value; }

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
  int score = -1;
  int goals = -1;
  int shots = -1;
  int saves = -1;
  int assists = -1;
  int touches = -1;
  int demos = -1;
  int crossbarHits = -1;
  std::wstring car;
  int shortcut = -1;  // stats event disambiguator, not a persistent player id
  bool lastScorer = false;
  bool lastCrossbar = false;

  int accuracy() const;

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
  int timeSeconds = -1;
  int ourScore = -1;
  int theirScore = -1;
  int goalSpeedKph = -1;
  int localMmr = -1;
  bool overtime = false;
  bool matchEnded = false;  // MatchEnded arrived for matchGuid; cleared when the match changes
};

class OpponentContext {
 public:
  OpponentContext();
  ~OpponentContext();

  OpponentContext(const OpponentContext&) = delete;
  OpponentContext& operator=(const OpponentContext&) = delete;

  void Start(HWND notifyWindow);
  void Stop();
  void SetCompareOwnMmr(bool enabled);

  OpponentSnapshot Snapshot() const;
  bool StatsConnected() const {
    std::lock_guard lock(mutex_);
    return state_.statsConnected;
  }
  // True once per RoundStarted for the live online match; clears after it is taken or ages out.
  bool TakeKickoff(std::chrono::steady_clock::duration maxAge) {
    std::lock_guard lock(mutex_);
    const bool pending =
        kickoffPending_ && std::chrono::steady_clock::now() - kickoffAt_ <= maxAge;
    kickoffPending_ = false;
    return pending;
  }
  // Playlist of the online session the Stats API last streamed, or 0 when none is live: no
  // UpdateState arrived for maxAge, the session has no match id (offline), or the match ended.
  // Updates stop outside a session and the podium keeps streaming after MatchEnded.
  int LiveOnlinePlaylist(std::chrono::steady_clock::duration maxAge) const {
    std::lock_guard lock(mutex_);
    return state_.playlistId && !state_.matchGuid.empty() && !state_.matchEnded &&
                   std::chrono::steady_clock::now() - stateAt_ <= maxAge
               ? state_.playlistId
               : 0;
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
  friend struct OpponentContextTestAccess;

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
  void UpdateStateLocked(const json::Value& data);
  void PublishLocked();
  void ResetMatchLocked();
  void RequestRankRefreshLocked();
  void RefreshRanks();
  bool FetchSkills(const std::wstring& primaryId, uint64_t generation, std::string* body,
                   std::wstring* error) const;

  static RankConfig LoadRankConfig();

  RankConfig rankConfig_;
  mutable std::mutex mutex_;
  OpponentSnapshot state_;
  HWND notifyWindow_ = nullptr;
  std::thread worker_;
  std::thread rankWorker_;
  std::atomic<bool> stopping_{false};
  std::atomic<uintptr_t> activeSocket_{static_cast<uintptr_t>(~uintptr_t{0})};
  bool replay_ = false;
  std::chrono::steady_clock::time_point stateAt_{};  // last UpdateState for state_.playlistId
  bool kickoffPending_ = false;  // RoundStarted arrived for the live online match
  std::chrono::steady_clock::time_point kickoffAt_{};
  bool compareOwnMmr_ = false;
  std::wstring localPrimaryId_;  // never exposed via Snapshot or queued without consent
  bool localTargetKnown_ = false;  // this live view unambiguously identifies the same account
  uint64_t rankGeneration_ = 0;  // invalidate in-flight work on roster, match or consent changes
  std::condition_variable rankCv_;
  bool rankPending_ = false;
  std::atomic<void*> rankSession_{nullptr};  // HINTERNET; closed by Stop() to abort a lookup
  std::unordered_map<std::wstring, CachedSkills> skillCache_;  // rank thread only
};

}  // namespace chatter::game
