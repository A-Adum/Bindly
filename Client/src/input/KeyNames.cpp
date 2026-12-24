#include "input/KeyNames.h"

#include <windows.h>
#include <algorithm>
#include "core/StringUtil.h"

namespace chatter {
const std::vector<KeyName>& AllKeyNames() {
  static const std::vector<KeyName> keys = {
    {VK_LBUTTON,L"MOUSE1",L"Left click"}, {VK_RBUTTON,L"MOUSE2",L"Right click"},
    {VK_LSHIFT,L"LSHIFT",L"Left Shift"}, {VK_RSHIFT,L"RSHIFT",L"Right Shift"},
    {VK_LCONTROL,L"LCTRL",L"Left Ctrl"}, {VK_RCONTROL,L"RCTRL",L"Right Ctrl"},
    {VK_LMENU,L"LALT",L"Left Alt"}, {VK_RMENU,L"RALT",L"Right Alt"},
    {VK_MBUTTON,L"MOUSE3",L"Mouse 3"}, {VK_XBUTTON1,L"MOUSE4",L"Mouse 4"}, {VK_XBUTTON2,L"MOUSE5",L"Mouse 5"},
    {VK_BACK,L"BACKSPACE",L"Backspace"}, {VK_TAB,L"TAB",L"Tab"}, {VK_RETURN,L"ENTER",L"Enter"},
    {VK_PAUSE,L"PAUSE",L"Pause"}, {VK_CAPITAL,L"CAPSLOCK",L"Caps Lock"}, {VK_ESCAPE,L"ESC",L"Escape"},
    {VK_SPACE,L"SPACE",L"Space"}, {VK_PRIOR,L"PAGEUP",L"Page Up"}, {VK_NEXT,L"PAGEDOWN",L"Page Down"},
    {VK_END,L"END",L"End"}, {VK_HOME,L"HOME",L"Home"}, {VK_LEFT,L"LEFT",L"Left"},
    {VK_UP,L"UP",L"Up"}, {VK_RIGHT,L"RIGHT",L"Right"}, {VK_DOWN,L"DOWN",L"Down"},
    {VK_SNAPSHOT,L"PRINTSCREEN",L"Print Screen"}, {VK_INSERT,L"INSERT",L"Insert"}, {VK_DELETE,L"DELETE",L"Delete"},
    {'0',L"0",L"0"}, {'1',L"1",L"1"}, {'2',L"2",L"2"}, {'3',L"3",L"3"}, {'4',L"4",L"4"},
    {'5',L"5",L"5"}, {'6',L"6",L"6"}, {'7',L"7",L"7"}, {'8',L"8",L"8"}, {'9',L"9",L"9"},
    {'A',L"A",L"A"}, {'B',L"B",L"B"}, {'C',L"C",L"C"}, {'D',L"D",L"D"}, {'E',L"E",L"E"},
    {'F',L"F",L"F"}, {'G',L"G",L"G"}, {'H',L"H",L"H"}, {'I',L"I",L"I"}, {'J',L"J",L"J"},
    {'K',L"K",L"K"}, {'L',L"L",L"L"}, {'M',L"M",L"M"}, {'N',L"N",L"N"}, {'O',L"O",L"O"},
    {'P',L"P",L"P"}, {'Q',L"Q",L"Q"}, {'R',L"R",L"R"}, {'S',L"S",L"S"}, {'T',L"T",L"T"},
    {'U',L"U",L"U"}, {'V',L"V",L"V"}, {'W',L"W",L"W"}, {'X',L"X",L"X"}, {'Y',L"Y",L"Y"}, {'Z',L"Z",L"Z"},
    {VK_NUMPAD0,L"NUMPAD0",L"NumPad 0"}, {VK_NUMPAD1,L"NUMPAD1",L"NumPad 1"},
    {VK_NUMPAD2,L"NUMPAD2",L"NumPad 2"}, {VK_NUMPAD3,L"NUMPAD3",L"NumPad 3"},
    {VK_NUMPAD4,L"NUMPAD4",L"NumPad 4"}, {VK_NUMPAD5,L"NUMPAD5",L"NumPad 5"},
    {VK_NUMPAD6,L"NUMPAD6",L"NumPad 6"}, {VK_NUMPAD7,L"NUMPAD7",L"NumPad 7"},
    {VK_NUMPAD8,L"NUMPAD8",L"NumPad 8"}, {VK_NUMPAD9,L"NUMPAD9",L"NumPad 9"},
    {VK_MULTIPLY,L"MULTIPLY",L"NumPad *"}, {VK_ADD,L"ADD",L"NumPad +"},
    {VK_SEPARATOR,L"SEPARATOR",L"NumPad Separator"}, {VK_SUBTRACT,L"SUBTRACT",L"NumPad -"},
    {VK_DECIMAL,L"DECIMAL",L"NumPad ."}, {VK_DIVIDE,L"DIVIDE",L"NumPad /"},
    {VK_F1,L"F1",L"F1"}, {VK_F2,L"F2",L"F2"}, {VK_F3,L"F3",L"F3"}, {VK_F4,L"F4",L"F4"},
    {VK_F5,L"F5",L"F5"}, {VK_F6,L"F6",L"F6"}, {VK_F7,L"F7",L"F7"}, {VK_F8,L"F8",L"F8"},
    {VK_F9,L"F9",L"F9"}, {VK_F10,L"F10",L"F10"}, {VK_F11,L"F11",L"F11"}, {VK_F12,L"F12",L"F12"},
    {VK_F13,L"F13",L"F13"}, {VK_F14,L"F14",L"F14"}, {VK_F15,L"F15",L"F15"}, {VK_F16,L"F16",L"F16"},
    {VK_F17,L"F17",L"F17"}, {VK_F18,L"F18",L"F18"}, {VK_F19,L"F19",L"F19"}, {VK_F20,L"F20",L"F20"},
    {VK_F21,L"F21",L"F21"}, {VK_F22,L"F22",L"F22"}, {VK_F23,L"F23",L"F23"}, {VK_F24,L"F24",L"F24"},
    {VK_NUMLOCK,L"NUMLOCK",L"Num Lock"}, {VK_SCROLL,L"SCROLLLOCK",L"Scroll Lock"},
    {VK_OEM_1,L"OEM1",L";"}, {VK_OEM_PLUS,L"PLUS",L"="}, {VK_OEM_COMMA,L"COMMA",L","},
    {VK_OEM_MINUS,L"MINUS",L"-"}, {VK_OEM_PERIOD,L"PERIOD",L"."}, {VK_OEM_2,L"OEM2",L"/"},
    {VK_OEM_3,L"OEM3",L"`"}, {VK_OEM_4,L"OEM4",L"["}, {VK_OEM_5,L"OEM5",L"\\"},
    {VK_OEM_6,L"OEM6",L"]"}, {VK_OEM_7,L"OEM7",L"'"}, {VK_OEM_102,L"OEM102",L"OEM 102"},
    {VK_VOLUME_MUTE,L"VOLUMEMUTE",L"Volume Mute"}, {VK_VOLUME_DOWN,L"VOLUMEDOWN",L"Volume Down"},
    {VK_VOLUME_UP,L"VOLUMEUP",L"Volume Up"}, {VK_MEDIA_NEXT_TRACK,L"MEDIANEXT",L"Next Track"},
    {VK_MEDIA_PREV_TRACK,L"MEDIAPREV",L"Previous Track"}, {VK_MEDIA_STOP,L"MEDIASTOP",L"Media Stop"},
    {VK_MEDIA_PLAY_PAUSE,L"MEDIAPLAYPAUSE",L"Play / Pause"}
  };
  return keys;
}
std::wstring VkDisplayName(uint32_t vk) {
  for (const auto& key : AllKeyNames()) if (key.vk == vk) return key.display;
  return vk ? L"Unknown key" : L"";
}
std::wstring VkStorageName(uint32_t vk) {
  for (const auto& key : AllKeyNames()) if (key.vk == vk) return key.storage;
  return L"";
}
uint32_t VkFromStorageName(std::wstring_view token) {
  const auto value = Trim(token);
  for (const auto& key : AllKeyNames()) {
    if (IEquals(value, key.storage) || IEquals(value, key.display)) return key.vk;
  }
  return 0;
}
bool IsModifierVk(uint32_t vk) {
  return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
         (vk >= VK_LSHIFT && vk <= VK_RMENU);
}
bool IsMouseVk(uint32_t vk) { return vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2; }
bool IsForbiddenHotkeyVk(uint32_t vk) {
  return !vk || IsModifierVk(vk) || vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_F12 ||
         VkStorageName(vk).empty();
}
struct GamepadButtonEntry {
  uint32_t       mask;
  const wchar_t* storage;
  const wchar_t* xbox;
  const wchar_t* ps;

