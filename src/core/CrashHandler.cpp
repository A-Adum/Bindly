#include "core/CrashHandler.h"

#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <exception>

#include "core/Logger.h"
#include "core/PathUtil.h"

namespace chatter {
namespace {

using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                          PMINIDUMP_EXCEPTION_INFORMATION,
                                          PMINIDUMP_USER_STREAM_INFORMATION,
                                          PMINIDUMP_CALLBACK_INFORMATION);

// Resolved at install time: loading a DLL from inside an exception filter can deadlock on
// the loader lock that the faulting thread may already hold.
MiniDumpWriteDumpFn  miniDumpWriteDump = nullptr;
LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
std::wstring         lastDumpPath;
bool                 installed = false;

std::wstring DumpPath() {
  SYSTEMTIME st{};
  GetSystemTime(&st);
  wchar_t name[96];
  swprintf_s(name, L"\\crash-%04d%02d%02d-%02d%02d%02d-%lu.dmp", st.wYear, st.wMonth,
             st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
  return AppDataDir() + name;
}

// Names the module the fault came from, which is the single most useful fact when the
// dump cannot be opened on the user's machine.
std::wstring FaultingModule(void* address) {
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCWSTR>(address), &module) ||
      !module) {
    return L"unknown";
  }
  wchar_t path[MAX_PATH]{};
  if (!GetModuleFileNameW(module, path, MAX_PATH)) return L"unknown";
  const wchar_t* leaf = wcsrchr(path, L'\\');
  return leaf ? leaf + 1 : path;
}

bool WriteDump(EXCEPTION_POINTERS* info, const std::wstring& path) {
  if (!miniDumpWriteDump) return false;
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;

  MINIDUMP_EXCEPTION_INFORMATION mei{};
  mei.ThreadId = GetCurrentThreadId();
  mei.ExceptionPointers = info;
  mei.ClientPointers = FALSE;

  const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo |
                                               MiniDumpWithUnloadedModules |
                                               MiniDumpWithIndirectlyReferencedMemory);
  const BOOL ok = miniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type,
                                    info ? &mei : nullptr, nullptr, nullptr);
  CloseHandle(file);
  if (!ok) DeleteFileW(path.c_str());
  return ok == TRUE;
}

LONG WINAPI Filter(EXCEPTION_POINTERS* info) {
  // The dump comes first: the logger takes a mutex, and a crash inside a logging call
  // would otherwise deadlock before any evidence exists.
  const std::wstring path = DumpPath();
  const bool dumped = WriteDump(info, path);
  if (dumped) lastDumpPath = path;

  const DWORD code = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0;
  void* address = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionAddress
                                                : nullptr;
  LogError(L"app", L"FATAL: exception 0x%08lX at %p in %ls; dump %ls", code, address,
           FaultingModule(address).c_str(), dumped ? path.c_str() : L"unavailable");
  Logger::Get().Shutdown();  // flush; the process is going down either way

  if (previousFilter) previousFilter(info);
  return EXCEPTION_EXECUTE_HANDLER;
}

void OnTerminate() {
  LogError(L"app", L"FATAL: std::terminate called (unhandled C++ exception)");
  Logger::Get().Shutdown();
  // Turn it into a fault so the filter above captures a dump with a real stack.
  RaiseException(0xE0000001, EXCEPTION_NONCONTINUABLE, 0, nullptr);
}

}  // namespace

void InstallCrashHandler() {
  if (installed) return;
  installed = true;

  if (HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll")) {
    miniDumpWriteDump =
        reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(dbghelp, "MiniDumpWriteDump"));
  }
  previousFilter = SetUnhandledExceptionFilter(Filter);
  std::set_terminate(OnTerminate);
}

std::wstring LastCrashDumpPath() { return lastDumpPath; }

}  // namespace chatter
