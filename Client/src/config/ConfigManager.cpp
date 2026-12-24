#include "config/ConfigManager.h"

#include <windows.h>
#include <algorithm>
#include <exception>
#include "app/Version.h"
#include "config/Serialize.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "core/Json.h"

namespace chatter {
namespace {
bool ReadConfig(const std::wstring& path, Config& config, std::wstring& error) {
  std::string bytes;
  if (!ReadTextFile(path, bytes, &error)) return false;
  const auto value = json::parse(bytes, &error);
  if (!error.empty()) { error = L"Invalid JSON: " + error; return false; }
  // The general FromJson() deliberately tolerates missing fields for importing
  // legacy fragments. A persisted *whole configuration* must have its identity
  // and data roots, or a truncated '{}' would silently become factory defaults.
  if (!value.isObject() || value[L"kind"].asString() != L"chatter.config" ||
      !value[L"version"].isNumber() || !value[L"settings"].isObject() ||
      !value[L"profiles"].isArray() || value[L"profiles"].size() == 0 ||
      !value[L"activeProfileId"].isString()) {
    error = L"Configuration is missing required fields (kind, version, settings, "
            L"profiles, or activeProfileId). It may be truncated.";
    return false;
  }
  Config parsed = MakeDefaultConfig();
  // Configurations from before the wizard have no evidence of completion.
  // An explicit false from the old wizard still counts as completed.
  parsed.settings.firstRun = true;
  if (!FromJson(value, parsed)) {
    error = L"Configuration has an invalid structure or unsupported version.";
    return false;
  }
  config = std::move(parsed);
  return true;
}
std::wstring TimestampedSnapshot(const std::wstring& path) {
  SYSTEMTIME now{};
  GetSystemTime(&now);
  wchar_t stamp[64]{};
  swprintf_s(stamp, L"%04u%02u%02u-%02u%02u%02u-%03u", now.wYear, now.wMonth,
             now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
  return path.substr(0, path.find_last_of(L'.')) + L".corrupt-" + stamp;
}
std::wstring SystemError(const wchar_t* prefix, DWORD code) {
  wchar_t* detail = nullptr;
  const DWORD count = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
      FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
      reinterpret_cast<wchar_t*>(&detail), 0, nullptr);
  std::wstring result = std::wstring(prefix) + L" (Windows error " + std::to_wstring(code) + L")";
  if (count && detail) {
    result += L": ";
    result.append(detail, count);
    while (!result.empty() && (result.back() == L'\r' || result.back() == L'\n')) result.pop_back();
  }
  if (detail) LocalFree(detail);
  return result;
}
} // namespace

std::wstring ConfigManager::Path() const {
  return configPathOverride_.empty() ? ConfigPath() : configPathOverride_;
}

SetupDraft ConfigManager::BeginSetup() const {
  return settings().firstRun ? setup_ : SetupDraft(settings());
}

void ConfigManager::RestoreSetup(bool fresh) {
  // The sidecar follows the installation's config path, never an imported
  // config, automatic backup, or exported profile. A fresh install starts over.
  const auto path = Path() + L".setup";
  setup_ = SetupDraft(settings());
  std::string bytes;
  if (!fresh && ReadBinaryFile(path, bytes, 2048)) {
    if (bytes == "done") {
      settings().firstRun = false;
      return;
    }
    const auto progress = json::parse(bytes);
    const int step = progress[L"step"].asInt(-1);
    if (step >= 0 && step <= 4 && step == progress[L"step"].asDouble()) {
      settings().firstRun = true;
      setup_.step = step;
      const double model = progress[L"style"].asDouble();
      setup_.style = model >= 0 && model < kControllerModelCount && model == static_cast<int>(model)
          ? static_cast<int>(model) : kXbox;
      FromJson(progress[L"open"], setup_.open);
      for (size_t i = 0; i < setup_.chat.size(); ++i)
        FromJson(progress[L"chat"][i], setup_.chat[i]);
      return;
    }
  }
  if (settings().firstRun) {
    if (!SaveSetupProgress(setup_)) lastError_ = L"Could not save setup progress. Setup may restart next time.";
  } else if (!WriteBinaryFileAtomic(path, "done")) {
    lastError_ = L"Could not save setup status. A restored backup may reopen setup.";
  }
}

bool ConfigManager::SaveSetupProgress(const SetupDraft& draft) {
  if (persistenceBlocked_) return false;
  if (!settings().firstRun) return true;  // Replay never reopens automatically.
  if (draft.style < 0 || draft.style >= kControllerModelCount) return false;
  auto data = json::Value::Object();
  data.set(L"step", json::Value(draft.step));
  data.set(L"style", json::Value(draft.style));
  data.set(L"open", ToJson(draft.open));
  auto chat = json::Value::Array();
  for (const auto& key : draft.chat) chat.push(ToJson(key));
  data.set(L"chat", std::move(chat));
  if (!WriteBinaryFileAtomic(Path() + L".setup", json::serialize(data))) return false;
  setup_ = draft;
  return true;
}

bool ConfigManager::FinishSetup(const SetupDraft* changes) {
  if (persistenceBlocked_) return false;
  const bool firstRun = settings().firstRun;
  if (!firstRun && !changes) return true;
  if (changes && (changes->style < 0 || changes->style >= kControllerModelCount)) return false;
  const SetupDraft before(settings());
  if (changes) changes->Apply(settings());
  settings().firstRun = false;
  MarkDirty();
  if (!SaveNow()) {
    before.Apply(settings());
    settings().firstRun = firstRun;
    return false;
  }
  // Commit controls first. If interrupted before this point, resume the
  // draft rather than claiming that unsaved controls are ready to use.
  if (firstRun && !WriteBinaryFileAtomic(Path() + L".setup", "done"))
    lastError_ = L"Settings saved, but setup may reopen next time. Check your settings folder permissions.";
  return true;
}

bool ConfigManager::Load() {
  dirty_ = false;
  persistenceBlocked_ = false;
  validBackup_ = false;
  preservedConfigPath_.clear();
  lastError_.clear();
  config_ = MakeDefaultConfig();
  ++revision_;
  try {
    const auto path = Path();
    std::wstring configError;
    const bool configExists = FileExists(path);
    if (configExists && ReadConfig(path, config_, configError)) {
      RestoreSetup(false);
      return true;
    }

    const auto backup = path + L".bak";
    const bool backupExists = FileExists(backup);
    Config recovered;
    std::wstring backupError;
    validBackup_ = backupExists && ReadConfig(backup, recovered, backupError);

    // There is nothing to recover on a genuine first install. In every other
    // failure case, keep the files untouched and do not let defaults get saved.
    if (!configExists && !backupExists) {
      config_.settings.firstRun = true;
      MarkDirty();
      if (!SaveNow()) {
        persistenceBlocked_ = true;
        lastError_ = L"Could not create new configuration at " + path + L". " + lastError_;
      } else {
        RestoreSetup(true);
      }
      return false;
    }

    persistenceBlocked_ = true;
    lastError_ = (configExists ? L"Cannot load the existing configuration:\n" + path +
         L"\nReason: " + configError :
         L"The configuration is missing, but a backup exists:\n" + path);
    lastError_ += L"\n\n";
    if (validBackup_) {
      lastError_ += L"A valid backup was found at:\n" + backup +
                    L"\nBindly will not restore it without your approval.";
    } else {
      lastError_ += backupExists ? L"The backup is also unusable:\n" + backup +
                                 L"\nReason: " + backupError :
                                 L"No backup file was found.";
    }
    lastError_ += L"\n\nNothing has been moved, deleted, or overwritten.";
    return false;
  } catch (const std::exception& e) {
    persistenceBlocked_ = true;
    validBackup_ = false;
    lastError_ = L"Could not load configuration at " + Path() + L": " +
                 Utf8ToWide(e.what()) + L". No files were changed.";
    return false;
  }
}

bool ConfigManager::RecoverFromBackup(std::wstring* error) {
  if (error) error->clear();
  if (!persistenceBlocked_ || !validBackup_) {
    if (error) *error = L"No pending recovery with a validated backup.";
    return false;
  }
  const auto path = Path();
  const auto backup = path + L".bak";
  Config recovered;
  std::wstring validationError;
  // Revalidate at the time of the user's explicit decision: backup may have changed.
  if (!ReadConfig(backup, recovered, validationError)) {
    validBackup_ = false;
    lastError_ = L"Backup is no longer valid: " + validationError;
    if (error) *error = lastError_;
    return false;
  }

  // Copy (never rename) the rejected original before committing a replacement.
  // If the snapshot fails, abort without touching config.json or config.json.bak.
  std::wstring preserved;
  if (FileExists(path)) {
    const std::wstring stem = TimestampedSnapshot(path);
    bool copied = false;
    for (unsigned suffix = 0; suffix < 1000; ++suffix) {
      preserved = stem + (suffix ? L"-" + std::to_wstring(suffix) : L"") + L".json";
      if (CopyFileW(path.c_str(), preserved.c_str(), TRUE)) { copied = true; break; }
      const DWORD code = GetLastError();
      if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) {
        lastError_ = SystemError(L"Cannot preserve original configuration", code);
        if (error) *error = lastError_;
        return false;
      }
    }
    if (!copied) {
      lastError_ = L"Unable to allocate a unique snapshot filename; recovery cancelled.";
      if (error) *error = lastError_;
      return false;
    }
  }

