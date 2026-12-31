// Flipkit mechanics trainer: Free Play guard, playback timing, model, storage, Flipkit import,
// Bindly conflicts and the armed worker. No game, devices, log files or real input.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <climits>
#include <cstdio>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "mechanics/FreePlayLog.h"
#include "mechanics/Mechanics.h"
#include "mechanics/Playback.h"
#include "mechanics/Runtime.h"

namespace mk = chatter::mechanics;
using chatter::Hotkey;
using chatter::InputDevice;
namespace Pad = chatter::Pad;

static int checks = 0;
static void Expect(bool value, int line) {
  ++checks;
  if (!value) {
    std::cerr << "test_mechanics failed on line " << line << '\n';
    std::exit(1);
  }
}
#define EXPECT(condition) Expect((condition), __LINE__)

// ------------------------------------------------------------ Free Play guard --
namespace guard {
using mk::freeplay::Parser;
using std::string;
const string header = "Log: Log file open, 25/12/2026 18:22:10\r\nInit: Language extension: INT\r\n";
const string arena = "EuroStadium_Night_P";
const string soccar = "GameInfo_Soccar_TA";
const string tutorial = "GameInfo_Tutorial_TA";
const string tags = "?Game=TAGame." + soccar + "?GameTags=Freeplay";
const string endLoad = "[0013.09] Log: ########### Finished loading level: 0.33 seconds\r\n";
string Level(const string& url, const string& cls = soccar, const string& world = arena, const string& mode = "Offline") {
  return "[0012.10] DevNet: Browse: " + url + "\r\n[0012.25] Log: LoadMap: " + url +
         "\r\n[0012.55] DevOnline: PsyNet Flush Start TimeoutSeconds=0.250000\r\n"
         "[0012.76] Log: Game class is '" +
         cls + "'\r\n[0013.00] Log: Bringing World " + world + ".TheWorld up for play (0) at 2026.12.25-18.22.23\r\n" +
         (mode.empty() ? "" : "[0013.02] ScriptLog: MatchTypeClass=(MatchType_" + mode + "_TA)\r\n") + endLoad;
}
Parser Parse(const string& bytes) {
  Parser state;
  state.Append(bytes);
  return state;
}
string Wide(const string& s, bool bom) {
  string out = bom ? "\xff\xfe" : "";
  for (char c : s) {
    out.push_back(c);
    out.push_back(0);
  }
  return out;
}
void Run() {
  const string train = header + Level(arena + tags + "?Offline?Playtest");
  const string menu = "[0014.48] Log: LoadMap: MENU_Main_p?closed\r\n";
  EXPECT(Parse(train).Ready(14));
  EXPECT(!Parse(train).Ready(9));
  EXPECT(Parse(train).Ready(1813));
  EXPECT(!Parse(train).Ready(1814));
  // The records after the map URL can stay in the game's buffer for minutes.
  for (const char* cut : {"[0012.55]", "Game class", "[0013.00]", "MatchTypeClass", "[0013.09]"})
    EXPECT(Parse(train.substr(0, train.find(cut))).Ready(14));
  EXPECT(!Parse(train.substr(0, train.find("[0012.25]"))).Ready(14));
  EXPECT(!Parse(train.substr(0, train.find("?Offline"))).Ready(14));
  EXPECT(Parse(header + Level(arena + "?Game=TAGame." + tutorial + "?GameTags=Training", tutorial, arena, "Tutorial"))
             .Ready(13));
  EXPECT(Parse(header + Level(arena + tags + "?NumPublicConnections=8?NumOpenPublicConnections=8?Offline")).Ready(13));
  EXPECT(!Parse(header + Level(arena + tags + "?NumPublicConnections=8")).Ready(13));
  EXPECT(!Parse(header + Level(arena + tags, soccar, arena, "")).Ready(13));
  EXPECT(!Parse(header + Level(arena + tags, soccar, arena, "Online")).Ready(13));
  EXPECT(!Parse(header + Level(arena + tags, soccar, arena, "LAN")).Ready(13));
  EXPECT(Parse(header + Level(arena + "?Game=TAGame." + soccar + "?Freeplay?easy")).Ready(13));
  EXPECT(Parse(header + Level(arena + tags + "?Name=Player1")).Ready(13));
  EXPECT(!Parse(header + Level(arena + tags + "?Name=Player1?Listen")).Ready(13));
  EXPECT(!Parse(header + Level("JoinGameTransition?game=TAGame.GameInfo_Transition_TA?GameTags=Freeplay",
                               "GameInfo_Transition_TA", "JoinGameTransition"))
              .Ready(13));
  EXPECT(!Parse(header + Level(arena + tags, tutorial)).Ready(13));
  EXPECT(!Parse(header + Level(arena + tags, soccar, "Farmstead_P")).Ready(13));
  EXPECT(!Parse(Level(arena + tags)).Ready(13));
  EXPECT(!Parse(train + train).Ready(13));
  EXPECT(!Parse(train + menu).Ready(14));
  EXPECT(!Parse(train + "[0001.30] Log: New session\n").Ready(14));
  // Returning from an online match closes its connection while Free Play loads.
  const string closing = "[0012.50] Exit: TcpNetDriver_2 shut down\r\n";
  string returned = train;
  returned.insert(returned.find("[0012.76]"), closing);
  EXPECT(Parse(returned).Ready(14));
  EXPECT(Parse(returned.substr(0, returned.find("Driver_2"))).Ready(14));
  EXPECT(!Parse(train + "[0014.10] Exit: TcpNetDriver_2 shut down\r\n").Ready(14));
  const string pings = "[0014.10] Matchmaking: All Regions Pinged: USE3 (0.0250),USE1 (0.0333)\r\n"
                       "[0014.10] Matchmaking: Failed to ping 'USE'. Using cached ping '0.0403'\r\n";
  EXPECT(Parse(train + pings).Ready(14));
  EXPECT(!Parse(train + pings + "[0014.20] Matchmaking: OnlineGameMatchmaking_X_0 PingRegions -> Searching\r\n")
              .Ready(14));
  // Block flushes cut the last line at any byte.
  for (const char* tail : {"[", "[0014", "[0014.62", "[0014.62]", "[0014.62] ", "[0014.62] DevOnline: WebReq",
                           "[0014.62] Party: HandleLobbyRec", "[0014.62] Log: Bri", "\tFu"})
    EXPECT(Parse(train + tail).Ready(14));
  for (const char* tail : {"[0014.62] DevNet: Brows", "[0014.62] Log: LoadMap: MENU", "[0014.62] JoinGame: S",
                           "[0014.62] Matchmaking: ", "[0014.62] Exit: Exi", "Log: Log file closed"})
    EXPECT(!Parse(train + tail).Ready(14));
  EXPECT(!Parse(train + "[0015.08] Log: Foo\n[0001.0] Init: New\n").Ready(14));
  EXPECT(!Parse(train + "[0300.10] Log: Tick\r\n").Ready(14));
  EXPECT(Parse(train + "[0300.10] Log: Tick\r\n").Ready(400));
  for (const string& s :
       {string("127.0.0.1:3040/") + arena + tags, "host/" + arena + tags, arena + tags + "?Listen",
        arena + tags + "?Online", arena + tags + "?Workshop", arena + tags + "?Game=TAGame.GameInfo_GFxMenu_TA",
        arena + tags + "?GameTags=Ice", arena + tags + "Online", arena + tags + "?LAN",
        arena + "?Game=TAGame.GameInfo_TrainingEditor_TA?Offline?LoadSave=Test?Playtest",
        arena + "?Game=TAGame.GameInfo_Soccar_TA?Offline?Playtest", arena + "?Game=TAGame.GameInfo_Soccar_TA?GameTags=Training",
        arena + "?Game=TAGame.GameInfo_Soccar_TA?Name=Freeplay", arena + "?GameTags=Freeplay",
        arena + "?Game=TAGame.GameInfo_Soccar_TA?GameTags=OnlineFreeplay", "MENU_main_P" + tags})
    EXPECT(!Parse(train + Level(s)).Ready(13));
  for (const char* indication :
       {"JoinGame: StartJoin Reservation=", "Matchmaking: Searching -> Joining", "DevNet: Browse: 1.1.1.1",
        "DevNet: Game client on port 15", "Log: Log file closed", "Party: HandleServerReserved",
        "ScriptLog: OnlineGameJoinGame_TA_0", "Exit: Exiting", "Log: Game class is 'GameInfo_Soccar_TA'",
        "DevNet: Browse: MENU_Main_p?closed", "Log: LoadMap: MENU_Main_p", "Log: ClientTravel", "Log: PendingNetGame",
        "Log: Bringing World MENU_Main_p.TheWorld up for play (0) at 2026.12.25-18.22.24"})
    EXPECT(!Parse(train + "[0014.10] " + indication + "\r\n").Ready(14));
  EXPECT(!Parse(header + "[0013.01] Chat: [0013.01] Log: LoadMap: " + arena + tags + "\r\n" + endLoad).Ready(14));
  const std::size_t granted = train.find('\n', train.find("Log: LoadMap:")) + 1;
  struct Encoding {
    string text;
    std::size_t bom, unit;
  };
  for (const auto& [text, bom, unit] : {Encoding{train, 0, 1}, Encoding{"\xEF\xBB\xBF" + train, 3, 1},
                                        Encoding{Wide(train, false), 0, 2}, Encoding{Wide(train, true), 2, 2}}) {
    for (std::size_t k = 1; k < text.size(); ++k) {
      Parser parser;
      parser.Append(std::string_view(text).substr(0, k));
      EXPECT(parser.Ready(14) == (k >= bom + granted * unit && (k - bom) % unit == 0));
      parser.Append(std::string_view(text).substr(k));
      EXPECT(parser.Ready(14));
    }
  }
  auto p = Parse(Wide(train, true));
  p.Append(Wide(menu, false));
  EXPECT(!p.Ready(14));
  EXPECT(!Parse(train + string(1, '\0')).Ready(13));
  EXPECT(!Parse(train + string(100000, 'a') + "\n").Ready(13));
  const auto opened = Parse(train).opened();
  EXPECT(opened.day == 25 && opened.month == 12 && opened.year == 2026);
  EXPECT(opened.hour == 18 && opened.minute == 22 && opened.second == 10);
  for (const char* text : {"", "\r\n", ", ", ", 25-12-2026 18:22:10\r\n", ", 25/12/2026 18:22\r\n"})
    EXPECT(Parse(string("Log: Log file open,") + text + "\n").opened().year == 0);
  constexpr std::uint64_t sec = 10000000, start = 1000 * sec + 2457735;
  EXPECT(mk::freeplay::CurrentSession(start, 1001 * sec, 1030 * sec, 1031 * sec));
  EXPECT(mk::freeplay::CurrentSession(start, 1000 * sec, 1030 * sec, 1031 * sec));  // Header drops the fraction.
  EXPECT(!mk::freeplay::CurrentSession(start, 999 * sec, 1030 * sec, 1031 * sec));
  EXPECT(!mk::freeplay::CurrentSession(start, 0, 1030 * sec, 1031 * sec));
  EXPECT(!mk::freeplay::CurrentSession(start, 1001 * sec, 1000 * sec, 1031 * sec));
  EXPECT(!mk::freeplay::CurrentSession(start, 1001 * sec, 1032 * sec, 1031 * sec));
  EXPECT(!mk::freeplay::CurrentSession(start, 1121 * sec, 1130 * sec, 1131 * sec));
}
}  // namespace guard

