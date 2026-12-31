// Bindly - Flipkit mechanics trainer: reads the game's Launch.log incrementally and decides
// whether the current RocketLeague.exe session is in local Free Play. Private builds only.
//
// Only process lifetime metadata and the log file are consulted, never game memory.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "mechanics/FreePlayLog.h"

namespace chatter::mechanics {

class FreePlayGuard {
 public:
  // Reads any new log bytes. True only when the log proves local Free Play for `pid`.
  bool Check(DWORD pid);
  const wchar_t* status() const { return message_; }

 private:
  bool Deny(const wchar_t* reason) {
    message_ = reason;
    return false;
  }

  std::wstring path_;
  DWORD process_ = 0;
  std::uint64_t epoch_ = 0, written_ = 0, fileId_ = 0, created_ = 0;
  DWORD volume_ = 0;
  LONGLONG offset_ = 0;
  freeplay::Parser parser_;
  const wchar_t* message_ = L"Waiting for Free Play";
};

}  // namespace chatter::mechanics
