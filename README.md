# Chatter 1.1

A native Windows desktop companion that provides a fully customizable external quick-chat system for Rocket League, with full support for **Controllers (Xbox / PlayStation / Switch / PC Gamepads)**, **Keyboards**, and **Mouse buttons**.

---

## What It Is & How It Works

Chatter is **100% external** to Rocket League:
* **No game injection**: Does not inject DLLs into Rocket League.
* **No function hooking**: Does not hook game functions.
* **No memory access**: Does not read or write game memory.
* **No game file modifications**: Game files are left untouched.
* **No BakkesMod requirement**: Works standalone.
* **No anti-cheat bypass**: Rocket League is treated like any standard foreground Windows application.

When a configured quick-chat binding (keyboard hotkey, mouse side button, or controller button/chord) is triggered:
1. **Foreground Verification**: Confirms `RocketLeague.exe` is the currently active foreground application.
2. **Chat Opener**: Sends the configured in-game chat key (default `T` for All Chat, `Y` for Team Chat).
3. **Pacing Delay**: Waits a configurable delay (`chatOpenDelayMs`).
4. **Unicode Typing**: Types the message character-by-character using Windows `SendInput` (`KEYEVENTF_UNICODE` for full emoji and international character support).
5. **Send Delay**: Waits a configurable delay (`sendDelayMs`).
6. **Enter**: Sends the Return key to submit the message.

If window focus changes away from Rocket League at any point during typing, the operation immediately aborts to prevent text leakage into other programs.

---

## Chatter 1.1 Features

* **Dedicated Visual Controller Binding Editor**:
  * Interactive vector controller diagram for Xbox and PlayStation controllers.
  * Visual button lighting on physical controller button presses.
  * Point-and-click chord construction, chord conflict detection, and recommended preset layouts.
  * Controller naming style toggle (Xbox: `A, B, X, Y, LB, RB, View` vs PlayStation: `Cross, Circle, Square, Triangle, L1, R1, Share`).
* **Profile-Switch Bindings**:
  * Configurable hotkeys (default: `Back + RB` / `Back + LB`) to cycle active profiles in-match with instant UI toast and tray feedback.
* **External Radial Quick-Chat Wheel Overlay**:
  * Optional transparent circular overlay centered on Rocket League.
  * Hold activation button, tilt stick or D-pad towards any of the 8 message segments, and release to send.
* **Full Universal Controller Support (via SDL2 GameController & HIDAPI)**:
  * **PlayStation 5 DualSense**, **PlayStation 4 DualShock 4** (with native touchpad button support!).
  * **Xbox Series X/S**, **Xbox One**, **Xbox 360**, and Elite controllers.
  * **Nintendo Switch Pro**, 8BitDo, and generic DirectInput / HID PC gamepads.
  * Single buttons and **button chords** (e.g. `Back + D-Pad Up`, `LB + A`, `LT + RT + Y`).
  * Thread-safe background polling marshalled cleanly to the UI message loop.
* **Timing Presets & Test Bench**:
  * Presets for Fast, Balanced (recommended), and Compatibility pacing, with advanced millisecond controls (0 ms allowed).
  * Isolated internal test bench sandbox for rehearsing messages, Unicode emojis, and timing without launching the game.
* **Diagnostics & Backup**:
  * One-click "Copy Diagnostics Report" to clipboard.
  * Full configuration export and import with `.bak` safety backups.
  * Automatic and manual update checking via GitHub Releases.
* **Live Dashboard**:
  * Real-time metrics for Rocket League focus, controller connectivity, active binds, and session stats.
  * Live typing progression (Opening chat, Typing X/Y, Pre-send wait, Sending, Cooldown).
  * Privacy-focused recent activity history (no message contents logged).
* **Crash-Safe Configuration**:
  * Saved in human-readable JSON at `%APPDATA%\Chatter\config.json`.
  * Automatic migration from older `ChatPad` folders if present.
  * Atomic file writes (`.tmp` flush + `.bak` rotation) ensure zero corruption on sudden power loss.
* **Native GUI**:
  * Rendered with Direct3D 11, Direct2D, and DirectWrite.
  * Window position & dimension memory with multi-monitor safety.
  * 0.00% CPU when minimized or idle in tray.
---

## Building from Source

### Prerequisites
* Windows 10 (1809+) or Windows 11
* Either:
  * **MinGW-w64 GCC 13+** (with C++20 support and Direct2D/DirectWrite headers)
  * **Visual Studio 2022** (MSVC v143+ with C++20)

### Option 1: MinGW-w64 (Command Line)
Simply run the included build script:
```bat
build-mingw.bat
```
The resulting executable will be placed in `build\Chatter.exe`.

### Option 2: MSVC / Visual Studio
Run the MSVC build script:
```bat
build-msvc.bat
```
Or open the project folder in Visual Studio or VS Code with CMake.

---

## License
MIT License.
