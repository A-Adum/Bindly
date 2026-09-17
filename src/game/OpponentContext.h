// Chatter - live Rocket League opponent context.
//
// Names / platform ids come only from Rocket League's documented local Stats API.
// Rank lookup is an optional HTTPS provider and is deliberately isolated here so the
// quick-chat path never depends on a reverse-engineered game API or game memory.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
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
  std::optional<OpponentPlayer> Resolve(OpponentTarget target) const;
  static std::optional<OpponentPlayer> ResolveFromSnapshot(const OpponentSnapshot& snapshot,
                                                           OpponentTarget target);

  // Pure helpers kept public for smoke tests and template/UI formatting.
  static std::wstring RankNameFromTier(int tier);
  static std::wstring RankShortName(std::wstring_view rankName);
  static std::wstring PlaylistName(int playlistId);

 private:
  struct RankConfig {
    std::wstring endpoint;
    std::wstring apiKey;
  };

  void WorkerMain();
  void SetConnected(bool connected, std::wstring status = {});
  void ProcessPacket(std::string_view jsonText);
  void Publish();
  void ClearMatch(std::wstring status);
  void MaybeRefreshRanks();
  bool FetchRanks(std::vector<OpponentPlayer>* players, int playlistId, std::wstring* error) const;

  static RankConfig LoadRankConfig();

  RankConfig rankConfig_;
  mutable std::mutex mutex_;
  OpponentSnapshot state_;
  HWND notifyWindow_ = nullptr;
  std::thread worker_;
  std::atomic<bool> stopping_{false};
  std::atomic<uintptr_t> activeSocket_{static_cast<uintptr_t>(~uintptr_t{0})};
  uint64_t rosterFingerprint_ = 0;
};

}  // namespace chatter::game
