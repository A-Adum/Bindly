// Private build: when a live send uses direct chat, when it types, and that it never does both.
// Direct chat and Windows input are link-time substitutes; nothing reaches the game or the desktop.
#include "chat/DirectChat.h"
#include "chat/QuickChatManager.h"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace chatter;
namespace {
const HWND gameWindow = reinterpret_cast<HWND>(1);
bool focused, shiftHeld;
std::vector<WORD> downs;
direct::State state;
direct::SendResult result;
std::vector<std::string> sent;
}  // namespace

namespace chatter {
RocketLeagueWindow::~RocketLeagueWindow() = default;
HWND RocketLeagueWindow::Window() { return gameWindow; }
HWND TestForegroundWindow() { return focused ? gameWindow : nullptr; }
namespace direct {
Install Load(const std::wstring&) { return {state, "command", L"", 1}; }
std::string Command(const Install& install, ChatChannel channel, std::wstring_view) {
  if (install.state != State::Ready) return {};
  return channel == ChatChannel::Team ? "team" : channel == ChatChannel::Party ? "party" : "all";
}
SendResult Send(int, std::string_view command) {
  sent.emplace_back(command);
  return result;
}
}  // namespace direct
namespace input_api {
HKL Layout(HWND) { return nullptr; }
bool Foreground(HWND target) { return target == TestForegroundWindow(); }
bool Down(int vk) { return vk == VK_SHIFT && shiftHeld; }
bool CapsLock() { return false; }
wchar_t WithCapsLock(UINT, bool, HKL) { return 0; }
UINT Scan(UINT vk, HKL) { return vk; }
SHORT Map(wchar_t, HKL) { return -1; }
uint64_t Now() { return 0; }
void Pause(DWORD) {}
UINT Send(UINT count, INPUT* events) {
  for (UINT i = 0; i < count; ++i) {
    const auto& k = events[i].ki;
    if (!(k.dwFlags & KEYEVENTF_KEYUP)) downs.push_back(k.dwFlags & KEYEVENTF_UNICODE ? k.wScan : k.wVk);
  }
  return count;
}
}  // namespace input_api
}  // namespace chatter

int main() {
  ConfigManager config;
  config.config() = MakeDefaultConfig();
  ProfileManager profiles(config);
  RocketLeagueWindow window;
  game::OpponentContext opponents;
  QuickChatManager chat(config, profiles, window, opponents);
  auto& settings = config.settings();
  settings.typingMode = TypingMode::Unicode;
  settings.focusStabilityMs = settings.sendDelayMs = settings.charDelayMs = settings.chatOpenDelayMs = 0;
  auto& slot = *profiles.FindSlot(1);
  slot.messages = {L"q"};
  slot.opponentTarget = OpponentTarget::None;
  slot.smartRules.clear();
  slot.channel = ChatChannel::Team;
  chat.Start(nullptr);
  auto run = [&](direct::State install, direct::SendResult outcome, TriggerSource source = TriggerSource::Radial) {
    state = install;
    result = outcome;
    sent.clear();
    downs.clear();
    focused = true;
    chat.ClearCooldowns();
    assert(chat.Trigger(1, source).accepted);
    const auto deadline = GetTickCount64() + 3500;
    while (chat.Status().busy && GetTickCount64() < deadline) Sleep(2);
    assert(!chat.Status().busy);
  };
  using direct::SendResult;
  using direct::State;
  const std::vector<WORD> typed{'Y', 'q', VK_RETURN};

  run(State::Ready, SendResult::Sent);
  assert(sent == std::vector<std::string>{"team"} && downs.empty() && chat.LastSend().sent);
  assert(!chat.Trigger(1, TriggerSource::Radial).accepted);  // cooldowns still apply

  shiftHeld = true;  // nothing is typed, so a held modifier can't garble the line
  run(State::Ready, SendResult::Sent);
  assert(sent.size() == 1 && downs.empty() && chat.LastSend().sent);
  shiftHeld = false;

  run(State::Ready, SendResult::Unavailable);
  assert(sent.size() == 1 && downs == typed && chat.LastSend().sent);

  run(State::Ready, SendResult::Interrupted);
  assert(sent.size() == 1 && downs.empty() && !chat.LastSend().sent && !chat.LastSend().reason.empty());

  for (auto install : {State::NotInstalled, State::Off, State::Outdated}) {
    run(install, SendResult::Sent);
    assert(sent.empty() && downs == typed);
  }

  chat.SetTestMode(true);  // Practice never reaches the game
  run(State::Ready, SendResult::Sent, TriggerSource::Ui);
  assert(sent.empty() && downs.empty());
  chat.SetTestMode(false);

  focused = false;
  sent.clear();
  chat.ClearCooldowns();
  assert(chat.Trigger(1, TriggerSource::Radial).reason == BlockReason::GameNotForeground && sent.empty());
  chat.Stop();
  std::cout << "direct pipeline OK\n";
}
