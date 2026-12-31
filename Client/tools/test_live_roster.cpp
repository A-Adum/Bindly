// Replay local Stats API packets through the production collector. No sockets, UI or input.
#include "game/OpponentContext.h"
#include "core/Json.h"
#include "core/StringUtil.h"
#include "game/Playlists.h"

#include <cassert>
#include <chrono>
#include <string>

namespace chatter::game {
struct OpponentContextTestAccess {
  static void Feed(OpponentContext& c, std::string_view packet) { c.ProcessPacket(packet); }
  static void Disconnect(OpponentContext& c) { c.SetConnected(false, L"Disconnected"); }
  static void Cache(OpponentContext& c, const wchar_t* id, const char* body) {
    c.skillCache_[id] = {body, std::chrono::steady_clock::now(), true};
  }
  static void Refresh(OpponentContext& c) { c.RefreshRanks(); }
  static bool LookedUp(const OpponentContext& c, const wchar_t* id) { return c.skillCache_.contains(id); }
  static uint64_t Generation(const OpponentContext& c) { return c.rankGeneration_; }
};
}  // namespace chatter::game

namespace {
using namespace chatter;
using namespace chatter::game;
using Access = OpponentContextTestAccess;
using T = OpponentTarget;

constexpr auto me = R"({"Name":"Me","TeamNum":1,"Shortcut":1,"PrimaryId":"Steam|1|0"})";
constexpr auto friendPlayer = R"({"Name":"Friend","TeamNum":1,"Shortcut":2,"PrimaryId":"Steam|2|0"})";
constexpr auto first = R"({"Name":"One","TeamNum":0,"Shortcut":3,"PrimaryId":"Epic|3|0",
  "Score":0,"Goals":0,"Shots":3,"Saves":2,"Assists":1,"Touches":0,"Demos":4,
  "Loadout":["body_grain","Skin_bartees"]})";
constexpr auto second = R"({"Name":"Two","TeamNum":0,"Shortcut":4,"PrimaryId":"Epic|4|0",
  "Score":140,"Goals":2,"Shots":6,"Touches":12,"Demos":1,"Loadout":["Body_Octane"]})";
constexpr auto third = R"({"Name":"Three","TeamNum":0,"Shortcut":5,"PrimaryId":"Unknown|0|0",
  "Goals":0,"Shots":4,"Touches":9,"Demos":0,"Loadout":["None","Skin_Octane"]})";
const std::string roster = std::string(me) + ',' + friendPlayer + ',' + first + ',' + second + ',' + third +
    R"(,{"Name":"Spectator","TeamNum":255,"PrimaryId":"Epic|5|0"})";
constexpr auto target = R"({"TeamNum":1,"Name":"Me","Shortcut":1})";
constexpr auto goal = R"({"MatchGuid":"A","Scorer":{"TeamNum":0,"Name":"Two","Shortcut":4},
  "BallLastTouch":{"Player":{"TeamNum":1,"Name":"Me"}},"GoalSpeed":2015})";
constexpr auto bar = R"({"MatchGuid":"A","BallLastTouch":{"Player":{"TeamNum":0,"Name":"One","Shortcut":3}}})";

void Feed(OpponentContext& c, std::string event, std::string data, bool encoded = false) {
  if (encoded) data = json::serialize(json::Value(Utf8ToWide(data)), false);
  Access::Feed(c, "{\"Event\":\"" + event + "\",\"Data\":" + data + "}");
}

std::string Frame(const std::string& players = roster, int playlist = 11, std::string guid = "A",
                  std::string viewed = target, bool replay = false) {
  return "{\"MatchGuid\":\"" + guid + "\",\"Players\":[" + players + "],\"Game\":{\"PlaylistId\":" +
         std::to_string(playlist) + ",\"bReplay\":" + (replay ? "true" : "false") +
         R"(,"Teams":[{"TeamNum":0,"Score":2},{"TeamNum":1,"Score":3}],"TimeSeconds":74,)"
         R"("bOvertime":false,"bHasTarget":true,"Target":)" + viewed + "}}";
}

