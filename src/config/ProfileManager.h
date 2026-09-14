// Chatter - profile and slot level operations on top of ConfigManager.
#pragma once

#include <string>
#include <vector>

#include "config/ConfigManager.h"
#include "config/Model.h"

namespace chatter {

class ProfileManager {
 public:
  explicit ProfileManager(ConfigManager& config) : config_(config) {}

  // --- profiles ---
  std::wstring Create(const std::wstring& name, bool withDefaultSlots);
  std::wstring Duplicate(const std::wstring& id);          // "" on failure
  bool         Rename(const std::wstring& id, const std::wstring& newName);
  bool         Remove(const std::wstring& id);             // refuses to delete the last one
  // Writes a single profile as JSON. `path` must be a full file path.
  bool         Export(const std::wstring& id, const std::wstring& path, std::wstring* error);
  // Reads a profile JSON; always assigns a fresh id and a unique name.
  std::wstring Import(const std::wstring& path, std::wstring* error);

  Profile* Find(const std::wstring& id);
  bool     NameTaken(const std::wstring& name, const std::wstring& exceptId = L"") const;
  std::wstring UniqueName(const std::wstring& base) const;

  // --- slots (active profile) ---
  QuickChatSlot* FindSlot(uint32_t slotId);
  uint32_t       AddSlot();                 // dynamic growth; 0 only on ID exhaustion
  bool           RemoveSlot(uint32_t slotId);
  bool           MoveSlot(uint32_t slotId, int delta);
  void           ResetSlot(uint32_t slotId);
  uint32_t       DuplicateSlot(uint32_t slotId);
  bool           CopySlotToProfile(uint32_t slotId, const std::wstring& targetProfileId);
  bool           MoveSlotToProfile(uint32_t slotId, const std::wstring& targetProfileId);

 private:
  ConfigManager& config_;
};

}  // namespace chatter
