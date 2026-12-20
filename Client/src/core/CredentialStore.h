// Chatter - per-Windows-user protected auth token storage.
#pragma once

#include <string>
#include <string_view>

namespace chatter {

// Stores only the Supabase refresh token, encrypted with Windows DPAPI for the current user.
// Access tokens are deliberately kept in memory only.
bool SaveProtectedRefreshToken(const std::wstring& path, std::wstring_view token, std::wstring* error = nullptr);
bool LoadProtectedRefreshToken(const std::wstring& path, std::wstring* token, std::wstring* error = nullptr);
bool ClearProtectedRefreshToken(const std::wstring& path, std::wstring* error = nullptr);

}  // namespace chatter