void CheckCameraIdentity() {
  OpponentContext c;
  // The local car and a teammate both carry vehicle fields. The camera points
  // at the second player, not the first entry with a car.
  const std::string live = R"({"Name":"Mate","PrimaryId":"Steam|1|0","TeamNum":0,"Shortcut":1,
      "bHasCar":true,"Boost":75,"Speed":1000,"bOnGround":true},
    {"Name":"Local","PrimaryId":"Epic|2|0","TeamNum":0,"Shortcut":2,
      "bHasCar":true,"Boost":0,"Speed":0,"bOnGround":true},
    {"Name":"Opponent","PrimaryId":"Steam|3|0","TeamNum":1,"Shortcut":3})";
  const auto packet = [&](const std::string& game) {
    Feed(c, "UpdateState", R"({"MatchGuid":"match","Players":[)" + live +
         R"(],"Game":{"PlaylistId":11,)" + game + "}}", true);
  };
  packet(R"("bHasTarget":false,"Target":{"TeamNum":0,"Name":"Local","Shortcut":2})");
  assert(!c.Snapshot().localTeamKnown && !c.Resolve(T::Opponent1));
  packet(R"("bHasTarget":true,"Target":{"TeamNum":0,"Name":"","Shortcut":0})");
  assert(!c.Snapshot().localTeamKnown);
  packet(R"("bHasTarget":true,"Target":{"TeamNum":1,"Name":"Local","Shortcut":2})");
  assert(!c.Snapshot().localTeamKnown);
  packet(R"("bHasTarget":true,"Target":{"TeamNum":0,"Name":"Local","Shortcut":2})");
  assert(c.Snapshot().localTeam == 0 && c.Snapshot().opponents.size() == 1);
  assert(c.Resolve(T::Opponent1)->name == L"Opponent");
  Access::Cache(c, L"Steam|3|0", R"({"playlists":[{"id":11,"mmr":800}]})");
  Access::Refresh(c);
  assert(!Access::LookedUp(c, L"Epic|2|0") && !Access::LookedUp(c, L"Steam|1|0"));
  Access::Cache(c, L"Epic|2|0", R"({"playlists":[{"id":11,"mmr":1100}]})");
  c.SetCompareOwnMmr(true);
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == 1100 && !Access::LookedUp(c, L"Steam|1|0"));
  packet(R"("bHasTarget":false)");
  assert(c.Snapshot().localMmr == -1 && c.Resolve(T::Opponent1)->name == L"Opponent");
  packet(R"("Target":{"Name":"Opponent","TeamNum":1,"Shortcut":3})");
  assert(c.Snapshot().localTeam == 0 && c.Resolve(T::Opponent1)->name == L"Opponent");
  packet(R"("bSpectating":true,"Target":{"TeamNum":0,"Name":"Local"})");
  assert(!c.Snapshot().localTeamKnown && !c.Resolve(T::Opponent1));
  packet(R"("Target":{"Shortcut":2})");
  assert(c.Snapshot().localTeam == 0);
  Feed(c, "UpdateState", Frame(std::string(first) +
      R"(,{"Name":"Local","TeamNum":1,"PrimaryId":"Epic|2|0"})", 11, "match", "{}"));
  assert(c.Snapshot().localTeam == 1 && c.Resolve(T::Opponent1)->name == L"One");
  Feed(c, "UpdateState", Frame(friendPlayer, 11, "match", R"({"Name":"Friend","TeamNum":1})"));
  assert(!c.Snapshot().localTeamKnown && !c.Resolve(T::Opponent1));
  Feed(c, "UpdateState", Frame(roster, 11, "next", R"({"Name":"Me"})"));
  assert(c.Snapshot().localTeam == 1 && c.Resolve(T::Opponent1)->name == L"One");
  Feed(c, "UpdateState", Frame(roster, 11, "third", R"({"PrimaryId":"Epic|3|0"})"));
  assert(c.Snapshot().localTeam == 0 && c.Resolve(T::Opponent1)->name == L"Me");
}

