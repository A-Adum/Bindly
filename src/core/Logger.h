// Chatter - lightweight troubleshooting log.
//
// This is deliberately NOT a keystroke logger: only application events are recorded
// (hotkey *bindings* that the user configured, game detection, message lifecycle,
// cooldowns, input errors). Raw keyboard input is never captured or written anywhere.
#pragma once

#include <cstdint>
#include <atomic>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace chatter {

enum class LogLevel { Trace = 0, Debug = 1, Info = 2, Warn = 3, Error = 4 };

const wchar_t* LogLevelName(LogLevel level);

struct LogEntry {
  uint64_t     seq = 0;
  uint64_t     unixMs = 0;      // wall clock, UTC ms
  LogLevel     level = LogLevel::Info;
  std::wstring category;        // "hotkey", "game", "input", "chat", "config", "ui"
  std::wstring message;
};

class Logger {
 public:
  static Logger& Get();

  // Opens the log file (append, UTF-8) and keeps at most ~512 KB by rotating once.
  void Init(const std::wstring& filePath, bool fileEnabled, LogLevel minLevel);
  void Shutdown();

  void SetFileEnabled(bool enabled);
  void SetMinLevel(LogLevel level);
  LogLevel minLevel() const { return minLevel_.load(std::memory_order_relaxed); }

  // Application-event metadata only. Never pass chat/message contents, clipboard
  // data or raw keystrokes. Entries are single-line and bounded to 4096 UTF-16 units.
  void Write(LogLevel level, std::wstring_view category, std::wstring_view message);
  void Writef(LogLevel level, std::wstring_view category, const wchar_t* fmt, ...);

  // Newest entries last. `max` == 0 returns everything retained (ring of 400).
  std::vector<LogEntry> Recent(size_t max = 0) const;
  // Monotonic counter, bumped on every accepted entry. Lets the UI repaint only on change.
  uint64_t revision() const { return revision_.load(std::memory_order_relaxed); }
  void Clear();

 private:
  Logger() = default;
  bool OpenFile();
  void CloseFile();
  void FileFailure(unsigned long code);
  void StoreEntry(LogEntry entry);
  void AppendToFile(const LogEntry& e);

  mutable std::mutex    mutex_;
  std::vector<LogEntry> ring_;
  size_t                ringHead_ = 0;
  size_t                ringCount_ = 0;
  uint64_t              nextSeq_ = 1;
  std::wstring          filePath_;
  void*                 file_ = nullptr;             // HANDLE
  uint64_t              fileBytes_ = 0;
  std::atomic<bool>     fileEnabled_{false};
  std::atomic<LogLevel> minLevel_{LogLevel::Info};
  std::atomic<uint64_t> revision_{0};
};

void LogTrace(std::wstring_view category, const wchar_t* fmt, ...);
void LogDebug(std::wstring_view category, const wchar_t* fmt, ...);
void LogInfo(std::wstring_view category, const wchar_t* fmt, ...);
void LogWarn(std::wstring_view category, const wchar_t* fmt, ...);
void LogError(std::wstring_view category, const wchar_t* fmt, ...);

}  // namespace chatter
