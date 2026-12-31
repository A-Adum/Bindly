// Run the live radial path without installing hooks, looking for a game or sending desktop input.
#include "chat/DirectChat.h"
#include "chat/QuickChatManager.h"
#include "core/Logger.h"
#include <cassert>
#include <chrono>
#include <vector>

using namespace chatter;
namespace chatter::game {
struct OpponentContextTestAccess {
  static void Feed(OpponentContext& context, std::string_view json) { context.ProcessPacket(json); }
  static void LoadRank(OpponentContext& c) {
    c.skillCache_[L"Epic|rival|0"] = {R"({"playlists":[{"id":11,"tier":13,"mmr":900}]})",
                                     std::chrono::steady_clock::now(), true};
    c.RefreshRanks();
  }
};
}
namespace {
const HWND gameWindow = reinterpret_cast<HWND>(1);
enum class Fault { None, RejectOnce, RejectAlways, Partial, AltTab, ShiftTap, ShiftHeld, Cancel, RejectEnter, RejectOpen };
Fault fault;
bool focused;
std::vector<WORD> downs;
unsigned rejected;
uint64_t waited;
using Clock = std::chrono::steady_clock;
Clock::time_point opened, first;
QuickChatManager* worker;
}
namespace chatter {
RocketLeagueWindow::~RocketLeagueWindow() = default;
HWND RocketLeagueWindow::Window() { return gameWindow; }
HWND TestForegroundWindow() { return focused ? gameWindow : nullptr; }
// This test covers typing. The real functions would read this PC's install and reach its game.
namespace direct {
Install Load(const std::wstring&) { return {}; }
std::string Command(const Install&, ChatChannel, std::wstring_view) { return {}; }
SendResult Send(int, std::string_view) { return SendResult::Unavailable; }
}
namespace input_api {
HKL Layout(HWND) { return nullptr; }
bool Foreground(HWND target) { return target == TestForegroundWindow(); }
bool Down(int vk) {
  return vk == VK_SHIFT && opened != Clock::time_point{} &&
         (fault == Fault::ShiftHeld || (fault == Fault::ShiftTap && waited < 80));
}
bool CapsLock() { return false; }
wchar_t WithCapsLock(UINT, bool, HKL) { return 0; }
UINT Scan(UINT vk, HKL) { return vk; }
SHORT Map(wchar_t, HKL) { return -1; }
uint64_t Now() { return waited; }
void Pause(DWORD ms) { waited += ms; }
UINT Send(UINT count, INPUT* events) {
  const auto& key = events[0].ki;
  if (key.dwFlags & KEYEVENTF_KEYUP) return count;
  const bool text = key.dwFlags & KEYEVENTF_UNICODE;
  if ((text && (fault == Fault::RejectAlways || (fault == Fault::RejectOnce && !rejected))) ||
      (fault == Fault::RejectOpen && opened == Clock::time_point{}) ||
      (fault == Fault::RejectEnter && key.wVk == VK_RETURN)) {
    ++rejected;
    SetLastError(ERROR_ACCESS_DENIED);
    return 0;
  }
  if (opened == Clock::time_point{}) {
    opened = Clock::now();
    if (fault == Fault::AltTab) focused = false;
    if (fault == Fault::Cancel) worker->CancelCurrent(true);
  } else if (text && first == Clock::time_point{}) first = Clock::now();
  if (text && fault == Fault::Partial) count = 1;
  for (UINT i = 0; i < count; ++i) {
    const auto& k = events[i].ki;
    if (!(k.dwFlags & KEYEVENTF_KEYUP)) downs.push_back(text ? k.wScan : k.wVk);
  }
  return count;
}
}
}