void CheckSelectors() {
  OpponentContext c;
  Feed(c, "UpdateState", Frame(), true);
  const auto s = c.Snapshot();
  assert(s.localTeamKnown && s.localTeam == 1 && s.opponents.size() == 3);
  assert(s.ourScore == 3 && s.theirScore == 2 && s.timeSeconds == 74 && !s.overtime);
  const auto& p = s.opponents.front();
  assert(p.score == 0 && p.goals == 0 && p.shots == 3 && p.accuracy() == 0);
  assert(p.saves == 2 && p.assists == 1 && p.touches == 0 && p.demos == 4 && p.crossbarHits == 0);
  assert(p.car == L"Fennec" && s.opponents[1].car == L"Octane" && s.opponents[2].car.empty());
  assert(s.opponents[1].accuracy() == 33 && s.opponents[1].saves == -1 && s.opponents[2].score == -1);
  assert(c.Resolve(T::LowestScore)->name == L"One" && c.Resolve(T::HighestScore)->name == L"Two");
  assert(c.Resolve(T::MostShotsNoGoals)->name == L"Three");
  assert(c.Resolve(T::FewestTouches)->name == L"One" && c.Resolve(T::MostDemos)->name == L"One");
  assert(c.Resolve(T::WorstAccuracy)->name == L"One");  // first of two tied on zero
  assert(!c.Resolve(T::LastScorer) && !c.Resolve(T::LastCrossbar) && !c.Resolve(T::BiggestRankGap));
  const auto generation = Access::Generation(c);
  Feed(c, "UpdateState", Frame());
  assert(c.Snapshot().revision == s.revision);
  const std::string sparse = std::string(me) + R"(,{"Name":"One","TeamNum":0,"PrimaryId":"Epic|3|0",
      "Score":-2,"Shots":0,"Goals":0,"Saves":"0","Touches":0.5,"Loadout":["body_road_hog"]})";
  Feed(c, "UpdateState", Frame(sparse + ',' + second + ',' + third));
  const auto updated = c.Snapshot();
  assert(updated.revision != s.revision && Access::Generation(c) == generation);
  const auto& zero = updated.opponents[0];
  assert(zero.score == -1 && zero.saves == -1 && zero.touches == -1 && zero.demos == -1);
  assert(zero.accuracy() == -1 && zero.car == L"Road Hog");
  assert(c.Resolve(T::WorstAccuracy)->name == L"Three" && c.Resolve(T::FewestTouches)->name == L"Three");
  Feed(c, "UpdateState", Frame(sparse));
  for (auto t : {T::LowestScore, T::HighestScore, T::MostShotsNoGoals, T::FewestTouches,
                 T::MostDemos, T::WorstAccuracy, T::BiggestRankGap}) assert(!c.Resolve(t));

  OpponentSnapshot ties;
  ties.opponents.resize(2);
  auto& a = ties.opponents[0];
  auto& b = ties.opponents[1];
  a.name = L"a";
  b.name = L"b";
  a.goals = 1;
  a.shots = 8;
  assert(a.accuracy() == 13);
  b.shots = 100;
  assert(b.accuracy() == -1);  // missing goals are not a miss
  assert(!OpponentContext::ResolveFromSnapshot(ties, T::MostShotsNoGoals));
  a.goals = b.goals = 1;
  a.shots = 32;
  b.shots = 33;
  assert(a.accuracy() == 3 && b.accuracy() == 3);
  assert(OpponentContext::ResolveFromSnapshot(ties, T::WorstAccuracy)->name == L"b");
  ties.localMmr = 1000;
  a.mmr = 900;
  b.mmr = 1100;
  a.score = b.score = a.touches = b.touches = 0;
  a.demos = b.demos = a.shots = b.shots = 2;
  a.goals = b.goals = 0;
  for (auto t : {T::LowestScore, T::HighestScore, T::MostShotsNoGoals, T::FewestTouches,
                 T::MostDemos, T::WorstAccuracy, T::BiggestRankGap})
    assert(OpponentContext::ResolveFromSnapshot(ties, t)->name == L"a");
}

