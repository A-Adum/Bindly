#include "mechanics/Trainer.h"

#include <windows.h>

#include <cwchar>

#include "core/Logger.h"
#include "core/PathUtil.h"
#include "game/Playlists.h"
#include "mechanics/FreePlayGuard.h"

namespace chatter::mechanics {

class Trainer::WinEnv final : public RuntimeEnv {
 public:
  explicit WinEnv(Hooks hooks) : hooks_(std::move(hooks)) {}

  Window Foreground() override { return GetForegroundWindow(); }

  unsigned long GameProcess(Window window) override {
    const HWND hwnd = static_cast<HWND>(window);
    if (!hwnd || IsIconic(hwnd)) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid || pid == GetCurrentProcessId()) return 0;
    const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    wchar_t path[MAX_PATH * 4];
    DWORD length = static_cast<DWORD>(std::size(path));
    const bool ok = QueryFullProcessImageNameW(h, 0, path, &length);
    CloseHandle(h);
    if (!ok) return 0;
    const wchar_t* base = wcsrchr(path, L'\\');
    return base && !_wcsicmp(base + 1, L"RocketLeague.exe") ? pid : 0;
  }

  unsigned long WindowProcess(Window window) override {
    DWORD pid = 0;
    GetWindowThreadProcessId(static_cast<HWND>(window), &pid);
    return pid;
  }

  bool KeyDown(int vk) override { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
  uint32_t PadButtons() override { return hooks_.padButtons ? hooks_.padButtons() : 0; }
  bool TakeKickoff() override { return hooks_.takeKickoff && hooks_.takeKickoff(); }
  bool Blocked() override {
    return KeyDown(VK_CONTROL) || KeyDown(VK_MENU) || KeyDown(VK_LWIN) || KeyDown(VK_RWIN) || KeyDown(VK_ESCAPE) ||
           (hooks_.busy && hooks_.busy());
  }
  // Local Free Play comes from Launch.log. Online sessions join a server, so their log
  // records lock the parser; the Stats API's live playlist id identifies them instead.
  bool GuardCheck(unsigned long pid) override {
    if (guard_.Check(pid)) {
      online_ = 0;
      return true;
    }
    online_ = hooks_.liveOnlinePlaylist ? hooks_.liveOnlinePlaylist() : 0;
    return online_ != 0;
  }
  std::wstring GuardStatus() override {
    if (!online_) return guard_.status();
    return online_ == game::kOnlineFreePlay ? L"Online Free Play detected" : L"Online match detected";
  }
  PlaybackResult Play(const std::vector<InputStep>& steps, const std::function<bool()>& allowed) override {
    return PlaySequence(steps, allowed);
  }
  uint64_t NowMs() override { return GetTickCount64(); }
  void SleepMs(int ms) override { Sleep(static_cast<DWORD>(ms)); }
  bool BlockWhileIdle() override { return true; }
  void Note(const std::wstring& line) override { LogInfo(L"mechanics", L"%ls", line.c_str()); }

 private:
  Hooks hooks_;
  FreePlayGuard guard_;  // worker thread only
  int online_ = 0;  // worker thread only: live Stats API playlist id
};

Trainer::Trainer(Hooks hooks) : env_(std::make_unique<WinEnv>(std::move(hooks))), runtime_(*env_) {}

Trainer::~Trainer() { Shutdown(); }

std::wstring Trainer::StoragePath() { return AppDataDir() + L"\\mechanics.json"; }

void Trainer::Start() {
  const std::wstring path = StoragePath();
  std::string bytes;
  std::wstring error;
  if (FileExists(path)) {
    if (!ReadTextFile(path, bytes, &error) || !LoadJson(bytes, config_, &error)) {
      config_ = DefaultConfig();
      notice_ = L"Mechanics settings couldn't be read, so defaults are in use. " + error +
                L" Your next change replaces mechanics.json and keeps the old file as mechanics.json.bak.";
      LogWarn(L"mechanics", L"%ls", notice_.c_str());
    }
  } else {
    const std::wstring legacy = ExecutableDir() + L"Flipkit.settings";  // ExecutableDir ends with a slash
    std::vector<std::wstring> notes;
    if (FileExists(legacy)) {
      if (Import(legacy, &notes, &error)) {
        notice_ = L"Imported your Flipkit settings from " + legacy + L".";
        for (const auto& note : notes) notice_ += L" " + note;
      } else {
        notice_ = L"Flipkit.settings beside Bindly wasn't imported. " + error;
      }
      LogInfo(L"mechanics", L"%ls", notice_.c_str());
    }
  }
  if (!thread_.joinable()) thread_ = std::thread([this] { runtime_.Run(); });
}

void Trainer::Shutdown() {
  runtime_.Shutdown();
  if (thread_.joinable()) thread_.join();
}

void Trainer::Save() {
  std::wstring error;
  saveFault_ = !WriteTextFileAtomic(StoragePath(), SaveJson(config_), &error);
  if (saveFault_) LogError(L"mechanics", L"Saving mechanics.json failed: %ls", error.c_str());
}

void Trainer::Changed() {
  const bool armed = runtime_.armed();
  Save();
  if (armed) runtime_.Arm(config_);
}

bool Trainer::Arm(const Settings& bindly, std::wstring* why) {
  std::wstring reason = Validate(config_);
  if (reason.empty()) reason = BindlyConflicts(config_, bindly);
  if (reason.empty()) {
    bool bound = false;
    for (const auto& m : config_.moves)
      for (const auto& t : m.trigger) bound |= t.valid();
    if (!bound) reason = L"Set a trigger on a mechanic first.";
  }
  if (reason.empty() && !runtime_.Arm(config_)) reason = L"Review your binds and timings before arming.";
  if (why) *why = reason;
  return reason.empty();
}

void Trainer::Disarm(std::wstring why) { runtime_.Stop(std::move(why)); }

void Trainer::Cancel(std::wstring why) { runtime_.Cancel(std::move(why)); }

bool Trainer::Import(const std::wstring& path, std::vector<std::wstring>* notes, std::wstring* error) {
  std::string bytes;
  std::wstring readError;
  if (!ReadBinaryFile(path, bytes, 16384 + 1, &readError)) {
    if (error) *error = readError.empty() ? L"That file couldn't be read." : readError;
    return false;
  }
  MechanicsConfig imported;
  if (!ImportFlipkit(bytes, imported, notes, error)) return false;
  config_ = std::move(imported);
  Changed();
  return true;
}

}  // namespace chatter::mechanics
