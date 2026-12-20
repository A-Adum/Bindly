#include "game/RocketLeagueWindow.h"
#include "core/Logger.h"
#include <algorithm>
namespace chatter {
namespace {
std::wstring ProcessName(HANDLE process) {
  wchar_t path[32768]; DWORD len = 32768;
  if (!QueryFullProcessImageNameW(process, 0, path, &len)) return {};
  std::wstring full(path, len);
  size_t pos = full.find_last_of(L"\\/");
  return pos == std::wstring::npos ? full : full.substr(pos + 1);
}
struct Search { HWND window = nullptr; HANDLE process = nullptr; DWORD pid = 0; };
BOOL CALLBACK FindGame(HWND w, LPARAM data) {
  if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
  DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
  if (!pid || pid == GetCurrentProcessId()) return TRUE;
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
  if (!p) return TRUE;
  if (_wcsicmp(ProcessName(p).c_str(), L"RocketLeague.exe") == 0 &&
      WaitForSingleObject(p, 0) == WAIT_TIMEOUT) {
    auto& s = *reinterpret_cast<Search*>(data);
    s = {w, p, pid}; return FALSE;
  }
  CloseHandle(p); return TRUE;
}
}
RocketLeagueWindow::~RocketLeagueWindow() { if (process_) CloseHandle(process_); }
void RocketLeagueWindow::SetProcessName(const std::wstring&) {
  // Identity is not configurable: an arbitrary process name would bypass the safety gate.
}
void RocketLeagueWindow::SetRescanInterval(int ms) {
  std::lock_guard lock(mutex_); rescanIntervalMs_ = std::clamp(ms, 250, 10000);
}
void RocketLeagueWindow::Invalidate() {
  std::lock_guard lock(mutex_);
  if (process_) CloseHandle(process_);
  process_ = nullptr; cached_ = nullptr; cachedPid_ = 0; lastScanMs_ = 0;
}
bool RocketLeagueWindow::ValidateLocked() {
  DWORD pid = 0;
  if (cached_) GetWindowThreadProcessId(cached_, &pid);
  if (cached_ && IsWindow(cached_) && pid == cachedPid_ && process_ &&
      WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) return true;
  if (process_) CloseHandle(process_);
  process_ = nullptr; cached_ = nullptr; cachedPid_ = 0; cachedTitle_.clear();
  return false;
}
HWND RocketLeagueWindow::Resolve(bool force) {
  std::lock_guard lock(mutex_);
  if (ValidateLocked()) return cached_;
  uint64_t now = GetTickCount64();
  if (!force && lastScanMs_ && now - lastScanMs_ < static_cast<uint64_t>(rescanIntervalMs_))
    return nullptr;
  lastScanMs_ = now;
  Search s; EnumWindows(FindGame, reinterpret_cast<LPARAM>(&s));
  cached_ = s.window; process_ = s.process; cachedPid_ = s.pid;
  if (cached_) {
    wchar_t title[512]{}; GetWindowTextW(cached_, title, 512); cachedTitle_ = title;
    LogInfo(L"game", L"Rocket League detected (pid %lu)", cachedPid_);
  }
  return cached_;
}
HWND RocketLeagueWindow::Window() { return Resolve(false); }
bool RocketLeagueWindow::IsRunning() { return Window() != nullptr; }
bool RocketLeagueWindow::IsForeground() {
  HWND game = Window(); return game && GetForegroundWindow() == game;
}
GameStatus RocketLeagueWindow::Snapshot() {
  Resolve(false);
  std::lock_guard lock(mutex_);
  bool valid = ValidateLocked();
  return {valid, valid && GetForegroundWindow() == cached_, cachedPid_, cachedTitle_};
}
std::wstring RocketLeagueWindow::ForegroundProcessName() {
  DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!p) return {};
  auto name = ProcessName(p); CloseHandle(p); return name;
}
}