void CheckEvents() {
  OpponentContext c;
  Feed(c, "UpdateState", Frame());
  Feed(c, "GoalScored", goal, true);
  Feed(c, "CrossbarHit", bar);
  Feed(c, "CrossbarHit", bar, true);
  assert(c.Resolve(T::LastScorer)->name == L"Two" && c.Snapshot().goalSpeedKph == 73);
  assert(c.Resolve(T::LastCrossbar)->name == L"One" && c.Resolve(T::LastCrossbar)->crossbarHits == 2);
  const auto before = c.Snapshot();
  Feed(c, "UpdateState", Frame());
  Feed(c, "GoalScored", R"({"MatchGuid":"old","Scorer":{"TeamNum":0,"Name":"One"}})");
  Feed(c, "MatchDestroyed", R"({"MatchGuid":"old"})");
  Feed(c, "UpdateState", Frame(second, 11, "A", R"({"Name":"Two","TeamNum":0})", true));
  Feed(c, "CrossbarHit", bar);
  Feed(c, "GoalScored", R"({"Scorer":{"TeamNum":0,"Name":"One"}})");
  assert(c.Snapshot().revision == before.revision);
  Feed(c, "GoalReplayEnd", "{}");
  Feed(c, "ClockUpdatedSeconds", R"({"TimeSeconds":3,"bOvertime":true})", true);
  assert(c.Snapshot().timeSeconds == 3 && c.Snapshot().overtime);
  const auto generation = Access::Generation(c);
  Feed(c, "UpdateState", Frame(std::string(me) + ',' + second + ',' + third + ',' + first));
  assert(Access::Generation(c) == generation && c.Resolve(T::LastScorer)->name == L"Two");
  assert(c.Resolve(T::Opponent3)->crossbarHits == 2 && c.Resolve(T::LastCrossbar)->name == L"One");
  Feed(c, "GoalScored", R"({"Scorer":{"TeamNum":1,"Name":"Two"},"GoalSpeed":1000})");
  Feed(c, "CrossbarHit", R"({"BallLastTouch":{"Player":{"Name":"One","TeamNum":1}}})");
  assert(!c.Resolve(T::LastScorer) && !c.Resolve(T::LastCrossbar));
  assert(c.Snapshot().goalSpeedKph == 36 && c.Resolve(T::Opponent3)->crossbarHits == 2);
  Feed(c, "GoalScored", R"({"Scorer":{"Name":"One","TeamNum":0}})");
  assert(c.Resolve(T::LastScorer)->name == L"One" && c.Snapshot().goalSpeedKph == -1);
  Feed(c, "PlayerLeft", R"({"PlayerName":"One","PrimaryId":"Epic|3|0"})");
  assert(!c.Resolve(T::LastScorer) && !c.Resolve(T::Opponent3));
  Feed(c, "UpdateState", Frame(std::string(me) + ',' + first + R"(,{"Name":"One","TeamNum":0,"Shortcut":8})"));
  Feed(c, "CrossbarHit", R"({"BallLastTouch":{"Player":{"Name":"One","TeamNum":0}}})");
  assert(!c.Resolve(T::LastCrossbar));
  Feed(c, "CrossbarHit", bar);
  assert(c.Resolve(T::LastCrossbar)->primaryId == L"Epic|3|0" && c.Resolve(T::Opponent1)->crossbarHits == 1);
}

