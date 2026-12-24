// Run the live radial path without installing hooks, looking for a game or sending desktop input.
#include "chat/QuickChatManager.h"
#include "core/Logger.h"
#include <cassert>
#include <chrono>
#include <vector>

using namespace chatter;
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
namespace input_api {
HKL Layout(HWND) { return nullptr; }
bool Foreground(HWND target) { return target == TestForegroundWindow(); }
bool Down(int vk) {
  return vk == VK_SHIFT && opened != Clock::time_point{} &&
         (fault == Fault::ShiftHeld || (fault == Fault::ShiftTap && waited < 80));
}
bool CapsLock() { return false; }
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
  chat.Stop();
}
