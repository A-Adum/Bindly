// Direct chat: install state, exact command bytes, and the socket exchange with a fake game.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cassert>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <string>

#include "chat/DirectChat.h"

using namespace chatter;
namespace fs = std::filesystem;

namespace {
const std::string kCommand = "BindlySay0123456789abcdef0123456789abcdef";

void WriteFile(const fs::path& path, const std::string& text) {
  std::ofstream(path, std::ios::binary) << text;
}

void WriteState(const fs::path& dir, const fs::path& package, const std::string& command = kCommand) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  assert(GetFileAttributesExW(package.c_str(), GetFileExInfoStandard, &data));
  const uint64_t modified =
      uint64_t{data.ftLastWriteTime.dwHighDateTime} << 32 | data.ftLastWriteTime.dwLowDateTime;
  WriteFile(dir / "direct-chat.json", "{\"command\":\"" + command + "\",\"package\":\"" + package.generic_string() +
            "\",\"size\":" + std::to_string(data.nFileSizeLow) + ",\"modified\":\"" + std::to_string(modified) + "\"}");
}

void TestInstallState() {
  const auto dir = fs::temp_directory_path() / ("bindly-direct-test-" + std::to_string(GetCurrentProcessId()));
  const auto package = dir / "TAGame" / "CookedPCConsole" / "TAGame.upk";
  fs::create_directories(package.parent_path());
  fs::create_directories(dir / "TAGame" / "Config");
  WriteFile(package, "patched");
  assert(direct::Load(dir.wstring()).state == direct::State::NotInstalled);
  WriteState(dir, package);
  auto install = direct::Load(dir.wstring());
  assert(install.state == direct::State::Ready && install.command == kCommand && install.port == 49124);
  WriteFile(dir / "TAGame" / "Config" / "TAStatsAPI.ini",
            "[TAGame.MatchStatsExporter_TA]\r\n; web\r\nPort=49123\r\nWebPort=5555\r\n");
  assert(direct::Load(dir.wstring()).port == 5555);

  assert(direct::SetEnabled(dir.wstring(), false));
  install = direct::Load(dir.wstring());
  assert(install.state == direct::State::Off && direct::Command(install, ChatChannel::All, L"hi").empty());
  assert(direct::SetEnabled(dir.wstring(), true));
  assert(direct::Load(dir.wstring()).state == direct::State::Ready);

  WriteFile(package, "a game update");
  install = direct::Load(dir.wstring());
  assert(install.state == direct::State::Outdated && direct::Command(install, ChatChannel::All, L"hi").empty());
  WriteState(dir, package, "BindlySay\\\"},");
  assert(direct::Load(dir.wstring()).state == direct::State::NotInstalled);
  WriteFile(dir / "direct-chat.json", "{broken");
  assert(direct::Load(dir.wstring()).state == direct::State::NotInstalled);
  fs::remove_all(dir);
}

void TestCommand() {
  const direct::Install install{direct::State::Ready, kCommand, L"x", 1};
  assert(direct::Command(install, ChatChannel::Team, L"Nice \"shot\"\\") ==
         "{\"Command\":\"" + kCommand + "Team\",\"Data\":{\"Text\":\"Nice \\\"shot\\\"\\\\\"}}");
  assert(direct::Command(install, ChatChannel::All, L"x").starts_with("{\"Command\":\"" + kCommand + "All\",\"Data\":"));
  assert(direct::Command(install, ChatChannel::Party, L"x").starts_with("{\"Command\":\"" + kCommand + "Party\",\"Data\":"));
  assert(!direct::Command(install, ChatChannel::All, std::wstring(120, L'a')).empty());
  assert(direct::Command(install, ChatChannel::All, std::wstring(121, L'a')).empty());
  assert(direct::Command(install, ChatChannel::All, L"").empty());
  assert(direct::Command(install, ChatChannel::All, L"two\nlines").empty());
}

struct Server {
  SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  int port = 0;
  Server() {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int size = sizeof(address);
    assert(bind(listener, reinterpret_cast<sockaddr*>(&address), size) == 0 && listen(listener, 1) == 0);
    getsockname(listener, reinterpret_cast<sockaddr*>(&address), &size);
    port = ntohs(address.sin_port);
  }
  ~Server() { closesocket(listener); }

  // Answers the handshake, floods match state like the game, and returns the unmasked command.
  std::string Accept(const std::string& reply) {
    const SOCKET s = accept(listener, nullptr, nullptr);
    std::string in;
    const auto more = [&] {
      char buffer[4096];
      const int n = recv(s, buffer, sizeof(buffer), 0);
      if (n > 0) in.append(buffer, static_cast<size_t>(n));
      return n > 0;
    };
    while (in.find("\r\n\r\n") == std::string::npos && more()) {}
    assert(in.find("Upgrade: websocket\r\n") != std::string::npos);
    in.erase(0, in.find("\r\n\r\n") + 4);
    send(s, reply.data(), static_cast<int>(reply.size()), 0);
    const std::string state = std::string("\x81\x7e\x40\x00", 4) + std::string(0x4000, 'x');
    if (reply.starts_with("HTTP/1.1 101")) send(s, state.data(), static_cast<int>(state.size()), 0);
    Sleep(60);  // the game only reads commands once per frame
    while (more()) {}
    closesocket(s);
    if (in.size() < 6) return {};
    assert(static_cast<unsigned char>(in[0]) == 0x81 && (in[1] & 0x80));
    size_t length = in[1] & 0x7F, at = 2;
    if (length == 126) {
      length = static_cast<size_t>(static_cast<unsigned char>(in[2])) << 8 | static_cast<unsigned char>(in[3]);
      at = 4;
    }
    assert(in.size() == at + 4 + length);
    std::string out;
    for (size_t i = 0; i < length; ++i) out += static_cast<char>(in[at + 4 + i] ^ in[at + i % 4]);
    return out;
  }
};

void TestSend() {
  const std::string accepted = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n\r\n";
  for (const std::string& command : {std::string("short"), std::string(125, 'a'), std::string(126, 'b'), std::string(700, 'c')}) {
    Server server;
    auto received = std::async(std::launch::async, [&] { return server.Accept(accepted); });
    assert(direct::Send(server.port, command) == direct::SendResult::Sent);
    assert(received.get() == command);
  }
  {
    Server server;
    auto received = std::async(std::launch::async, [&] { return server.Accept("HTTP/1.1 404 Not Found\r\n\r\n"); });
    assert(direct::Send(server.port, "x") == direct::SendResult::Unavailable);
    assert(received.get().empty());
  }
  int closed = 0;
  { Server server; closed = server.port; }
  auto start = GetTickCount64();
  assert(direct::Send(closed, "x") == direct::SendResult::Unavailable && GetTickCount64() - start < 1000);
  {
    Server silent;  // accepts the connection but never answers
    start = GetTickCount64();
    assert(direct::Send(silent.port, "x") == direct::SendResult::Unavailable && GetTickCount64() - start < 1500);
  }
  assert(direct::Send(0, "x") == direct::SendResult::Unavailable);
}
}  // namespace

int main() {
  WSADATA wsa{};
  assert(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
  TestInstallState();
  TestCommand();
  TestSend();
  WSACleanup();
  std::cout << "direct chat OK\n";
}
