// Chatter - owns the in-memory configuration and its crash-safe persistence.
//
// Threading: every API, including Snapshot(), is UI-thread-only. The UI passes
// detached snapshots to workers; workers never read the live configuration.
#pragma once

#include <cstdint>
#include <string>
#include <utility>

#include "config/Model.h"

namespace chatter {

// Only these controls can change in setup. Keep the draft out of the live
// bindings and out of shared backups until the player chooses Finish.
struct SetupDraft {
  int step = 0;
  int style = 0;
  Hotkey open;
  std::array<Hotkey, 3> chat{};

  SetupDraft() = default;
  explicit SetupDraft(const Settings& s)
      : style(s.controllerNamingStyle), open(s.radialHotkey),
        chat{s.allChatKey, s.teamChatKey, s.partyChatKey} {}
  void Apply(Settings& s) const {
    s.controllerNamingStyle = style;
    s.radialHotkey = open;
    s.allChatKey = chat[0];
    s.teamChatKey = chat[1];
    s.partyChatKey = chat[2];
  }
};

class ConfigManager {
 public:
  ConfigManager() = default;
  // Alternate path for isolated filesystem regression tests; normal runs use ConfigPath().
  explicit ConfigManager(std::wstring configPath) : configPathOverride_(std::move(configPath)) {}

  // Loads %APPDATA%\Chatter\config.json. A missing first-install config creates defaults;
  // an unreadable config (or a missing config with a backup) blocks all persistence until
  // the user explicitly restores a validated backup. Never renames a failed config.
  bool Load();
  bool needsRecovery() const { return persistenceBlocked_; }
  bool hasValidBackup() const { return validBackup_; }
  // Explicit recovery: snapshot the unreadable original before atomically installing a
  // revalidated backup. Retains the .bak file. Never writes defaults over unreadable data.
  bool RecoverFromBackup(std::wstring* error = nullptr);
  const std::wstring& preservedConfigPath() const { return preservedConfigPath_; }

  SetupDraft BeginSetup() const;
  bool SaveSetupProgress(const SetupDraft& draft);
  bool FinishSetup(const SetupDraft* changes);  // null skips setup without applying edits

  // Marks the configuration dirty. The pending write is flushed by Tick() after
  // kAutoSaveDelayMs of quiet time, or immediately by SaveNow().
  void MarkDirty();
  // Moving the window or counting a send must not invalidate an editor's history or an open preview.
  void MarkPlacementDirty();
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
  bool               persistenceBlocked_ = false;  // never overwrite a rejected configuration
  bool               validBackup_ = false;
  uint64_t           dirtySince_ = 0;   // GetTickCount64 when most recently dirtied
  uint64_t           revision_ = 1;
  std::wstring       lastError_;
  std::wstring       configPathOverride_;
  std::wstring       preservedConfigPath_;
  std::wstring       Path() const;
  void RestoreSetup(bool fresh);
  SetupDraft setup_;
};

}  // namespace chatter
