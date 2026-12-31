#include "chat/DirectInstall.h"

#include <tlhelp32.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <utility>

#include "../../res/resource.h"
#include "app/Messages.h"
#include "core/Json.h"
#include "core/Logger.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"

namespace chatter::direct {
namespace {
constexpr int kMaxFailures = 3;  // per version of the game file
constexpr DWORD kPatcherTimeoutMs = 120000;

std::wstring ChoiceFile(const std::wstring& dir) {
  return (std::filesystem::path(dir) / L"direct-chat-choice.json").wstring();
}

// 0 when the file is missing.
uint64_t Modified(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
  return uint64_t{data.ftLastWriteTime.dwHighDateTime} << 32 | data.ftLastWriteTime.dwLowDateTime;
}
uint64_t FileTimeNow() {
  FILETIME now{};
  GetSystemTimeAsFileTime(&now);
  return uint64_t{now.dwHighDateTime} << 32 | now.dwLowDateTime;
}

struct CloseHandleDeleter { void operator()(void* h) const { CloseHandle(h); } };
using Handle = std::unique_ptr<void, CloseHandleDeleter>;

std::optional<std::wstring> RunningGame() {
  const HANDLE raw = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (raw == INVALID_HANDLE_VALUE) return std::wstring{};  // unknown: treat it as running
  const Handle snapshot(raw);
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL more = Process32FirstW(raw, &entry); more; more = Process32NextW(raw, &entry)) {
    if (_wcsicmp(entry.szExeFile, L"RocketLeague.exe") != 0) continue;
    const Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID));
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    if (!process || !QueryFullProcessImageNameW(process.get(), 0, path.data(), &length)) length = 0;
    path.resize(length);
    return path;
  }
  return std::nullopt;
}

bool RunPatcher(const std::wstring& dir, const std::wstring& arguments, std::wstring& message) {
  const HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_DIRECT_PATCHER), RT_RCDATA);
  const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  const auto exe = (std::filesystem::path(dir) / L"bindly-direct-chat.exe").wstring();
  // Written fresh every time, so nothing left in the folder is ever run.
  if (!bytes || !WriteBinaryFileAtomic(exe, {static_cast<const char*>(bytes), SizeofResource(nullptr, found)})) {
    message = L"Bindly couldn't unpack its installer.";
    return false;
  }
  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE readRaw = nullptr, writeRaw = nullptr;
  if (!CreatePipe(&readRaw, &writeRaw, &inherit, 0)) {
    message = L"Bindly couldn't start its installer.";
    return false;
  }
  const Handle read(readRaw);
  Handle write(writeRaw);
  SetHandleInformation(readRaw, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdOutput = startup.hStdError = writeRaw;
  PROCESS_INFORMATION info{};
  std::wstring command = L"\"" + exe + L"\" " + arguments;
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                      nullptr, &startup, &info)) {
    message = L"Windows blocked Bindly's installer (error " + std::to_wstring(GetLastError()) + L").";
    DeleteFileW(exe.c_str());
    return false;
  }
  const Handle process(info.hProcess), thread(info.hThread);
  write.reset();
  // It prints one line at most, which always fits the pipe's buffer.
  if (WaitForSingleObject(info.hProcess, kPatcherTimeoutMs) != WAIT_OBJECT_0) {
    message = L"The installer is taking too long.";
    return false;
  }
  std::string text(4096, '\0');
  DWORD available = 0, length = 0, code = 1;
  if (PeekNamedPipe(readRaw, nullptr, 0, nullptr, &available, nullptr) && available)
    ReadFile(readRaw, text.data(), std::min<DWORD>(available, static_cast<DWORD>(text.size())), &length, nullptr);
  text.resize(length);
  GetExitCodeProcess(info.hProcess, &code);
  message = Trim(Utf8ToWide(text));
  DeleteFileW(exe.c_str());
  return code == 0;
}
}  // namespace

InstallEnv WindowsInstallEnv(const std::wstring& dir) {
  InstallEnv env;
  env.runningGame = RunningGame;
  env.patcher = [dir](const std::wstring& arguments, std::wstring& message) {
    return RunPatcher(dir, arguments, message);
  };
  return env;
}

void Installer::Start(std::wstring dir, HWND notify, InstallEnv env) {
  dir_ = std::move(dir);
  notify_ = notify;
  env_ = std::move(env);
  std::string text;
  if (const auto file = ChoiceFile(dir_); FileExists(file)) {
    // A damaged file must not turn into a new question or a yes.
    view_.choice = Choice::No;
    if (ReadTextFile(file, text)) {
      const auto root = json::parse(text);
      if (root[L"directChat"].asBool()) view_.choice = Choice::Yes;
      game_ = root[L"game"].asString();
    }
  }
  thread_ = std::thread(&Installer::Run, this);
}

void Installer::Stop() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  wake_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void Installer::Choose(bool on) {
  std::lock_guard lock(mutex_);
  view_.choice = on ? Choice::Yes : Choice::No;
  view_.note.clear();
  SaveLocked();
  if (view_.state != State::NotInstalled) SetEnabled(dir_, on);
  if (view_.state == State::Ready || view_.state == State::Off) view_.state = on ? State::Ready : State::Off;
  changed_ = true;
  wake_.notify_all();
}

