#pragma once

#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace chatter::net {

enum class UpdateStatus {
  Idle,
  Checking,
  UpToDate,
  UpdateAvailable,
  Failed
};

struct UpdateInfo {
  UpdateStatus status = UpdateStatus::Idle;
  std::wstring currentVersion = L"1.1.0";
  std::wstring latestVersion;
  std::wstring releaseNotes;
  std::wstring downloadUrl;
  std::wstring errorMessage;
};

class UpdateChecker {
 public:
  UpdateChecker();
  ~UpdateChecker();

  void CheckForUpdatesAsync(bool manual = false);
  UpdateInfo GetInfo() const;
  std::wstring GetReleaseNotes() const;
  void OpenDownloadPage() const;

  static const wchar_t* RepositoryUrl() { return L"https://github.com/A-Adum/ChatPad"; }
  static const wchar_t* ReleasesUrl() { return L"https://github.com/A-Adum/ChatPad/releases"; }
 private:
  void Worker(bool manual);

  mutable std::mutex mutex_;
  UpdateInfo         info_;
  std::thread        thread_;
  std::atomic<bool>  checking_{false};
};

}  // namespace chatter::net
