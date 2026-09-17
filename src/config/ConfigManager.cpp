#include "config/ConfigManager.h"

#include <windows.h>
#include <algorithm>
#include <exception>
#include "config/Serialize.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"
#include "core/Json.h"

namespace chatter {
namespace {
bool ReadConfig(const std::wstring& path, Config& config, std::wstring& error) {
  std::string bytes;
  if (!ReadTextFile(path,bytes)) { error = L"Unable to read configuration file."; return false; }
  const auto value = json::parse(bytes,&error);
  if (!error.empty()) return false;
  Config parsed = MakeDefaultConfig();
  if (!FromJson(value,parsed)) { error = L"Configuration has an invalid structure or unsupported version."; return false; }
  config = std::move(parsed);
  return true;
}
bool PreserveCorrupt(const std::wstring& path, std::wstring& preserved) {
  SYSTEMTIME now{}; GetSystemTime(&now);
  wchar_t timestamp[64]{};
  swprintf(timestamp,64,L"%04u%02u%02u-%02u%02u%02u-%03u",now.wYear,now.wMonth,now.wDay,
           now.wHour,now.wMinute,now.wSecond,now.wMilliseconds);
  const auto stem = path.substr(0,path.find_last_of(L'.')) + L".corrupt-" + timestamp;
  for (uint32_t suffix = 0;; ++suffix) {
    preserved = stem + (suffix ? L"-" + std::to_wstring(suffix) : L"") + L".json";
    if (MoveFileExW(path.c_str(),preserved.c_str(),MOVEFILE_WRITE_THROUGH)) return true;
    const DWORD e = GetLastError();
    if (e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS) return false;
    if (suffix == UINT32_MAX) return false;
  }
}
}
bool ConfigManager::Load() {
  dirty_ = false;
  persistenceBlocked_ = false;
  lastError_.clear();
  config_ = MakeDefaultConfig();
  ++revision_;
  try {
    const auto path = ConfigPath();
    std::wstring error;
    if (FileExists(path) && ReadConfig(path,config_,error)) return true;
    const bool corrupt = FileExists(path);
    std::wstring preserved;
    if (corrupt && !PreserveCorrupt(path,preserved)) {
      persistenceBlocked_ = true;
      lastError_ = L"Could not preserve the unreadable configuration. Saving is disabled to protect it: " + path;
    }
    Config recovered;
    std::wstring backupError;
    const bool haveBackup = FileExists(path + L".bak") && ReadConfig(path + L".bak",recovered,backupError);
    if (haveBackup) config_ = std::move(recovered);
    else if (!corrupt) config_.settings.firstRun = true;
    if (!persistenceBlocked_) {
      MarkDirty();
      const bool saved = SaveNow();
      if (saved && corrupt) lastError_ = (haveBackup ? L"Recovered configuration from backup. " : L"Loaded defaults. ") +
                                        std::wstring(L"Preserved the unreadable file at ") + preserved;
      else if (saved && haveBackup) lastError_ = L"Recovered missing configuration from backup.";
    }
    return haveBackup;
  } catch (const std::exception&) {
    lastError_ = L"Could not load configuration. Defaults are active; the existing files have not been replaced.";
    persistenceBlocked_ = true;
    return false;
  }
}
void ConfigManager::MarkDirty() {
  ClampSettings(config_.settings);
  dirty_ = true;
  dirtySince_ = GetTickCount64();
  ++revision_;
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
    if (!WriteTextFileAtomic(ConfigPath(),text,&lastError_)) { dirty_ = true; return false; }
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
    root.set(L"appVersion", json::Value(L"1.1.0"));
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
      if (error) *error = L"Unsupported file format. Expected a Chatter full backup or configuration file.";
      return false;
    }

    Config imported;
    if (!FromJson(configValue, imported)) {
      if (error) *error = L"Configuration validation failed. Profiles or settings contain invalid data.";
      return false;
    }

    SaveNow();
    const auto path = ConfigPath();
    SYSTEMTIME now{};
    GetSystemTime(&now);
    wchar_t timestamp[64]{};
    swprintf_s(timestamp, L"%04u%02u%02u-%02u%02u%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    std::wstring preImportBackup = path + L".pre-import-" + timestamp + L".bak";
    std::string currentBytes;
    if (ReadTextFile(path, currentBytes)) {
      WriteTextFile(preImportBackup, currentBytes, nullptr);
    }

    config_ = std::move(imported);
    MarkDirty();
    SaveNow();
    return true;
  } catch (const std::exception& e) {
    if (error) *error = L"Import failed: " + Utf8ToWide(e.what());
    return false;
  }
}
}  // namespace chatter