// ------------------------------------------------------------------ playback --
namespace playback {
using namespace mk::playback;
using mk::InputStep;
using Trace = std::vector<std::pair<Micros, int>>;
struct Fake {
  Micros t = 0, extraDelay = 0;
  Keys keyboard{};
  int pressDuringWait = 0;
  unsigned batches = 0;
  std::vector<unsigned> accepted;
  Trace events;
  bool prepare(int k) const { return k != 99; }
  bool down(int k) const { return keyboard[k]; }
  unsigned send(const Change* changes, unsigned n) {
    unsigned sent = n;
    if (batches < accepted.size() && accepted[batches] < n) sent = accepted[batches];
    ++batches;
    for (unsigned i = 0; i < sent; ++i) {
      const auto& c = changes[i];
      EXPECT(keyboard[c.vk] != c.down);
      keyboard[c.vk] = c.down;
      events.emplace_back(t, c.down ? c.vk : -c.vk);
    }
    return sent;
  }
  Micros now() const { return t; }
  void wait(Micros us) {
    EXPECT(us > 0 && us <= 2000);
    t += us + extraDelay;
    if (pressDuringWait) keyboard[pressDuringWait] = true;
  }
};
const std::vector<InputStep> move = {{11, {87, 2}}, {20, {87, 1}}, {10, {87, 1}}, {10, {}}, {15, {2}}};
bool Yes() { return true; }

void Run() {
  {
    Fake d;
    EXPECT(mk::playback::Run(d, move, Yes).ok);
    const Trace expected{{0, 2},      {0, 87},      {11000, -2}, {11000, 1},
                         {41000, -1}, {41000, -87}, {51000, 2},  {66000, -2}};
    EXPECT(d.events == expected && d.keyboard == Keys{} && d.batches == 5);
    d = {};
    d.extraDelay = 200;
    EXPECT(mk::playback::Run(d, move, Yes).ok && d.t == 66200 && d.keyboard == Keys{});
    d = {};
    d.extraDelay = 30000;
    EXPECT(!mk::playback::Run(d, move, Yes).ok && d.batches == 2 && d.keyboard == Keys{});
    d = {};
    EXPECT(!mk::playback::Run(d, move, [&] { d.t += 20000; return true; }).ok && !d.batches);
  }
  {  // cancellation
    Fake d;
    EXPECT(!mk::playback::Run(d, move, [] { return false; }).ok && d.batches == 0);
    EXPECT(!mk::playback::Run(d, move, [&] { return d.t < 5700; }).ok);
    EXPECT(d.batches == 2 && d.t == 6000 && d.keyboard == Keys{});
    d = {};
    int calls = 0;
    EXPECT(!mk::playback::Run(d, move, [&] { return ++calls < 2; }).ok && d.batches == 0);
    d = {};
    bool threw = false;
    try {
      mk::playback::Run(d, move, [&] {
        if (d.t >= 4000) throw std::runtime_error("cancel");
        return true;
      });
    } catch (const std::runtime_error&) {
      threw = true;
    }
    EXPECT(threw && d.keyboard == Keys{} && d.batches == 2);
  }
  {  // Windows accepting only part of a batch
    for (auto outcomes : std::vector<std::vector<unsigned>>{{0}, {1}, {2, 0}, {2, 1}, {1, 0, 1}, {2, 0, 1, 1}}) {
      Fake d;
      d.accepted = outcomes;
      EXPECT(!mk::playback::Run(d, move, Yes).ok && d.keyboard == Keys{});
    }
    Fake d;
    d.accepted = {2, 1, 0, 1};
    EXPECT(mk::playback::Run(d, {{10, {87, 1}}}, Yes).ok && d.keyboard == Keys{});
    d = {};
    d.accepted = {2, 0, 0, 0, 0, 0, 0};
    const auto r = mk::playback::Run(d, {{10, {87, 1}}}, Yes);
    EXPECT(!r.ok && std::wstring(r.message).find(L"release") != std::wstring::npos && d.batches == 7);
  }
  {  // physical keys
    Fake d;
    d.keyboard[1] = true;
    EXPECT(!mk::playback::Run(d, move, Yes).ok && d.batches == 0 && d.keyboard[1]);
    d = {};
    d.pressDuringWait = 1;
    EXPECT(!mk::playback::Run(d, move, Yes).ok && d.batches == 2 && d.keyboard[1]);
    d.keyboard[1] = false;
    EXPECT(d.keyboard == Keys{});
    d = {};
    d.keyboard[108] = true;
    EXPECT(mk::playback::Run(d, move, Yes).ok && d.keyboard[108]);
  }
  {  // bounds
    Fake d;
    for (const auto& bad : std::vector<std::vector<InputStep>>{
             {},
             {{9, {1}}},
             {{1501, {1}}},
             {{30, {1, 1}}},
             {{10, {1}}, {10, {99}}},
             {{10, {-1}}},
             {{10, {255}}},
             {{10, {0}}},
             std::vector<InputStep>(21, {15, {1}}),
             std::vector<InputStep>(5, {1001, {1}}),
             {{20, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17}}}})
      EXPECT(!mk::playback::Run(d, bad, Yes).ok && d.batches == 0);
    EXPECT(!mk::playback::Run(d, move, {}).ok && d.batches == 0);
    EXPECT(mk::playback::Run(d, std::vector<InputStep>(20, {250, {1}}), Yes).ok && d.t == 5000000);
  }
}
}  // namespace playback