  // Use a unique sibling staging file and an atomic rename. Do NOT use the
  // ordinary WriteTextFileAtomic(path, ...) here: it would rotate the bad
  // original into config.json.bak, destroying the only validated backup.
  const std::wstring stem = path + L".restore." + std::to_wstring(GetCurrentProcessId()) +
                            L"." + std::to_wstring(GetTickCount64());
  std::wstring staging;
  bool staged = false;
  for (unsigned suffix = 0; suffix < 1000; ++suffix) {
    staging = stem + L"." + std::to_wstring(suffix);
    if (CopyFileW(backup.c_str(), staging.c_str(), TRUE)) { staged = true; break; }
    const DWORD code = GetLastError();
    if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) {
      lastError_ = SystemError(L"Cannot stage validated backup", code);
      if (error) *error = lastError_;
      return false;
    }
  }
  if (!staged) {
    lastError_ = L"Unable to allocate a temporary recovery filename.";
    if (error) *error = lastError_;
    return false;
  }
  Config stagedConfig;
  if (!ReadConfig(staging, stagedConfig, validationError)) {
    DeleteFileW(staging.c_str());
    lastError_ = L"Staged backup validation failed: " + validationError;
    if (error) *error = lastError_;
    return false;
  }
  if (!MoveFileExW(staging.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    const DWORD code = GetLastError();
    DeleteFileW(staging.c_str());
    lastError_ = SystemError(L"Cannot install recovered configuration", code);
    if (error) *error = lastError_;
    return false;
  }
  config_ = std::move(stagedConfig);
  dirty_ = false;
  persistenceBlocked_ = false;
  validBackup_ = false;
  preservedConfigPath_ = std::move(preserved);
  lastError_.clear();
  RestoreSetup(false);
  ++revision_;
  return true;
}
void ConfigManager::MarkDirty() {
  ClampSettings(config_.settings);
  ++revision_;
  MarkPlacementDirty();
}
void ConfigManager::MarkPlacementDirty() {
  dirty_ = true;
  dirtySince_ = GetTickCount64();
}
void ConfigManager::Tick() {
  if (!dirty_ || persistenceBlocked_) return;
  if (GetTickCount64() - dirtySince_ >= kAutoSaveDelayMs) {
    if (!SaveNow()) dirtySince_ = GetTickCount64();
  }
}
bool ConfigManager::SaveNow() {
  if (persistenceBlocked_) return false;
  try {
    ClampSettings(config_.settings);
    const auto text = json::serialize(ToJson(config_));
    if (!WriteTextFileAtomic(Path(),text,&lastError_)) { dirty_ = true; return false; }
    dirty_ = false;
    lastError_.clear();
    return true;
  } catch (const std::exception&) {
    dirty_ = true;
    lastError_ = L"Configuration contains incomplete or invalid text and could not be saved. Previous files are unchanged.";
    return false;
  }
}
Profile* ConfigManager::activeProfile() {
  auto& profiles = config_.profiles;
  const auto it = std::find_if(profiles.begin(),profiles.end(),[&](const Profile& p) { return p.id == config_.activeProfileId; });
  return it == profiles.end() ? nullptr : &*it;
}
const Profile* ConfigManager::activeProfile() const {
  const auto& profiles = config_.profiles;
  const auto it = std::find_if(profiles.begin(),profiles.end(),[&](const Profile& p) { return p.id == config_.activeProfileId; });
  return it == profiles.end() ? nullptr : &*it;
}
bool ConfigManager::SetActiveProfile(const std::wstring& id) {
  const auto& profiles = config_.profiles;
  if (std::none_of(profiles.begin(),profiles.end(),[&](const Profile& p) { return p.id == id; })) return false;
  if (config_.activeProfileId != id) { config_.activeProfileId = id; MarkDirty(); }
  return true;
}
ConfigManager::ExecSnapshot ConfigManager::Snapshot() const {
  ExecSnapshot result{config_.settings};
  ClampSettings(result.settings);
  return result;
}