  const wchar_t* Display(int model) const {
    if (model == kDualShock4 && mask == Pad::Misc1) return L"Misc 1"; // No microphone button on PS4.
    return IsPlayStation(model) ? ps : xbox;
  }
};

static const GamepadButtonEntry kGamepadButtons[] = {
  {Pad::LT,         L"LT",         L"LT",         L"L2"},
  {Pad::RT,         L"RT",         L"RT",         L"R2"},
  {Pad::LB,         L"LB",         L"LB",         L"L1"},
  {Pad::RB,         L"RB",         L"RB",         L"R1"},
  {Pad::Back,       L"BACK",       L"View",       L"Share"},
  {Pad::Start,      L"START",      L"Menu",       L"Options"},
  {Pad::LeftThumb,  L"LEFT_THUMB", L"LS",         L"L3"},
  {Pad::RightThumb, L"RIGHT_THUMB",L"RS",         L"R3"},
  {Pad::Guide,      L"GUIDE",      L"Xbox",       L"PS"},
  {Pad::Touchpad,   L"TOUCHPAD",   L"Touchpad",   L"Touchpad"},
  {Pad::DPadUp,     L"DPAD_UP",    L"D-Pad Up",   L"D-Pad Up"},
  {Pad::DPadDown,   L"DPAD_DOWN",  L"D-Pad Down", L"D-Pad Down"},
  {Pad::DPadLeft,   L"DPAD_LEFT",  L"D-Pad Left", L"D-Pad Left"},
  {Pad::DPadRight,  L"DPAD_RIGHT", L"D-Pad Right",L"D-Pad Right"},
  {Pad::Y,          L"Y",          L"Y",          L"Triangle"},
  {Pad::X,          L"X",          L"X",          L"Square"},
  {Pad::B,          L"B",          L"B",          L"Circle"},
  {Pad::A,          L"A",          L"A",          L"Cross"},
  {Pad::Misc1,      L"MISC1",      L"Paddle/Mic", L"Mute"},
};

std::wstring GamepadButtonDisplay(uint32_t mask, int namingStyle) {
  if (!mask) return L"";
  std::wstring res;
  for (const auto& e : kGamepadButtons) {
    if (mask & e.mask) {
      if (!res.empty()) res += L" + ";
      res += e.Display(namingStyle);
    }
  }
  return res;
}

std::wstring GamepadButtonSingleName(uint32_t singleBit, int namingStyle) {
  for (const auto& e : kGamepadButtons) {
    if (e.mask == singleBit) {
      return e.Display(namingStyle);
    }
  }
  return L"";
}

std::wstring GamepadButtonStorage(uint32_t mask) {
  if (!mask) return L"";
  std::wstring res;
  for (const auto& e : kGamepadButtons) {
    if (mask & e.mask) {
      if (!res.empty()) res += L"+";
      res += e.storage;
    }
  }
  return res;
}

uint32_t GamepadButtonFromStorage(std::wstring_view token) {
  std::wstring upper = ToUpper(Trim(token));
  for (const auto& e : kGamepadButtons) {
    if (upper == e.storage) return e.mask;
  }
  if (upper == L"SELECT" || upper == L"VIEW" || upper == L"SHARE") return Pad::Back;
  if (upper == L"MENU" || upper == L"OPTIONS") return Pad::Start;
  if (upper == L"L1") return Pad::LB;
  if (upper == L"R1") return Pad::RB;
  if (upper == L"L2") return Pad::LT;
  if (upper == L"R2") return Pad::RT;
  if (upper == L"L3" || upper == L"LEFT_THUMB") return Pad::LeftThumb;
  if (upper == L"R3" || upper == L"RIGHT_THUMB") return Pad::RightThumb;
  if (upper == L"DPADUP") return Pad::DPadUp;
  if (upper == L"DPADDOWN") return Pad::DPadDown;
  if (upper == L"DPADLEFT") return Pad::DPadLeft;
  if (upper == L"DPADRIGHT") return Pad::DPadRight;
  return 0;
}

uint32_t GamepadButtonsFromStorage(std::wstring_view text) {
  std::wstring trimmed = Trim(text);
  if (trimmed.empty()) return 0;
  // Tolerate the "PAD:" prefix so a value copied out of a hotkey field still parses.
  if (StartsWith(ToUpper(trimmed), L"PAD:")) trimmed = trimmed.substr(4);
  uint32_t mask = 0;
  for (const auto& part : Split(trimmed, L'+', false)) mask |= GamepadButtonFromStorage(part);
  return mask;
}

std::wstring HotkeyStorage(const Hotkey& hk) {
  if (hk.isGamepad()) {
    if (!hk.gamepadButtons) return {};
    return L"PAD:" + GamepadButtonStorage(hk.gamepadButtons);
  }
  const auto key = VkStorageName(hk.vk);
  if (key.empty()) return {};
  std::wstring result;
  if (hk.mods & Mod::Ctrl) result += L"CTRL+";
  if (hk.mods & Mod::Alt) result += L"ALT+";
  if (hk.mods & Mod::Shift) result += L"SHIFT+";
  if (hk.mods & Mod::Win) result += L"WIN+";
  return result + key;
}

std::wstring HotkeyDisplay(const Hotkey& hk, int namingStyle) {
  if (!hk.valid()) return L"Unbound";
  if (hk.isGamepad()) {
    return L"Pad: " + GamepadButtonDisplay(hk.gamepadButtons, namingStyle);
  }
  std::wstring result;
  if (hk.mods & Mod::Ctrl) result += L"Ctrl + ";
  if (hk.mods & Mod::Alt) result += L"Alt + ";
  if (hk.mods & Mod::Shift) result += L"Shift + ";
  if (hk.mods & Mod::Win) result += L"Win + ";
  return result + VkDisplayName(hk.vk);
}

Hotkey HotkeyFromStorage(std::wstring_view text) {
  std::wstring trimmed = Trim(text);
  if (trimmed.empty()) return {};
  if (StartsWith(ToUpper(trimmed), L"PAD:")) {
    std::wstring body = trimmed.substr(4);
    const auto parts = Split(body, L'+', false);
    uint32_t mask = 0;
    for (const auto& part : parts) {
      uint32_t btn = GamepadButtonFromStorage(part);
      if (btn) mask |= btn;
    }
    if (mask) {
      Hotkey hk;
      hk.device = InputDevice::Gamepad;
      hk.gamepadButtons = mask;
      return hk;
    }
    return {};
  }
  const auto parts = Split(trimmed, L'+', true);
  Hotkey result;
  if (parts.empty()) return {};
  for (size_t i = 0; i < parts.size(); ++i) {
    const auto part = ToUpper(Trim(parts[i]));
    uint32_t modifier = Mod::None;
    if (part == L"CTRL") modifier = Mod::Ctrl;
    else if (part == L"ALT") modifier = Mod::Alt;
    else if (part == L"SHIFT") modifier = Mod::Shift;
    else if (part == L"WIN") modifier = Mod::Win;
    if (modifier) {
      if (i + 1 == parts.size() || (result.mods & modifier)) return {};
      result.mods |= modifier;
    } else {
      if (i + 1 != parts.size()) return {};
      result.vk = VkFromStorageName(part);
      if (!result.vk) return {};
    }
  }
  return result;
}

Hotkey NormalizeCapturedHotkey(uint32_t vk, uint32_t mods) {
  mods &= Mod::Ctrl | Mod::Alt | Mod::Shift | Mod::Win;
  if (IsModifierVk(vk)) {
    if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) mods |= Mod::Shift;
    else if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) mods |= Mod::Ctrl;
    else if (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU) mods |= Mod::Alt;
    else mods |= Mod::Win;
    return {InputDevice::Keyboard, 0, mods, 0};
  }
  return {InputDevice::Keyboard, vk, mods, 0};
}

std::wstring ValidateHotkey(const Hotkey& hk) {
  if (hk.isGamepad()) {
    if (!hk.gamepadButtons) return L"Choose at least one controller button.";
    return L"";
  }
  if (!hk.valid()) return hk.mods ? L"Choose a key, not only modifiers." : L"";
  if (hk.mods & ~(Mod::Ctrl | Mod::Alt | Mod::Shift | Mod::Win)) return L"Unknown modifier flags.";
  if (IsForbiddenHotkeyVk(hk.vk)) return L"This key is reserved or cannot be bound globally.";
  if (hk.mods & Mod::Win) return L"Windows-key shortcuts are reserved by the system.";
  if ((hk.mods & Mod::Alt) && (hk.vk == VK_TAB || hk.vk == VK_ESCAPE || hk.vk == VK_F4 || hk.vk == VK_SPACE))
    return L"This Alt shortcut is reserved by Windows.";
  if ((hk.mods & Mod::Ctrl) && (hk.vk == VK_ESCAPE || hk.vk == VK_BACK ||
      (hk.vk == VK_DELETE && (hk.mods & Mod::Alt)))) return L"This Ctrl shortcut is reserved by Windows.";
  return L"";
}
}  // namespace chatter
