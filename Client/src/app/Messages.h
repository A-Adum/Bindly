// Chatter - private window messages used to marshal work onto the UI thread.
#pragma once

#include <windows.h>

namespace chatter {

// Posted by background threads to the main window.
constexpr UINT WM_CHATTER_EVENT = WM_APP + 0x100;  // wParam = ChatterEvent, lParam = slot id
constexpr UINT WM_CHATTER_ACTIVATE = WM_APP + 0x110;  // another launch requests the main window
constexpr UINT WM_CHATTER_TRAY = WM_APP + 0x101;   // tray icon notifications
constexpr UINT WM_CHATTER_TASKBAR_CREATED = WM_APP + 0x102;
constexpr UINT WM_CHATTER_GAMEPAD_TRIGGER = WM_APP + 0x103;  // wParam = HotkeyKind
constexpr UINT WM_CHATTER_GAMEPAD_CAPTURE = WM_APP + 0x104;  // wParam = ok, lParam = chord
constexpr UINT WM_CHATTER_RADIAL_ACTION  = WM_APP + 0x105;
constexpr UINT WM_CHATTER_MAPPING = WM_APP + 0x106;  // wParam = held buttons, lParam = foreground at press

enum class ChatterEvent : WPARAM {
  StateChanged = 1,   // typing started/finished/cooldown changed -> repaint
  MessageSent = 2,    // completed successfully (lParam = slot id)
  MessageAborted = 3,
  MessageFailed = 4,
  TestOutput = 5,     // test-mode buffer grew
  LogAppended = 6,
  AuthChanged = 7,     // account request/session state changed -> repaint
  OpponentContextChanged = 8, // Stats API roster / rank context changed -> repaint
  ModifierTimeout = 9,   // a modifier remained down through the input grace period
  MatchEnded = 10,       // Stats API reported the end of the live match -> auto-queue
};

}  // namespace chatter