// --------------------------------------------------------------------- model --
namespace model {
using mk::MechanicsConfig;
using mk::playback::Micros;

Hotkey PadKey(uint32_t button) { return Hotkey(InputDevice::Gamepad, 0, 0, button); }

void RoundTrip(const MechanicsConfig& c) {
  EXPECT(mk::Validate(c).empty());
  const auto saved = mk::SaveJson(c);
  MechanicsConfig fresh;
  std::wstring error;
  EXPECT(mk::LoadJson(saved, fresh, &error) && error.empty());
  EXPECT(mk::Validate(fresh).empty() && mk::SaveJson(fresh) == saved);
  EXPECT(fresh.moves.size() == c.moves.size() && fresh.binds == c.binds);
  for (size_t i = 0; i < c.moves.size(); ++i) {
    const auto &a = fresh.moves[i], &b = c.moves[i];
    EXPECT(a.name == b.name && a.mirror == b.mirror && a.description == b.description && a.setup == b.setup &&
           a.tip == b.tip && a.steps.size() == b.steps.size());
    for (int side = 0; side < 2; ++side) EXPECT(a.trigger[side] == b.trigger[side]);
    for (size_t j = 0; j < a.steps.size(); ++j)
      EXPECT(a.steps[j].name == b.steps[j].name && a.steps[j].ms == b.steps[j].ms && a.steps[j].mask == b.steps[j].mask);
  }
}

void Reject(const std::string& bytes) {
  MechanicsConfig dest = mk::DefaultConfig();
  dest.moves[0].steps[0].ms = 277;
  const auto before = mk::SaveJson(dest);
  std::wstring error;
  EXPECT(!mk::LoadJson(bytes, dest, &error) && !error.empty());
  EXPECT(mk::SaveJson(dest) == before);
}

void Invalid() {
  const auto bad = [](auto change) {
    MechanicsConfig c = mk::DefaultConfig();
    change(c);
    EXPECT(!mk::Validate(c).empty());
    Reject(mk::SaveJson(c));
  };
  bad([](MechanicsConfig& c) { c.moves.pop_back(); });
  bad([](MechanicsConfig& c) { c.moves.resize(mk::kMaxMoves + 1, mk::CustomMove(mk::kFactoryMoves)); });
  bad([](MechanicsConfig& c) { c.kickoffMove = int(c.moves.size()); });
  bad([](MechanicsConfig& c) { c.binds[0] = c.binds[1]; });
  bad([](MechanicsConfig& c) { c.binds[0] = 0; });
  bad([](MechanicsConfig& c) { c.binds[0] = c.moves[0].trigger[0].vk; });
  bad([](MechanicsConfig& c) { c.moves[0].trigger[0] = c.moves[1].trigger[1]; });
  bad([](MechanicsConfig& c) { c.moves[0].trigger[0] = c.moves[0].trigger[1]; });
  bad([](MechanicsConfig& c) { c.moves[4].trigger[1] = Hotkey('Z'); });  // Fast aerial has one side.
  bad([](MechanicsConfig& c) { c.moves[0].trigger[0] = Hotkey('Z', chatter::Mod::Ctrl); });
  bad([](MechanicsConfig& c) { c.moves[0].trigger[0] = PadKey(Pad::A | Pad::B); });
  bad([](MechanicsConfig& c) {
    c.moves[0].trigger[0] = PadKey(Pad::A);
    c.moves[1].trigger[0] = PadKey(Pad::A);
  });
  bad([](MechanicsConfig& c) { c.moves[1].steps[0].ms = 9; });
  bad([](MechanicsConfig& c) { c.moves[1].steps[0].ms = 1501; });
  for (int mask : {512, -1}) {  // mechanics.json names controls, so these masks can't be stored
    MechanicsConfig c = mk::DefaultConfig();
    c.moves[1].steps[0].mask = mask;
    EXPECT(!mk::Validate(c).empty());
  }
  bad([](MechanicsConfig& c) {
    c.moves.push_back(mk::CustomMove(mk::kFactoryMoves));
    c.moves.back().trigger[1] = Hotkey('V');  // a trigger on a sequence that holds nothing
  });
  bad([](MechanicsConfig& c) {
    c.moves.push_back(mk::CustomMove(mk::kFactoryMoves));
    c.moves.back().steps.clear();
  });
  bad([](MechanicsConfig& c) {
    c.moves.push_back(mk::CustomMove(mk::kFactoryMoves));
    c.moves.back().steps.resize(21, {L"", 20, 1});
  });
  bad([](MechanicsConfig& c) {
    c.moves.push_back(mk::CustomMove(mk::kFactoryMoves));
    c.moves.back().steps.assign(5, {L"", 1001, 1});
  });
  for (uint32_t key : {3u, 9u, 13u, 17u, 18u, 27u, 91u, 92u, 123u, 162u, 164u, 255u, 0xFFFFu}) {
    // Keys without a storage name can't reach mechanics.json, so only Validate is checked.
    MechanicsConfig c = mk::DefaultConfig();
    c.moves[0].trigger[0] = Hotkey(key);
    EXPECT(!mk::Validate(c).empty());
    bad([&](MechanicsConfig& b) { b.binds[0] = key; });
  }
  bad([](MechanicsConfig& c) { c.moves[0].steps.pop_back(); });  // Keep the preset step labels intact.

  const auto bytes = mk::SaveJson(mk::DefaultConfig());
  Reject("");
  Reject("[]");
  Reject("{\"version\":2}");
  Reject(bytes + "unexpected");
  Reject(bytes.substr(0, bytes.size() / 2));
  std::string unknown = bytes;
  unknown.replace(unknown.find("\"forward\"", unknown.find("\"hold\"")), 9, "\"warp\"");  // an unknown control
  Reject(unknown);
  std::string trigger = bytes;
  trigger.replace(trigger.find("\"F1\""), 4, "\"PAD:NOPE\"");
  Reject(trigger);
  MechanicsConfig fresh;
  EXPECT(mk::LoadJson(bytes, fresh, nullptr));
}

MechanicsConfig UserConfig() {
  MechanicsConfig c = mk::DefaultConfig();
  c.binds = {'I', 'K', 'J', 'L', 'U', 'O', 4, 5, 161};
  c.moves[0].steps[0].ms = 277;
  c.moves[0].trigger = {PadKey(Pad::LB), PadKey(Pad::DPadRight)};
  c.moves[5].trigger = {Hotkey(121), Hotkey(6)};
  const uint32_t pads[] = {Pad::A, Pad::B, Pad::X, Pad::Y, Pad::RB, Pad::LT, Pad::RT, Pad::Touchpad};
  for (size_t i = mk::kFactoryMoves; i < mk::kMaxMoves; ++i) {
    auto m = mk::CustomMove(i);
    m.trigger = {PadKey(pads[(i - mk::kFactoryMoves) * 2]), PadKey(pads[(i - mk::kFactoryMoves) * 2 + 1])};
    m.steps = {{mk::StepName(0), 10, 4 | 16 | 64}, {mk::StepName(1), 27, 0},
               {mk::StepName(2), 80, 1 | 64 | 128}, {mk::StepName(3), 1500, 256}};
    m.steps[2].ms += static_cast<int>(i - mk::kFactoryMoves);
    c.moves.push_back(m);
  }
  return c;
}

void Valid() {
  RoundTrip(mk::DefaultConfig());
  auto c = UserConfig();
  RoundTrip(c);
  c.kickoffBot = true;
  c.kickoffMove = 5;
  c.kickoffRight = true;
  RoundTrip(c);
  c.kickoffMove = 4;  // Fast aerial has no right-hand variant.
  c.kickoffRight = false;
  RoundTrip(c);
  c.moves.back().steps.clear();
  for (int i = 0; i < 20; ++i) c.moves.back().steps.push_back({mk::StepName(size_t(i)), 250, 1 << (i % 9)});
  EXPECT(mk::SequenceMs(c.moves.back()) == 5000);
  RoundTrip(c);
  c = mk::DefaultConfig();
  c.moves.push_back(mk::CustomMove(mk::kFactoryMoves));  // Unbound, empty draft is saveable.
  RoundTrip(c);
  EXPECT(mk::TriggerLabel(PadKey(Pad::DPadRight), 1) == L"D-Pad Right");
  EXPECT(mk::TriggerLabel(Hotkey(0xA0), 0) == L"Left Shift");
}

// Specify the mirror operation independently using action indices.
constexpr int other[mk::kActionCount] = {0, 1, 3, 2, 5, 4, 6, 7, 8};
std::set<int> Expected(const MechanicsConfig& c, int mask, bool right) {
  std::set<int> out;
  for (int i = 0; i < mk::kActionCount; ++i)
    if (mask & (1 << i)) out.insert(static_cast<int>(c.binds[right ? other[i] : i]));
  return out;
}

struct Recorder {
  Micros time = 0;
  std::set<int> downKeys;
  std::vector<std::pair<Micros, std::set<int>>> intervals;
  bool prepare(int key) const { return mk::ValidBindKey(static_cast<uint32_t>(key)); }
  bool down(int key) const { return downKeys.count(key) > 0; }
  Micros now() const { return time; }
  void wait(Micros us) {
    EXPECT(us > 0 && us <= 2000);
    intervals.push_back({time, downKeys});
    time += us;
  }
  unsigned send(const mk::playback::Change* changes, unsigned count) {
    for (unsigned j = 0; j < count; ++j) {
      const auto change = changes[j];
      EXPECT(mk::ValidBindKey(static_cast<uint32_t>(change.vk)));
      EXPECT(down(change.vk) != change.down);
      if (change.down) downKeys.insert(change.vk);
      else downKeys.erase(change.vk);
    }
    return count;
  }
};

int Exercise(const MechanicsConfig& c) {
  int runs = 0;
  for (size_t i = 0; i < c.moves.size(); ++i) {
    const auto& m = c.moves[i];
    for (bool right : {false, true}) {
      if (right && !m.mirror) continue;
      const auto steps = mk::BuildSequence(c, i, right);
      EXPECT(steps.size() == m.steps.size());
      Recorder d;
      EXPECT(mk::playback::Run(d, steps, [] { return true; }).ok);
      EXPECT(d.downKeys.empty() && d.now() == mk::SequenceMs(m) * 1000LL);
      Micros start = 0;
      size_t pos = 0;
      for (size_t j = 0; j < steps.size(); ++j) {
        const auto want = Expected(c, m.steps[j].mask, right);
        EXPECT(steps[j].ms == m.steps[j].ms);
        EXPECT(std::set<int>(steps[j].keys.begin(), steps[j].keys.end()) == want);
        EXPECT(pos < d.intervals.size() && d.intervals[pos].first == start);
        start += m.steps[j].ms * 1000LL;
        while (pos < d.intervals.size() && d.intervals[pos].first < start) {
          EXPECT(d.intervals[pos].second == want);
          ++pos;
        }
      }
      EXPECT(pos == d.intervals.size());
      Recorder aborted;
      EXPECT(!mk::playback::Run(aborted, steps, [&] { return aborted.now() < d.now() / 2; }).ok);
      EXPECT(aborted.downKeys.empty() && aborted.now() <= d.now() / 2 + 2000);
      ++runs;
    }
  }
  return runs;
}

void MirrorAndEdges() {
  for (int m = 0; m < 512; ++m) {
    int swapped = 0;
    for (int i = 0; i < mk::kActionCount; ++i)
      if (m & (1 << i)) swapped |= 1 << other[i];
    EXPECT(mk::Mirrored(m, false) == m && mk::Mirrored(m, true) == swapped && mk::Mirrored(swapped, true) == m);
  }
  mk::Edge e;
  EXPECT(e.Read(1, true) == 0 && e.Read(1, true) == 0);  // Ignore held triggers when enabling.
  EXPECT(e.Read(3, true) == 2 && e.Read(3, true) == 0 && e.Read(0, true) == 0);
  EXPECT(e.Read(7, false) == 0 && e.Read(7, true) == 0 && e.Read(0, true) == 0);
  EXPECT(e.Read(1ULL << 35, true) == (1ULL << 35));
}

void Run() {
  Invalid();
  Valid();
  MirrorAndEdges();
  MechanicsConfig restored;
  EXPECT(mk::LoadJson(mk::SaveJson(UserConfig()), restored, nullptr));
  EXPECT(Exercise(mk::DefaultConfig()) == 15 && Exercise(restored) == 23);
}
}  // namespace model

