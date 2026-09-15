#include "config/Serialize.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>
#include "core/StringUtil.h"
#include "input/KeyNames.h"

namespace chatter {
namespace {
using json::Value;
void Read(const Value& v, const wchar_t* key, bool& out) { if (v[key].isBool()) out = v[key].asBool(); }
void Read(const Value& v, const wchar_t* key, int& out) {
  if (!v[key].isNumber()) return;
  const double n = v[key].asDouble();
  if (std::isfinite(n)) out = static_cast<int>(std::clamp(n, static_cast<double>(INT32_MIN), static_cast<double>(INT32_MAX)));
}
void Read(const Value& v, const wchar_t* key, std::wstring& out) { if (v[key].isString()) out = v[key].asString(); }
void Read(const Value& v, const wchar_t* key, Hotkey& out) { if (v.has(key)) FromJson(v[key], out); }
uint32_t ReadId(const Value& v, uint32_t fallback) {
  if (!v.isNumber()) return fallback;
  const double n = v.asDouble();
  return std::isfinite(n) && n >= 1 && n <= UINT32_MAX && std::floor(n) == n ? static_cast<uint32_t>(n) : fallback;
}
void BoundText(std::wstring& text, size_t length) {
  if (text.size() > length) {
    size_t end = length;
    if (end && IsHighSurrogate(text[end - 1])) --end;
    text.resize(end);
  }
}
}
Value ToJson(const Hotkey& hk) { return Value(HotkeyStorage(hk)); }
Value ToJson(const QuickChatSlot& slot) {
  auto v = Value::Object();
  v.set(L"id", Value(static_cast<double>(slot.id)));
  v.set(L"name", Value(slot.name));
  auto messages = Value::Array();
  for (const auto& message : slot.messages) messages.push(Value(message));
  v.set(L"messages", std::move(messages));
  v.set(L"channel", Value(static_cast<int>(slot.channel)));
  v.set(L"enabled", Value(slot.enabled));
  return v;
}
Value ToJson(const QuickChatWheel& wheel) {
  auto v = Value::Object();
  v.set(L"name", Value(wheel.name));
  auto slots = Value::Array();
  for (const auto& slot : wheel.slots) slots.push(ToJson(slot));
  v.set(L"slots", std::move(slots));
  return v;
}
Value ToJson(const Profile& profile) {
  auto v = Value::Object();
  v.set(L"kind", Value(L"chatter.profile")); v.set(L"version", Value(2));
  v.set(L"id", Value(profile.id)); v.set(L"name", Value(profile.name));
  v.set(L"nextSlotId", Value(static_cast<double>(profile.nextSlotId)));
  auto wheels = Value::Array();
  for (const auto& wheel : profile.wheels) wheels.push(ToJson(wheel));
  v.set(L"wheels", std::move(wheels));
  return v;
}
Value ToJson(const Settings& settings) {
  Settings s = settings;
  ClampSettings(s);
  auto v = Value::Object();
  v.set(L"allChatKey", ToJson(s.allChatKey)); v.set(L"teamChatKey", ToJson(s.teamChatKey));
  v.set(L"partyChatKey", ToJson(s.partyChatKey)); v.set(L"cancelHotkey", ToJson(s.cancelHotkey));
  v.set(L"nextProfileHotkey", ToJson(s.nextProfileHotkey));
  v.set(L"prevProfileHotkey", ToJson(s.prevProfileHotkey));
  v.set(L"radialHotkey", ToJson(s.radialHotkey));
  v.set(L"enableRadialMenu", Value(s.enableRadialMenu));
  v.set(L"radialDeadzone", Value(s.radialDeadzone));
  v.set(L"radialScalePercent", Value(s.radialScalePercent));
  v.set(L"radialPositionMode", Value(s.radialPositionMode));
  v.set(L"radialOffsetX", Value(s.radialOffsetX));
  v.set(L"radialOffsetY", Value(s.radialOffsetY));
  v.set(L"timingPreset", Value(static_cast<int>(s.timingPreset)));
  v.set(L"charDelayMs", Value(s.charDelayMs)); v.set(L"charJitterPercent", Value(s.charJitterPercent));
  v.set(L"randomizeTyping", Value(s.randomizeTyping)); v.set(L"chatOpenDelayMs", Value(s.chatOpenDelayMs));
  v.set(L"sendDelayMs", Value(s.sendDelayMs)); v.set(L"globalCooldownMs", Value(s.globalCooldownMs));
  v.set(L"perMessageCooldownMs", Value(s.perMessageCooldownMs)); v.set(L"queueMessages", Value(s.queueMessages));
  v.set(L"maxQueueLength", Value(s.maxQueueLength)); v.set(L"maxMessageLength", Value(s.maxMessageLength));
  v.set(L"requireForeground", Value(true)); v.set(L"quickChatEnabled", Value(s.quickChatEnabled));
  v.set(L"startWithWindows", Value(s.startWithWindows)); v.set(L"startMinimized", Value(s.startMinimized));
  v.set(L"minimizeToTray", Value(s.minimizeToTray)); v.set(L"notifyOnSend", Value(s.notifyOnSend));
  v.set(L"typingMode", Value(static_cast<int>(s.typingMode))); v.set(L"processName", Value(L"RocketLeague.exe"));
  v.set(L"detectIntervalMs", Value(s.detectIntervalMs)); v.set(L"logToFile", Value(s.logToFile));
  v.set(L"logLevel", Value(s.logLevel));
  v.set(L"closeToTray", Value(s.closeToTray));
  v.set(L"controllerNamingStyle", Value(s.controllerNamingStyle));
  v.set(L"preferredController", Value(s.preferredController));
  v.set(L"appTheme", Value(static_cast<int>(s.appTheme)));
  v.set(L"windowX", Value(s.windowX)); v.set(L"windowY", Value(s.windowY));
  v.set(L"windowWidth", Value(s.windowWidth)); v.set(L"windowHeight", Value(s.windowHeight));
  v.set(L"windowMaximized", Value(s.windowMaximized));
  v.set(L"firstRun", Value(s.firstRun));
  v.set(L"autoCheckUpdates", Value(s.autoCheckUpdates));
  return v;
}
Value ToJson(const Config& config) {
  auto v = Value::Object();
  v.set(L"kind", Value(L"chatter.config")); v.set(L"version", Value(config.version));
  v.set(L"settings", ToJson(config.settings)); v.set(L"activeProfileId", Value(config.activeProfileId));
  auto profiles = Value::Array();
  for (const auto& profile : config.profiles) profiles.push(ToJson(profile));
  v.set(L"profiles", std::move(profiles));
  return v;
}
void FromJson(const Value& v, Hotkey& out) {
  if (!v.isString()) return;
  out = HotkeyFromStorage(v.asString());
  if (!ValidateHotkey(out).empty()) out = {};
}
bool FromJson(const Value& v, QuickChatSlot& out) {
  if (!v.isObject()) return false;
  out.id = ReadId(v[L"id"], out.id);
  Read(v,L"name",out.name);
  Read(v,L"enabled",out.enabled);
  // Slots used to hold a single "message" string; they now hold interchangeable variants.
  // Legacy configs also carry a per-slot "bind", which is radial-only now and ignored.
  if (v.has(L"messages") && v[L"messages"].isArray()) {
    out.messages.clear();
    for (const auto& item : v[L"messages"].items())
      if (item.isString()) out.messages.push_back(item.asString());
  } else if (v.has(L"message")) {
    std::wstring single;
    Read(v,L"message",single);
    out.messages.assign(1, single);
  }
  int channel = static_cast<int>(out.channel); Read(v,L"channel",channel);
  out.channel = channel >= 0 && channel <= 2 ? static_cast<ChatChannel>(channel) : ChatChannel::All;
  return true;
}
bool FromJson(const Value& v, QuickChatWheel& out) {
  if (!v.isObject() || (v.has(L"slots") && !v[L"slots"].isArray())) return false;
  Read(v,L"name",out.name);
  if (v.has(L"slots")) {
    out.slots.clear();
    out.slots.reserve(v[L"slots"].size());
    for (const auto& value : v[L"slots"].items()) {
      QuickChatSlot slot;
      if (!FromJson(value,slot)) return false;
      out.slots.push_back(std::move(slot));
    }
  }
  return true;
}
bool FromJson(const Value& v, Profile& out) {
  if (!v.isObject() || (v.has(L"kind") && v[L"kind"].asString() != L"chatter.profile")) return false;
  if (v.has(L"wheels") && !v[L"wheels"].isArray()) return false;
  if (v.has(L"slots") && !v[L"slots"].isArray()) return false;
  Profile parsed = out;
  Read(v,L"id",parsed.id); Read(v,L"name",parsed.name);
  parsed.nextSlotId = ReadId(v[L"nextSlotId"], parsed.nextSlotId);
  if (v.has(L"wheels")) {
    parsed.wheels.clear();
    parsed.wheels.reserve(v[L"wheels"].size());
    for (const auto& value : v[L"wheels"].items()) {
      QuickChatWheel wheel;
      if (!FromJson(value,wheel)) return false;
      parsed.wheels.push_back(std::move(wheel));
    }
  } else if (v.has(L"slots")) {
    // Migration: wheels used to be implicit (wheel = index / 8). Chunk the flat slot list
    // into pages of kRadialSectorCount, preserving order so every slot keeps its sector.
    parsed.wheels.clear();
    for (const auto& value : v[L"slots"].items()) {
      QuickChatSlot slot;
      if (!FromJson(value,slot)) return false;
      if (parsed.wheels.empty() || parsed.wheels.back().slots.size() >= kRadialSectorCount)
        parsed.wheels.push_back({DefaultWheelName(parsed.wheels.size()), {}});
      parsed.wheels.back().slots.push_back(std::move(slot));
    }
  }
  SanitizeProfile(parsed);
  out = std::move(parsed);
  return true;
}
void FromJson(const Value& v, Settings& out) {
  if (v.isObject()) {
    Read(v,L"allChatKey",out.allChatKey); Read(v,L"teamChatKey",out.teamChatKey); Read(v,L"partyChatKey",out.partyChatKey);
    Read(v,L"cancelHotkey",out.cancelHotkey);
    Read(v,L"nextProfileHotkey",out.nextProfileHotkey);
    Read(v,L"prevProfileHotkey",out.prevProfileHotkey);
    Read(v,L"radialHotkey",out.radialHotkey);
    Read(v,L"enableRadialMenu",out.enableRadialMenu);
    Read(v,L"radialDeadzone",out.radialDeadzone);
    Read(v,L"radialScalePercent",out.radialScalePercent);
    Read(v,L"radialPositionMode",out.radialPositionMode);
    Read(v,L"radialOffsetX",out.radialOffsetX);
    Read(v,L"radialOffsetY",out.radialOffsetY);
    int preset = static_cast<int>(out.timingPreset); Read(v,L"timingPreset",preset);
    out.timingPreset = (preset >= 0 && preset <= 3) ? static_cast<TimingPreset>(preset) : TimingPreset::Balanced;
    Read(v,L"charDelayMs",out.charDelayMs);
    Read(v,L"charJitterPercent",out.charJitterPercent); Read(v,L"randomizeTyping",out.randomizeTyping);
    Read(v,L"chatOpenDelayMs",out.chatOpenDelayMs); Read(v,L"sendDelayMs",out.sendDelayMs);
    Read(v,L"globalCooldownMs",out.globalCooldownMs); Read(v,L"perMessageCooldownMs",out.perMessageCooldownMs);
    Read(v,L"queueMessages",out.queueMessages); Read(v,L"maxQueueLength",out.maxQueueLength);
    Read(v,L"maxMessageLength",out.maxMessageLength); Read(v,L"quickChatEnabled",out.quickChatEnabled);
    Read(v,L"startWithWindows",out.startWithWindows); Read(v,L"startMinimized",out.startMinimized);
    Read(v,L"minimizeToTray",out.minimizeToTray); Read(v,L"notifyOnSend",out.notifyOnSend);
    Read(v,L"detectIntervalMs",out.detectIntervalMs); Read(v,L"logToFile",out.logToFile); Read(v,L"logLevel",out.logLevel);
    Read(v,L"closeToTray",out.closeToTray); Read(v,L"controllerNamingStyle",out.controllerNamingStyle);
    Read(v,L"preferredController",out.preferredController);
    if (out.preferredController.empty()) out.preferredController = L"auto";
    int themeVal = static_cast<int>(out.appTheme); Read(v,L"appTheme",themeVal);
    out.appTheme = (themeVal >= 0 && themeVal <= 4) ? static_cast<AppTheme>(themeVal) : AppTheme::ElectricBlue;
    Read(v,L"windowX",out.windowX); Read(v,L"windowY",out.windowY);
    Read(v,L"windowWidth",out.windowWidth); Read(v,L"windowHeight",out.windowHeight);
    Read(v,L"windowMaximized",out.windowMaximized);
    Read(v,L"firstRun",out.firstRun); Read(v,L"autoCheckUpdates",out.autoCheckUpdates);
    int mode = static_cast<int>(out.typingMode); Read(v,L"typingMode",mode); out.typingMode = static_cast<TypingMode>(mode);
  }
  ClampSettings(out);
}
bool FromJson(const Value& v, Config& out) {
  if (!v.isObject() || (v.has(L"kind") && v[L"kind"].asString() != L"chatter.config") ||
      (v.has(L"version") && (!v[L"version"].isNumber() || (v[L"version"].asDouble() != 1 && v[L"version"].asDouble() != 2))) ||
      (v.has(L"settings") && !v[L"settings"].isObject()) || (v.has(L"profiles") && !v[L"profiles"].isArray())) return false;
  Config parsed = out;
  parsed.version = 2;
  FromJson(v[L"settings"],parsed.settings);
  Read(v,L"activeProfileId",parsed.activeProfileId);
  if (v.has(L"profiles")) {
    parsed.profiles.clear();
    parsed.profiles.reserve(v[L"profiles"].size());
    for (const auto& value : v[L"profiles"].items()) {
      Profile profile;
      if (!FromJson(value,profile)) return false;
      parsed.profiles.push_back(std::move(profile));
    }
  }
  if (parsed.profiles.empty()) parsed.profiles = MakeDefaultConfig().profiles;
  std::unordered_set<std::wstring> reserved, seen;
  for (const auto& p : parsed.profiles) if (!p.id.empty()) reserved.insert(p.id);
  uint64_t idCounter = 1;
  for (auto& p : parsed.profiles) {
    if (p.id.empty() || !seen.insert(p.id).second) {
      do { p.id = L"repaired-" + std::to_wstring(idCounter++); } while (reserved.count(p.id));
      reserved.insert(p.id); seen.insert(p.id);
    }
  }
  if (std::none_of(parsed.profiles.begin(), parsed.profiles.end(), [&](const Profile& p) { return p.id == parsed.activeProfileId; }))
    parsed.activeProfileId = parsed.profiles.front().id;
  out = std::move(parsed);
  return true;
}
void ClampSettings(Settings& s) {
  s.charDelayMs = std::clamp(s.charDelayMs, 0, 1000);
  s.charJitterPercent = std::clamp(s.charJitterPercent, 0, 100);
  s.chatOpenDelayMs = std::clamp(s.chatOpenDelayMs, 0, 5000);
  s.sendDelayMs = std::clamp(s.sendDelayMs, 0, 5000);
  s.globalCooldownMs = std::clamp(s.globalCooldownMs, 250, 60000);
  s.perMessageCooldownMs = std::clamp(s.perMessageCooldownMs, 500, 300000);
  s.maxQueueLength = std::clamp(s.maxQueueLength, 1, 20);
  s.maxMessageLength = std::clamp(s.maxMessageLength, 1, 500);
  s.detectIntervalMs = std::clamp(s.detectIntervalMs, 100, 10000);
  s.radialDeadzone = std::clamp(s.radialDeadzone, 1000, 30000);
  s.radialScalePercent = std::clamp(s.radialScalePercent, 60, 200);
  s.radialPositionMode = std::clamp(s.radialPositionMode, 0, 5);
  s.radialOffsetX = std::clamp(s.radialOffsetX, -2000, 2000);
  s.radialOffsetY = std::clamp(s.radialOffsetY, -2000, 2000);
  s.windowWidth = std::clamp(s.windowWidth, 800, 4000);
  s.windowHeight = std::clamp(s.windowHeight, 600, 3000);
  s.controllerNamingStyle = std::clamp(s.controllerNamingStyle, 0, 1);
  if (static_cast<int>(s.appTheme) < 0 || static_cast<int>(s.appTheme) > 4) s.appTheme = AppTheme::ElectricBlue;
  s.logLevel = std::clamp(s.logLevel, 0, 4);
  if (static_cast<int>(s.timingPreset) < 0 || static_cast<int>(s.timingPreset) > 3) s.timingPreset = TimingPreset::Balanced;
  if (s.typingMode != TypingMode::Auto && s.typingMode != TypingMode::Unicode) s.typingMode = TypingMode::Auto;
  s.requireForeground = true;
  s.processName = L"RocketLeague.exe";
  const Settings defaults;
  auto repair = [](Hotkey& key, const Hotkey& fallback, bool keyboardOnly) {
    if (!key.valid() || !ValidateHotkey(key).empty() || (keyboardOnly && IsMouseVk(key.vk))) key = fallback;
  };
  repair(s.partyChatKey, defaults.partyChatKey, true); repair(s.cancelHotkey, defaults.cancelHotkey, false);
  repair(s.nextProfileHotkey, defaults.nextProfileHotkey, false);
  repair(s.prevProfileHotkey, defaults.prevProfileHotkey, false);
  repair(s.radialHotkey, defaults.radialHotkey, false);
}
void SanitizeProfile(Profile& p) {
  p.name = Trim(SanitizeMessage(p.name));
  BoundText(p.name,80);
  if (p.name.empty()) p.name = L"Profile";
  p.id = Trim(SanitizeMessage(p.id)); BoundText(p.id,128);

  // A wheel holds at most kRadialSectorCount slots: anything beyond the eighth sector is
  // unreachable in the overlay, so overflow spills into a following page instead.
  std::vector<QuickChatWheel> repaired;
  for (auto& wheel : p.wheels) {
    wheel.name = Trim(SanitizeMessage(wheel.name)); BoundText(wheel.name,40);
    for (size_t i = 0; i < wheel.slots.size(); i += kRadialSectorCount) {
      QuickChatWheel page;
      page.name = i == 0 ? wheel.name : std::wstring{};
      const size_t end = std::min(i + kRadialSectorCount, wheel.slots.size());
      page.slots.assign(std::make_move_iterator(wheel.slots.begin() + i),
                        std::make_move_iterator(wheel.slots.begin() + end));
      repaired.push_back(std::move(page));
    }
  }
  p.wheels = std::move(repaired);
  for (size_t w = 0; w < p.wheels.size(); ++w)
    if (p.wheels[w].name.empty()) p.wheels[w].name = DefaultWheelName(w);

  std::unordered_set<uint32_t> reserved, seen;
  uint32_t highest = 0;
  for (const auto& wheel : p.wheels)
    for (const auto& slot : wheel.slots)
      if (slot.id) { reserved.insert(slot.id); highest = std::max(highest,slot.id); }
  uint32_t next = p.nextSlotId ? p.nextSlotId : 1;
  if (highest != UINT32_MAX) next = std::max(next,highest + 1);
  auto unused = [&]() {
    const uint32_t start = next;
    while (reserved.count(next)) {
      next = next == UINT32_MAX ? 1 : next + 1;
      if (next == start) return uint32_t{0};
    }
    return next;
  };
  for (auto& wheel : p.wheels) {
    for (auto& slot : wheel.slots) {
      if (!slot.id || !seen.insert(slot.id).second) {
        slot.id = unused(); reserved.insert(slot.id); seen.insert(slot.id);
      }
      slot.name = Trim(SanitizeMessage(slot.name)); BoundText(slot.name,80);
      if (slot.name.empty()) slot.name = L"Message " + std::to_wstring(slot.id);
      for (auto& message : slot.messages) { message = SanitizeMessage(message); BoundText(message,500); }
      // Blank variants would make the random pick silently do nothing.
      std::erase_if(slot.messages, [](const std::wstring& m) { return m.empty(); });
      if (slot.messages.size() > kMaxMessageVariants) slot.messages.resize(kMaxMessageVariants);
      if (static_cast<int>(slot.channel) < 0 || static_cast<int>(slot.channel) > 2) slot.channel = ChatChannel::All;
    }
  }
  p.nextSlotId = unused();
}
}  // namespace chatter
