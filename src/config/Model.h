// Chatter - plain configuration data model. No Win32, no logic.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace chatter {

// Modifier bitmask. Values intentionally match RegisterHotKey's MOD_* flags so the
// hotkey manager can pass them straight through (MOD_ALT 1, MOD_CONTROL 2,
// MOD_SHIFT 4, MOD_WIN 8).
namespace Mod {
enum : uint32_t {
  None = 0,
  Alt = 0x0001,
  Ctrl = 0x0002,
  Shift = 0x0004,
  Win = 0x0008,
};
}

namespace Pad {
enum : uint32_t {
  None = 0,
  DPadUp = 0x0001,
  DPadDown = 0x0002,
  DPadLeft = 0x0004,
  DPadRight = 0x0008,
  Start = 0x0010,       // Menu / Options
  Back = 0x0020,        // View / Share / Select
  LeftThumb = 0x0040,   // LS / L3
  RightThumb = 0x0080,  // RS / R3
  LB = 0x0100,          // Left Bumper / L1
  RB = 0x0200,          // Right Bumper / R1
  LT = 0x0400,          // Left Trigger / L2
  RT = 0x0800,          // Right Trigger / R2
  A = 0x1000,           // A / Cross
  B = 0x2000,           // B / Circle
  X = 0x4000,           // X / Square
  Y = 0x8000,           // Y / Triangle
  Touchpad = 0x010000,  // PS4 / PS5 DualSense Touchpad click
  Guide = 0x020000,     // PS / Xbox / Home button
  Misc1 = 0x040000,     // Mic button / Paddle
};
}  // namespace Pad

enum class InputDevice : uint8_t {
  Keyboard = 0,
  Gamepad = 1,
};

struct Hotkey {
  InputDevice device = InputDevice::Keyboard;
  uint32_t    vk = 0;              // For Keyboard/Mouse: virtual-key code.
  uint32_t    mods = 0;            // For Keyboard/Mouse: Mod::* bitmask.
  uint32_t    gamepadButtons = 0;  // For Gamepad: Pad::* bitmask (supports chords).

  constexpr Hotkey() = default;
  constexpr Hotkey(uint32_t v, uint32_t m = Mod::None)
      : device(InputDevice::Keyboard), vk(v), mods(m), gamepadButtons(0) {}
  constexpr Hotkey(InputDevice dev, uint32_t v, uint32_t m, uint32_t pad)
      : device(dev), vk(v), mods(m), gamepadButtons(pad) {}

  bool isGamepad() const { return device == InputDevice::Gamepad; }
  bool valid() const {
    return isGamepad() ? (gamepadButtons != 0) : (vk != 0);
  }

  friend bool operator==(const Hotkey& a, const Hotkey& b) {
    if (a.device != b.device) return false;
    if (a.isGamepad()) return a.gamepadButtons == b.gamepadButtons;
    return a.vk == b.vk && a.mods == b.mods;
  }
  friend bool operator!=(const Hotkey& a, const Hotkey& b) { return !(a == b); }
};

enum class ChatChannel : int { All = 0, Team = 1, Party = 2 };

// How a character is converted into synthetic keyboard input.
enum class TypingMode : int {
  Auto = 0,        // layout-aware virtual key + scancode, Unicode fallback (best for games)
  Unicode = 1,     // always KEYEVENTF_UNICODE
  VirtualKey = 2,  // always layout-mapped virtual keys, unmappable characters are skipped
};

struct QuickChatSlot {
  uint32_t     id = 0;   // stable id, unique inside its profile
  std::wstring name;
  std::wstring message;
  Hotkey       bind;
  ChatChannel  channel = ChatChannel::All;
  bool         enabled = true;
};

struct Profile {
  std::wstring               id;    // stable, generated once
  std::wstring               name;
  std::vector<QuickChatSlot> slots;
  uint32_t                   nextSlotId = 1;
};

struct Settings {
  // --- Rocket League chat keys (never assumed; user editable) ---
  Hotkey allChatKey{0x54 /*T*/, Mod::None};
  Hotkey teamChatKey{0x59 /*Y*/, Mod::None};
  Hotkey partyChatKey{0x55 /*U*/, Mod::None};

  // --- Timing (milliseconds) ---
  int  charDelayMs = 22;          // per character
  int  charJitterPercent = 35;    // +/- variation applied when randomizeTyping
  bool randomizeTyping = true;
  int  chatOpenDelayMs = 90;      // after pressing the chat key
  int  sendDelayMs = 60;          // after the last character, before Enter

  // --- Safety / anti-spam ---
  Hotkey cancelHotkey{0x58 /*X*/, Mod::Ctrl | Mod::Shift};
  int    globalCooldownMs = 600;
  int    perMessageCooldownMs = 1500;
  bool   queueMessages = false;   // disabled by default, on purpose
  int    maxQueueLength = 3;
  int    maxMessageLength = 180;
  bool   requireForeground = true;

  // --- Behaviour ---
  bool       quickChatEnabled = true;   // master switch
  bool       startWithWindows = false;
  bool       startMinimized = false;
  bool       minimizeToTray = true;
  bool       notifyOnSend = false;
  TypingMode typingMode = TypingMode::Auto;

  // --- Game detection ---
  std::wstring processName = L"RocketLeague.exe";
  int          detectIntervalMs = 1000;   // window rescan throttle, also UI status refresh

  // --- Diagnostics ---
  bool logToFile = true;
  int  logLevel = 2;  // LogLevel::Info
};

struct Config {
  int                  version = 1;
  Settings             settings;
  std::vector<Profile> profiles;
  std::wstring         activeProfileId;
};

const wchar_t* ChannelShortName(ChatChannel c);   // "All" / "Team" / "Party"
const wchar_t* ChannelDisplayName(ChatChannel c); // "All Chat" / "Team Chat" / "Party Chat"
const wchar_t* TypingModeName(TypingMode m);

// Builds the stock configuration: six profiles (Default, Ranked, Casual, Tournament,
// Funny, Team), the first one populated with 16 ready-to-edit quick-chat slots.
Config MakeDefaultConfig();

// 16 by default, but nothing in the code assumes it: slots are a dynamic vector and the
// UI grows with them.
constexpr int kDefaultSlotCount = 16;

}  // namespace chatter