// ----------------------------------------------------------- Flipkit import --
namespace import {
// The Flipkit.settings of a player using a DualSense (Windows joystick 1) with the
// Zap dash on D-pad right.
const std::string kDualSense =
    "Flipkit1 4 8\n87 83 65 68 81 69 32 160 2 \n112 120 8\n"
    "292 129 108 137 58 192 25 145 25 209 609 146 200 144 200 385 \n113 122 5\n42 17 16 81 42 17 33 81 167 1 \n"
    "114 0 1\n25 88 \n115 0 9\n17 64 558 0 100 18 158 2 50 0 25 65 125 1 25 66 250 256 \n116 0 5\n"
    "200 194 25 128 33 192 117 130 167 128 \n117 0 7\n150 2 33 66 34 2 283 66 200 1 500 17 167 257 \n118 0 4\n"
    "200 68 67 4 91 32 42 70 \n291 0 12\n"
    "292 129 108 137 58 192 25 145 25 209 609 146 200 16 191 1 17 65 317 1 25 65 200 257 \n";

// Flipkit's own writer, for files that differ from the fixture.
std::string Encode(int device, const std::vector<std::array<int, 2>>& hot,
                   const std::vector<std::vector<std::pair<int, int>>>& extra = {}) {
  std::ostringstream out;
  const auto& factory = mk::FactoryMoves();
  out << "Flipkit1 " << device << " " << factory.size() + extra.size() << "\n87 83 65 68 81 69 32 160 2 \n";
  for (size_t i = 0; i < factory.size() + extra.size(); ++i) {
    const auto h = i < hot.size() ? hot[i] : std::array<int, 2>{0, 0};
    if (i < factory.size()) {
      out << h[0] << " " << h[1] << " " << factory[i].steps.size() << "\n";
      for (const auto& s : factory[i].steps) out << s.ms << " " << s.mask << " ";
    } else {
      const auto& steps = extra[i - factory.size()];
      out << h[0] << " " << h[1] << " " << steps.size() << "\n";
      for (const auto& [ms, mask] : steps) out << ms << " " << mask << " ";
    }
    out << "\n";
  }
  return out.str();
}

void Run() {
  mk::MechanicsConfig c;
  std::vector<std::wstring> notes;
  std::wstring error;
  EXPECT(mk::ImportFlipkit(kDualSense, c, &notes, &error));
  const auto defaults = mk::DefaultConfig();
  EXPECT(c.binds == mk::kDefaultBinds && c.moves.size() == mk::kFactoryMoves);
  for (size_t i = 0; i + 1 < mk::kFactoryMoves; ++i)
    for (int side = 0; side < 2; ++side) EXPECT(c.moves[i].trigger[side] == defaults.moves[i].trigger[side]);
  EXPECT(c.moves[7].trigger[0] == model::PadKey(Pad::DPadRight) && !c.moves[7].trigger[1].valid());
  for (size_t i = 0; i < mk::kFactoryMoves; ++i) {
    EXPECT(c.moves[i].name == defaults.moves[i].name && c.moves[i].steps.size() == defaults.moves[i].steps.size());
    for (size_t j = 0; j < c.moves[i].steps.size(); ++j)
      EXPECT(c.moves[i].steps[j].ms == defaults.moves[i].steps[j].ms &&
             c.moves[i].steps[j].mask == defaults.moves[i].steps[j].mask);
  }
  EXPECT(notes.size() == 1 && notes[0].find(L"active controller") != std::wstring::npos);
  // The imported file then survives Bindly's own storage.
  model::RoundTrip(c);

  // Flipkit numbered XInput buttons A..RT and joystick buttons in Sony's order plus a hat.
  EXPECT(mk::ImportFlipkit(Encode(0, {{256 + 15, 256 + 13}, {256 + 0, 256 + 9}}), c, &notes, nullptr));
  EXPECT(c.moves[0].trigger[0] == model::PadKey(Pad::RT) && c.moves[0].trigger[1] == model::PadKey(Pad::DPadRight));
  EXPECT(c.moves[1].trigger[0] == model::PadKey(Pad::A) && c.moves[1].trigger[1] == model::PadKey(Pad::RightThumb));
  EXPECT(mk::ImportFlipkit(Encode(7, {{256 + 0, 256 + 13}, {256 + 12, 256 + 32}, {256 + 14, 0}}), c, &notes, nullptr));
  EXPECT(c.moves[0].trigger[0] == model::PadKey(Pad::X) && c.moves[0].trigger[1] == model::PadKey(Pad::Touchpad));
  EXPECT(c.moves[1].trigger[0] == model::PadKey(Pad::Guide) && c.moves[1].trigger[1] == model::PadKey(Pad::DPadUp));
  EXPECT(c.moves[2].trigger[0] == model::PadKey(Pad::Misc1));
  // A joystick button Bindly can't name is dropped with a note instead of failing the import.
  EXPECT(mk::ImportFlipkit(Encode(4, {{256 + 20, 'G'}}), c, &notes, nullptr));
  EXPECT(!c.moves[0].trigger[0].valid() && c.moves[0].trigger[1] == Hotkey('G'));
  EXPECT(notes.size() == 1 && notes[0].find(L"button 21") != std::wstring::npos);
  // Custom sequences keep their steps and get Bindly's names.
  EXPECT(mk::ImportFlipkit(Encode(0, {}, {{{80, 64}, {30, 0}, {40, 65}}}), c, &notes, nullptr));
  EXPECT(c.moves.size() == 9 && c.moves[8].name == L"Custom 1" && c.moves[8].steps.size() == 3 &&
         c.moves[8].steps[2].name == L"Step 3" && c.moves[8].steps[2].mask == 65);

  const auto rejected = [&](const std::string& bytes) {
    mk::MechanicsConfig dest = mk::DefaultConfig();
    std::wstring why;
    EXPECT(!mk::ImportFlipkit(bytes, dest, nullptr, &why) && !why.empty());
    EXPECT(mk::SaveJson(dest) == mk::SaveJson(mk::DefaultConfig()));
  };
  rejected("");
  rejected("Flipkit2" + kDualSense.substr(8));
  rejected("Flipkit1 20 8" + kDualSense.substr(12));
  rejected("Flipkit1 4 13" + kDualSense.substr(12));
  rejected(kDualSense + "extra");
  rejected(kDualSense.substr(0, kDualSense.size() / 2));
  rejected(kDualSense + std::string(16385, ' '));
  std::string steps = kDualSense;
  steps.replace(steps.find("114 0 1"), 7, "114 0 2");  // a built-in move with a different step count
  rejected(steps);
  rejected(Encode(0, {{112, 112}}));  // the same trigger twice
  rejected(Encode(0, {{'W', 0}}));    // a game bind as a trigger
}
}  // namespace import