bool ConfigManager::ExportFullBackup(const std::wstring& targetPath, std::wstring* error) {
  try {
    ClampSettings(config_.settings);
    json::Value root = json::Value::Object();
    root.set(L"kind", json::Value(L"chatter.full_backup"));
    root.set(L"version", json::Value(2));
    root.set(L"appVersion", json::Value(kAppVersion));
    SYSTEMTIME st{};
    GetSystemTime(&st);
    wchar_t ts[64];
    swprintf_s(ts, L"%04u-%02u-%02uT%02u:%02u:%02uZ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    root.set(L"exportedAt", json::Value(ts));
    root.set(L"config", ToJson(config_));
    const auto text = json::serialize(root);
    return WriteTextFile(targetPath, text, error);
  } catch (const std::exception& e) {
    if (error) *error = L"Export serialization failed: " + Utf8ToWide(e.what());
    return false;
  }
}

bool ConfigManager::ImportFullBackup(const std::wstring& sourcePath, std::wstring* error) {
  try {
    std::string bytes;
    if (!ReadTextFile(sourcePath, bytes)) {
      if (error) *error = L"Unable to read file: " + sourcePath;
      return false;
    }
    std::wstring parseErr;
    auto root = json::parse(bytes, &parseErr);
    if (!parseErr.empty() || !root.isObject()) {
      if (error) *error = L"Invalid JSON: " + (parseErr.empty() ? L"Expected a JSON object." : parseErr);
      return false;
    }

    json::Value configValue;
    if (root.has(L"kind") && root[L"kind"].asString() == L"chatter.full_backup") {
      if (!root.has(L"config") || !root[L"config"].isObject()) {
        if (error) *error = L"Invalid backup file: missing 'config' object.";
        return false;
      }
      configValue = root[L"config"];
    } else if (root.has(L"kind") && root[L"kind"].asString() == L"chatter.config") {
      configValue = root;
    } else {
      if (error) *error = L"Unsupported file format. Expected a Bindly full backup or configuration file.";
      return false;
    }

    Config imported;
    if (!FromJson(configValue, imported)) {
      if (error) *error = L"Configuration validation failed. Profiles or settings contain invalid data.";
      return false;
    }
    // A shared backup cannot opt this player into sending their ID to a rank provider.
    imported.settings.compareOwnMmr = config_.settings.compareOwnMmr;
    imported.settings.firstRun = config_.settings.firstRun;

    if (persistenceBlocked_) {
      if (error) *error = L"Settings are locked for recovery. Restore the validated backup first.";
      return false;
    }
    if (dirty_ && !SaveNow()) {
      if (error) *error = lastError_;
      return false;
    }
    const auto path = Path();
    SYSTEMTIME now{};
    GetSystemTime(&now);
    wchar_t timestamp[64]{};
    swprintf_s(timestamp, L"%04u%02u%02u-%02u%02u%02u-%03u", now.wYear, now.wMonth,
               now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    const std::wstring stem = path + L".pre-import-" + timestamp;
    std::wstring preImportBackup;
    if (FileExists(path)) {
      bool copied = false;
      for (unsigned suffix = 0; suffix < 1000; ++suffix) {
        preImportBackup = stem + (suffix ? L"-" + std::to_wstring(suffix) : L"") + L".bak";
        if (CopyFileW(path.c_str(), preImportBackup.c_str(), TRUE)) { copied = true; break; }
        const DWORD code = GetLastError();
        if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) {
          if (error) *error = SystemError(L"Cannot preserve existing configuration before import", code);
          return false;
        }
      }
      if (!copied) {
        if (error) *error = L"Could not allocate a unique pre-import backup filename.";
        return false;
      }
    }
    std::wstring writeError;
    if (!WriteTextFileAtomic(path, json::serialize(ToJson(imported)), &writeError)) {
      if (error) *error = writeError;
      return false;
    }
    config_ = std::move(imported);
    dirty_ = false;
    ++revision_;
    lastError_.clear();
    return true;
  } catch (const std::exception& e) {
    if (error) *error = L"Import failed: " + Utf8ToWide(e.what());
    return false;
  }
}
}  // namespace chatter
