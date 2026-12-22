#include "PathUtil.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <limits>
#include <mutex>
#include <system_error>
#include <vector>

namespace chatter {
namespace {
constexpr size_t kMaxFileBytes = 16 * 1024 * 1024;
std::mutex writeMutex;
std::atomic<uint64_t> tempSequence{0};

class FileHandle {
 public:
  explicit FileHandle(HANDLE h) : handle(h) {}
  ~FileHandle() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
  bool valid() const { return handle != INVALID_HANDLE_VALUE; }
  bool close() {
    const HANDLE h = handle;
    handle = INVALID_HANDLE_VALUE;
    return h == INVALID_HANDLE_VALUE || CloseHandle(h);
  }
  HANDLE handle;
};

bool Fail(std::wstring* error, const wchar_t* operation, DWORD code = GetLastError()) {
  if (error) {
    wchar_t* detail = nullptr;
    const DWORD count = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
        FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, reinterpret_cast<wchar_t*>(&detail), 0, nullptr);
    *error = operation;
    *error += L" (" + std::to_wstring(code) + L")";
    if (count && detail) {
      *error += L": ";
      error->append(detail, count);
      LocalFree(detail);
      while (!error->empty() && (error->back() == L'\r' || error->back() == L'\n')) error->pop_back();
    }
  }
  return false;
}

bool ValidateText(std::string_view text, std::wstring* error) {
  if (error) error->clear();
  if (text.size() > kMaxFileBytes) return Fail(error, L"Text exceeds the 16 MiB file limit", ERROR_FILE_TOO_LARGE);
  if (!text.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0))
    return Fail(error, L"Text is not valid UTF-8", ERROR_NO_UNICODE_TRANSLATION);
  return true;
}

bool WriteAndFlush(HANDLE file, std::string_view text, std::wstring* error) {
  size_t offset = 0;
  while (offset < text.size()) {
    DWORD written = 0;
    const DWORD count = static_cast<DWORD>(std::min<size_t>(text.size() - offset, 1024 * 1024));
    if (!WriteFile(file, text.data() + offset, count, &written, nullptr)) return Fail(error, L"Cannot write file");
    if (!written) return Fail(error, L"File write made no progress", ERROR_WRITE_FAULT);
    offset += written;
  }
  return FlushFileBuffers(file) ? true : Fail(error, L"Cannot flush file to disk");
}
}  // namespace

std::wstring ExecutablePath() {
  std::vector<wchar_t> buffer(512);
  for (;;) {
    const DWORD count = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!count) return {};
    if (count < buffer.size()) return std::wstring(buffer.data(), count);
    if (buffer.size() >= 32768) return {};
    buffer.resize(std::min<size_t>(32768, buffer.size() * 2));
  }
}
std::wstring ExecutableDir() {
  const auto path = ExecutablePath();
  const auto slash = path.find_last_of(L"\\/");
  return slash == path.npos ? std::wstring{} : path.substr(0, slash + 1);
}
bool EnsureDirectory(const std::wstring& path) {
  if (path.empty() || path.find(L'\0') != path.npos) return false;
  std::error_code error;
  const std::filesystem::path directory(path);
  if (std::filesystem::is_directory(directory, error)) return true;
  error.clear();
  if (std::filesystem::create_directories(directory, error)) return true;
  error.clear();
  return std::filesystem::is_directory(directory, error);
}
const std::wstring& AppDataDir() {
  static const std::wstring directory = [] {
    PWSTR roaming = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roaming);
    std::wstring path;
    if (SUCCEEDED(result) && roaming) {
      std::wstring chatterPath = std::wstring(roaming) + L"\\Chatter";
      std::wstring oldPath = std::wstring(roaming) + L"\\ChatPad";
      std::error_code ec;
      if (!std::filesystem::exists(chatterPath, ec) && std::filesystem::exists(oldPath, ec)) {
        std::filesystem::copy(oldPath, chatterPath, std::filesystem::copy_options::recursive, ec);
      }
      path = chatterPath;
    }
    CoTaskMemFree(roaming);
    if (!path.empty() && EnsureDirectory(path)) return path;
    return ExecutableDir();
  }();
  return directory;
}
std::wstring ConfigPath() { return (std::filesystem::path(AppDataDir()) / L"config.json").wstring(); }
std::wstring ProfilesDir() {
  const auto path = (std::filesystem::path(AppDataDir()) / L"profiles").wstring();
  EnsureDirectory(path);
  return path;
}
std::wstring LogPath() { return (std::filesystem::path(AppDataDir()) / L"chatter.log").wstring(); }
std::wstring WheelTemplateDir() { return (std::filesystem::path(AppDataDir()) / L"templates").wstring(); }
std::vector<std::wstring> ListWheelTemplates() {
  std::vector<std::wstring> names;
  std::error_code error;
  const std::filesystem::path directory(WheelTemplateDir());
  // Reading never creates the directory: a missing one simply means "no templates yet".
  for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
    std::error_code entryError;
    if (!it->is_regular_file(entryError) || entryError) continue;
    const auto& path = it->path();
    if (path.extension() != L".json") continue;
    auto name = path.stem().wstring();
    if (!name.empty()) names.push_back(std::move(name));
  }
  std::sort(names.begin(), names.end());
  return names;
}
bool FileExists(const std::wstring& path) {
  if (path.empty() || path.find(L'\0') != path.npos) return false;
  const DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}
