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
uint64_t BindId(const Hotkey& key) { return (static_cast<uint64_t>(key.mods) << 32) | key.vk; }
}
Value ToJson(const Hotkey& hk) { return Value(HotkeyStorage(hk)); }
Value ToJson(const QuickChatSlot& slot) {
  auto v = Value::Object();
  v.set(L"id", Value(static_cast<double>(slot.id)));
  v.set(L"name", Value(slot.name)); v.set(L"message", Value(slot.message));
  v.set(L"bind", ToJson(slot.bind)); v.set(L"channel", Value(static_cast<int>(slot.channel)));
  v.set(L"enabled", Value(slot.enabled));
  return v;
}
Value ToJson(const Profile& profile) {
  auto v = Value::Object();
  v.set(L"kind", Value(L"chatter.profile")); v.set(L"version", Value(1));
  v.set(L"id", Value(profile.id)); v.set(L"name", Value(profile.name));
  v.set(L"nextSlotId", Value(static_cast<double>(profile.nextSlotId)));
  auto slots = Value::Array();
  for (const auto& slot : profile.slots) slots.push(ToJson(slot));
  v.set(L"slots", std::move(slots));
  return v;
}
Value ToJson(const Settings& settings) {
  Settings s = settings;
  ClampSettings(s);
  auto v = Value::Object();
  v.set(L"allChatKey", ToJson(s.allChatKey)); v.set(L"teamChatKey", ToJson(s.teamChatKey));
  v.set(L"partyChatKey", ToJson(s.partyChatKey)); v.set(L"cancelHotkey", ToJson(s.cancelHotkey));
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
  Read(v,L"name",out.name); Read(v,L"message",out.message); Read(v,L"bind",out.bind); Read(v,L"enabled",out.enabled);
  int channel = static_cast<int>(out.channel); Read(v,L"channel",channel);
  out.channel = channel >= 0 && channel <= 2 ? static_cast<ChatChannel>(channel) : ChatChannel::All;
  return true;
}
bool FromJson(const Value& v, Profile& out) {
  if (!v.isObject() || (v.has(L"kind") && v[L"kind"].asString() != L"chatter.profile")) return false;
  if (v.has(L"slots") && !v[L"slots"].isArray()) return false;
  Profile parsed = out;
  Read(v,L"id",parsed.id); Read(v,L"name",parsed.name);
  parsed.nextSlotId = ReadId(v[L"nextSlotId"], parsed.nextSlotId);
  if (v.has(L"slots")) {
    parsed.slots.clear();
    parsed.slots.reserve(v[L"slots"].size());
    for (const auto& value : v[L"slots"].items()) {
      QuickChatSlot slot;
      if (!FromJson(value,slot)) return false;
      parsed.slots.push_back(std::move(slot));
    }
  }
  SanitizeProfile(parsed);
  out = std::move(parsed);
  return true;
}
void FromJson(const Value& v, Settings& out) {
  if (v.isObject()) {
    Read(v,L"allChatKey",out.allChatKey); Read(v,L"teamChatKey",out.teamChatKey); Read(v,L"partyChatKey",out.partyChatKey);
    Read(v,L"cancelHotkey",out.cancelHotkey); Read(v,L"charDelayMs",out.charDelayMs);
    Read(v,L"charJitterPercent",out.charJitterPercent); Read(v,L"randomizeTyping",out.randomizeTyping);
    Read(v,L"chatOpenDelayMs",out.chatOpenDelayMs); Read(v,L"sendDelayMs",out.sendDelayMs);
    Read(v,L"globalCooldownMs",out.globalCooldownMs); Read(v,L"perMessageCooldownMs",out.perMessageCooldownMs);
    Read(v,L"queueMessages",out.queueMessages); Read(v,L"maxQueueLength",out.maxQueueLength);
    Read(v,L"maxMessageLength",out.maxMessageLength); Read(v,L"quickChatEnabled",out.quickChatEnabled);
    Read(v,L"startWithWindows",out.startWithWindows); Read(v,L"startMinimized",out.startMinimized);
    Read(v,L"minimizeToTray",out.minimizeToTray); Read(v,L"notifyOnSend",out.notifyOnSend);
    Read(v,L"detectIntervalMs",out.detectIntervalMs); Read(v,L"logToFile",out.logToFile); Read(v,L"logLevel",out.logLevel);
    int mode = static_cast<int>(out.typingMode); Read(v,L"typingMode",mode); out.typingMode = static_cast<TypingMode>(mode);
  }
  ClampSettings(out);
}
bool FromJson(const Value& v, Config& out) {
  if (!v.isObject() || (v.has(L"kind") && v[L"kind"].asString() != L"chatter.config") ||
      (v.has(L"version") && (!v[L"version"].isNumber() || v[L"version"].asDouble() != 1)) ||
      (v.has(L"settings") && !v[L"settings"].isObject()) || (v.has(L"profiles") && !v[L"profiles"].isArray())) return false;
  Config parsed = out;
  parsed.version = 1;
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
    for (auto& slot : p.slots) if (slot.bind == parsed.settings.cancelHotkey) slot.bind = {};
  }
  if (std::none_of(parsed.profiles.begin(), parsed.profiles.end(), [&](const Profile& p) { return p.id == parsed.activeProfileId; }))
    parsed.activeProfileId = parsed.profiles.front().id;
  out = std::move(parsed);
  return true;
}
void ClampSettings(Settings& s) {
  s.charDelayMs = std::clamp(s.charDelayMs, 0, 1000);
  s.charJitterPercent = std::clamp(s.charJitterPercent, 0, 100);
  s.chatOpenDelayMs = std::clamp(s.chatOpenDelayMs, 20, 5000);
  s.sendDelayMs = std::clamp(s.sendDelayMs, 20, 5000);
  s.globalCooldownMs = std::clamp(s.globalCooldownMs, 250, 60000);
  s.perMessageCooldownMs = std::clamp(s.perMessageCooldownMs, 500, 300000);
  s.maxQueueLength = std::clamp(s.maxQueueLength, 1, 20);
  s.maxMessageLength = std::clamp(s.maxMessageLength, 1, 500);
  s.detectIntervalMs = std::clamp(s.detectIntervalMs, 100, 10000);
  s.logLevel = std::clamp(s.logLevel, 0, 4);
  if (s.typingMode != TypingMode::Auto && s.typingMode != TypingMode::Unicode) s.typingMode = TypingMode::Auto;
  s.requireForeground = true;
  s.processName = L"RocketLeague.exe";
  const Settings defaults;
  auto repair = [](Hotkey& key, const Hotkey& fallback, bool keyboardOnly) {
    if (!key.valid() || !ValidateHotkey(key).empty() || (keyboardOnly && IsMouseVk(key.vk))) key = fallback;
  };
  repair(s.allChatKey, defaults.allChatKey, true); repair(s.teamChatKey, defaults.teamChatKey, true);
  repair(s.partyChatKey, defaults.partyChatKey, true); repair(s.cancelHotkey, defaults.cancelHotkey, false);
}
void SanitizeProfile(Profile& p) {
  p.name = Trim(SanitizeMessage(p.name));
  BoundText(p.name,80);
  if (p.name.empty()) p.name = L"Profile";
  p.id = Trim(SanitizeMessage(p.id)); BoundText(p.id,128);
  std::unordered_set<uint32_t> reserved, seen;
  std::unordered_set<uint64_t> bindings;
  uint32_t highest = 0;
  for (const auto& slot : p.slots) if (slot.id) { reserved.insert(slot.id); highest = std::max(highest,slot.id); }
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
  for (auto& slot : p.slots) {
    if (!slot.id || !seen.insert(slot.id).second) {
      slot.id = unused(); reserved.insert(slot.id); seen.insert(slot.id);
    }
    slot.name = Trim(SanitizeMessage(slot.name)); BoundText(slot.name,80);
    if (slot.name.empty()) slot.name = L"Message " + std::to_wstring(slot.id);
    slot.message = SanitizeMessage(slot.message); BoundText(slot.message,500);
    if (static_cast<int>(slot.channel) < 0 || static_cast<int>(slot.channel) > 2) slot.channel = ChatChannel::All;
    if (!ValidateHotkey(slot.bind).empty() || (slot.bind.valid() && !bindings.insert(BindId(slot.bind)).second)) slot.bind = {};
  }
  p.nextSlotId = unused();
}
}  // namespace chatter
