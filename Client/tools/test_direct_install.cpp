// Instant chat's installer loop with a fake game and patcher: consent, waiting, reapplying, giving up.
#include "chat/DirectInstall.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "core/StringUtil.h"

using namespace chatter;
namespace fs = std::filesystem;
using direct::Choice;
using direct::State;

namespace {
void WriteFile(const fs::path& path, const std::string& text) {
  std::ofstream(path, std::ios::binary) << text;
}

struct Fake {
  fs::path dir = fs::temp_directory_path() /
                 ("bindly-install-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(count++));
  fs::path game = dir / "rocket league";
  fs::path package = game / "TAGame" / "CookedPCConsole" / "TAGame.upk";
  fs::path state = dir / "direct-chat.json";
  std::mutex mutex;
  bool running = false, fail = false;
  std::vector<std::wstring> calls;
  static inline int count = 0;

  Fake() {
    fs::create_directories(package.parent_path());
    WriteFile(package, "original");
  }
  ~Fake() { fs::remove_all(dir); }

  void WriteState() {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    assert(GetFileAttributesExW(package.c_str(), GetFileExInfoStandard, &data));
    const uint64_t modified =
        uint64_t{data.ftLastWriteTime.dwHighDateTime} << 32 | data.ftLastWriteTime.dwLowDateTime;
    WriteFile(state, "{\"command\":\"BindlySay0123456789abcdef0123456789abcdef\",\"package\":\"" +
              package.generic_string() + "\",\"size\":" + std::to_string(data.nFileSizeLow) +
              ",\"modified\":\"" + std::to_string(modified) + "\"}");
  }
  direct::InstallEnv Env() {
    direct::InstallEnv env;
    env.pollMs = 2;
    env.retryMs = 0;
    env.settleMs = 0;
    env.runningGame = [this]() -> std::optional<std::wstring> {
      std::lock_guard lock(mutex);
      if (!running) return std::nullopt;
      return (game / "Binaries" / "Win64" / "RocketLeague.exe").wstring();
    };
    env.patcher = [this](const std::wstring& arguments, std::wstring& message) {
      std::lock_guard lock(mutex);
      assert(!running);
      calls.push_back(arguments);
      if (fail) {
        message = L"no luck";
        return false;
      }
      if (arguments == L"remove") {
        fs::remove(state);
      } else {
        assert(arguments == L"install --game \"" + game.wstring() + L"\"");
        WriteFile(package, "patched");
        WriteState();
      }
      return true;
    };
    return env;
  }
  void Set(bool isRunning, bool fails = false) {
    std::lock_guard lock(mutex);
    running = isRunning;
    fail = fails;
  }
  std::vector<std::wstring> Calls() {
    std::lock_guard lock(mutex);
    return calls;
  }
};

template <class F>
void Until(F done) {
  const auto deadline = GetTickCount64() + 5000;
  while (!done()) {
    assert(GetTickCount64() < deadline);
    Sleep(2);
  }
}

void TestConsentAndLifecycle() {
  Fake fake;
  const std::wstring install = L"install --game \"" + fake.game.wstring() + L"\"";
  {
    direct::Installer installer;
    installer.Start(fake.dir.wstring(), nullptr, fake.Env());
    Until([&] { return installer.Snapshot().choice == Choice::Unasked; });
    Sleep(60);
    assert(fake.Calls().empty());  // nothing happens before an answer

    installer.Choose(true);
    Until([&] { return installer.Snapshot().note.find(L"Start Rocket League once") != std::wstring::npos; });
    fake.Set(true);
    Until([&] { return installer.Snapshot().note.find(L"Close Rocket League") != std::wstring::npos; });
    Sleep(40);
    assert(fake.Calls().empty());  // never while the game runs
    fake.Set(false);
    Until([&] { return installer.Snapshot().state == State::Ready; });
    assert(fake.Calls() == std::vector<std::wstring>{install} && installer.Snapshot().note.empty());
    Sleep(60);
    assert(fake.Calls().size() == 1);
  }
  {
    // The answer and game folder survive a restart; a game update is patched again.
    WriteFile(fake.package, "a newer original");
    direct::Installer installer;
    installer.Start(fake.dir.wstring(), nullptr, fake.Env());
    Until([&] { return fake.Calls().size() == 3 && installer.Snapshot().state == State::Ready; });
    assert(fake.Calls()[1] == L"remove" && fake.Calls()[2] == install);

    fake.Set(true);
    installer.Choose(false);
    assert(direct::Load(fake.dir.wstring()).state == State::Off);  // typing again at once
    Until([&] { return installer.Snapshot().note.find(L"restore") != std::wstring::npos; });
    assert(fake.Calls().size() == 3);
    fake.Set(false);
    Until([&] { return installer.Snapshot().state == State::NotInstalled; });
    assert(fake.Calls().size() == 4 && fake.Calls()[3] == L"remove");
  }
  direct::Installer installer;
  installer.Start(fake.dir.wstring(), nullptr, fake.Env());
  Sleep(60);
  assert(installer.Snapshot().choice == Choice::No && fake.Calls().size() == 4);  // no second question
}

void TestFailuresStop() {
  Fake fake;
  WriteFile(fake.dir / "direct-chat-choice.json",
            "{\"directChat\":true,\"game\":\"" + fake.game.generic_string() + "\"}");
  fake.game = fs::path(fake.game.generic_wstring());
  fake.Set(false, true);
  direct::Installer installer;
  installer.Start(fake.dir.wstring(), nullptr, fake.Env());
  Until([&] { return fake.Calls().size() == 3; });
  Sleep(80);
  assert(fake.Calls().size() == 3);
  assert(installer.Snapshot().note.find(L"no luck") != std::wstring::npos);
  fake.Set(false, false);
  WriteFile(fake.package, "an update that fits");
  Until([&] { return installer.Snapshot().state == State::Ready; });
  assert(fake.Calls().size() == 4 && installer.Snapshot().note.empty());
}

void TestExistingAndDamagedState() {
  {
    Fake fake;  // installed by hand before Bindly could ask
    fake.WriteState();
    direct::Installer installer;
    installer.Start(fake.dir.wstring(), nullptr, fake.Env());
    assert(installer.Snapshot().choice != Choice::Unasked);
    Until([&] { return installer.Snapshot().choice == Choice::Yes; });
    assert(fake.Calls().empty());
  }
  {
    Fake fake;
    WriteFile(fake.dir / "direct-chat-choice.json", "{broken");
    direct::Installer installer;
    installer.Start(fake.dir.wstring(), nullptr, fake.Env());
    Sleep(60);
    assert(installer.Snapshot().choice == Choice::No && fake.Calls().empty());
  }
  {
    Fake fake;  // a launcher may still be writing the file
    WriteFile(fake.dir / "direct-chat-choice.json",
              "{\"directChat\":true,\"game\":\"" + fake.game.generic_string() + "\"}");
    auto env = fake.Env();
    env.settleMs = 60000;
    direct::Installer installer;
    installer.Start(fake.dir.wstring(), nullptr, env);
    Until([&] { return installer.Snapshot().note.find(L"just changed") != std::wstring::npos; });
    Sleep(40);
    assert(fake.Calls().empty());
  }
}
}  // namespace

int main() {
  TestConsentAndLifecycle();
  TestFailuresStop();
  TestExistingAndDamagedState();
  std::cout << "direct install OK\n";
}
