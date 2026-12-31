#include "mechanics/FreePlayGuard.h"

#include <shlobj.h>

namespace chatter::mechanics {
namespace {

struct Handle {
  HANDLE h;
  ~Handle() {
    if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
  }
};

std::uint64_t Value(FILETIME t) { return (std::uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

std::uint64_t Value(const freeplay::Stamp& t) {
  SYSTEMTIME local{}, utc{};
  local.wDay = WORD(t.day);
  local.wMonth = WORD(t.month);
  local.wYear = WORD(t.year);
  local.wHour = WORD(t.hour);
  local.wMinute = WORD(t.minute);
  local.wSecond = WORD(t.second);
  FILETIME out{};
  return TzSpecificLocalTimeToSystemTime(nullptr, &local, &utc) && SystemTimeToFileTime(&utc, &out) ? Value(out)
                                                                                                    : 0;
}

}  // namespace

bool FreePlayGuard::Check(DWORD pid) {
  if (!pid) return Deny(L"Waiting for Rocket League");
  if (path_.empty()) {
    wchar_t folder[MAX_PATH]{};
    if (SHGetFolderPathW(nullptr, CSIDL_PERSONAL | CSIDL_FLAG_DONT_VERIFY, nullptr, SHGFP_TYPE_CURRENT, folder) !=
            S_OK ||
        !folder[0])
      return Deny(L"Cannot locate Documents");
    path_ = std::wstring(folder) + L"\\My Games\\Rocket League\\TAGame\\Logs\\Launch.log";
  }
  Handle app{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)};
  FILETIME start{}, exit{}, kernel{}, user{}, now{};
  DWORD code = 0;
  if (!app.h || !GetProcessTimes(app.h, &start, &exit, &kernel, &user) || !GetExitCodeProcess(app.h, &code) ||
      code != STILL_ACTIVE)
    return Deny(L"Cannot verify the game session");
  Handle file{CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
  BY_HANDLE_FILE_INFORMATION info{};
  if (file.h == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file.h, &info))
    return Deny(L"Cannot read Launch.log in Documents");
  GetSystemTimeAsFileTime(&now);
  const auto id = (std::uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
  if (info.nFileSizeHigh || !info.nFileSizeLow) return Deny(L"Waiting for a readable Launch.log");
  const LONGLONG size = info.nFileSizeLow;
  if (process_ != pid || epoch_ != Value(start) || created_ != Value(info.ftCreationTime) ||
      volume_ != info.dwVolumeSerialNumber || fileId_ != id || size < offset_ ||
      (size == offset_ && written_ != Value(info.ftLastWriteTime))) {
    process_ = pid;
    epoch_ = Value(start);
    volume_ = info.dwVolumeSerialNumber;
    fileId_ = id;
    created_ = Value(info.ftCreationTime);
    parser_ = {};
    offset_ = 0;
  }
  written_ = Value(info.ftLastWriteTime);
  if (size > offset_) {
    LARGE_INTEGER cursor{};
    cursor.QuadPart = offset_;
    if (!SetFilePointerEx(file.h, cursor, nullptr, FILE_BEGIN)) return Deny(L"Cannot seek in Launch.log");
    // Cap work per poll. No playback until the entire log is consumed.
    char chunk[16384];
    for (int block = 0; offset_ < size && block < 16; ++block) {
      const DWORD todo = size - offset_ > LONGLONG(sizeof(chunk)) ? DWORD(sizeof(chunk)) : DWORD(size - offset_);
      DWORD read = 0;
      if (!ReadFile(file.h, chunk, todo, &read, nullptr) || read != todo) return Deny(L"Cannot read Launch.log");
      parser_.Append({chunk, read});
      offset_ += read;
    }
  }
  LARGE_INTEGER end{};
  if (!GetFileSizeEx(file.h, &end) || end.QuadPart != offset_) return Deny(L"Reading the current session");
  if (parser_.invalid()) return Deny(L"Unrecognized Launch.log format");
  if (!freeplay::CurrentSession(Value(start), Value(parser_.opened()), written_, Value(now)))
    return Deny(L"Launch.log does not match this session");
  if (!parser_.FreePlay()) return Deny(L"Enter Free Play on a standard map");
  if (!parser_.Fresh((Value(now) - epoch_) / 10000000)) return Deny(L"Log is stale. Re-enter Free Play");
  message_ = L"Local Free Play detected";
  return true;
}

}  // namespace chatter::mechanics
