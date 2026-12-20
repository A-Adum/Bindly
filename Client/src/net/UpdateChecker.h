#pragma once

#include <atomic>
#include <mutex>
#include <thread>

#include "net/ReleaseInfo.h"

namespace chatter::net {

class UpdateChecker {
 public:
  ~UpdateChecker();

  void CheckForUpdatesAsync(bool manual = false);
  UpdateInfo GetInfo() const;
  static std::wstring_view GetReleaseNotes(const UpdateInfo& info);
  static void OpenDownloadPage();

  static constexpr const wchar_t* RepositoryUrl() { return L"https://github.com/A-Adum/Bindly"; }

 private:
  void Worker(bool manual);

  mutable std::mutex mutex_;
  UpdateInfo         info_;
  std::thread        thread_;
  std::atomic<bool>  checking_{false};
};

}  // namespace chatter::net