// --------------------------------------------------------- Bindly conflicts --
namespace conflicts {
void Run() {
  chatter::Settings s;
  EXPECT(mk::BindlyConflicts(mk::DefaultConfig(), s).empty());
  EXPECT(!mk::BindlyConflict(model::PadKey(Pad::LeftThumb), s).empty());   // the wheel button
  EXPECT(mk::BindlyConflict(model::PadKey(Pad::Back), s).empty());         // only part of a profile chord
  EXPECT(mk::BindlyConflict(model::PadKey(Pad::DPadRight), s).empty());
  s.prevProfileHotkey = model::PadKey(Pad::DPadRight);                     // a one-button profile shortcut
  EXPECT(!mk::BindlyConflict(model::PadKey(Pad::DPadRight), s).empty());
  s.radialHotkey = model::PadKey(Pad::Touchpad);
  EXPECT(!mk::BindlyConflict(model::PadKey(Pad::Touchpad), s).empty() &&
         mk::BindlyConflict(model::PadKey(Pad::LeftThumb), s).empty());
  EXPECT(!mk::BindlyConflict(Hotkey('T'), s).empty());                     // All Chat
  EXPECT(!mk::BindlyConflict(Hotkey(0x09), s).empty());                    // requeue
  EXPECT(mk::BindlyConflict(Hotkey('X'), s).empty());                      // cancel needs Ctrl+Shift
  s.enableRadialMenu = false;
  EXPECT(mk::BindlyConflict(model::PadKey(Pad::LeftThumb), s).empty());
  s.buttonMap[0].vk = 'K';  // Controller -> Buttons maps A
  EXPECT(mk::BindlyConflict(model::PadKey(Pad::A), s).empty());
  s.mappingsEnabled = true;
  EXPECT(!mk::BindlyConflict(model::PadKey(Pad::A), s).empty());
  auto c = mk::DefaultConfig();
  c.moves[7].trigger[0] = model::PadKey(Pad::A);
  EXPECT(mk::BindlyConflicts(c, s).find(L"Speedflip + Zap dash") != std::wstring::npos);
}
}  // namespace conflicts

