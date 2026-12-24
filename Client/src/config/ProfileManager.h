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
  // Shareable pack: messages/wheels plus a few portable radial preferences, without
  // machine-specific hotkeys/window state. Import always creates a fresh profile.
  bool         ExportPack(const std::wstring& id, const std::wstring& path, std::wstring* error);
  std::wstring ImportPack(const std::wstring& path, std::wstring* error);
  // Community assets are validated off-thread. Only installing the exact preview
  // mutates the live configuration and allocates a new profile identity.
  static bool  PreviewPack(const std::string& bytes, Profile& profile, std::wstring& error);
  std::wstring InstallPack(Profile profile);
  static bool  EncodePack(const Profile& profile, std::string& bytes, std::wstring& error);

  Profile* Find(const std::wstring& id);
  bool     NameTaken(const std::wstring& name, const std::wstring& exceptId = L"") const;
  std::wstring UniqueName(const std::wstring& base) const;

  // --- wheels (active profile) ---
  QuickChatWheel* FindWheel(size_t wheelIndex);
  size_t          WheelCount() const;
  size_t          AddWheel();                                    // index of the new page
  size_t          AddRankRoastsWheel();                          // appends an editable all-chat wheel
  size_t          AddLiveStatsRoastWheel();                      // only available when a live rule matches
  bool            RemoveWheel(size_t wheelIndex);                // refuses the last page
  bool            MoveWheel(size_t wheelIndex, int delta);       // reorder whole pages
  bool            RenameWheel(size_t wheelIndex, const std::wstring& name);
  // Inserts a copy of `wheelIndex` directly after it, with fresh slot ids (ids are the
  // cooldown key, so a duplicated wheel must never share them) and a unique wheel name.
  size_t          DuplicateWheel(size_t wheelIndex);             // SIZE_MAX on failure
  // Exact-sector placement, which is what the visual wheel editor drags produce.
  // Fails when the target sector is occupied: use SwapSlots for that case.
  bool            MoveSlotToSector(uint32_t slotId, size_t wheelIndex, size_t sector);
  bool            SwapSlots(size_t wheelA, size_t sectorA, size_t wheelB, size_t sectorB);
  bool            CopyWheelToProfile(size_t wheelIndex, const std::wstring& targetProfileId);
  // One wheel as its own JSON document, and back as a new page of the active profile.
  bool            ExportWheel(size_t wheelIndex, const std::wstring& path, std::wstring* error);
  size_t          ImportWheel(const std::wstring& path, std::wstring* error);  // SIZE_MAX on failure
  // Named wheel documents in WheelTemplateDir(), listed by ListWheelTemplates().
  bool            SaveWheelTemplate(size_t wheelIndex, const std::wstring& templateName, std::wstring* error);
  size_t          ImportWheelTemplate(const std::wstring& templateName, std::wstring* error);

  // --- slots (active profile) ---
  QuickChatSlot* FindSlot(uint32_t slotId);
  SlotLocation   LocateSlot(uint32_t slotId) const;
  // Appends to the given wheel. 0 when the page is full or ids are exhausted.
  uint32_t       AddSlot(size_t wheelIndex);
  bool           RemoveSlot(uint32_t slotId);
  // Reorders inside the slot's own wheel.
  bool           MoveSlot(uint32_t slotId, int delta);
  bool           MoveSlotToWheel(uint32_t slotId, size_t wheelIndex);
  void           ResetSlot(uint32_t slotId);
  uint32_t       DuplicateSlot(uint32_t slotId);
  bool           CopySlotToProfile(uint32_t slotId, const std::wstring& targetProfileId);
  bool           MoveSlotToProfile(uint32_t slotId, const std::wstring& targetProfileId);

 private:
  ConfigManager& config_;
};

}  // namespace chatter
