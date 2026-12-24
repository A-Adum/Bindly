#include "config/ProfileManager.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <exception>
#include <initializer_list>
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
bool PlainText(const json::Value& value, size_t max, bool nonempty, bool community = false) {
  if (!value.isString()) return false;
  const auto text = value.asString();
  return text.size() <= max && (!nonempty || !Trim(text).empty()) && SanitizeMessage(text) == text &&
         (!community || text.find_first_of(L"\u061c\u200e\u200f\u202a\u202b\u202c\u202d\u202e\u2066\u2067\u2068\u2069") == text.npos);
}

bool Integer(const json::Value& value, int max) {
  const double n = value.asDouble();
  return value.isNumber() && n >= 0 && n <= max && std::floor(n) == n;
}

bool ValidTarget(const json::Value& slot) {
  return !slot.has(L"opponentTarget") ||
         Integer(slot[L"opponentTarget"], static_cast<int>(OpponentTarget::Count) - 1);
}

bool ValidRuleParameters(const json::Value& rule) {
  const auto& condition = rule[L"condition"];
  if (!Integer(condition, static_cast<int>(SmartRuleCondition::Count) - 1)) return false;
  const auto kind = static_cast<SmartRuleCondition>(condition.asInt());
  return Integer(rule[L"value"], SmartRuleValueMax(kind)) &&
         (!rule.has(L"playlistId") || Integer(rule[L"playlistId"], 1024));
}

// Local packs and wheel templates do not have the stricter community text and
// size limits, but their targets and rules must survive a round trip unchanged.
bool ValidWheelSelectors(const json::Value& wheel) {
  for (const auto& slot : wheel[L"slots"].items()) {
    if (!ValidTarget(slot)) return false;
    if (!slot.has(L"smartRules")) continue;
    const auto& rules = slot[L"smartRules"];
    if (!rules.isArray() || rules.size() > kMaxSmartChatRules) return false;
    for (const auto& rule : rules.items())
      if (!ValidRuleParameters(rule)) return false;
  }
  return true;
}

bool PackFields(const json::Value& value, std::initializer_list<std::wstring_view> allowed) {
  if (!value.isObject() || value.size() > allowed.size()) return false;
  for (const auto& member : value.members())
    if (std::find(allowed.begin(), allowed.end(), member.first) == allowed.end()) return false;
  return true;
}

// Check the wire schema before the tolerant config readers can drop variants,
// spill sectors, repair IDs or clamp a rule into a different condition.
bool ValidCommunityPack(const json::Value& root) {
  const auto& wheels = root[L"wheels"];
  if (!PackFields(root, {L"kind", L"version", L"name", L"variantMode", L"wheels"}) ||
      !PlainText(root[L"name"], 80, true, true) || !Integer(root[L"variantMode"], 2) ||
      wheels.size() > 64) return false;

  std::unordered_set<uint32_t> ids;
  size_t count = 0;
  bool hasMessage = false;
  auto variants = [&](const json::Value& list, size_t max) {
    if (!list.isArray() || list.size() > max || (count += list.size()) > 1024) return false;
    for (const auto& message : list.items()) {
      if (!PlainText(message, 500, false, true)) return false;
      if (!hasMessage && !Trim(message.asString()).empty()) hasMessage = true;
    }
    return true;
  };
  for (const auto& wheel : wheels.items()) {
    const auto& slots = wheel[L"slots"];
    if (!PackFields(wheel, {L"name", L"slots"}) || !PlainText(wheel[L"name"], 40, true, true) ||
        !slots.isArray() || slots.size() > kRadialSectorCount) return false;
    for (const auto& slot : slots.items()) {
      if (!PackFields(slot, {L"id", L"name", L"enabled", L"channel", L"messages", L"variantMode",
                             L"opponentTarget", L"smartRules"}) ||
          !PositiveId(slot[L"id"]) || !ids.insert(static_cast<uint32_t>(slot[L"id"].asDouble())).second ||
          !PlainText(slot[L"name"], 80, true, true) || !slot[L"enabled"].isBool() ||
          !Integer(slot[L"channel"], 2) || (slot.has(L"variantMode") && !Integer(slot[L"variantMode"], 2)) ||
          !ValidTarget(slot) || !variants(slot[L"messages"], kMaxMessageVariants)) return false;
      if (!slot.has(L"smartRules")) continue;
      const auto& rules = slot[L"smartRules"];
      if (!rules.isArray() || rules.size() > kMaxSmartChatRules) return false;
      for (const auto& rule : rules.items()) {
        if (!PackFields(rule, {L"condition", L"value", L"playlistId", L"messages"}) ||
            !ValidRuleParameters(rule) || !variants(rule[L"messages"], kMaxSmartRuleVariants)) return false;
      }
    }
  }
  return hasMessage;
}