void CheckPrivacyAndCache() {
  OpponentContext c;
  Access::Cache(c, L"Epic|3|0", R"({"playlists":[{"id":11,"mmr":600,"tier":9},{"id":13,"mmr":1100}]})");
  Access::Cache(c, L"Epic|4|0", R"({"playlists":[{"id":11,"mmr":1150}]})");
  Feed(c, "UpdateState", Frame());
  Access::Refresh(c);  // no worker/session; unapproved IDs must not even enter the cache
  assert(!Access::LookedUp(c, L"Steam|1|0") && !Access::LookedUp(c, L"Steam|2|0"));
  assert(!Access::LookedUp(c, L"Epic|5|0") && !Access::LookedUp(c, L"Unknown|0|0"));
  assert(c.Resolve(T::LowestRanked)->mmr == 600 && c.Resolve(T::HighestRanked)->mmr == 1150);
  assert(!c.Resolve(T::BiggestRankGap));
  Feed(c, "UpdateState", Frame(roster, 11, "A", R"({"Name":"One","TeamNum":0})"));
  Access::Refresh(c);
  assert(c.Snapshot().localTeam == 1 && !Access::LookedUp(c, L"Steam|1|0") && !Access::LookedUp(c, L"Steam|2|0"));
  Feed(c, "UpdateState", Frame(std::string(first) + R"(,{"Name":"Me","PrimaryId":"Steam|1|0","TeamNum":0})",
                                11, "A", "{}"));
  Access::Refresh(c);
  assert(!Access::LookedUp(c, L"Steam|1|0") && !c.Resolve(T::Opponent2));
  Feed(c, "UpdateState", Frame());
  Access::Refresh(c);
  Access::Cache(c, L"Steam|1|0", R"({"playlists":[{"id":11,"mmr":999.6},{"id":13,"mmr":1050}]})");
  const auto off = c.Snapshot();
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == -1 && c.Snapshot().revision == off.revision);
  c.SetCompareOwnMmr(true);
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == 1000 && c.Resolve(T::BiggestRankGap)->name == L"One");
  const auto live = c.Snapshot();
  Feed(c, "UpdateState", Frame());
  c.SetCompareOwnMmr(true);
  Access::Refresh(c);
  assert(c.Snapshot().revision == live.revision);
  for (int i = 0; i < 2; ++i) {
    Feed(c, "UpdateState", Frame(roster, 11, "A", R"({"Name":"Friend","TeamNum":1})"));
    Access::Refresh(c);
    assert(!Access::LookedUp(c, L"Steam|2|0") && c.Snapshot().localMmr == -1);
  }
  Feed(c, "UpdateState", Frame());
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == 1000);
  c.SetCompareOwnMmr(false);
  assert(c.Snapshot().localMmr == -1 && !c.Resolve(T::BiggestRankGap));
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == -1);
  c.SetCompareOwnMmr(true);
  Feed(c, "CrossbarHit", bar);
  Feed(c, "GoalScored", goal);
  Feed(c, "UpdateState", Frame(roster, 13));
  assert(!c.Resolve(T::LowestRanked) && c.Snapshot().localMmr == -1 && !c.Resolve(T::LastCrossbar));
  assert(c.Snapshot().goalSpeedKph == -1 && !c.Resolve(T::LastScorer));
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == 1050 && c.Resolve(T::Opponent1)->mmr == 1100);
  assert(!c.Resolve(T::Opponent2)->hasRank() && c.Resolve(T::BiggestRankGap)->name == L"One");
  Feed(c, "UpdateState", Frame(roster, 6));
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == -1 && !c.Resolve(T::HighestRanked));
  Feed(c, "UpdateState", Frame(roster, 11, "B", target, true));
  assert(!c.Snapshot().localTeamKnown && c.Snapshot().opponents.empty());
  const auto duplicate = roster + R"(,{"TeamNum":1,"Name":"Me","PrimaryId":"Steam|6|0","Shortcut":6})";
  Feed(c, "UpdateState", Frame(duplicate, 11, "B", R"({"Name":"Me","TeamNum":1})"));
  assert(!c.Snapshot().localTeamKnown && !c.Resolve(T::Opponent1));
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == -1 && !Access::LookedUp(c, L"Steam|6|0"));
  Feed(c, "UpdateState", Frame(duplicate, 11, "B"));
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == 1000 && !Access::LookedUp(c, L"Steam|6|0"));
  Feed(c, "UpdateState", Frame(roster, 11, "B", R"({"Name":"One","TeamNum":1})"));
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == -1 && !Access::LookedUp(c, L"Steam|2|0"));
  Feed(c, "UpdateState", R"({"MatchGuid":"C","Game":{"PlaylistId":11,"bIsSpectator":true,
    "bHasTarget":true,"Target":{"TeamNum":1,"Name":"Me"}},"Players":[)" + roster +
    R"(,{"TeamNum":0,"Name":"Watch","PrimaryId":"Steam|7|0","bHasCar":true}]})");
  Access::Refresh(c);
  assert(c.Snapshot().localMmr == -1 && !Access::LookedUp(c, L"Steam|7|0"));
}

