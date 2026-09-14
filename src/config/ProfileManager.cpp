#include "config/ProfileManager.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <exception>
#include <unordered_set>
#include "config/Serialize.h"
#include "core/Json.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"

namespace chatter {
namespace {
std::wstring Name(std::wstring_view text, size_t limit = 80) {
  auto name = Trim(SanitizeMessage(text));
  if (name.size() > limit) {
    if (limit && IsHighSurrogate(name[limit - 1])) --limit;
    name.resize(limit);
  }
  return name;
}
std::wstring NewId(const Config& config) {
  static uint64_t sequence = 0;
  FILETIME ft{}; GetSystemTimeAsFileTime(&ft);
  const uint64_t stamp = (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
  std::wstring id;
  do {
    id = L"profile-" + std::to_wstring(stamp) + L"-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++sequence);
  } while (std::any_of(config.profiles.begin(),config.profiles.end(),[&](const Profile& p) { return p.id == id; }));
  return id;
}
bool PositiveId(const json::Value& value) {
  if (!value.isNumber()) return false;
  const auto n = value.asDouble();
  return std::isfinite(n) && n >= 1 && n <= UINT32_MAX && n == std::floor(n);
}
bool PlainText(const json::Value& value, size_t max, bool nonempty) {
  if (!value.isString()) return false;
  const auto text = value.asString();
  return text.size() <= max && (!nonempty || !Trim(text).empty()) && SanitizeMessage(text) == text;
}
// Legacy profiles may still carry a per-slot "bind" string; it is accepted and ignored.
bool ValidateImport(const json::Value& value, std::wstring& error) {
  if (!value.isObject() || value[L"kind"].asString() != L"chatter.profile" ||
      !value[L"version"].isNumber() || value[L"version"].asDouble() != 1 ||
      !PlainText(value[L"id"],128,true) || !PlainText(value[L"name"],80,true) ||
      !PositiveId(value[L"nextSlotId"]) || !value[L"slots"].isArray()) {
    error = L"Not a valid Chatter profile (expected version 1, identity, name, nextSlotId and slots).";
    return false;
  }
  std::unordered_set<uint32_t> ids;
  for (const auto& slot : value[L"slots"].items()) {
    if (!slot.isObject() || !PositiveId(slot[L"id"]) || !PlainText(slot[L"name"],80,true) ||
        !PlainText(slot[L"message"],500,false) || !slot[L"enabled"].isBool() ||
        !slot[L"channel"].isNumber() || slot[L"channel"].asDouble() < 0 || slot[L"channel"].asDouble() > 2 ||
        slot[L"channel"].asDouble() != std::floor(slot[L"channel"].asDouble())) {
      error = L"Profile contains an invalid slot. Text, IDs, enabled flags and channels must be valid.";
      return false;
    }
    const uint32_t id = static_cast<uint32_t>(slot[L"id"].asDouble());
    if (!ids.insert(id).second) { error = L"Profile contains duplicate slot IDs."; return false; }
  }
  if (ids.count(static_cast<uint32_t>(value[L"nextSlotId"].asDouble()))) {
    error = L"Profile nextSlotId is already in use."; return false;
  }
  return true;
}
}
Profile* ProfileManager::Find(const std::wstring& id) {
  auto& profiles = config_.config().profiles;
  const auto it = std::find_if(profiles.begin(),profiles.end(),[&](const Profile& p) { return p.id == id; });
  return it == profiles.end() ? nullptr : &*it;
}
bool ProfileManager::NameTaken(const std::wstring& name, const std::wstring& exceptId) const {
  const auto candidate = Name(name);
  for (const auto& p : config_.config().profiles) if (p.id != exceptId && IEquals(Name(p.name),candidate)) return true;
  return false;
}
std::wstring ProfileManager::UniqueName(const std::wstring& base) const {
  auto name = Name(base);
  if (name.empty()) name = L"Profile";
  if (!NameTaken(name)) return name;
  for (uint64_t i = 2;; ++i) {
    auto suffix = L" (" + std::to_wstring(i) + L")";
    auto candidate = Name(name,80 - suffix.size()) + suffix;
    if (!NameTaken(candidate)) return candidate;
  }
}
std::wstring ProfileManager::Create(const std::wstring& name, bool withDefaultSlots) {
  Profile profile;
  if (withDefaultSlots) profile = std::move(MakeDefaultConfig().profiles.front());
  profile.id = NewId(config_.config());
  profile.name = UniqueName(name);
  const auto id = profile.id;
  config_.config().profiles.push_back(std::move(profile));
  config_.config().activeProfileId = id;
  config_.MarkDirty();
  return id;
}
std::wstring ProfileManager::Duplicate(const std::wstring& id) {
  const auto* source = Find(id);
  if (!source) return L"";
  Profile copy = *source;
  copy.id = NewId(config_.config());
  copy.name = UniqueName(source->name + L" Copy");
  SanitizeProfile(copy);
  const auto newId = copy.id;
  config_.config().profiles.push_back(std::move(copy));
  config_.config().activeProfileId = newId;
  config_.MarkDirty();
  return newId;
}
bool ProfileManager::Rename(const std::wstring& id, const std::wstring& newName) {
  auto* profile = Find(id);
  const auto name = Name(newName);
  if (!profile || name.empty() || NameTaken(name,id)) return false;
  if (profile->name != name) { profile->name = name; config_.MarkDirty(); }
  return true;
}
bool ProfileManager::Remove(const std::wstring& id) {
  auto& config = config_.config();
  if (config.profiles.size() <= 1) return false;
  const auto it = std::find_if(config.profiles.begin(),config.profiles.end(),[&](const Profile& p) { return p.id == id; });
  if (it == config.profiles.end()) return false;
  const bool active = config.activeProfileId == id;
  const size_t index = static_cast<size_t>(it - config.profiles.begin());
  config.profiles.erase(it);
  if (active) config.activeProfileId = config.profiles[std::min(index,config.profiles.size() - 1)].id;
  config_.MarkDirty();
  return true;
}
bool ProfileManager::Export(const std::wstring& id, const std::wstring& path, std::wstring* error) {
  if (error) error->clear();
  const auto* profile = Find(id);
  if (!profile) { if (error) *error = L"Profile no longer exists."; return false; }
  try {
    const auto value = ToJson(*profile);
    std::wstring validationError;
    if (!ValidateImport(value,validationError)) {
      if (error) *error = validationError;
      return false;
    }
    return WriteTextFileAtomic(path,json::serialize(value),error);
  } catch (const std::exception&) {
    if (error) *error = L"Profile contains invalid or incomplete Unicode text and could not be exported.";
    return false;
  }
}
std::wstring ProfileManager::Import(const std::wstring& path, std::wstring* error) {
  if (error) error->clear();
  try {
    std::string text;
    if (!ReadTextFile(path,text)) { if (error) *error = L"Unable to read the profile file."; return L""; }
    std::wstring why;
    const auto value = json::parse(text,&why);
    if (!why.empty() || !ValidateImport(value,why)) {
      if (error) *error = why;
      return L"";
    }
    Profile profile;
    if (!FromJson(value,profile)) { if (error) *error = L"Invalid profile structure."; return L""; }
    profile.id = NewId(config_.config());
    profile.name = UniqueName(profile.name);
    const auto id = profile.id;
    config_.config().profiles.push_back(std::move(profile));
    config_.config().activeProfileId = id;
    config_.MarkDirty();
    return id;
  } catch (const std::exception&) {
    if (error) *error = L"Profile could not be imported. No partial profile was added.";
    return L"";
  }
}
QuickChatSlot* ProfileManager::FindSlot(uint32_t slotId) {
  auto* profile = config_.activeProfile();
  if (!profile) return nullptr;
  const auto it = std::find_if(profile->slots.begin(),profile->slots.end(),[&](const QuickChatSlot& s) { return s.id == slotId; });
  return it == profile->slots.end() ? nullptr : &*it;
}
uint32_t ProfileManager::AddSlot() {
  auto* profile = config_.activeProfile();
  if (!profile) return 0;
  std::unordered_set<uint32_t> used;
  for (const auto& slot : profile->slots) used.insert(slot.id);
  uint32_t id = profile->nextSlotId ? profile->nextSlotId : 1;
  const auto start = id;
  while (used.count(id)) { id = id == UINT32_MAX ? 1 : id + 1; if (id == start) return 0; }
  QuickChatSlot slot;
  slot.id = id; slot.name = L"Message " + std::to_wstring(id);
  profile->slots.push_back(std::move(slot));
  used.insert(id);
  uint32_t next = id == UINT32_MAX ? 1 : id + 1;
  while (used.count(next)) { next = next == UINT32_MAX ? 1 : next + 1; if (next == id) { next = 0; break; } }
  profile->nextSlotId = next;
  config_.MarkDirty();
  return id;
}
bool ProfileManager::RemoveSlot(uint32_t slotId) {
  auto* profile = config_.activeProfile();
  if (!profile) return false;
  const auto it = std::find_if(profile->slots.begin(),profile->slots.end(),[&](const QuickChatSlot& s) { return s.id == slotId; });
  if (it == profile->slots.end()) return false;
  profile->slots.erase(it);
  config_.MarkDirty();
  return true;
}
bool ProfileManager::MoveSlot(uint32_t slotId, int delta) {
  auto* profile = config_.activeProfile();
  if (!profile || !delta) return false;
  const auto it = std::find_if(profile->slots.begin(),profile->slots.end(),[&](const QuickChatSlot& s) { return s.id == slotId; });
  if (it == profile->slots.end()) return false;
  const auto index = it - profile->slots.begin();
  const auto target = static_cast<int64_t>(index) + delta;
  if (target < 0 || static_cast<uint64_t>(target) >= profile->slots.size()) return false;
  if (target > index) std::rotate(it,it + 1,profile->slots.begin() + target + 1);
  else std::rotate(profile->slots.begin() + target,it,it + 1);
  config_.MarkDirty();
  return true;
}
void ProfileManager::ResetSlot(uint32_t slotId) {
  auto* slot = FindSlot(slotId);
  if (!slot) return;
  QuickChatSlot replacement;
  if (slotId >= 1 && slotId <= kDefaultSlotCount) replacement = MakeDefaultConfig().profiles.front().slots[slotId - 1];
  else { replacement.id = slotId; replacement.name = L"Message " + std::to_wstring(slotId); }
  *slot = std::move(replacement);
  config_.MarkDirty();
}

uint32_t ProfileManager::DuplicateSlot(uint32_t slotId) {
  auto* profile = config_.activeProfile();
  if (!profile) return 0;
  const auto it = std::find_if(profile->slots.begin(), profile->slots.end(),
                               [&](const QuickChatSlot& s) { return s.id == slotId; });
  if (it == profile->slots.end()) return 0;
  QuickChatSlot copy = *it;

  std::unordered_set<uint32_t> used;
  for (const auto& s : profile->slots) used.insert(s.id);
  uint32_t id = profile->nextSlotId ? profile->nextSlotId : 1;
  const auto start = id;
  while (used.count(id)) { id = id == UINT32_MAX ? 1 : id + 1; if (id == start) return 0; }

  copy.id = id;
  copy.name = copy.name + L" (Copy)";
  profile->slots.push_back(std::move(copy));
  used.insert(id);

  uint32_t next = id == UINT32_MAX ? 1 : id + 1;
  while (used.count(next)) { next = next == UINT32_MAX ? 1 : next + 1; if (next == id) { next = 0; break; } }
  profile->nextSlotId = next;
  config_.MarkDirty();
  return id;
}

bool ProfileManager::CopySlotToProfile(uint32_t slotId, const std::wstring& targetProfileId) {
  auto* sourceProfile = config_.activeProfile();
  if (!sourceProfile) return false;
  const auto it = std::find_if(sourceProfile->slots.begin(), sourceProfile->slots.end(),
                               [&](const QuickChatSlot& s) { return s.id == slotId; });
  if (it == sourceProfile->slots.end()) return false;
  auto* targetProfile = Find(targetProfileId);
  if (!targetProfile || targetProfile == sourceProfile) return false;

  QuickChatSlot copy = *it;
  std::unordered_set<uint32_t> used;
  for (const auto& s : targetProfile->slots) used.insert(s.id);
  uint32_t id = targetProfile->nextSlotId ? targetProfile->nextSlotId : 1;
  const auto start = id;
  while (used.count(id)) { id = id == UINT32_MAX ? 1 : id + 1; if (id == start) return false; }

  copy.id = id;
  targetProfile->slots.push_back(std::move(copy));
  used.insert(id);

  uint32_t next = id == UINT32_MAX ? 1 : id + 1;
  while (used.count(next)) { next = next == UINT32_MAX ? 1 : next + 1; if (next == id) { next = 0; break; } }
  targetProfile->nextSlotId = next;
  config_.MarkDirty();
  return true;
}

bool ProfileManager::MoveSlotToProfile(uint32_t slotId, const std::wstring& targetProfileId) {
  if (!CopySlotToProfile(slotId, targetProfileId)) return false;
  return RemoveSlot(slotId);
}
}  // namespace chatter
