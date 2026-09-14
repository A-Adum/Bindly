#include "net/UpdateChecker.h"

#include <windows.h>
#include <wininet.h>
#include <shellapi.h>

#include <algorithm>
#include <vector>

#include "core/Json.h"
#include "core/Logger.h"
#include "core/StringUtil.h"

namespace chatter::net {

namespace {

struct SemVer {
  int major = 0;
  int minor = 0;
  int patch = 0;
};

SemVer ParseVersion(std::wstring_view v) {
  SemVer res{};
  while (!v.empty() && (v.front() == L'v' || v.front() == L'V' || v.front() == L' ')) {
    v.remove_prefix(1);
  }
  const auto parts = Split(v, L'.', false);
  if (parts.size() >= 1) res.major = std::wcstol(parts[0].c_str(), nullptr, 10);
  if (parts.size() >= 2) res.minor = std::wcstol(parts[1].c_str(), nullptr, 10);
  if (parts.size() >= 3) res.patch = std::wcstol(parts[2].c_str(), nullptr, 10);
  return res;
}

bool IsNewerVersion(const SemVer& remote, const SemVer& current) {
  if (remote.major != current.major) return remote.major > current.major;
  if (remote.minor != current.minor) return remote.minor > current.minor;
  return remote.patch > current.patch;
}

}  // namespace

UpdateChecker::UpdateChecker() {
  info_.currentVersion = L"1.1.0";
}

UpdateChecker::~UpdateChecker() {
  if (thread_.joinable()) {
    thread_.join();
  }
}

void UpdateChecker::CheckForUpdatesAsync(bool manual) {
  if (checking_.exchange(true)) return;
  if (thread_.joinable()) thread_.join();

  {
    std::lock_guard lock(mutex_);
    info_.status = UpdateStatus::Checking;
    info_.errorMessage.clear();
  }

  thread_ = std::thread(&UpdateChecker::Worker, this, manual);
}

UpdateInfo UpdateChecker::GetInfo() const {
  std::lock_guard lock(mutex_);
  return info_;
}

std::wstring UpdateChecker::GetReleaseNotes() const {
  std::lock_guard lock(mutex_);
  if (!info_.releaseNotes.empty()) {
    return info_.releaseNotes;
  }
  return L"Chatter 1.1.0 Release Notes:\n\n"
         L"• Canonical Controller Binding Identity: Fixed critical bug where different controller chords collapsed to the same identity. Every controller chord is now uniquely hashed and tracked.\n"
         L"• Thread-Safe Gamepad Callbacks: Gamepad polling thread now marshals triggers and chord captures directly to the UI message loop via PostMessage, preventing UI race conditions.\n"
         L"• Visual Controller Binding Editor: Interactive vector controller diagram supporting Xbox and PlayStation button styles, real-time button glow on physical press, and recommended layout presets.\n"
         L"• In-Match Profile-Switch Bindings: Configurable hotkeys (default Back + RB / Back + LB) to cycle through profiles with instant toast and tray feedback.\n"
         L"• Multi-Page Radial Quick-Chat Wheel: Access all chats in your profile with in-flight bumper paging [LB / RB], custom scaling (60%–200%), and screen position anchors.\n"
         L"• 5 Luxury Theme Presets: Electric Cyan, Midnight Nebula, Cyber Mint, Sunset Ember, and Stealth Onyx.\n"
         L"• Timing Presets: Fast, Balanced, and Compatibility presets, with advanced timing parameters supporting 0 ms character delays.\n"
         L"• Live Dashboard & Session Activity: Real-time game focus, controller connectivity, live typing progress bar, and privacy-first session history.\n"
         L"• Isolated Test Bench: Test typing and emojis safely without launching Rocket League or activating cooldowns.\n"
         L"• Diagnostics & Full Backup: One-click diagnostics report, full JSON configuration export/import with automatic .bak safety backups.\n"
         L"• GitHub Release Integration: Asynchronous update checking against https://github.com/A-Adum/ChatPad.";
}

void UpdateChecker::OpenDownloadPage() const {
  std::wstring url;
  {
    std::lock_guard lock(mutex_);
    url = info_.downloadUrl;
  }
  if (url.empty()) {
    url = ReleasesUrl();
  }
  ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOW);
}