void CheckReset() {
  OpponentContext c;
  Feed(c, "UpdateState", Frame());
  Feed(c, "GoalScored", goal);
  Feed(c, "CrossbarHit", bar);
  Feed(c, "UpdateState", Frame(roster, 11, "new"));
  assert(c.Snapshot().goalSpeedKph == -1 && !c.Resolve(T::LastScorer) && !c.Resolve(T::LastCrossbar));
  assert(c.Resolve(T::Opponent1)->crossbarHits == 0);
  Feed(c, "UpdateState", R"({"MatchGuid":"new","Players":[],"Game":{"PlaylistId":11}})");
  assert(c.Snapshot().opponents.empty() && c.Snapshot().ourScore == -1 && c.Snapshot().theirScore == -1);
  assert(c.Snapshot().timeSeconds == -1);
  Feed(c, "UpdateState", Frame());
  Feed(c, "MatchCreated", R"({"MatchGuid":"other"})");
  assert(!c.Snapshot().localTeamKnown && c.Snapshot().opponents.empty());
  Feed(c, "UpdateState", Frame());
  Feed(c, "GoalScored", goal);
  Feed(c, "MatchDestroyed", R"({"MatchGuid":"A"})", true);
  const auto ended = c.Snapshot();
  assert(ended.opponents.empty() && ended.matchGuid.empty() && ended.timeSeconds == -1);
  assert(ended.goalSpeedKph == -1 && ended.ourScore == -1 && ended.theirScore == -1);
  Access::Feed(c, R"({"Event":"MatchDestroyed"})");
  assert(c.Snapshot().revision == ended.revision);
  Feed(c, "UpdateState", Frame());
  Feed(c, "GoalScored", goal);
  Access::Disconnect(c);
  const auto disconnected = c.Snapshot();
  assert(disconnected.opponents.empty() && !disconnected.localTeamKnown && disconnected.matchGuid.empty());
  assert(disconnected.timeSeconds == -1 && disconnected.localMmr == -1 && disconnected.goalSpeedKph == -1);
}

// Auto-queue arms from matchEnded, so it must belong to the live online match only.
void CheckMatchEnded() {
  OpponentContext c;
  Feed(c, "UpdateState", Frame());
  Feed(c, "MatchEnded", R"({"MatchGuid":"other","WinnerTeamNum":1})");
  assert(!c.Snapshot().matchEnded);
  Feed(c, "MatchEnded", R"({"MatchGuid":"A","WinnerTeamNum":1})", true);
  const auto ended = c.Snapshot();
  assert(ended.matchEnded && ended.matchGuid == L"A" && ended.localTeamKnown && ended.playlistId == 11);
  Feed(c, "MatchEnded", R"({"MatchGuid":"A","WinnerTeamNum":1})");
  assert(c.Snapshot().revision == ended.revision);  // reported once
  Feed(c, "UpdateState", Frame());  // the podium keeps streaming the same match
  assert(c.Snapshot().matchEnded);
  Feed(c, "MatchDestroyed", R"({"MatchGuid":"A"})");
  assert(!c.Snapshot().matchEnded);
  Feed(c, "UpdateState", Frame(roster, 11, "next"));
  assert(!c.Snapshot().matchEnded);
  // Offline matches report no id and have nothing to requeue.
  OpponentContext offline;
  Feed(offline, "UpdateState", Frame(roster, 8, ""));
  Feed(offline, "MatchEnded", R"({"MatchGuid":"","WinnerTeamNum":0})");
  assert(!offline.Snapshot().matchEnded);
}

