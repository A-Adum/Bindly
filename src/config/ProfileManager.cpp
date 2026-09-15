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
// Accepts both formats: version 2 profiles carry named "wheels", version 1 profiles carry
// a flat "slots" array that the reader chunks into pages. Legacy per-slot "bind" strings
// and single "message" strings are accepted and converted.
bool ValidateImport(const json::Value& value, std::wstring& error) {
  const bool hasWheels = value[L"wheels"].isArray();
  const bool hasSlots = value[L"slots"].isArray();
  const double version = value[L"version"].isNumber() ? value[L"version"].asDouble() : 0.0;
  if (!value.isObject() || value[L"kind"].asString() != L"chatter.profile" ||
      (version != 1 && version != 2) ||
      !PlainText(value[L"id"],128,true) || !PlainText(value[L"name"],80,true) ||
      !PositiveId(value[L"nextSlotId"]) || (!hasWheels && !hasSlots)) {
    error = L"Not a valid Chatter profile (expected identity, name, nextSlotId and wheels or slots).";
    return false;
  }

  std::unordered_set<uint32_t> ids;
  auto validateSlot = [&](const json::Value& slot) {
    if (!slot.isObject() || !PositiveId(slot[L"id"]) || !PlainText(slot[L"name"],80,true) ||
        !slot[L"enabled"].isBool() ||
        !slot[L"channel"].isNumber() || slot[L"channel"].asDouble() < 0 || slot[L"channel"].asDouble() > 2 ||
        slot[L"channel"].asDouble() != std::floor(slot[L"channel"].asDouble())) {
      error = L"Profile contains an invalid slot. Text, IDs, enabled flags and channels must be valid.";
      return false;
    }
    if (slot[L"messages"].isArray()) {
      for (const auto& message : slot[L"messages"].items())
        if (!PlainText(message,500,false)) {
          error = L"Profile contains an invalid message variant."; return false;
        }
    } else if (!PlainText(slot[L"message"],500,false)) {
      error = L"Profile contains an invalid message."; return false;
    }
    const uint32_t id = static_cast<uint32_t>(slot[L"id"].asDouble());
    if (!ids.insert(id).second) { error = L"Profile contains duplicate slot IDs."; return false; }
    return true;
  };

  if (hasWheels) {
    for (const auto& wheel : value[L"wheels"].items()) {
      if (!wheel.isObject() || !wheel[L"slots"].isArray() || !PlainText(wheel[L"name"],40,false)) {
        error = L"Profile contains an invalid wheel. Every page needs a name and a slot list.";
        return false;
      }
      for (const auto& slot : wheel[L"slots"].items()) if (!validateSlot(slot)) return false;
    }
  } else {
    for (const auto& slot : value[L"slots"].items()) if (!validateSlot(slot)) return false;
  }

  if (ids.count(static_cast<uint32_t>(value[L"nextSlotId"].asDouble()))) {
    error = L"Profile nextSlotId is already in use."; return false;
  }
  return true;
}
}  // namespace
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
QuickChatWheel* ProfileManager::FindWheel(size_t wheelIndex) {
  auto* profile = config_.activeProfile();
  if (!profile || wheelIndex >= profile->wheels.size()) return nullptr;
  return &profile->wheels[wheelIndex];
}
size_t ProfileManager::WheelCount() const {
  const auto* profile = config_.activeProfile();
  return profile ? profile->wheels.size() : 0;
}
size_t ProfileManager::AddWheel() {
  auto* profile = config_.activeProfile();
  if (!profile) return 0;
  profile->wheels.push_back({DefaultWheelName(profile->wheels.size()), {}});
  config_.MarkDirty();
  return profile->wheels.size() - 1;
}
bool ProfileManager::RemoveWheel(size_t wheelIndex) {
  auto* profile = config_.activeProfile();
  if (!profile || wheelIndex >= profile->wheels.size()) return false;
  if (profile->wheels.size() <= 1) return false;  // a profile always has one page
  profile->wheels.erase(profile->wheels.begin() + static_cast<ptrdiff_t>(wheelIndex));
  config_.MarkDirty();
  return true;
}
bool ProfileManager::MoveWheel(size_t wheelIndex, int delta) {
  auto* profile = config_.activeProfile();
  if (!profile || !delta || wheelIndex >= profile->wheels.size()) return false;
  const auto target = static_cast<int64_t>(wheelIndex) + delta;
  if (target < 0 || static_cast<size_t>(target) >= profile->wheels.size()) return false;
  auto first = profile->wheels.begin() + static_cast<ptrdiff_t>(wheelIndex);
  auto dest = profile->wheels.begin() + static_cast<ptrdiff_t>(target);
  if (target > static_cast<int64_t>(wheelIndex)) std::rotate(first, first + 1, dest + 1);
  else std::rotate(dest, first, first + 1);
  config_.MarkDirty();
  return true;
}
bool ProfileManager::RenameWheel(size_t wheelIndex, const std::wstring& name) {
  auto* wheel = FindWheel(wheelIndex);
  if (!wheel) return false;
  auto trimmed = Name(name, 40);
  if (trimmed.empty()) trimmed = DefaultWheelName(wheelIndex);
  if (wheel->name != trimmed) { wheel->name = std::move(trimmed); config_.MarkDirty(); }
  return true;
}
QuickChatSlot* ProfileManager::FindSlot(uint32_t slotId) {
  auto* profile = config_.activeProfile();
  return profile ? FindProfileSlot(*profile, slotId) : nullptr;
}
SlotLocation ProfileManager::LocateSlot(uint32_t slotId) const {
  const auto* profile = config_.activeProfile();
  return profile ? LocateProfileSlot(*profile, slotId) : SlotLocation{};
}

