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
  // Downloads and verifies the available release next to the running program, then reports Ready.
  // Opens the release page instead when the release has no published checksum.
  void InstallAsync();
  void InstallFailed(std::wstring message);
  // Each install failure is returned once.
  std::wstring TakeInstallError();
  UpdateInfo GetInfo() const;
  UpdateStatus Status() const;
  // True while a repaint or a follow-up step is due.
  bool busy() const;

  static std::string Sha256(std::string_view bytes);
  static bool Verified(const std::wstring& path, uint64_t size, std::string_view sha256);
  // "<exe>.update" becomes the program and the running one becomes "<exe>.old". Undone on failure.
  static bool SwapExecutable(const std::wstring& exe);
  static bool RestoreExecutable(const std::wstring& exe);
  static std::wstring_view GetReleaseNotes(const UpdateInfo& info);
  static void OpenDownloadPage();

  static constexpr const wchar_t* RepositoryUrl() { return L"https://github.com/A-Adum/Bindly"; }

 private:
  void Worker(bool manual);
  void InstallWorker();
  std::wstring Download(const UpdateInfo& release, const std::wstring& path);

  mutable std::mutex mutex_;
  UpdateInfo         info_;
  std::wstring       installError_;
  std::thread        thread_;
  std::atomic<bool>  checking_{false};
  std::atomic<bool>  cancel_{false};
};

}  // namespace chatter::net
