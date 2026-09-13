// Chatter - private window messages used to marshal work onto the UI thread.
#pragma once

#include <windows.h>

namespace chatter {

// Posted by background threads to the main window.
constexpr UINT WM_CHATTER_EVENT = WM_APP + 0x100;  // wParam = ChatterEvent, lParam = slot id
constexpr UINT WM_CHATTER_TRAY = WM_APP + 0x101;   // tray icon notifications
constexpr UINT WM_CHATTER_TASKBAR_CREATED = WM_APP + 0x102;

enum class ChatterEvent : WPARAM {
  StateChanged = 1,   // typing started/finished/cooldown changed -> repaint
  MessageSent = 2,    // completed successfully (lParam = slot id)
  MessageAborted = 3,
  MessageFailed = 4,
  TestOutput = 5,     // test-mode buffer grew
  LogAppended = 6,
};

}  // namespace chatter
