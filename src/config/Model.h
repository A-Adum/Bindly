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

enum class HotkeyKind { Cancel, NextProfile, PrevProfile, RadialMenu };

enum class AppTheme : int {
  ElectricBlue = 0,
  MidnightNebula = 1,
  EmeraldMint = 2,
  SunsetEmber = 3,
  StealthOnyx = 4,
};

struct Hotkey;

struct BindingKey {
  uint64_t value = 0;

  constexpr BindingKey() = default;
  constexpr explicit BindingKey(uint64_t v) : value(v) {}
  constexpr explicit BindingKey(const Hotkey& hk);

  constexpr bool operator==(const BindingKey& other) const = default;
  constexpr auto operator<=>(const BindingKey& other) const = default;
  constexpr explicit operator uint64_t() const { return value; }
  constexpr bool empty() const { return value == 0; }
  constexpr bool valid() const { return value != 0; }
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

  constexpr bool isGamepad() const { return device == InputDevice::Gamepad; }
  constexpr bool valid() const {
    return isGamepad() ? (gamepadButtons != 0) : (vk != 0);
  }

  constexpr BindingKey bindingKey() const { return BindingKey(*this); }
  constexpr uint64_t   hash() const { return BindingKey(*this).value; }

  friend constexpr bool operator==(const Hotkey& a, const Hotkey& b) {
    if (a.device != b.device) return false;
    if (a.isGamepad()) return a.gamepadButtons == b.gamepadButtons;
    return a.vk == b.vk && a.mods == b.mods;
  }
  friend constexpr bool operator!=(const Hotkey& a, const Hotkey& b) { return !(a == b); }
};

constexpr BindingKey::BindingKey(const Hotkey& hk) {
  if (!hk.valid()) {
    value = 0;
  } else if (hk.device == InputDevice::Gamepad) {
    // Tag bit 56 set to distinguish gamepad chords from keyboard/mouse bindings.
    value = (uint64_t{1} << 56) | static_cast<uint64_t>(hk.gamepadButtons);
  } else {
    value = (static_cast<uint64_t>(hk.mods) << 16) | static_cast<uint64_t>(hk.vk);
  }
}

enum class ChatChannel : int { All = 0, Team = 1, Party = 2 };

enum class TimingPreset : int {
  Fast = 0,
  Balanced = 1,
  Compatibility = 2,
  Custom = 3,
};

// How a character is converted into synthetic keyboard input.
enum class TypingMode : int {
  Auto = 0,        // layout-aware virtual key + scancode, Unicode fallback (best for games)
  Unicode = 1,     // always KEYEVENTF_UNICODE
  VirtualKey = 2,  // always layout-mapped virtual keys, unmappable characters are skipped
};
// A quick chat lives at a position on the radial wheel. Its index inside the profile's
// slot vector is its wheel position: wheel = index / 8, sector = index % 8.
// Quick chats are intentionally NOT individually bindable; the radial menu is the only
// way to send them, so a profile can hold far more messages than a keyboard could bind.
struct QuickChatSlot {
  uint32_t     id = 0;   // stable id, unique inside its profile
  std::wstring name;
  std::wstring message;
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

  // --- Timing (milliseconds) & Presets ---
  TimingPreset timingPreset = TimingPreset::Balanced;
  int  charDelayMs = 22;          // per character
  int  charJitterPercent = 35;    // +/- variation applied when randomizeTyping
  bool randomizeTyping = true;
  int  chatOpenDelayMs = 90;      // after pressing the chat key
  int  sendDelayMs = 60;          // after the last character, before Enter
  // --- Safety / anti-spam ---
  Hotkey cancelHotkey{0x58 /*X*/, Mod::Ctrl | Mod::Shift};
  Hotkey nextProfileHotkey{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::RB};
  Hotkey prevProfileHotkey{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::LB};
  Hotkey radialHotkey{InputDevice::Gamepad, 0, 0, Pad::Back};
  bool   enableRadialMenu = true;
  int    radialDeadzone = 8000;
  int    radialScalePercent = 100; // 60% to 200% (default 100)
  int    radialPositionMode = 0;   // 0 = Center, 1 = Top-Center, 2 = Bottom-Center, 3 = Left, 4 = Right, 5 = Custom
  int    radialOffsetX = 0;        // pixel offset (-1000 .. +1000)
  int    radialOffsetY = 0;        // pixel offset (-1000 .. +1000)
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
  bool       closeToTray = false;
  int          controllerNamingStyle = 0; // 0 = Auto/Xbox, 1 = PlayStation
  std::wstring preferredController = L"auto"; // "auto" or specific device name
  AppTheme     appTheme = AppTheme::ElectricBlue;

  // --- Window & session state ---
  int  windowX = -1;
  int  windowY = -1;
  int  windowWidth = 1040;
  int  windowHeight = 700;
  bool windowMaximized = false;
  bool firstRun = false;
  bool autoCheckUpdates = true;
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
// "Wheel 1 · Up" — where this slot index sits on the radial menu.
std::wstring RadialPositionLabel(size_t slotIndex);
// 8 sectors per radial wheel page.
constexpr size_t kRadialSectorCount = 8;
const wchar_t* TypingModeName(TypingMode m);

// Builds the stock configuration: six profiles (Default, Ranked, Casual, Tournament,
// Funny, Team), the first one populated with 16 ready-to-edit quick-chat slots.
Config MakeDefaultConfig();

// 16 by default, but nothing in the code assumes it: slots are a dynamic vector and the
// UI grows with them.
constexpr int kDefaultSlotCount = 16;
}  // namespace chatter

template <>
struct std::hash<chatter::BindingKey> {
  size_t operator()(const chatter::BindingKey& k) const noexcept {
    return std::hash<uint64_t>{}(k.value);
  }
};