bool DecodePack(const std::string& bytes, Profile& out, std::wstring& error, bool community) {
  error.clear();
  if (community && bytes.size() > 256 * 1024) {
    error = L"Community packs must be 256 KiB or smaller.";
    return false;
  }
  const auto value = json::parse(bytes, &error);
  if (!error.empty()) return false;
  if (value[L"kind"].asString() != L"chatter.pack" || value[L"version"].asDouble() != 1 ||
      !value[L"wheels"].isArray() || (community && !ValidCommunityPack(value))) {
    error = L"Not a valid Bindly share pack.";
    return false;
  }
  Profile profile;
  profile.name = Name(value[L"name"].asString());
  if (profile.name.empty()) profile.name = L"Imported Pack";
  profile.wheels.reserve(value[L"wheels"].size());
  for (const auto& wheel : value[L"wheels"].items()) {
    if ((!community && !ValidWheelSelectors(wheel)) || !FromJson(wheel, profile.wheels.emplace_back())) {
      error = L"The pack contains an invalid wheel.";
      return false;
    }
  }
  if (Integer(value[L"variantMode"], 2)) {
    profile.radial.overrideVariantMode = true;
    profile.radial.variantMode = static_cast<VariantMode>(value[L"variantMode"].asInt());
  }
  SanitizeProfile(profile);
  if (profile.wheels.empty()) profile.wheels.push_back({DefaultWheelName(0), {}});
  out = std::move(profile);
  return true;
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
    error = L"Not a valid Bindly profile (expected identity, name, nextSlotId and wheels or slots).";
    return false;
  }

  std::unordered_set<uint32_t> ids;
  auto validateSlot = [&](const json::Value& slot) {
    if (!slot.isObject() || !PositiveId(slot[L"id"]) || !PlainText(slot[L"name"],80,true) ||
        !slot[L"enabled"].isBool() || !Integer(slot[L"channel"], 2) || !ValidTarget(slot)) {
      error = L"Profile contains an invalid slot. Check the text, ID, enabled flag, channel and opponent target.";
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
    // The import validator must cover nested smart rule text too. Otherwise an
    // imported pack could bypass the slot message size/control-character limits.
    if (slot.has(L"smartRules")) {
      const auto& rules = slot[L"smartRules"];
      if (!rules.isArray() || rules.size() > kMaxSmartChatRules) {
        error = L"Profile contains too many smart chat rules."; return false;
      }
      for (const auto& rule : rules.items()) {
        if (!rule.isObject() || !rule[L"messages"].isArray() ||
            rule[L"messages"].size() > kMaxSmartRuleVariants || !ValidRuleParameters(rule)) {
          error = L"Profile contains an invalid smart chat rule."; return false;
        }
        for (const auto& text : rule[L"messages"].items()) {
          if (!PlainText(text, 500, false)) {
            error = L"Profile contains an invalid smart rule message."; return false;
          }
        }
      }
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
  config.favoriteProfileIds.erase(it->id);
  std::erase_if(config.communityProfiles, [&](const auto& entry) { return entry.second == it->id; });
  config.favoriteSends.erase(it->id);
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
    return InstallPack(std::move(profile));
  } catch (const std::exception&) {
    if (error) *error = L"Profile could not be imported. No partial profile was added.";
    return L"";
  }
}

bool ProfileManager::EncodePack(const Profile& profile, std::string& bytes, std::wstring& error) {
  error.clear();
  try {
    auto root = json::Value::Object();
    root.set(L"kind", json::Value(L"chatter.pack"));
    root.set(L"version", json::Value(1));
    root.set(L"name", json::Value(profile.name));
    root.set(L"variantMode", json::Value(static_cast<int>(profile.radial.variantMode)));
    auto wheels = json::Value::Array();
    for (const auto& wheel : profile.wheels) {
      auto page = ToJson(wheel);
      if (!ValidWheelSelectors(page)) {
        bytes.clear();
        error = L"This pack contains an invalid opponent target or smart rule.";
        return false;
      }
      wheels.push(std::move(page));
    }
    root.set(L"wheels", std::move(wheels));
    bytes = json::serialize(root);
    return true;
  } catch (const std::exception&) {
    bytes.clear();
    error = L"This pack contains invalid text or is too large to export.";
    return false;
  }
}

bool ProfileManager::ExportPack(const std::wstring& id, const std::wstring& path, std::wstring* error) {
  if (error) error->clear();
  const auto* profile = Find(id);
  if (!profile) { if (error) *error = L"Profile no longer exists."; return false; }
  std::string bytes;
  std::wstring why;
  if (!EncodePack(*profile, bytes, why)) {
    if (error) *error = std::move(why);
    return false;
  }
  return WriteTextFileAtomic(path, bytes, error);
}

bool ProfileManager::PreviewPack(const std::string& bytes, Profile& profile, std::wstring& error) {
  return DecodePack(bytes, profile, error, true);
}

std::wstring ProfileManager::InstallPack(Profile profile) {
  auto& config = config_.config();
  profile.id = NewId(config);
  profile.name = UniqueName(profile.name);
  const auto id = profile.id;
  config.profiles.push_back(std::move(profile));
  config.activeProfileId = id;
  config_.MarkDirty();
  return id;
}

std::wstring ProfileManager::ImportPack(const std::wstring& path, std::wstring* error) {
  if (error) error->clear();
  std::string bytes;
  if (!ReadTextFile(path, bytes, error)) return L"";
  Profile profile;
  std::wstring why;
  if (!DecodePack(bytes, profile, why, false)) {
    if (error) *error = std::move(why);
    return L"";
  }
  return InstallPack(std::move(profile));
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

// --- whole-wheel operations -------------------------------------------------------
// These live at the end of the file because every one of them has to mint fresh slot
// ids through ClaimSlotId: a copied or imported page that reused an id would share the
// original's cooldown.
namespace {
// Wheel names are per profile, so a duplicate or an import must not come out looking
// exactly like the page it came from.
std::wstring UniqueWheelName(const Profile& profile, const std::wstring& base) {
  auto name = Name(base, 40);
  if (name.empty()) name = DefaultWheelName(profile.wheels.size());
  const auto taken = [&](const std::wstring& candidate) {
    return std::any_of(profile.wheels.begin(), profile.wheels.end(),
                       [&](const QuickChatWheel& w) { return IEquals(Name(w.name, 40), candidate); });
  };
  if (!taken(name)) return name;
  for (uint64_t i = 2;; ++i) {
    const auto suffix = L" (" + std::to_wstring(i) + L")";
    auto candidate = Name(name, 40 - suffix.size()) + suffix;
    if (!taken(candidate)) return candidate;
  }
}
// Appends `wheel` to `profile` with a unique name and ids drawn from that profile. Ids
// are claimed after the page is in place so each claim sees the previous one as used.
size_t AppendWheel(Profile& profile, QuickChatWheel wheel) {
  if (wheel.slots.size() > kRadialSectorCount) wheel.slots.resize(kRadialSectorCount);
  wheel.name = UniqueWheelName(profile, wheel.name);
  for (auto& slot : wheel.slots) slot.id = 0;
  profile.wheels.push_back(std::move(wheel));
  const size_t index = profile.wheels.size() - 1;
  for (auto& slot : profile.wheels[index].slots) slot.id = ClaimSlotId(profile);
  SanitizeProfile(profile);  // repairs an exhausted id space and bounds every string
  return index;
}
}  // namespace

size_t ProfileManager::AddRankRoastsWheel() {
  auto* profile = config_.activeProfile();
  if (!profile) return SIZE_MAX;

  QuickChatWheel wheel{L"Rank roasts", {}};
  wheel.slots.reserve(kRadialSectorCount);
  const auto add = [&](const wchar_t* name, OpponentTarget target,
                       std::vector<std::wstring> messages) -> QuickChatSlot& {
    auto& slot = wheel.slots.emplace_back();
    slot.name = name;
    slot.channel = ChatChannel::All;
    slot.opponentTarget = target;
    slot.messages = std::move(messages);
    return slot;
  };

  // First match wins. Even the fallback requires a real rank, including Unranked.
  auto& roast = add(L"By rank", OpponentTarget::Random,
                    {L"{name}, {rank} and already dodging placements?"});
  roast.smartRules = {
      {SmartRuleCondition::TierAtLeast, 22, 0, {L"{name}, {rank_short} stands for Still Shooting Left?"}},
      {SmartRuleCondition::TierAtLeast, 19, 0, {L"{name}, {rank} and the post has more saves?"}},
      {SmartRuleCondition::TierAtLeast, 16, 0, {L"{name}, {rank} in free play, Bronze in rotation."}},
      {SmartRuleCondition::TierAtLeast, 13, 0, {L"{name}, {rank} and still cracking under pressure?"}},
      {SmartRuleCondition::TierAtLeast, 10, 0, {L"{name}, {rank} and trying flip resets before learning to land?"}},
      {SmartRuleCondition::TierAtLeast, 7, 0, {L"{name}, {rank} in ball chasing, last in touching it."}},
      {SmartRuleCondition::TierAtLeast, 4, 0, {L"{name}, {rank} because you're second to every ball?"}},
      {SmartRuleCondition::TierAtLeast, 1, 0, {L"{name}, {rank} and still looking for the ball cam button?"}},
  };
  add(L"Top rank", OpponentTarget::HighestRanked,
      {L"{name}, you're their best at {rank}? We're good.",
       L"{name}, {rank_short} with {mmr} MMR and that's the carry?"});
  add(L"Low rank", OpponentTarget::LowestRanked,
      {L"{name}, {rank}? How heavy is that backpack?",
       L"{name}, {mmr} MMR at {rank_short} and still giving orders?"});
  add(L"Opponent 1", OpponentTarget::Opponent1,
      {L"{name}, who did your {rank} placements?", L"{name}, {rank} with a rental controller?"});
  add(L"Opponent 2", OpponentTarget::Opponent2,
      {L"{name}, {rank} and rotating straight to their boost?", L"{name}, how much was the {rank} account?"});
  add(L"Opponent 3", OpponentTarget::Opponent3,
      {L"{name}, is double committing a {rank} requirement?", L"{name}, {rank} in 3s, playing solos?"});
  add(L"Open net", OpponentTarget::Random,
      {L"{name}, how wide are the nets in {rank}?", L"{name}, {rank} and the open net won the 1v1?"});
  add(L"Whiff", OpponentTarget::Random,
      {L"{name}, was that a {rank} fake or did you just miss?", L"{name}, {rank} air dribble, minus the ball."});

  const size_t index = AppendWheel(*profile, std::move(wheel));
  config_.MarkDirty();
  return index;
}

size_t ProfileManager::AddLiveStatsRoastWheel() {
  auto* profile = config_.activeProfile();
  if (!profile) return SIZE_MAX;

  QuickChatWheel wheel{L"Live stats roasts", {}};
  wheel.slots.reserve(kRadialSectorCount);
  // No ordinary fallback: a failed condition must leave the sector unavailable.
  // Each pool includes a line that needs only the target and the tested stats.
  const auto add = [&](const wchar_t* name, OpponentTarget target, SmartRuleCondition condition,
                       int threshold, std::vector<std::wstring> messages) {
    auto& slot = wheel.slots.emplace_back();
    slot.name = name;
    slot.channel = ChatChannel::All;
    slot.opponentTarget = target;
    slot.smartRules.push_back({condition, threshold, 0, std::move(messages)});
  };
  add(L"Still no goal", OpponentTarget::MostShotsNoGoals, SmartRuleCondition::ShotsAtLeast, 3,
      {L"{name}, {shots} shots, {goals} goals. Explain.",
       L"{name}, after {shots} shots the net is starting to feel ignored.",
       L"{name}, is {shots} shots for {goals} goals normal in {rank}?"});
  add(L"Low score", OpponentTarget::LowestScore, SmartRuleCondition::ScoreAtMost, 100,
      {L"{name}, {score} points? Even the scoreboard rounded up.",
       L"{name}, {score} points and {assists} assists. Saving it all for next game?",
       L"{name}, {rank} with {score} points is crazy.",
       L"{name}, {mmr_gap} MMR between us and you're on {score} points?"});
  add(L"Wrong sport", OpponentTarget::MostDemos, SmartRuleCondition::MoreDemosThanGoals, 0,
      {L"{name}, more demos than goals. Wrong sport.",
       L"{name}, demos: {demos}. Goals: {goals}. The ball doesn't explode.",
       L"{name}, {rank} in bumper cars with {demos} demos?"});
  add(L"Spectating?", OpponentTarget::FewestTouches, SmartRuleCondition::TouchesAtMost, 5,
      {L"{name}, touches: {touches}. How's the view from there?",
       L"{name}, {touches} touches on the ball. Is that {car} in park?",
       L"{name}, {mmr} MMR and {touches} touches?"});
  add(L"Bad aim", OpponentTarget::WorstAccuracy, SmartRuleCondition::AccuracyAtMost, 25,
      {L"{name}, {accuracy}% accuracy. Have you tried aiming?",
       L"{name}, {accuracy}% on {shots} shots. The crowd feels targeted.",
       L"{name}, {rank} mechanics, {accuracy}% accuracy. Priorities."});
  add(L"Crossbar", OpponentTarget::LastCrossbar, SmartRuleCondition::CrossbarHitsAtLeast, 1,
      {L"{name}, crossbar hits: {crossbar_hits}. Aim a little lower.",
       L"{name}, the crossbar says stop calling. Hits: {crossbar_hits}.",
       L"{name}, {rank} and still playing the crossbar challenge?"});
  add(L"No saves", OpponentTarget::HighestScore, SmartRuleCondition::SavesAtMost, 0,
      {L"{name}, {saves} saves. Appreciate the open net.",
       L"{name}, {score} points but {saves} saves? All gas, no brakes.",
       L"{name}, {rank} in {playlist} with {saves} saves?"});
  add(L"Last goal", OpponentTarget::LastScorer, SmartRuleCondition::GoalsAtLeast, 1,
      {L"{name}, goals: {goals}. How many were on purpose?",
       L"{name}, {goal_speed} km/h? Was that a shot or a clear?",
       L"{name}, nice goal. It's {team_score} with {time_left} on the clock.",
       L"{name}, did they teach that bounce in {rank}?"});

  const size_t index = AppendWheel(*profile, std::move(wheel));
  config_.MarkDirty();
  return index;
}

size_t ProfileManager::DuplicateWheel(size_t wheelIndex) {
  auto* profile = config_.activeProfile();
  if (!profile || wheelIndex >= profile->wheels.size()) return SIZE_MAX;
  QuickChatWheel copy = profile->wheels[wheelIndex];
  copy.name = UniqueWheelName(*profile, profile->wheels[wheelIndex].name + L" (copy)");
  for (auto& slot : copy.slots) slot.id = 0;
  const size_t index = wheelIndex + 1;
  profile->wheels.insert(profile->wheels.begin() + static_cast<ptrdiff_t>(index), std::move(copy));
  for (auto& slot : profile->wheels[index].slots) slot.id = ClaimSlotId(*profile);
  SanitizeProfile(*profile);
  config_.MarkDirty();
  return index;
}
bool ProfileManager::MoveSlotToSector(uint32_t slotId, size_t wheelIndex, size_t sector) {
  auto* profile = config_.activeProfile();
  if (!profile || wheelIndex >= profile->wheels.size()) return false;
  const auto at = LocateProfileSlot(*profile, slotId);
  if (!at.found) return false;
  auto& target = profile->wheels[wheelIndex].slots;
  if (at.wheel != wheelIndex && target.size() >= kRadialSectorCount) return false;
  // A wheel's slots are dense, so its only free sector is the one past its last slot;
  // the slot being moved does not count as occupying its own wheel any more. Landing on
  // an occupied sector is a swap, which is a different operation.
  if (sector != (at.wheel == wheelIndex ? target.size() - 1 : target.size())) return false;
  auto& source = profile->wheels[at.wheel].slots;
  QuickChatSlot moved = std::move(source[at.sector]);
  source.erase(source.begin() + static_cast<ptrdiff_t>(at.sector));
  auto& destination = profile->wheels[wheelIndex].slots;
  destination.insert(destination.begin() + static_cast<ptrdiff_t>(sector), std::move(moved));
  config_.MarkDirty();
  return true;
}
bool ProfileManager::SwapSlots(size_t wheelA, size_t sectorA, size_t wheelB, size_t sectorB) {
  auto* profile = config_.activeProfile();
  if (!profile || wheelA >= profile->wheels.size() || wheelB >= profile->wheels.size()) return false;
  if (sectorA >= profile->wheels[wheelA].slots.size() || sectorB >= profile->wheels[wheelB].slots.size())
    return false;
  if (wheelA == wheelB && sectorA == sectorB) return true;  // already where it belongs
  std::swap(profile->wheels[wheelA].slots[sectorA], profile->wheels[wheelB].slots[sectorB]);
  config_.MarkDirty();
  return true;
}
bool ProfileManager::CopyWheelToProfile(size_t wheelIndex, const std::wstring& targetProfileId) {
  auto* sourceProfile = config_.activeProfile();
  if (!sourceProfile || wheelIndex >= sourceProfile->wheels.size()) return false;
  auto* targetProfile = Find(targetProfileId);
  if (!targetProfile || targetProfile == sourceProfile) return false;
  AppendWheel(*targetProfile, sourceProfile->wheels[wheelIndex]);
  config_.MarkDirty();
  return true;
}
bool ProfileManager::ExportWheel(size_t wheelIndex, const std::wstring& path, std::wstring* error) {
  if (error) error->clear();
  const auto* wheel = FindWheel(wheelIndex);
  if (!wheel) { if (error) *error = L"That wheel no longer exists."; return false; }
  try {
    const auto value = ToJsonStandalone(*wheel);
    if (!ValidWheelSelectors(value)) {
      if (error) *error = L"This wheel contains an invalid opponent target or smart rule.";
      return false;
    }
    return WriteTextFileAtomic(path, json::serialize(value), error);
  } catch (const std::exception&) {
    if (error) *error = L"This wheel contains invalid or incomplete Unicode text and could not be exported.";
    return false;
  }
}
size_t ProfileManager::ImportWheel(const std::wstring& path, std::wstring* error) {
  if (error) error->clear();
  auto* profile = config_.activeProfile();
  if (!profile) { if (error) *error = L"There is no active profile to import into."; return SIZE_MAX; }
  try {
    std::string text;
    if (!ReadTextFile(path, text)) { if (error) *error = L"Unable to read the wheel file."; return SIZE_MAX; }
    std::wstring why;
    const auto value = json::parse(text, &why);
    if (!why.empty()) { if (error) *error = why; return SIZE_MAX; }
    QuickChatWheel wheel;
    if (!ValidWheelSelectors(value) || !FromJsonStandalone(value, wheel)) {
      if (error) *error = L"That file is not a Bindly wheel.";
      return SIZE_MAX;
    }
    const size_t index = AppendWheel(*profile, std::move(wheel));
    config_.MarkDirty();
    return index;
  } catch (const std::exception&) {
    if (error) *error = L"The wheel could not be imported. No partial wheel was added.";
    return SIZE_MAX;
  }
}
bool ProfileManager::SaveWheelTemplate(size_t wheelIndex, const std::wstring& templateName,
                                       std::wstring* error) {
  if (error) error->clear();
  if (!FindWheel(wheelIndex)) { if (error) *error = L"That wheel no longer exists."; return false; }
  if (Trim(templateName).empty()) { if (error) *error = L"Enter a name for this template."; return false; }
  const auto directory = WheelTemplateDir();
  if (!EnsureDirectory(directory)) {
    if (error) *error = L"Could not create the templates folder in %APPDATA%\\Chatter.";
    return false;
  }
  return ExportWheel(wheelIndex, directory + L"\\" + SanitizeFileName(templateName) + L".json", error);
}
size_t ProfileManager::ImportWheelTemplate(const std::wstring& templateName, std::wstring* error) {
  if (error) error->clear();
  if (Trim(templateName).empty()) { if (error) *error = L"Pick a template first."; return SIZE_MAX; }
  const auto path = WheelTemplateDir() + L"\\" + SanitizeFileName(templateName) + L".json";
  if (!FileExists(path)) { if (error) *error = L"That template is no longer on disk."; return SIZE_MAX; }
  return ImportWheel(path, error);
}
}  // namespace chatter