// The mechanics trainer unlocks Online Free Play and live online matches from this id, so it
// must never outlive the session or stay unlocked for offline matches and the podium.
void CheckLivePlaylist() {
  using namespace std::chrono_literals;
  OpponentContext c;
  assert(!c.LiveOnlinePlaylist(1h));
  Feed(c, "UpdateState", Frame(me, kOnlineFreePlay, "F"));
  assert(c.LiveOnlinePlaylist(1h) == kOnlineFreePlay);
  assert(!c.LiveOnlinePlaylist(-1ns));  // updates stopped
  Feed(c, "MatchDestroyed", R"({"MatchGuid":"F"})");
  assert(!c.LiveOnlinePlaylist(1h));
  Feed(c, "UpdateState", Frame(me, kOnlineFreePlay, "F"));
  Feed(c, "UpdateState", Frame(roster, 11, "R"));
  assert(c.LiveOnlinePlaylist(1h) == 11);
  // Offline matches carry no match id.
  Feed(c, "UpdateState", Frame(roster, 8, ""));
  assert(!c.LiveOnlinePlaylist(1h));
  // The podium keeps streaming after MatchEnded; the next match unlocks again.
  Feed(c, "UpdateState", Frame(roster, 11, "R"));
  Feed(c, "MatchEnded", R"({"MatchGuid":"R","WinnerTeamNum":1})");
  assert(!c.LiveOnlinePlaylist(1h));
  Feed(c, "UpdateState", Frame(roster, 11, "S"));
  assert(c.LiveOnlinePlaylist(1h) == 11);
  // A replay of another match is not a live online session.
  Feed(c, "UpdateState", Frame(roster, 11, "T", target, true));
  assert(!c.LiveOnlinePlaylist(1h));
  Feed(c, "UpdateState", Frame(me, kOnlineFreePlay, "F"));
  Access::Disconnect(c);
  assert(!c.LiveOnlinePlaylist(1h));
}
// Kickoff bot arms from RoundStarted, so it must belong to a live online match only.
void CheckKickoff() {
  using namespace std::chrono_literals;
  OpponentContext c;
  assert(!c.TakeKickoff(1h));
  Feed(c, "UpdateState", Frame());
  Feed(c, "RoundStarted", R"({"MatchGuid":"A"})");
  assert(c.TakeKickoff(1h));
  assert(!c.TakeKickoff(1h));  // reported once
  Feed(c, "RoundStarted", R"({"MatchGuid":"other"})");
  assert(!c.TakeKickoff(1h));
  // Offline matches carry no match id.
  Feed(c, "UpdateState", Frame(roster, 8, ""));
  Feed(c, "RoundStarted", R"({"MatchGuid":""})");
  assert(!c.TakeKickoff(1h));
  // Online Free Play is not a kickoff match.
  Feed(c, "UpdateState", Frame(me, kOnlineFreePlay, "F"));
  Feed(c, "RoundStarted", R"({"MatchGuid":"F"})");
  assert(!c.TakeKickoff(1h));
  // The podium and replays are not live kickoffs.
  Feed(c, "UpdateState", Frame());
  Feed(c, "MatchEnded", R"({"MatchGuid":"A","WinnerTeamNum":1})");
  Feed(c, "RoundStarted", R"({"MatchGuid":"A"})");
  assert(!c.TakeKickoff(1h));
  Feed(c, "UpdateState", Frame(roster, 11, "B"));
  Feed(c, "GoalReplayStart", R"({"MatchGuid":"B"})");
  Feed(c, "RoundStarted", R"({"MatchGuid":"B"})");
  assert(!c.TakeKickoff(1h));
  Feed(c, "GoalReplayEnd", "{}");
  Feed(c, "RoundStarted", R"({"MatchGuid":"B"})");
  assert(c.TakeKickoff(1h));
  Feed(c, "RoundStarted", R"({"MatchGuid":"B"})");
  assert(!c.TakeKickoff(-1ns));  // aged out
  assert(!c.TakeKickoff(1h));
  // A destroyed match clears a pending kickoff.
  Feed(c, "UpdateState", Frame(roster, 11, "C"));
  Feed(c, "RoundStarted", R"({"MatchGuid":"C"})");
  Feed(c, "MatchDestroyed", R"({"MatchGuid":"C"})");
  assert(!c.TakeKickoff(1h));
}
}  // namespace

int main() {
  CheckCameraIdentity();
  CheckSelectors();
  CheckEvents();
  CheckPrivacyAndCache();
  CheckReset();
  CheckMatchEnded();
  CheckLivePlaylist();
  CheckKickoff();
}
