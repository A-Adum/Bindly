#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "app/Version.h"
#include "core/Json.h"

namespace chatter::net {

enum class UpdateStatus { Idle, Checking, UpToDate, UpdateAvailable, Downloading, Ready, Failed };

struct UpdateInfo {
  UpdateStatus status = UpdateStatus::Idle;
  std::wstring latestVersion;
  std::wstring releaseNotes;
  std::wstring errorMessage;
  std::string sha256;   // Lowercase hex. Empty when the release cannot be installed from the app.
  uint64_t size = 0;
  int progress = 0;     // Percent downloaded.
};

inline constexpr size_t kMaxReleaseBytes = 512 * 1024;
inline constexpr size_t kMaxExecutableBytes = 128 * 1024 * 1024;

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
  if (info.latestVersion.front() == L'v' || info.latestVersion.front() == L'V') info.latestVersion.erase(0, 1);
  if (info.status != UpdateStatus::UpdateAvailable) return info;
  info.releaseNotes = root[L"body"].asString();
  for (const auto& asset : root[L"assets"].items()) {
    if (asset[L"name"].asString() != L"Chatter.exe" || asset[L"state"].asString() != L"uploaded") continue;
    const std::wstring digest = asset[L"digest"].asString();
    const double size = asset[L"size"].asDouble();
    if (digest.size() != 71 || !digest.starts_with(L"sha256:") ||
        digest.find_first_not_of(L"0123456789abcdef", 7) != digest.npos ||
        size < 1 || size > static_cast<double>(kMaxExecutableBytes)) break;
    info.size = static_cast<uint64_t>(size);
    std::transform(digest.begin() + 7, digest.end(), std::back_inserter(info.sha256),
                   [](wchar_t c) { return static_cast<char>(c); });
    break;
  }
  return info;
}

}  // namespace chatter::net
