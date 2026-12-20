#pragma once

#include <array>
#include <limits>
#include <string>
#include <string_view>

#include "app/Version.h"
#include "core/Json.h"

namespace chatter::net {

enum class UpdateStatus { Idle, Checking, UpToDate, UpdateAvailable, Failed };

struct UpdateInfo {
  UpdateStatus status = UpdateStatus::Idle;
  std::wstring latestVersion;
  std::wstring releaseNotes;
  std::wstring errorMessage;
};

inline constexpr size_t kMaxReleaseBytes = 512 * 1024;

// The latest stable release must have exactly three decimal components, optionally prefixed by v.
using ReleaseVersion = std::array<unsigned, 3>;
inline bool ParseReleaseTag(std::wstring_view tag, ReleaseVersion& version) {
  if (tag.starts_with(L'v') || tag.starts_with(L'V')) tag.remove_prefix(1);
  for (size_t i = 0; i < version.size(); ++i) {
    if (i != 0) {
      if (!tag.starts_with(L'.')) return false;
      tag.remove_prefix(1);
    }
    const size_t digits = tag.find_first_not_of(L"0123456789");
    const auto part = tag.substr(0, digits);
    if (part.empty() || (part.size() > 1 && part.front() == L'0')) return false;
    unsigned value = 0;
    for (const wchar_t c : part) {
      const unsigned digit = c - L'0';
      if (value > (std::numeric_limits<unsigned>::max() - digit) / 10) return false;
      value = value * 10 + digit;
    }
    version[i] = value;
    tag.remove_prefix(part.size());
  }
  return tag.empty();
}

inline UpdateInfo UpdateFailed(std::wstring message) {
  UpdateInfo info;
  info.status = UpdateStatus::Failed;
  info.errorMessage = std::move(message);
  return info;
}

inline UpdateInfo ParseReleaseResponse(unsigned status, std::string_view response) {
  if (status != 200) {
    return UpdateFailed(status == 404 ? L"No public release is available."
                                      : L"GitHub update check failed (HTTP " + std::to_wstring(status) + L").");
  }
  if (response.size() > kMaxReleaseBytes) return UpdateFailed(L"Release response is too large.");
  const auto root = json::parse(response);
  UpdateInfo info;
  info.latestVersion = root[L"tag_name"].asString();
  ReleaseVersion remote{};
  if (!ParseReleaseTag(info.latestVersion, remote) ||
      (root.has(L"draft") && root[L"draft"].asBool(true)) ||
      (root.has(L"prerelease") && root[L"prerelease"].asBool(true))) {
    return UpdateFailed(L"Invalid release information from GitHub.");
  }
  constexpr ReleaseVersion current{BINDLY_VERSION_MAJOR, BINDLY_VERSION_MINOR, BINDLY_VERSION_PATCH};
  info.status = remote > current ? UpdateStatus::UpdateAvailable : UpdateStatus::UpToDate;
  if (info.status == UpdateStatus::UpdateAvailable) info.releaseNotes = root[L"body"].asString();
  return info;
}

}  // namespace chatter::net
