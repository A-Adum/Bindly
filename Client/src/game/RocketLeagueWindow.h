// Chatter - Rocket League window discovery.
//
// Strictly read-only, public Win32 window/process enumeration: EnumWindows +
// QueryFullProcessImageNameW. Nothing is injected, hooked, read or written inside the
// game process; Rocket League is treated exactly like any other foreground application.
//
// The handle is cached and *validated* before use (IsWindow + owning pid still matches +
// process still alive). A full rescan happens at most once per rescanIntervalMs, and
// only when someone asks and the cache is stale, so there is no background polling.
#pragma once

#include <windows.h>

#include <cstdint>
#include <mutex>
#include <string>

namespace chatter {

struct GameStatus {
  bool         running = false;
  bool         foreground = false;
  DWORD        pid = 0;
  std::wstring title;
};

class RocketLeagueWindow {
 public:
  ~RocketLeagueWindow();
  void SetProcessName(const std::wstring& exeName);
  void SetRescanInterval(int ms);
  void Invalidate();  // force the next query to rescan

  // Validated cached handle, or nullptr. Cheap; rescans at most once per interval.
  HWND Window();
  bool IsRunning();
  // Cheapest possible check: GetForegroundWindow() compared against the cached handle.
  // Falls back to a throttled rescan when the comparison fails.
  bool IsForeground();
  GameStatus Snapshot();

  // Name of the process owning the current foreground window ("" when unknown).
  // Used for diagnostics when a send is refused.
  static std::wstring ForegroundProcessName();

 private:
  HWND        Resolve(bool force);
  bool        ValidateLocked();

  std::mutex   mutex_;
  HWND         cached_ = nullptr;
  DWORD        cachedPid_ = 0;
  HANDLE       process_ = nullptr; // SYNCHRONIZE + QUERY_LIMITED only; no memory rights
  std::wstring cachedTitle_;
  std::wstring processName_ = L"RocketLeague.exe";
  uint64_t     lastScanMs_ = 0;
  int          rescanIntervalMs_ = 1000;
};

}  // namespace chatter