int main() {
  ConfigManager config;
  config.config() = MakeDefaultConfig();
  ProfileManager profiles(config);
  RocketLeagueWindow window;
  game::OpponentContext opponents;
  QuickChatManager chat(config, profiles, window, opponents);
  worker = &chat;
  auto& settings = config.settings();
  settings.typingMode = TypingMode::Unicode;
  settings.focusStabilityMs = settings.sendDelayMs = settings.charDelayMs = 0;
  settings.adaptiveTyping = settings.randomizeTyping = false;
  auto& slot = *profiles.FindSlot(1);
  slot.messages = {L"q\U0001F680"};
  slot.opponentTarget = OpponentTarget::None;
  slot.smartRules.clear();
  chat.Start(nullptr);
  auto run = [&](Fault failure, const wchar_t* expected) {
    Logger::Get().Clear();
    fault = failure;
    focused = true;
    rejected = 0;
    opened = first = {};
    waited = 0;
    downs.clear();
    chat.ClearCooldowns();
    assert(chat.Trigger(1, TriggerSource::Radial).accepted);
    if (settings.chatOpenDelayMs == 150) assert(!chat.Trigger(1, TriggerSource::Radial).accepted);
    const auto deadline = GetTickCount64() + 3500;
    while (chat.Status().busy && GetTickCount64() < deadline) Sleep(2);
    assert(!chat.Status().busy);
    std::wstring log;
    for (const auto& entry : Logger::Get().Recent()) log += entry.message + L"\n";
    assert(log.find(slot.messages.front()) == std::wstring::npos);
    assert(log.find(expected) != std::wstring::npos);
  };
  for (auto channel : {ChatChannel::All, ChatChannel::Team, ChatChannel::Party}) {
    slot.channel = channel;
    run(Fault::None, L"stage=complete");
    const WORD opener = channel == ChatChannel::All ? 'T' : channel == ChatChannel::Team ? 'Y' : 'U';
    assert(downs == std::vector<WORD>({opener, 'q', 0xD83D, 0xDE80, VK_RETURN}));
    assert(first - opened >= std::chrono::milliseconds(150));
    const auto report = chat.LastSend();
    assert(report.sent && report.channel == channel && report.unicode == 2 && report.message == slot.messages.front());
    // Trying again during the cooldown must not turn a good send into a failed check.
    assert(!chat.Trigger(1, TriggerSource::Radial).accepted && chat.LastSend().id == report.id);
  }
  {
    const auto before = chat.LastSend().id;
    settings.quickChatEnabled = false;
    assert(!chat.Trigger(1, TriggerSource::Radial).accepted);
    settings.quickChatEnabled = true;
    const auto report = chat.LastSend();
    assert(report.id > before && !report.sent && report.reason == BlockReasonText(BlockReason::MasterDisabled));
  }
  settings.chatOpenDelayMs = 0;
  run(Fault::RejectOnce, L"retries=1 recovered=1");
  assert(rejected == 1 && downs == std::vector<WORD>({'U', 'q', 0xD83D, 0xDE80, VK_RETURN}));
  run(Fault::RejectAlways, L"stage=type");
  assert(rejected == 2 && downs == std::vector<WORD>({'U'}));
  settings.retryFailedKeystroke = false;
  run(Fault::RejectAlways, L"stage=type");
  assert(rejected == 1 && downs.size() == 1);
  settings.retryFailedKeystroke = true;
  run(Fault::Partial, L"1/2");
  assert(downs == std::vector<WORD>({'U', 'q'}));
  run(Fault::RejectOpen, L"stage=open");
  assert(rejected == 1 && downs.empty());
  assert(!chat.LastSend().sent && !chat.LastSend().reason.empty());
  run(Fault::RejectEnter, L"stage=enter");
  assert(rejected == 1 && downs.size() == 4);
  run(Fault::ShiftTap, L"stage=complete");
  assert(waited >= 80 && downs.back() == VK_RETURN);
  run(Fault::ShiftHeld, L"stage=type");
  assert(waited == 300 && downs.size() == 1);
  settings.chatOpenDelayMs = 250;
  run(Fault::None, L"stage=complete");
  assert(first - opened >= std::chrono::milliseconds(250));
  for (auto failure : {Fault::AltTab, Fault::Cancel}) {
    run(failure, L"stage=");
    assert(downs == std::vector<WORD>({'U'}));
  }

  // No unpreviewed live line may go out, even if a missing stat arrives on release.
  slot.channel = ChatChannel::All;
  slot.opponentTarget = OpponentTarget::LowestScore;
  slot.messages = {L"{name}: {score}"};
  settings.chatOpenDelayMs = 0;
  chat.ClearCooldowns();
  downs.clear();
  assert(!chat.PreviewSlot(1).valid);
  auto feed = [&](int score, int time, const char* id) {
    game::OpponentContextTestAccess::Feed(opponents,
        std::string(R"({"Event":"UpdateState","Data":{"MatchGuid":"m","Game":{"PlaylistId":11,)"
                    R"("bHasTarget":true,"Target":{"TeamNum":0},"TimeSeconds":)") +
        std::to_string(time) + R"(},"Players":[{"TeamNum":1,"Name":"Rival","Shortcut":2,"PrimaryId":")" +
        id + R"(","Goals":0,"Shots":5,"Score":)" + std::to_string(score) + "}]}}");
  };
  feed(10, 98, "Epic|one|0");
  assert(chat.Trigger(1, TriggerSource::Radial).reason == BlockReason::PreviewChanged);
  assert(chat.PreviewSlot(1).text == L"Rival: 10");
  feed(11, 98, "Epic|one|0");
  assert(chat.Trigger(1, TriggerSource::Radial).reason == BlockReason::PreviewChanged);
  assert(chat.PreviewSlot(1).text == L"Rival: 11");
  feed(11, 98, "Epic|two|0");  // Identical display name and score, different player.
  assert(chat.Trigger(1, TriggerSource::Radial).reason == BlockReason::PreviewChanged);
  assert(downs.empty());
  assert(chat.PreviewSlot(1).text == L"Rival: 11");
  feed(11, 97, "Epic|two|0");  // An unrelated tick must not block the selected line.
  run(Fault::None, L"stage=complete");
  assert(downs == std::vector<WORD>({'T','R','i','v','a','l',':',' ','1','1',VK_RETURN}));
  slot.messages.clear();
  slot.smartRules = {{SmartRuleCondition::ScoreAtMost, 11, 0, {L"{score} points?"}}};
  assert(chat.PreviewSlot(1).text == L"11 points?");
  feed(12, 96, "Epic|two|0");
  assert(chat.Trigger(1, TriggerSource::Radial).reason == BlockReason::DynamicTargetUnavailable);
  assert(!chat.PreviewSlot(1).valid);
  chat.ReleaseAllPreviews();
  const size_t liveWheel = profiles.AddLiveStatsRoastWheel();
  const auto* wheel = profiles.FindWheel(liveWheel);
  assert(wheel && wheel->slots.size() == kRadialSectorCount);
  for (const auto& sector : wheel->slots) {
    const auto preview = chat.PreviewSlot(sector.id);
    const bool ready = sector.opponentTarget == OpponentTarget::MostShotsNoGoals ||
                       sector.opponentTarget == OpponentTarget::LowestScore ||
                       sector.opponentTarget == OpponentTarget::WorstAccuracy;
    assert(preview.valid == ready);
  }
  // Two observed opponents qualify for all eight sectors, without a rank lookup.
  using game::OpponentContextTestAccess;
  OpponentContextTestAccess::Feed(opponents, R"({"Event":"UpdateState","Data":{"MatchGuid":"m",
    "Game":{"PlaylistId":11,"bHasTarget":true,"Target":{"TeamNum":0},"TimeSeconds":63},
    "Players":[{"Name":"Rival","TeamNum":1,"PrimaryId":"Epic|two|0","Shortcut":2,"Score":12,
                "Goals":0,"Shots":5,"Demos":3,"Touches":2,"Saves":1,"Assists":0},
               {"Name":"Scorer","TeamNum":1,"PrimaryId":"Epic|three|0","Shortcut":3,"Score":150,
                "Goals":1,"Shots":1,"Demos":0,"Touches":10,"Saves":0,"Assists":0}]}})");
  OpponentContextTestAccess::Feed(opponents, R"({"Event":"CrossbarHit","Data":{"MatchGuid":"m",
    "BallLastTouch":{"Player":{"Name":"Rival","Shortcut":2,"TeamNum":1}}}})");
  OpponentContextTestAccess::Feed(opponents, R"({"Event":"GoalScored","Data":{"MatchGuid":"m",
    "Scorer":{"Name":"Scorer","Shortcut":3,"TeamNum":1},"GoalSpeed":2000}})");
  for (const auto& sector : wheel->slots) {
    const auto preview = chat.PreviewSlot(sector.id);
    assert(preview.valid && preview.text.find(L'{') == std::wstring::npos);
    const bool scorer = sector.opponentTarget == OpponentTarget::HighestScore ||
                        sector.opponentTarget == OpponentTarget::LastScorer;
    assert(preview.text.find(scorer ? L"Scorer" : L"Rival") != std::wstring::npos);
  }
  OpponentContextTestAccess::Feed(opponents, R"({"Event":"MatchDestroyed","Data":{"MatchGuid":"m"}})");
  for (const auto& sector : wheel->slots) assert(!chat.PreviewSlot(sector.id).valid);
  const auto* ranks = profiles.FindWheel(profiles.AddRankRoastsWheel());
  assert(ranks);
  OpponentContextTestAccess::Feed(opponents, R"({"Event":"UpdateState","Data":{"MatchGuid":"ranked",
    "Game":{"PlaylistId":11,"bHasTarget":true,"Target":{"Name":"Self","TeamNum":0,"Shortcut":2}},
    "Players":[{"Name":"Mate","TeamNum":0,"PrimaryId":"Steam|1|0","Shortcut":1,"Boost":90},
               {"Name":"Self","TeamNum":0,"PrimaryId":"Steam|2|0","Shortcut":2,"bHasCar":true},
               {"Name":"Rival","TeamNum":1,"PrimaryId":"Epic|rival|0","Shortcut":3}]}})");
  OpponentContextTestAccess::LoadRank(opponents);
  const auto whiff = chat.PreviewSlot(ranks->slots.back().id);
  assert(whiff.valid && whiff.text.starts_with(L"Rival,") && whiff.text.find(L"Diamond") != std::wstring::npos);
  chat.Stop();
}