Installer::View Installer::Snapshot() const {
  std::lock_guard lock(mutex_);
  auto view = view_;
  // Don't let the question appear before an existing install was noticed.
  if (!ready_ && view.choice == Choice::Unasked) view.choice = Choice::No;
  return view;
}

void Installer::SaveLocked() const {
  auto root = json::Value::Object();
  root.set(L"directChat", json::Value(view_.choice == Choice::Yes));
  root.set(L"game", json::Value(game_));
  std::wstring error;
  if (!WriteTextFileAtomic(ChoiceFile(dir_), json::serialize(root), &error))
    LogWarn(L"chat", L"Direct chat choice not saved: %ls", error.c_str());
}

void Installer::Publish(State state, std::wstring note) {
  {
    std::lock_guard lock(mutex_);
    ready_ = true;
    if (view_.state == state && view_.note == note) return;
    view_.state = state;
    view_.note = std::move(note);
  }
  if (notify_) PostMessageW(notify_, WM_CHATTER_EVENT, static_cast<WPARAM>(ChatterEvent::StateChanged), 0);
}

void Installer::Run() {
  std::unique_lock lock(mutex_);
  while (!stop_) {
    if (std::exchange(changed_, false)) {
      failures_ = 0;
      retryAt_ = 0;
      error_.clear();
    }
    lock.unlock();
    const bool pending = Tick();
    lock.lock();
    wake_.wait_for(lock, std::chrono::milliseconds(pending ? env_.pollMs : env_.pollMs * 5),
                   [this] { return stop_ || changed_; });
  }
}

bool Installer::Tick() {
  const auto install = Load(dir_);
  Choice choice;
  std::wstring game;
  {
    std::lock_guard lock(mutex_);
    if (view_.choice == Choice::Unasked && install.state != State::NotInstalled) {
      view_.choice = Choice::Yes;  // installed by hand
      SaveLocked();
    }
    if (game_.empty() && !install.package.empty())
      game_ = std::filesystem::path(install.package).parent_path().parent_path().parent_path().wstring();
    choice = view_.choice;
    game = game_;
  }
  const bool add = choice == Choice::Yes && (install.state == State::NotInstalled || install.state == State::Outdated);
  const bool remove = choice == Choice::No && install.state != State::NotInstalled;
  if (!add && !remove) {
    Publish(install.state, {});
    return false;
  }

  if (const auto running = env_.runningGame()) {
    // <game>\Binaries\Win64\RocketLeague.exe
    const auto root = std::filesystem::path(*running).parent_path().parent_path().parent_path().wstring();
    if (!running->empty() && !root.empty() && root != game) {
      std::lock_guard lock(mutex_);
      game_ = root;
      SaveLocked();
    }
    Publish(install.state, add ? L"Close Rocket League to finish turning this on. Bindly types until then."
                               : L"Close Rocket League to restore its original file.");
    return true;
  }
  if (add && game.empty()) {
    Publish(install.state, L"Start Rocket League once so Bindly can find it, then close it.");
    return true;
  }
  const auto package = add ? (std::filesystem::path(game) / L"TAGame" / L"CookedPCConsole" / L"TAGame.upk").wstring()
                           : install.package;
  const uint64_t modified = Modified(package);
  if (add && !modified) {
    {
      std::lock_guard lock(mutex_);
      game_.clear();  // the game moved
      SaveLocked();
    }
    Publish(install.state, L"Start Rocket League once so Bindly can find it, then close it.");
    return true;
  }
  if (modified != failedFile_) {
    failures_ = 0;
    retryAt_ = 0;
    error_.clear();
  }
  if (add && FileTimeNow() < modified + env_.settleMs * 10000) {
    Publish(install.state, L"Rocket League's files just changed. Turning on shortly.");
    return true;
  }
  if (failures_ >= kMaxFailures || GetTickCount64() < retryAt_) {
    Publish(install.state, error_);
    return failures_ < kMaxFailures;
  }

  Publish(install.state, add ? L"Turning on. Wait a moment before starting Rocket League."
                             : L"Restoring Rocket League's original file.");
  std::wstring message;
  bool ok = install.state == State::NotInstalled || env_.patcher(L"remove", message);
  if (ok && add) ok = env_.patcher(L"install --game \"" + game + L"\"", message);
  if (ok) {
    failures_ = 0;
    error_.clear();
    LogInfo(L"chat", L"Direct chat %ls", add ? L"installed" : L"removed");
    Publish(Load(dir_).state, {});
    return false;
  }
  ++failures_;
  failedFile_ = Modified(package);
  retryAt_ = GetTickCount64() + env_.retryMs;
  error_ = (add ? L"Couldn't turn this on, so Bindly keeps typing. " : L"Couldn't restore the game file. ") + message;
  LogWarn(L"chat", L"Direct chat %ls failed: %ls", add ? L"install" : L"removal", message.c_str());
  Publish(Load(dir_).state, error_);
  return true;
}

}  // namespace chatter::direct
