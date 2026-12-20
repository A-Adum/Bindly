#include "net/UpdateChecker.h"

#include <windows.h>
#include <wininet.h>
#include <shellapi.h>
#include <memory>

#include "core/Logger.h"

namespace chatter::net {
namespace {

UpdateInfo FetchRelease() {
  using InternetHandle = std::unique_ptr<void, decltype(&InternetCloseHandle)>;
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
  if (thread_.joinable()) thread_.join();
}

void UpdateChecker::CheckForUpdatesAsync(bool manual) {
  if (checking_.exchange(true)) return;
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

std::wstring_view UpdateChecker::GetReleaseNotes(const UpdateInfo& info) {
  if (!info.releaseNotes.empty()) return info.releaseNotes;
  return L"Bindly " BINDLY_VERSION_STRING L" release notes\n\n"
         L"• On first launch, choose your controls and chat keys, then try a simulated send.\n"
         L"• Show live controller input over Rocket League and adjust the overlay size and position.\n"
         L"• Edit controller skins and colors to match your layout.\n"
         L"• Map controller buttons to keyboard and mouse actions.\n"
         L"• Opponent rank lookup is optional. Quick chat works without a rank provider or an account.";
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
