#include "core/CredentialStore.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "core/PathUtil.h"
#include "core/StringUtil.h"

namespace chatter {
namespace {

constexpr char kMagic[] = "CHATTER_AUTH_V1\n";
constexpr wchar_t kEntropyText[] = L"Chatter Supabase refresh token v1";
constexpr DWORD kMaxCredentialBytes = 64 * 1024;

std::wstring CredentialPath() {
  return (std::filesystem::path(AppDataDir()) / L"auth.dat").wstring();
}

DATA_BLOB EntropyBlob() {
  DATA_BLOB entropy{};
  entropy.pbData = reinterpret_cast<BYTE*>(const_cast<wchar_t*>(kEntropyText));
  entropy.cbData = static_cast<DWORD>((std::size(kEntropyText) - 1) * sizeof(wchar_t));
  return entropy;
}

bool SetError(std::wstring* error, std::wstring_view text, DWORD code = ERROR_SUCCESS) {
  if (!error) return false;
  *error = text;
  if (code != ERROR_SUCCESS) *error += L" (" + std::to_wstring(code) + L")";
  return false;
}

bool WriteAll(const std::wstring& path, const BYTE* data, DWORD size, std::wstring* error) {
  const std::wstring temp = path + L".tmp";
  HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, nullptr);
  if (file == INVALID_HANDLE_VALUE) return SetError(error, L"Cannot open protected session file", GetLastError());
  DWORD offset = 0;
  bool ok = true;
  while (offset < size) {
    DWORD written = 0;
    if (!WriteFile(file, data + offset, size - offset, &written, nullptr) || written == 0) {
      ok = false;
      SetError(error, L"Cannot write protected session file", GetLastError());
      break;
    }
    offset += written;
  }
  if (ok && !FlushFileBuffers(file)) {
    ok = false;
    SetError(error, L"Cannot flush protected session file", GetLastError());
  }
  CloseHandle(file);
  if (!ok) {
    DeleteFileW(temp.c_str());
    return false;
  }
  if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    const DWORD code = GetLastError();
    DeleteFileW(temp.c_str());
    return SetError(error, L"Cannot replace protected session file", code);
  }
  return true;
}

bool ReadAll(const std::wstring& path, std::vector<BYTE>* bytes, std::wstring* error) {
  bytes->clear();
  HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    const DWORD code = GetLastError();
    if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
    return SetError(error, L"Cannot open protected session file", code);
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > static_cast<decltype(size.QuadPart)>(kMaxCredentialBytes)) {
    CloseHandle(file);
    return SetError(error, L"Protected session file is invalid", ERROR_INVALID_DATA);
  }
  bytes->resize(static_cast<size_t>(size.QuadPart));
  DWORD offset = 0;
  while (offset < bytes->size()) {
    DWORD received = 0;
    if (!ReadFile(file, bytes->data() + offset,
                  static_cast<DWORD>(bytes->size() - offset), &received, nullptr) || received == 0) {
      const DWORD code = GetLastError();
      CloseHandle(file);
      bytes->clear();
      return SetError(error, L"Cannot read protected session file", code);
    }
    offset += received;
  }
  CloseHandle(file);
  return true;
}

}  // namespace

bool SaveProtectedRefreshToken(std::wstring_view token, std::wstring* error) {
  if (error) error->clear();
  if (token.empty()) return ClearProtectedRefreshToken(error);

  std::string utf8;
  try {
    utf8 = WideToUtf8(token);
  } catch (...) {
    return SetError(error, L"Refresh token encoding is invalid", ERROR_NO_UNICODE_TRANSLATION);
  }
  if (utf8.size() > 32 * 1024) {
    if (!utf8.empty()) SecureZeroMemory(utf8.data(), utf8.size());
    return SetError(error, L"Refresh token is unexpectedly large", ERROR_INVALID_DATA);
  }

  std::string payload(kMagic);
  payload += utf8;
  if (!utf8.empty()) SecureZeroMemory(utf8.data(), utf8.size());
  DATA_BLOB input{};
  input.pbData = reinterpret_cast<BYTE*>(payload.data());
  input.cbData = static_cast<DWORD>(payload.size());
  DATA_BLOB output{};
  DATA_BLOB entropy = EntropyBlob();
  if (!CryptProtectData(&input, L"Chatter account session", &entropy, nullptr, nullptr,
                        CRYPTPROTECT_UI_FORBIDDEN, &output)) {
    const DWORD code = GetLastError();
    SecureZeroMemory(payload.data(), payload.size());
    return SetError(error, L"Windows could not protect the account session", code);
  }
  const bool ok = WriteAll(CredentialPath(), output.pbData, output.cbData, error);
  SecureZeroMemory(payload.data(), payload.size());
  LocalFree(output.pbData);
  return ok;
}

bool LoadProtectedRefreshToken(std::wstring* token, std::wstring* error) {
  if (!token) return SetError(error, L"Missing token output", ERROR_INVALID_PARAMETER);
  token->clear();
  if (error) error->clear();
  std::vector<BYTE> encrypted;
  if (!ReadAll(CredentialPath(), &encrypted, error)) return false;
  if (encrypted.empty()) return true;

  DATA_BLOB input{static_cast<DWORD>(encrypted.size()), encrypted.data()};
  DATA_BLOB output{};
  DATA_BLOB entropy = EntropyBlob();
  if (!CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &output)) {
    const DWORD code = GetLastError();
    SecureZeroMemory(encrypted.data(), encrypted.size());
    return SetError(error, L"Saved account session could not be decrypted for this Windows user", code);
  }
  std::string payload(reinterpret_cast<char*>(output.pbData), output.cbData);
  SecureZeroMemory(output.pbData, output.cbData);
  LocalFree(output.pbData);
  SecureZeroMemory(encrypted.data(), encrypted.size());
  const std::string magic(kMagic);
  if (payload.size() < magic.size() || payload.compare(0, magic.size(), magic) != 0) {
    SecureZeroMemory(payload.data(), payload.size());
    return SetError(error, L"Saved account session has an unknown format", ERROR_INVALID_DATA);
  }
  try {
    *token = Utf8ToWide(std::string_view(payload).substr(magic.size()));
  } catch (...) {
    SecureZeroMemory(payload.data(), payload.size());
    return SetError(error, L"Saved account session is corrupt", ERROR_INVALID_DATA);
  }
  SecureZeroMemory(payload.data(), payload.size());
  return true;
}

bool ClearProtectedRefreshToken(std::wstring* error) {
  if (error) error->clear();
  const std::wstring path = CredentialPath();
  if (DeleteFileW(path.c_str())) return true;
  const DWORD code = GetLastError();
  if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
  return SetError(error, L"Saved account session could not be removed", code);
}

}  // namespace chatter