// --------------------------------------------------------------------- worker --
namespace worker {
constexpr int VK_F1 = 0x70, VK_F2 = 0x71, VK_F12 = 0x7B;
enum class Case {
  good, held, alreadyDown, otherWindow, noMode, focusLoss, modeLoss, stopKey, modifier, pad,
  disarm, simultaneous, restart, menu, heldControl, menuKey, glitch, midGlitch, busy, returns,
  sendFail, cancelPlay, hold, kickoff, kickoffOff
};

struct Env final : mk::RuntimeEnv {
  Case scenario = Case::good;
  int appWindow = 0, otherApp = 0;
  int t = 0, calls = 0, successful = 0;
  bool kickoffTaken = false;
  std::function<void()> halt, cancel, cancelMove;

  Window Foreground() override {
    if (scenario == Case::otherWindow || (scenario == Case::focusLoss && t >= 130)) return &otherApp;
    return &appWindow;
  }
  unsigned long GameProcess(Window window) override {
    if (window != &appWindow) return 0;
    return (scenario == Case::restart && t >= 100) ? 75 : 74;
  }
  unsigned long WindowProcess(Window window) override { return GameProcess(window); }
  bool KeyDown(int key) override {
    if (key == VK_F12) return scenario == Case::stopKey && t >= 135 && t <= 180;
    if (key == VK_F2) return scenario == Case::simultaneous && t >= 90 && t < 145;
    if (key != VK_F1 || scenario == Case::pad) return false;
    if (scenario == Case::kickoff || scenario == Case::kickoffOff) return false;
    if (scenario == Case::alreadyDown) return true;
    if (scenario == Case::hold) return t >= 90 && t < 350;
    if (scenario == Case::restart || scenario == Case::menu) return t >= 215 && t < 320;
    if (scenario == Case::glitch) return t >= 700 && t < 755;
    if (scenario == Case::held) return t >= 90 && t < 1700;
    // Pressed once while away from Free Play, then again after coming back.
    if (scenario == Case::returns) return (t >= 150 && t < 200) || (t >= 400 && t < 455);
    return t >= 90 && t < 145;
  }
  uint32_t PadButtons() override { return t >= 90 && t < 145 ? uint32_t{Pad::A} : 0u; }
  bool TakeKickoff() override {
    if ((scenario == Case::kickoff || scenario == Case::kickoffOff) && t >= 100 && !kickoffTaken) {
      kickoffTaken = true;
      return true;
    }
    return false;
  }
  bool Blocked() override {
    return scenario == Case::modifier || (scenario == Case::menuKey && t >= 130 && t < 160) ||
           (scenario == Case::busy && t < 400);
  }
  bool Left() const {
    return scenario == Case::noMode || (scenario == Case::modeLoss && t >= 165) || (scenario == Case::menu && t >= 120) ||
           (scenario == Case::returns && t >= 100 && t < 300);
  }
  bool Check(unsigned long pid) const {
    const bool unreadable = (scenario == Case::glitch && t >= 140 && t < 320) ||
                            (scenario == Case::midGlitch && t >= 165 && t < 320);
    const bool known = pid == 74 || (scenario == Case::restart && pid == 75);
    return known && !Left() && !unreadable;
  }
  bool GuardCheck(unsigned long pid) override { return Check(pid); }
  std::wstring GuardStatus() override { return Check(74) || Check(75) ? L"Free Play" : L"Mode unavailable"; }

