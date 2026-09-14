#include <windows.h>
#include <objbase.h>
#include <exception>

#include "app/App.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int) {
  // The manifest requests PerMonitorV2; runtime fallback supports unpackaged hosts.
  using SetDpiFn = BOOL(WINAPI*)(void*);
  if (auto pSetDpi = reinterpret_cast<SetDpiFn>(
          reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")))) {
    pSetDpi(reinterpret_cast<void*>(-4)); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
  }
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  if (FAILED(com)) {
    MessageBoxW(nullptr, L"Windows COM initialization failed.", L"Chatter", MB_ICONERROR);
    return 1;
  }
  int result = 1;
  try {
    chatter::App app;
    result = app.Run(instance, commandLine ? commandLine : L"");
  } catch (const std::exception&) {
    MessageBoxW(nullptr, L"Chatter encountered an unexpected error and must close. Your last saved configuration is preserved.",
                L"Chatter", MB_ICONERROR);
  } catch (...) {
    MessageBoxW(nullptr, L"Chatter encountered an unexpected error and must close.", L"Chatter", MB_ICONERROR);
  }
  CoUninitialize();
  return result;
}