namespace {
// Claims an unused slot id inside `profile` and advances its cursor. 0 when exhausted.
uint32_t ClaimSlotId(Profile& profile) {
  std::unordered_set<uint32_t> used;
  for (const auto& wheel : profile.wheels)
    for (const auto& slot : wheel.slots) used.insert(slot.id);
  uint32_t id = profile.nextSlotId ? profile.nextSlotId : 1;
  const auto start = id;
  while (used.count(id)) { id = id == UINT32_MAX ? 1 : id + 1; if (id == start) return 0; }
  used.insert(id);
  uint32_t next = id == UINT32_MAX ? 1 : id + 1;
  while (used.count(next)) { next = next == UINT32_MAX ? 1 : next + 1; if (next == id) { next = 0; break; } }
  profile.nextSlotId = next;
  return id;
}
}  // namespace

uint32_t ProfileManager::AddSlot(size_t wheelIndex) {
  auto* profile = config_.activeProfile();
  if (!profile || wheelIndex >= profile->wheels.size()) return 0;
  auto& wheel = profile->wheels[wheelIndex];
  if (wheel.slots.size() >= kRadialSectorCount) return 0;  // the page is full
  const uint32_t id = ClaimSlotId(*profile);
  if (!id) return 0;
  QuickChatSlot slot;
  slot.id = id;
  slot.name = L"Message " + std::to_wstring(id);
  wheel.slots.push_back(std::move(slot));
  config_.MarkDirty();
  return id;
}
bool ProfileManager::RemoveSlot(uint32_t slotId) {
  auto* profile = config_.activeProfile();
  if (!profile) return false;
  const auto at = LocateProfileSlot(*profile, slotId);
  if (!at.found) return false;
  auto& slots = profile->wheels[at.wheel].slots;
  slots.erase(slots.begin() + static_cast<ptrdiff_t>(at.sector));
  config_.MarkDirty();
  return true;
}
bool ProfileManager::MoveSlot(uint32_t slotId, int delta) {
  auto* profile = config_.activeProfile();
  if (!profile || !delta) return false;
  const auto at = LocateProfileSlot(*profile, slotId);
  if (!at.found) return false;
  auto& slots = profile->wheels[at.wheel].slots;
  const auto target = static_cast<int64_t>(at.sector) + delta;
  if (target < 0 || static_cast<size_t>(target) >= slots.size()) return false;
  auto first = slots.begin() + static_cast<ptrdiff_t>(at.sector);
  auto dest = slots.begin() + static_cast<ptrdiff_t>(target);
  if (target > static_cast<int64_t>(at.sector)) std::rotate(first, first + 1, dest + 1);
  else std::rotate(dest, first, first + 1);
  config_.MarkDirty();
  return true;
}
bool ProfileManager::MoveSlotToWheel(uint32_t slotId, size_t wheelIndex) {
  auto* profile = config_.activeProfile();
  if (!profile || wheelIndex >= profile->wheels.size()) return false;
  const auto at = LocateProfileSlot(*profile, slotId);
  if (!at.found || at.wheel == wheelIndex) return false;
  if (profile->wheels[wheelIndex].slots.size() >= kRadialSectorCount) return false;
  auto& source = profile->wheels[at.wheel].slots;
  QuickChatSlot moved = std::move(source[at.sector]);
  source.erase(source.begin() + static_cast<ptrdiff_t>(at.sector));
  profile->wheels[wheelIndex].slots.push_back(std::move(moved));
  config_.MarkDirty();
  return true;
}
void ProfileManager::ResetSlot(uint32_t slotId) {
  auto* profile = config_.activeProfile();
  if (!profile) return;
  const auto at = LocateProfileSlot(*profile, slotId);
  if (!at.found) return;
  // Restore the stock slot that occupies the same sector of the same wheel, when one
  // exists; otherwise just blank it out but keep its identity and position.
  QuickChatSlot replacement;
  const auto stock = MakeDefaultConfig().profiles.front();
  if (at.wheel < stock.wheels.size() && at.sector < stock.wheels[at.wheel].slots.size())
    replacement = stock.wheels[at.wheel].slots[at.sector];
  else
    replacement.name = L"Message " + std::to_wstring(slotId);
  replacement.id = slotId;
  profile->wheels[at.wheel].slots[at.sector] = std::move(replacement);
  config_.MarkDirty();
}
uint32_t ProfileManager::DuplicateSlot(uint32_t slotId) {
  auto* profile = config_.activeProfile();
  if (!profile) return 0;
  const auto at = LocateProfileSlot(*profile, slotId);
  if (!at.found) return 0;
  // Duplicates land on the first page with a free sector, so a full wheel is not a
  // dead end; a new page is created when every existing one is full.
  size_t targetWheel = profile->wheels.size();
  if (profile->wheels[at.wheel].slots.size() < kRadialSectorCount) {
    targetWheel = at.wheel;
  } else {
    for (size_t w = 0; w < profile->wheels.size(); ++w)
      if (profile->wheels[w].slots.size() < kRadialSectorCount) { targetWheel = w; break; }
  }
  QuickChatSlot copy = profile->wheels[at.wheel].slots[at.sector];
  const uint32_t id = ClaimSlotId(*profile);
  if (!id) return 0;
  copy.id = id;
  copy.name = copy.name + L" (Copy)";
  if (targetWheel >= profile->wheels.size()) {
    profile->wheels.push_back({DefaultWheelName(profile->wheels.size()), {}});
    targetWheel = profile->wheels.size() - 1;
  }
  profile->wheels[targetWheel].slots.push_back(std::move(copy));
  config_.MarkDirty();
  return id;
}
bool ProfileManager::CopySlotToProfile(uint32_t slotId, const std::wstring& targetProfileId) {
  auto* sourceProfile = config_.activeProfile();
  if (!sourceProfile) return false;
  const auto at = LocateProfileSlot(*sourceProfile, slotId);
  if (!at.found) return false;
  auto* targetProfile = Find(targetProfileId);
  if (!targetProfile || targetProfile == sourceProfile) return false;

  size_t targetWheel = targetProfile->wheels.size();
  for (size_t w = 0; w < targetProfile->wheels.size(); ++w)
    if (targetProfile->wheels[w].slots.size() < kRadialSectorCount) { targetWheel = w; break; }

  QuickChatSlot copy = sourceProfile->wheels[at.wheel].slots[at.sector];
  const uint32_t id = ClaimSlotId(*targetProfile);
  if (!id) return false;
  copy.id = id;
  if (targetWheel >= targetProfile->wheels.size()) {
    targetProfile->wheels.push_back({DefaultWheelName(targetProfile->wheels.size()), {}});
    targetWheel = targetProfile->wheels.size() - 1;
  }
  targetProfile->wheels[targetWheel].slots.push_back(std::move(copy));
  config_.MarkDirty();
  return true;
}
bool ProfileManager::MoveSlotToProfile(uint32_t slotId, const std::wstring& targetProfileId) {
  if (!CopySlotToProfile(slotId, targetProfileId)) return false;
  return RemoveSlot(slotId);
}
}  // namespace chatter
