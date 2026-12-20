// Chatter - virtual-key <-> human name mapping and hotkey text formatting.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "config/Model.h"

namespace chatter {

struct KeyName {
  uint32_t       vk;
  const wchar_t* storage;  // stable token written to JSON, e.g. "NUMPAD1"
  const wchar_t* display;  // shown in the UI, e.g. "NumPad 1"
};

const std::vector<KeyName>& AllKeyNames();

// "NumPad 1", "F1", "Mouse 4", "A", "-" ... Empty string for vk == 0.
std::wstring VkDisplayName(uint32_t vk);
// Stable token for JSON. Empty string for vk == 0.
std::wstring VkStorageName(uint32_t vk);
// Parses a stable token (case-insensitive). Returns 0 when unknown.
uint32_t     VkFromStorageName(std::wstring_view token);

bool IsModifierVk(uint32_t vk);   // Ctrl/Alt/Shift/Win (incl. L/R variants)
bool IsMouseVk(uint32_t vk);      // VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2
// Keys Windows refuses to register globally or that would be dangerous to steal.
bool IsForbiddenHotkeyVk(uint32_t vk);

// Gamepad button display / storage formatting (namingStyle: 0 = Xbox, 1 = PlayStation)
std::wstring GamepadButtonDisplay(uint32_t buttonMask, int namingStyle = 0);
std::wstring GamepadButtonSingleName(uint32_t singleBit, int namingStyle = 0);
std::wstring GamepadButtonStorage(uint32_t buttonMask);
uint32_t     GamepadButtonFromStorage(std::wstring_view token);
// Parses a "+"-joined button list back into a mask. Unlike a chord, the result is used
// as a *set* by radial wheel navigation: any listed button acts on its own.
uint32_t     GamepadButtonsFromStorage(std::wstring_view text);
std::wstring HotkeyDisplay(const Hotkey& hk, int namingStyle = 0);
// "CTRL+SHIFT+F1", "" when unbound.
std::wstring HotkeyStorage(const Hotkey& hk);
Hotkey       HotkeyFromStorage(std::wstring_view text);

// Normalizes left/right modifier keys to their generic form and folds a bare modifier
// press into the modifier mask (so "Ctrl" alone never becomes a bind).
Hotkey NormalizeCapturedHotkey(uint32_t vk, uint32_t mods);

// Human readable reason why a hotkey cannot be used, or empty when it is fine.
std::wstring ValidateHotkey(const Hotkey& hk);

}  // namespace chatter
