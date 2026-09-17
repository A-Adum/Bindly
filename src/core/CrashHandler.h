// Chatter - last-resort crash reporting.
//
// A process that vanishes leaves nothing to debug: Windows Error Reporting is frequently
// disabled, so an intermittent crash produced no dump, no event-log record and no log
// line. This installs a filter that records the faulting exception and writes a minidump
// beside the log, so the next occurrence is diagnosable instead of anecdotal.
#pragma once

#include <string>

namespace chatter {

// Idempotent. Installs the unhandled-exception filter and a std::terminate handler.
void InstallCrashHandler();

// %APPDATA%\Chatter\crash-<UTC timestamp>-<pid>.dmp of the most recent crash, or empty.
std::wstring LastCrashDumpPath();

}  // namespace chatter
