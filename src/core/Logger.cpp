#include "Logger.h"
#include "StringUtil.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <stdexcept>

namespace chatter {
namespace {
constexpr size_t kRingSize = 400;
constexpr uint64_t kLogBytes = 256 * 1024;  // Current plus one backup: 512 KiB total.

uint64_t NowMs() {
  FILETIME time{};
  GetSystemTimeAsFileTime(&time);
  const uint64_t ticks = (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
  return ticks / 10000 - 11644473600000ULL;
}
LogLevel ValidLevel(LogLevel level) {
  return static_cast<int>(level) >= static_cast<int>(LogLevel::Trace) &&
         static_cast<int>(level) <= static_cast<int>(LogLevel::Error) ? level : LogLevel::Info;
}
std::wstring BoundedField(std::wstring_view value, size_t limit) {
  size_t length = std::min(value.size(), limit);
  if (length < value.size() && length && IsHighSurrogate(value[length - 1]) && IsLowSurrogate(value[length])) --length;
  const auto prefix = value.substr(0, length);
  // Validate before stripping controls, so broken UTF-16 never silently becomes a
  // different event. The caller substitutes an explicit rejected-event diagnostic.
  for (size_t i = 0; i < prefix.size(); ++i) {
    if (IsHighSurrogate(prefix[i])) {
      if (i + 1 >= prefix.size() || !IsLowSurrogate(prefix[i + 1])) throw std::invalid_argument("Invalid log UTF-16");
      ++i;
    } else if (IsLowSurrogate(prefix[i])) throw std::invalid_argument("Invalid log UTF-16");
  }
  return SanitizeMessage(prefix);
}
void LogV(LogLevel level, std::wstring_view category, const wchar_t* fmt, va_list args) {
  auto& logger = Logger::Get();
  if (level < logger.minLevel()) return;
  logger.Write(level, category, VFmt(fmt, args));
}
}  // namespace

const wchar_t* LogLevelName(LogLevel level) {
  switch (level) {
    case LogLevel::Trace: return L"TRACE";
    case LogLevel::Debug: return L"DEBUG";
    case LogLevel::Info: return L"INFO";
    case LogLevel::Warn: return L"WARN";
    case LogLevel::Error: return L"ERROR";
  }
  return L"INFO";
}
Logger& Logger::Get() { static Logger logger; return logger; }
void Logger::CloseFile() {
  if (file_) {
    FlushFileBuffers(static_cast<HANDLE>(file_));
    CloseHandle(static_cast<HANDLE>(file_));
    file_ = nullptr;
  }
  fileBytes_ = 0;
}
void Logger::StoreEntry(LogEntry entry) {
  if (ring_.empty()) ring_.resize(kRingSize);
  entry.seq = nextSeq_++;
  ring_[ringHead_] = std::move(entry);
  ringHead_ = (ringHead_ + 1) % kRingSize;
  ringCount_ = std::min(ringCount_ + 1, kRingSize);
  revision_.fetch_add(1, std::memory_order_relaxed);
}
void Logger::FileFailure(unsigned long code) {
  CloseFile();
  fileEnabled_.store(false, std::memory_order_relaxed);
  LogEntry entry;
  entry.unixMs = NowMs();
  entry.level = LogLevel::Warn;
  entry.category = L"logger";
  entry.message = L"File logging disabled after a filesystem error (" + std::to_wstring(code) + L"). In-memory event logging remains available.";
  StoreEntry(std::move(entry));
}
bool Logger::OpenFile() {
  if (file_) return true;
  if (!fileEnabled_.load(std::memory_order_relaxed)) return false;
  if (filePath_.empty() || filePath_.find(L'\0') != filePath_.npos) {
    FileFailure(ERROR_INVALID_NAME);
    return false;
  }
  const auto backup = filePath_ + L".1";
  WIN32_FILE_ATTRIBUTE_DATA attributes{};
  if (GetFileAttributesExW(backup.c_str(), GetFileExInfoStandard, &attributes)) {
    const uint64_t bytes = (static_cast<uint64_t>(attributes.nFileSizeHigh) << 32) | attributes.nFileSizeLow;
    if (bytes > kLogBytes && !DeleteFileW(backup.c_str())) { FileFailure(GetLastError()); return false; }
  } else if (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) {
    FileFailure(GetLastError()); return false;
  }
  const HANDLE handle = CreateFileW(filePath_.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ,
                                    nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) { FileFailure(GetLastError()); return false; }
  file_ = handle;
  LARGE_INTEGER size{};
  if (GetFileType(handle) != FILE_TYPE_DISK) { FileFailure(ERROR_INVALID_HANDLE); return false; }
  if (!GetFileSizeEx(handle, &size)) { FileFailure(GetLastError()); return false; }
  if (size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) > kLogBytes) {
    // A preexisting unbounded log must not become an unbounded rotated backup.
    LARGE_INTEGER zero{};
    if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN) || !SetEndOfFile(handle)) {
      FileFailure(GetLastError()); return false;
    }
    size.QuadPart = 0;
  }
  fileBytes_ = static_cast<uint64_t>(size.QuadPart);
  LARGE_INTEGER zero{};
  if (!SetFilePointerEx(handle, zero, nullptr, FILE_END)) { FileFailure(GetLastError()); return false; }
  return true;
}
void Logger::Init(const std::wstring& filePath, bool fileEnabled, LogLevel minLevel) {
  std::lock_guard lock(mutex_);
  CloseFile();
  filePath_ = filePath;
  minLevel_.store(ValidLevel(minLevel), std::memory_order_relaxed);
  fileEnabled_.store(fileEnabled, std::memory_order_relaxed);
  if (fileEnabled) OpenFile();
}
void Logger::Shutdown() {
  std::lock_guard lock(mutex_);
  CloseFile();
  fileEnabled_.store(false, std::memory_order_relaxed);
}
void Logger::SetFileEnabled(bool enabled) {
  std::lock_guard lock(mutex_);
  fileEnabled_.store(enabled, std::memory_order_relaxed);
  if (enabled) OpenFile(); else CloseFile();
}
void Logger::SetMinLevel(LogLevel level) { minLevel_.store(ValidLevel(level), std::memory_order_relaxed); }
void Logger::Write(LogLevel level, std::wstring_view category, std::wstring_view message) {
  level = ValidLevel(level);
  if (level < minLevel_.load(std::memory_order_relaxed)) return;
  LogEntry entry;
  entry.unixMs = NowMs();
  entry.level = level;
  try {
    entry.category = BoundedField(category, 64);
    entry.message = BoundedField(message, 4096);
  } catch (const std::invalid_argument&) {
    entry.level = LogLevel::Warn;
    entry.category = L"logger";
    entry.message = L"Application log entry rejected because its metadata contained malformed UTF-16.";
  }
  std::lock_guard lock(mutex_);
  if (level < minLevel_.load(std::memory_order_relaxed)) return;
  // Append before moving the entry into the ring. File errors generate their own
  // bounded in-memory diagnostic and disable disk output instead of recurring.
  if (fileEnabled_.load(std::memory_order_relaxed)) AppendToFile(entry);
  StoreEntry(std::move(entry));
}
void Logger::Writef(LogLevel level, std::wstring_view category, const wchar_t* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  LogV(level, category, fmt, args);
  va_end(args);
}
void Logger::AppendToFile(const LogEntry& entry) {
  if (!OpenFile()) return;
  const uint64_t ticks = (entry.unixMs + 11644473600000ULL) * 10000;
  const FILETIME fileTime{static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
  SYSTEMTIME time{};
  FileTimeToSystemTime(&fileTime, &time);
  std::wstring line = Fmt(L"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ [%ls] [",
      static_cast<unsigned>(time.wYear), static_cast<unsigned>(time.wMonth), static_cast<unsigned>(time.wDay),
      static_cast<unsigned>(time.wHour), static_cast<unsigned>(time.wMinute), static_cast<unsigned>(time.wSecond),
      static_cast<unsigned>(time.wMilliseconds), LogLevelName(entry.level));
  line += entry.category;
  line += L"] ";
  line += entry.message;
  line += L"\r\n";
  const auto bytes = WideToUtf8(line);
  if (fileBytes_ + bytes.size() > kLogBytes) {
    if (!FlushFileBuffers(static_cast<HANDLE>(file_))) { FileFailure(GetLastError()); return; }
    CloseFile();
    if (!MoveFileExW(filePath_.c_str(), (filePath_ + L".1").c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
      FileFailure(GetLastError()); return;
    }
    if (!OpenFile()) return;
  }
  size_t offset = 0;
  while (offset < bytes.size()) {
    DWORD written = 0;
    if (!WriteFile(static_cast<HANDLE>(file_), bytes.data() + offset,
                   static_cast<DWORD>(bytes.size() - offset), &written, nullptr)) {
      FileFailure(GetLastError()); return;
    }
    if (!written) { FileFailure(ERROR_WRITE_FAULT); return; }
    offset += written;
    fileBytes_ += written;
  }
  if (!FlushFileBuffers(static_cast<HANDLE>(file_))) FileFailure(GetLastError());
}
std::vector<LogEntry> Logger::Recent(size_t max) const {
  std::lock_guard lock(mutex_);
  const size_t count = max == 0 ? ringCount_ : std::min(max, ringCount_);
  std::vector<LogEntry> result;
  result.reserve(count);
  const size_t start = (ringHead_ + kRingSize - count) % kRingSize;
  for (size_t i = 0; i < count; ++i) result.push_back(ring_[(start + i) % kRingSize]);
  return result;
}
void Logger::Clear() {
  std::lock_guard lock(mutex_);
  ring_.clear();
  ringHead_ = ringCount_ = 0;
  revision_.fetch_add(1, std::memory_order_relaxed);
}
void LogTrace(std::wstring_view category, const wchar_t* fmt, ...) {
  va_list args; va_start(args, fmt); LogV(LogLevel::Trace, category, fmt, args); va_end(args);
}
void LogDebug(std::wstring_view category, const wchar_t* fmt, ...) {
  va_list args; va_start(args, fmt); LogV(LogLevel::Debug, category, fmt, args); va_end(args);
}
void LogInfo(std::wstring_view category, const wchar_t* fmt, ...) {
  va_list args; va_start(args, fmt); LogV(LogLevel::Info, category, fmt, args); va_end(args);
}
void LogWarn(std::wstring_view category, const wchar_t* fmt, ...) {
  va_list args; va_start(args, fmt); LogV(LogLevel::Warn, category, fmt, args); va_end(args);
}
void LogError(std::wstring_view category, const wchar_t* fmt, ...) {
  va_list args; va_start(args, fmt); LogV(LogLevel::Error, category, fmt, args); va_end(args);
}
}  // namespace chatter