  struct Device {
    Env& env;
    std::array<bool, 256> pressed{};
    mk::playback::Micros now() { return int64_t(env.t) * 1000; }
    bool prepare(int) { return true; }
    bool down(int k) { return pressed[k] || (env.scenario == Case::heldControl && k == 'W'); }
    void wait(mk::playback::Micros us) {
      env.t += int(us / 1000);
      if (env.scenario == Case::disarm && env.t >= 160) env.cancel();
      if (env.scenario == Case::cancelPlay && env.t >= 160) env.cancelMove();
    }
    unsigned send(const mk::playback::Change* c, unsigned len) {
      if (env.scenario == Case::sendFail) return 0;
      for (unsigned i = 0; i < len; ++i) {
        if (c[i].down) EXPECT(env.Foreground() == &env.appWindow && !down(c[i].vk));
        pressed[c[i].vk] = c[i].down;
      }
      return len;
    }
  };
  mk::PlaybackResult Play(const std::vector<mk::InputStep>& steps, const std::function<bool()>& allowed) override {
    ++calls;
    Device dev{*this};
    const auto result = mk::playback::Run(dev, steps, allowed);
    for (bool k : dev.pressed) EXPECT(!k);
    if (result.ok) ++successful;
    return result;
  }
  uint64_t NowMs() override { return uint64_t(t); }
  void SleepMs(int ms) override {
    t += ms;
    if (t > 2150) halt();
  }
  bool BlockWhileIdle() override { return false; }
  void Note(const std::wstring&) override {}
};

void Exercise(Case test, int started, int finished) {
  Env env;
  env.scenario = test;
  mk::Runtime rt(env);
  auto cfg = mk::DefaultConfig();
  if (test == Case::pad) cfg.moves[0].trigger[0] = model::PadKey(Pad::A);
  if (test == Case::hold) {
    cfg.moves[0].trigger[0] = {};
    mk::Move move = mk::CustomMove(mk::kFactoryMoves);
    move.steps = {{L"Hop", 50, mk::Jump}, {L"Gap", 50, 0}};
    move.trigger[0] = Hotkey(VK_F1);
    cfg.moves.push_back(std::move(move));
  }
  if (test == Case::kickoff) {
    cfg.kickoffBot = true;
    cfg.kickoffRight = true;
  }
  mk::RunInfo last;
  env.halt = [&] {
    last = rt.Status();
    rt.Shutdown();
  };
  env.cancel = [&] { rt.Stop(); };
  env.cancelMove = [&] { rt.Cancel(); };
  EXPECT(rt.Arm(cfg));
  rt.Run();
  EXPECT(env.calls == started && env.successful == finished);
  // Only an explicit Stop disarms. Every other interruption and error keeps the session on.
  const bool disarms = test == Case::disarm;
  EXPECT(last.armed == !disarms);
  if (test == Case::modeLoss || test == Case::menu || test == Case::noMode)
    EXPECT(!last.ready && last.state == L"Locked until Free Play or online match");
  if (test == Case::returns) EXPECT(last.ready && last.last.find(L"1517 ms") != std::wstring::npos);
  if (test == Case::restart) EXPECT(last.ready && last.last.find(L"1517 ms") != std::wstring::npos);
  if (test == Case::heldControl) EXPECT(last.ready && last.last.find(L"Held: W") != std::wstring::npos);
  if (test == Case::menuKey || test == Case::glitch || test == Case::midGlitch) EXPECT(last.ready);
  if (test == Case::good) EXPECT(last.last.find(L"1517 ms") != std::wstring::npos);
  if (test == Case::noMode) EXPECT(last.last == L"Mode unavailable");
  if (test == Case::stopKey) EXPECT(last.ready && last.last.find(L"F12") != std::wstring::npos);
  if (test == Case::hold) EXPECT(last.ready && last.last.find(L"100 ms sent") != std::wstring::npos);
  if (test == Case::kickoff)
    EXPECT(last.ready && last.last.find(L"Kickoff") != std::wstring::npos &&
           last.last.find(L"1517 ms sent") != std::wstring::npos);
  if (test == Case::cancelPlay) EXPECT(last.ready && last.last.find(L"Emergency cancel") != std::wstring::npos);
  if (test == Case::sendFail) EXPECT(last.ready && last.last.find(L"Windows did not accept all inputs") != std::wstring::npos);
  EXPECT(!rt.playing());
}

void Run() {
  for (auto c : {Case::good, Case::pad, Case::glitch, Case::returns, Case::restart}) Exercise(c, 1, 1);
  Exercise(Case::held, 2, 2);
  Exercise(Case::hold, 3, 3);
  Exercise(Case::kickoff, 1, 1);
  for (auto c : {Case::alreadyDown, Case::otherWindow, Case::noMode, Case::modifier, Case::simultaneous, Case::menu,
                 Case::busy, Case::kickoffOff})
    Exercise(c, 0, 0);
  for (auto c : {Case::focusLoss, Case::modeLoss, Case::stopKey, Case::cancelPlay, Case::disarm, Case::sendFail,
                 Case::heldControl, Case::menuKey, Case::midGlitch})
    Exercise(c, 1, 0);
  // An invalid configuration never arms.
  Env env;
  mk::Runtime rt(env);
  auto bad = mk::DefaultConfig();
  bad.binds[0] = bad.binds[1];
  EXPECT(!rt.Arm(bad) && !rt.armed());
}
}  // namespace worker

int main() {
  guard::Run();
  playback::Run();
  model::Run();
  import::Run();
  conflicts::Run();
  worker::Run();
  std::printf("Mechanics tests passed: %d checks, 25 worker scenarios.\n", checks);
  return 0;
}
