// Chatter - owns the in-memory configuration and its crash-safe persistence.
//
// Threading: every API, including Snapshot(), is UI-thread-only. The UI passes
// detached snapshots to workers; workers never read the live configuration.
#pragma once

#include <cstdint>
#include <string>

#include "config/Model.h"

namespace chatter {

class ConfigManager {
 public:
  ConfigManager() = default;

  // Loads %APPDATA%\Chatter\config.json. Missing/corrupt file -> defaults are created
  // and written (a corrupt file is preserved as config.corrupt-<timestamp>.json).
  // Never fails fatally; returns false when defaults had to be used.
  bool Load();

  // Marks the configuration dirty. The pending write is flushed by Tick() after
  // kAutoSaveDelayMs of quiet time, or immediately by SaveNow().
  void MarkDirty();
  bool dirty() const { return dirty_; }

  // Call from the UI message loop / idle timer. Cheap when nothing is dirty.
  void Tick();
  bool SaveNow();

  // Full configuration export and import (versioned, schema-validated)
  bool ExportFullBackup(const std::wstring& targetPath, std::wstring* error);
  bool ImportFullBackup(const std::wstring& sourcePath, std::wstring* error);
  Settings&       settings() { return config_.settings; }
  const Settings& settings() const { return config_.settings; }
  Config&         config() { return config_; }
  const Config&   config() const { return config_; }

  Profile*       activeProfile();
  const Profile* activeProfile() const;
  bool           SetActiveProfile(const std::wstring& id);

  // Detached copy taken on the UI thread before dispatching work.
  struct ExecSnapshot {
    Settings settings;
  };
  ExecSnapshot Snapshot() const;

  // Bumped on every MarkDirty(); lets the UI and HotkeyManager detect changes.
  uint64_t revision() const { return revision_; }
  const std::wstring& lastError() const { return lastError_; }

  static constexpr int kAutoSaveDelayMs = 600;

 private:
  Config             config_;
  bool               dirty_ = false;
  bool               persistenceBlocked_ = false;  // never overwrite an unpreserved corrupt file
  uint64_t           dirtySince_ = 0;   // GetTickCount64 when most recently dirtied
  uint64_t           revision_ = 1;
  std::wstring       lastError_;
};

}  // namespace chatter
