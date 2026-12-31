// Private builds only (BINDLY_FLIPKIT).
#include "chat/DirectChat.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <filesystem>
#include <random>

#include "core/Json.h"
#include "core/PathUtil.h"
#include "core/StringUtil.h"

namespace chatter::direct {
namespace {
constexpr size_t kMaxChars = 120;  // the chat box's own limit
constexpr DWORD kTimeoutMs = 500;
constexpr DWORD kDrainMs = 150;

std::wstring ConfigFile(const std::wstring& dir) {
  return (std::filesystem::path(dir) / L"direct-chat.json").wstring();
}

struct Winsock {
  WSADATA data{};
  bool ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
  ~Winsock() { if (ok) WSACleanup(); }
};
struct Socket {
  SOCKET handle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  ~Socket() { if (handle != INVALID_SOCKET) closesocket(handle); }
};

// Bytes accepted before the first failure.
size_t SendAll(SOCKET s, std::string_view bytes) {
  size_t sent = 0;
  while (sent < bytes.size()) {
    const int n = send(s, bytes.data() + sent, static_cast<int>(bytes.size() - sent), 0);
    if (n <= 0) break;
    sent += static_cast<size_t>(n);
  }
  return sent;
}

// Loopback answers at once or not at all, so don't use the system's 2 s connect retry.
bool Connect(SOCKET s, int port) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(static_cast<u_short>(port));
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  u_long nonblocking = 1;
  if (ioctlsocket(s, FIONBIO, &nonblocking) != 0) return false;
  if (connect(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
    if (WSAGetLastError() != WSAEWOULDBLOCK) return false;
    fd_set writable, failed;
    FD_ZERO(&writable); FD_SET(s, &writable);
    FD_ZERO(&failed); FD_SET(s, &failed);
    timeval wait{0, static_cast<long>(kTimeoutMs) * 1000};
    if (select(0, nullptr, &writable, &failed, &wait) != 1 || !FD_ISSET(s, &writable)) return false;
  }
  nonblocking = 0;
  return ioctlsocket(s, FIONBIO, &nonblocking) == 0;
}

bool Handshake(SOCKET s, int port) {
  // The key only has to be 16 bytes of base64; the server is the local game.
  const std::string request =
      "GET / HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
      "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
      "Sec-WebSocket-Key: QmluZGx5RGlyZWN0Q2hhdA==\r\nSec-WebSocket-Version: 13\r\n\r\n";
  if (SendAll(s, request) != request.size()) return false;
  std::string reply;
  const uint64_t deadline = GetTickCount64() + kTimeoutMs;
  while (reply.find("\r\n\r\n") == std::string::npos) {
    std::array<char, 1024> buffer{};
    if (reply.size() > 8192 || GetTickCount64() > deadline) return false;
    const int n = recv(s, buffer.data(), static_cast<int>(buffer.size()), 0);
    if (n <= 0) return false;
    reply.append(buffer.data(), static_cast<size_t>(n));
  }
  return reply.starts_with("HTTP/1.1 101");
}

std::string TextFrame(std::string_view text) {
  std::string frame{static_cast<char>(0x81)};
  if (text.size() < 126) {
    frame += static_cast<char>(0x80 | text.size());
  } else {
    frame += static_cast<char>(0x80 | 126);
    frame += static_cast<char>(text.size() >> 8);
    frame += static_cast<char>(text.size() & 0xFF);
  }
  std::random_device random;
  const uint32_t value = random();
  const char mask[4] = {static_cast<char>(value), static_cast<char>(value >> 8),
                        static_cast<char>(value >> 16), static_cast<char>(value >> 24)};
  frame.append(mask, 4);
  for (size_t i = 0; i < text.size(); ++i) frame += static_cast<char>(text[i] ^ mask[i % 4]);
  return frame;
}
}  // namespace

Install Load(const std::wstring& dir) {
  Install out;
  std::string text;
  const auto file = ConfigFile(dir);
  if (!FileExists(file) || !ReadTextFile(file, text)) return out;
  const auto root = json::parse(text);
  const auto command = root[L"command"].asString();
  out.package = root[L"package"].asString();
  const bool valid = command.size() == 41 && command.starts_with(L"BindlySay") &&
      std::all_of(command.begin() + 9, command.end(), [](wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f');
      });
  if (!valid || out.package.empty()) return out;
  out.command = WideToUtf8(command);
  const auto ini = std::filesystem::path(out.package).parent_path().parent_path() / L"Config" / L"TAStatsAPI.ini";
  out.port = static_cast<int>(
      GetPrivateProfileIntW(L"TAGame.MatchStatsExporter_TA", L"WebPort", 49124, ini.c_str()));
  WIN32_FILE_ATTRIBUTE_DATA live{};
  const bool found = GetFileAttributesExW(out.package.c_str(), GetFileExInfoStandard, &live) != 0;
  const uint64_t size = uint64_t{live.nFileSizeHigh} << 32 | live.nFileSizeLow;
  const uint64_t modified = uint64_t{live.ftLastWriteTime.dwHighDateTime} << 32 | live.ftLastWriteTime.dwLowDateTime;
  if (!found || static_cast<double>(size) != root[L"size"].asDouble() ||
      std::to_wstring(modified) != root[L"modified"].asString())
    out.state = State::Outdated;
  else
    out.state = root[L"enabled"].asBool(true) ? State::Ready : State::Off;
  return out;
}

bool SetEnabled(const std::wstring& dir, bool enabled) {
  std::string text;
  const auto file = ConfigFile(dir);
  if (!ReadTextFile(file, text)) return false;
  auto root = json::parse(text);
  if (!root.isObject()) return false;
  root.set(L"enabled", json::Value(enabled));
  return WriteTextFileAtomic(file, json::serialize(root), nullptr);
}

std::string Command(const Install& install, ChatChannel channel, std::wstring_view text) {
  if (install.state != State::Ready || text.empty() || CodePointCount(text) > kMaxChars ||
      std::any_of(text.begin(), text.end(), [](wchar_t c) { return c < 0x20 || c == 0x7F; }))
    return {};
  const char* name = channel == ChatChannel::Team ? "Team" : channel == ChatChannel::Party ? "Party" : "All";
  // The game compares this prefix byte for byte: no spaces, this member order.
  return "{\"Command\":\"" + install.command + name + "\",\"Data\":{\"Text\":" +
         json::serialize(json::Value(text), false) + "}}";
}

SendResult Send(int port, std::string_view command) {
  if (command.empty() || command.size() > 0xFFFF || port <= 0 || port > 65535) return SendResult::Unavailable;
  const Winsock winsock;
  if (!winsock.ok) return SendResult::Unavailable;
  const Socket s;
  if (s.handle == INVALID_SOCKET || !Connect(s.handle, port)) return SendResult::Unavailable;
  DWORD timeout = kTimeoutMs;
  setsockopt(s.handle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
  setsockopt(s.handle, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
  if (!Handshake(s.handle, port)) return SendResult::Unavailable;
  const auto frame = TextFrame(command);
  const size_t sent = SendAll(s.handle, frame);
  if (sent != frame.size()) return sent ? SendResult::Interrupted : SendResult::Unavailable;
  // The game streams match state to every client. Closing with that unread resets the connection,
  // which can discard the command before the game's next frame reads it.
  timeout = kDrainMs;
  setsockopt(s.handle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
  const uint64_t until = GetTickCount64() + kDrainMs;
  std::array<char, 16384> buffer;
  while (GetTickCount64() < until && recv(s.handle, buffer.data(), static_cast<int>(buffer.size()), 0) > 0) {}
  shutdown(s.handle, SD_SEND);
  return SendResult::Sent;
}

}  // namespace chatter::direct
