// Bindly - direct chat: sends a line through Rocket League's local Stats API instead of typing it.
// Private builds only (BINDLY_FLIPKIT). Works only after tools/direct-chat patched TAGame.upk.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "config/Model.h"

namespace chatter::direct {

enum class State {
  NotInstalled,
  Off,
  Outdated,  // TAGame.upk is no longer the file that was patched, usually after a game update
  Ready,
};

struct Install {
  State        state = State::NotInstalled;
  std::string  command;  // secret: never log it
  std::wstring package;
  int          port = 0;
};

// Reads direct-chat.json from `dir` (Bindly's data folder) and checks the game file against it.
Install Load(const std::wstring& dir);
bool SetEnabled(const std::wstring& dir, bool enabled);

// The exact bytes the patched game compares, or empty when the line can't be sent this way.
std::string Command(const Install& install, ChatChannel channel, std::wstring_view text);

enum class SendResult {
  Sent,         // handed to the game; the Stats API never confirms chat
  Unavailable,  // nothing was sent, so typing the line instead is safe
  Interrupted,  // part of the command left; sending again could repeat the message
};
SendResult Send(int port, std::string_view command);

}  // namespace chatter::direct
