#pragma once

#include <windows.h>
#include <string>

#include "core/PathUtil.h"

namespace chatter {

enum class UsagePreference { DefaultOn, Enabled, Disabled };

inline UsagePreference ReadUsagePreference(const std::wstring& path) {
  if (path.empty()) return UsagePreference::Disabled;
  // Only an absent file uses the default. Never override a locked or damaged choice.
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return GetLastError() == ERROR_FILE_NOT_FOUND ? UsagePreference::DefaultOn
                                                  : UsagePreference::Disabled;
  }
  std::string value;
  return ReadTextFile(path, value) && value == "enabled-v1"
      ? UsagePreference::Enabled : UsagePreference::Disabled;
}

inline bool SaveUsageConsent(const std::wstring& path, bool enabled) {
  if (path.empty()) return false;
  return WriteTextFile(path, enabled ? "enabled-v1" : "disabled", nullptr);
}

}  // namespace chatter