void UpdateChecker::Worker(bool manual) {
  LogInfo(L"update", L"Starting update check (manual=%d)", manual ? 1 : 0);

  HINTERNET hInternet = InternetOpenW(
      L"Chatter-UpdateChecker/1.1.0", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
  if (!hInternet) {
    std::lock_guard lock(mutex_);
    info_.status = UpdateStatus::Failed;
    info_.errorMessage = L"Unable to initialize network subsystem.";
    checking_.store(false);
    return;
  }

  DWORD timeoutMs = 7000;
  InternetSetOptionW(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
  InternetSetOptionW(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));

  const wchar_t* url = L"https://api.github.com/repos/A-Adum/ChatPad/releases/latest";
  HINTERNET hUrl = InternetOpenUrlW(
      hInternet, url, L"Accept: application/vnd.github.v3+json\r\n", -1,
      INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);

  if (!hUrl) {
    DWORD err = GetLastError();
    InternetCloseHandle(hInternet);
    std::lock_guard lock(mutex_);
    info_.status = UpdateStatus::Failed;
    info_.errorMessage = err == ERROR_INTERNET_NAME_NOT_RESOLVED
        ? L"No internet connection or server unreachable."
        : L"Could not connect to release server.";
    LogInfo(L"update", L"Update check failed to open URL: error %lu", err);
    checking_.store(false);
    return;
  }

  std::string response;
  char buffer[4096];
  DWORD bytesRead = 0;
  while (InternetReadFile(hUrl, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0) {
    response.append(buffer, bytesRead);
    if (response.size() > 512 * 1024) break; // cap at 512KB
  }

  InternetCloseHandle(hUrl);
  InternetCloseHandle(hInternet);

  std::wstring parseErr;
  auto root = json::parse(response, &parseErr);
  if (!parseErr.empty() || !root.isObject()) {
    std::lock_guard lock(mutex_);
    info_.status = UpdateStatus::Failed;
    info_.errorMessage = L"Invalid response received from release server.";
    LogInfo(L"update", L"Update check received non-JSON or invalid data");
    checking_.store(false);
    return;
  }

  std::wstring tagName;
  if (root.has(L"tag_name") && root[L"tag_name"].isString()) {
    tagName = root[L"tag_name"].asString();
  }

  std::wstring htmlUrl = ReleasesUrl();
  if (root.has(L"html_url") && root[L"html_url"].isString()) {
    htmlUrl = root[L"html_url"].asString();
  }

  std::wstring body;
  if (root.has(L"body") && root[L"body"].isString()) {
    body = root[L"body"].asString();
  }

  if (tagName.empty()) {
    std::lock_guard lock(mutex_);
    info_.status = UpdateStatus::UpToDate;
    checking_.store(false);
    return;
  }

  SemVer remoteVer = ParseVersion(tagName);
  SemVer currentVer = ParseVersion(info_.currentVersion);

  {
    std::lock_guard lock(mutex_);
    info_.latestVersion = tagName;
    info_.downloadUrl = htmlUrl;
    info_.releaseNotes = body;

    if (IsNewerVersion(remoteVer, currentVer)) {
      info_.status = UpdateStatus::UpdateAvailable;
      LogInfo(L"update", L"Update available: current=%ls, latest=%ls",
              info_.currentVersion.c_str(), tagName.c_str());
    } else {
      info_.status = UpdateStatus::UpToDate;
      LogInfo(L"update", L"Chatter is up to date (%ls)", info_.currentVersion.c_str());
    }
  }

  checking_.store(false);
}

}  // namespace chatter::net
