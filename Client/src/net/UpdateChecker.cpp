#include "net/UpdateChecker.h"

#include <windows.h>
#include <bcrypt.h>
#include <wininet.h>
#include <shellapi.h>
#include <memory>
#include <utility>

#include "core/Logger.h"
#include "core/PathUtil.h"

namespace chatter::net {
namespace {

using InternetHandle = std::unique_ptr<void, decltype(&InternetCloseHandle)>;

UpdateInfo FetchRelease() {
  InternetHandle session(InternetOpenW(kUserAgent, INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0),
                         InternetCloseHandle);
  if (!session) return UpdateFailed(L"Unable to initialize network subsystem.");

  DWORD timeoutMs = 7000;
  InternetSetOptionW(session.get(), INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
  InternetSetOptionW(session.get(), INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
  constexpr wchar_t url[] = L"https://api.github.com/repos/A-Adum/Bindly/releases/latest";
  constexpr wchar_t headers[] = L"Accept: application/vnd.github+json\r\n";
  InternetHandle request(InternetOpenUrlW(session.get(), url, headers, ARRAYSIZE(headers) - 1,
      INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE |
      INTERNET_FLAG_NO_AUTO_REDIRECT | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI, 0), InternetCloseHandle);
  if (!request) return UpdateFailed(L"Could not connect to GitHub.");

  DWORD status = 0;
  DWORD length = sizeof(status);
  if (!HttpQueryInfoW(request.get(), HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &length, nullptr))
    return UpdateFailed(L"Could not read GitHub response status.");
  if (status != 200) return ParseReleaseResponse(status, {});

  std::string response;
  char buffer[4096];
  const ULONGLONG started = GetTickCount64();
  for (;;) {
    DWORD bytesRead = 0;
    if (GetTickCount64() - started >= timeoutMs ||
        !InternetReadFile(request.get(), buffer, sizeof(buffer), &bytesRead))
      return UpdateFailed(L"Could not finish reading the GitHub release.");
    if (!bytesRead) break;
    if (bytesRead > kMaxReleaseBytes - response.size()) return UpdateFailed(L"Release response is too large.");
    response.append(buffer, bytesRead);
  }
  return ParseReleaseResponse(status, response);
}

}  // namespace

UpdateChecker::~UpdateChecker() {
  cancel_ = true;
  if (thread_.joinable()) thread_.join();
}

void UpdateChecker::CheckForUpdatesAsync(bool manual) {
  if (Status() == UpdateStatus::Ready || checking_.exchange(true)) return;
  if (thread_.joinable()) thread_.join();
  {
    std::lock_guard lock(mutex_);
    info_ = {};
    info_.status = UpdateStatus::Checking;
  }
  thread_ = std::thread(&UpdateChecker::Worker, this, manual);
}

UpdateInfo UpdateChecker::GetInfo() const {
  std::lock_guard lock(mutex_);
  return info_;
}

UpdateStatus UpdateChecker::Status() const {
  std::lock_guard lock(mutex_);
  return info_.status;
}

bool UpdateChecker::busy() const {
  std::lock_guard lock(mutex_);
  return info_.status == UpdateStatus::Checking || info_.status == UpdateStatus::Downloading ||
         info_.status == UpdateStatus::Ready || !installError_.empty();
}

void UpdateChecker::InstallAsync() {
#ifdef BINDLY_FLIPKIT
  // A release download is the public build, which has no mechanics trainer.
  InstallFailed(L"This build includes the mechanics trainer, so it doesn't install public releases. "
                L"Pull the new source and rebuild with build-mingw.bat flipkit.");
#else
  if (checking_.exchange(true)) return;
  if (thread_.joinable()) thread_.join();
  bool installable = false;
  {
    std::lock_guard lock(mutex_);
    if (info_.status == UpdateStatus::UpdateAvailable && !info_.sha256.empty()) {
      installable = true;
      info_.status = UpdateStatus::Downloading;
      info_.progress = 0;
      info_.errorMessage.clear();
    }
  }
  if (installable) {
    thread_ = std::thread(&UpdateChecker::InstallWorker, this);
  } else {
    checking_ = false;
    OpenDownloadPage();
  }
#endif
}

void UpdateChecker::InstallFailed(std::wstring message) {
  LogError(L"update", L"Update not installed: %ls", message.c_str());
  std::lock_guard lock(mutex_);
  info_.status = UpdateStatus::UpdateAvailable;
  info_.errorMessage = message;
  installError_ = std::move(message);
}

std::wstring UpdateChecker::TakeInstallError() {
  std::lock_guard lock(mutex_);
  return std::exchange(installError_, {});
}

void UpdateChecker::InstallWorker() {
  const UpdateInfo release = GetInfo();
  const std::wstring staged = ExecutablePath() + L".update";
  LogInfo(L"update", L"Downloading Bindly %ls", release.latestVersion.c_str());
  std::wstring error = Download(release, staged);
  if (error.empty() && !Verified(staged, release.size, release.sha256))
    error = L"The download did not match GitHub's checksum. Nothing was changed.";
  if (error.empty()) {
    LogInfo(L"update", L"Verified Bindly %ls", release.latestVersion.c_str());
    std::lock_guard lock(mutex_);
    info_.status = UpdateStatus::Ready;
  } else {
    DeleteFileW(staged.c_str());
    InstallFailed(std::move(error));
  }
  checking_ = false;
}

std::wstring UpdateChecker::Download(const UpdateInfo& release, const std::wstring& path) {
  std::unique_ptr<void, decltype(&CloseHandle)> file(nullptr, CloseHandle);
  const HANDLE created = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (created == INVALID_HANDLE_VALUE)
    return L"Bindly cannot write to its own folder. Move it to a normal folder, or download the update yourself.";
  file.reset(created);

  // The address comes from the validated version, never from the release response.
  const std::wstring url = std::wstring(RepositoryUrl()) + L"/releases/download/v" + release.latestVersion + L"/Bindly.exe";
  InternetHandle session(InternetOpenW(kUserAgent, INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0), InternetCloseHandle);
  if (!session) return L"Unable to initialize network subsystem.";
  DWORD timeoutMs = 10000;
  InternetSetOptionW(session.get(), INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
  InternetSetOptionW(session.get(), INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
  // GitHub redirects to its file host. WinINet refuses a redirect from HTTPS to HTTP.
  InternetHandle request(InternetOpenUrlW(session.get(), url.c_str(), nullptr, 0,
      INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE |
      INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI, 0), InternetCloseHandle);
  DWORD status = 0, length = sizeof(status);
  if (!request || !HttpQueryInfoW(request.get(), HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &length, nullptr))
    return L"Could not connect to GitHub to download the update.";
  if (status != 200) return L"GitHub could not provide the update (HTTP " + std::to_wstring(status) + L").";

  const auto buffer = std::make_unique<char[]>(64 * 1024);
  uint64_t received = 0;
  for (;;) {
    DWORD bytes = 0, written = 0;
    if (cancel_) return L"Update cancelled.";
    if (!InternetReadFile(request.get(), buffer.get(), 64 * 1024, &bytes)) return L"The download was interrupted. Try again.";
    if (!bytes) break;
    received += bytes;
    if (received > release.size) return L"The download was larger than expected. Nothing was changed.";
    if (!WriteFile(file.get(), buffer.get(), bytes, &written, nullptr) || written != bytes)
      return L"Could not save the update. Check your free disk space.";
    std::lock_guard lock(mutex_);
    info_.progress = static_cast<int>(received * 100 / release.size);
  }
  if (!FlushFileBuffers(file.get())) return L"Could not save the update. Check your free disk space.";
  return {};
}

std::string UpdateChecker::Sha256(std::string_view bytes) {
  unsigned char digest[32];
  if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
                 static_cast<ULONG>(bytes.size()), digest, sizeof(digest)) != 0) return {};
  std::string hex;
  for (const unsigned char c : digest) {
    hex += "0123456789abcdef"[c >> 4];
    hex += "0123456789abcdef"[c & 15];
  }
  return hex;
}

bool UpdateChecker::Verified(const std::wstring& path, uint64_t size, std::string_view sha256) {
  std::string bytes;
  return sha256.size() == 64 && ReadBinaryFile(path, bytes, kMaxExecutableBytes) && bytes.size() == size &&
         bytes.starts_with("MZ") && Sha256(bytes) == sha256;
}

bool UpdateChecker::SwapExecutable(const std::wstring& exe) {
  // Windows allows a running program to be renamed, but not overwritten.
  const std::wstring old = exe + L".old";
  if (!MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) return false;
  if (MoveFileExW((exe + L".update").c_str(), exe.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
  MoveFileExW(old.c_str(), exe.c_str(), 0);
  return false;
}

bool UpdateChecker::RestoreExecutable(const std::wstring& exe) {
  return MoveFileExW((exe + L".old").c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::wstring_view UpdateChecker::GetReleaseNotes(const UpdateInfo& info) {
  if (!info.releaseNotes.empty()) return info.releaseNotes;
  return L"Bindly " BINDLY_VERSION_STRING L" release notes\n\n"
         L"• The app file is now named Bindly.exe. You can delete the old Chatter.exe.\n"
         L"• Update Bindly from the sidebar with one click. Your settings stay.\n"
         L"• Every download is checked against GitHub's checksum before it is installed.\n"
         L"• Updating waits for chats in progress and stays out of the way of your game.";
}

void UpdateChecker::OpenDownloadPage() {
  // Never pass URLs or other data from the release response to the shell.
  ShellExecuteW(nullptr, L"open", L"https://github.com/A-Adum/Bindly/releases/latest", nullptr, nullptr, SW_SHOW);
}

void UpdateChecker::Worker(bool manual) {
  LogInfo(L"update", L"Starting update check (manual=%d)", manual ? 1 : 0);
  auto result = FetchRelease();
  if (result.status == UpdateStatus::Failed)
    LogInfo(L"update", L"Update check failed: %ls", result.errorMessage.c_str());
  else
    LogInfo(L"update", L"Current=%ls, latest=%ls", kAppVersion, result.latestVersion.c_str());
  {
    std::lock_guard lock(mutex_);
    info_ = std::move(result);
  }
  checking_.store(false);
}

}  // namespace chatter::net