bool ReadTextFile(const std::wstring& path, std::string& utf8Out, std::wstring* error) {
  if (!ReadBinaryFile(path, utf8Out, kMaxFileBytes, error)) return false;
  if (ValidateText(utf8Out, error)) return true;
  utf8Out.clear();
  return false;
}
bool ReadBinaryFile(const std::wstring& path, std::string& bytes, size_t maxBytes, std::wstring* error) {
  bytes.clear();
  if (error) error->clear();
  if (path.empty() || path.find(L'\0') != path.npos)
    return Fail(error, L"Invalid file path", ERROR_INVALID_NAME);
  FileHandle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
  if (!file.valid()) return Fail(error, L"Cannot open file for reading");
  if (GetFileType(file.handle) != FILE_TYPE_DISK)
    return Fail(error, L"Not a disk file", ERROR_INVALID_HANDLE);
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file.handle, &size)) return Fail(error, L"Cannot determine file size");
  if (size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) > maxBytes)
    return Fail(error, L"File exceeds the size limit", ERROR_FILE_TOO_LARGE);
  std::string text(static_cast<size_t>(size.QuadPart), '\0');
  size_t offset = 0;
  while (offset < text.size()) {
    DWORD received = 0;
    const DWORD count = static_cast<DWORD>(std::min<size_t>(text.size() - offset, 1024 * 1024));
    if (!ReadFile(file.handle, text.data() + offset, count, &received, nullptr))
      return Fail(error, L"Cannot read file");
    if (!received) return Fail(error, L"File ended before all bytes could be read", ERROR_HANDLE_EOF);
    offset += received;
  }
  bytes = std::move(text);
  return true;
}
bool WriteTextFile(const std::wstring& path, std::string_view utf8, std::wstring* error) {
  if (!ValidateText(utf8, error)) return false;
  if (path.empty() || path.find(L'\0') != path.npos) return Fail(error, L"Invalid file path", ERROR_INVALID_NAME);
  FileHandle file(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr));
  if (!file.valid()) return Fail(error, L"Cannot open file for writing");
  if (!WriteAndFlush(file.handle, utf8, error)) return false;
  return file.close() ? true : Fail(error, L"Cannot close written file");
}
static bool WriteAtomic(const std::wstring& path, std::string_view bytes, bool keepBackup, std::wstring* error) {
  if (path.empty() || path.find(L'\0') != path.npos) return Fail(error, L"Invalid file path", ERROR_INVALID_NAME);
  std::lock_guard lock(writeMutex);
  std::wstring temporary;
  HANDLE handle = INVALID_HANDLE_VALUE;
  for (unsigned attempt = 0; attempt < 32; ++attempt) {
    temporary = path + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
                std::to_wstring(tempSequence.fetch_add(1, std::memory_order_relaxed));
    handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) break;
    if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS)
      return Fail(error, L"Cannot create temporary file");
  }
  if (handle == INVALID_HANDLE_VALUE) return Fail(error, L"Cannot create unique temporary file", ERROR_FILE_EXISTS);
  FileHandle file(handle);
  if (!WriteAndFlush(file.handle, bytes, error)) {
    file.close();
    DeleteFileW(temporary.c_str());
    return false;
  }
  if (!file.close()) {
    const DWORD code = GetLastError();
    DeleteFileW(temporary.c_str());
    return Fail(error, L"Cannot close temporary file", code);
  }
  if (!keepBackup) {
    if (MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temporary.c_str());
    return false;
  }
  const std::wstring backup = path + L".bak";
  if (ReplaceFileW(path.c_str(), temporary.c_str(), backup.c_str(), 0, nullptr, nullptr)) return true;
  DWORD code = GetLastError();
  if (code == ERROR_FILE_NOT_FOUND) {
    // No REPLACE_EXISTING: a concurrent creator must not lose its file or backup.
    if (MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    code = GetLastError();
  }
  DeleteFileW(temporary.c_str());
  return Fail(error, L"Cannot atomically replace file; previous file or backup retained", code);
}
bool WriteTextFileAtomic(const std::wstring& path, std::string_view utf8, std::wstring* error) {
  return ValidateText(utf8, error) && WriteAtomic(path, utf8, true, error);
}
bool WriteBinaryFileAtomic(const std::wstring& path, std::string_view bytes) {
  return WriteAtomic(path, bytes, false, nullptr);
}
}  // namespace chatter
