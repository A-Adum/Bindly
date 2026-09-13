# ChatPad

A native Windows desktop companion that provides a fully customizable external quick-chat system for Rocket League, with full support for **Controllers (Xbox / XInput)**, **Keyboards**, and **Mouse buttons**.

---

## What It Is & How It Works

ChatPad is **100% external** to Rocket League:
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

## Features

* **Full Controller Support**:
  * Xbox Series X/S, Xbox One, Xbox 360, and all XInput-compatible gamepads.
  * Supports single buttons (`Back`, `L3`, `R3`, `LB`, `RB`, etc.) and **button chords** (e.g. `Back + D-Pad Up`, `LB + A`, `LT + RT + Y`).
  * Dedicated low-overhead background polling thread (100 Hz when active, 1 Hz when idle).
* **Global Keyboard & Mouse Binds**:
  * Global hotkeys via `RegisterHotKey` with `MOD_NOREPEAT`.
  * Extra mouse buttons (Mouse 4 / Mouse 5 side buttons, Middle click).
* **Interactive Bind Capture ("Set Bind")**:
  * Click "Set Bind" and press any keyboard key, mouse button, or controller chord to assign it instantly.
* **Anti-Spam & Timing**:
  * Configurable global cooldown and per-message cooldown.
  * Configurable typing speed and optional random jitter.
  * Emergency cancel hotkey (default `Ctrl+Shift+X` or any custom bind).
* **Profiles**:
  * Six built-in profiles: `Default`, `Ranked`, `Casual`, `Tournament`, `Funny`, `Team`.
  * Create, duplicate, rename, delete, import, and export profiles.
* **Test Mode**:
  * Built-in sandbox allowing players to test and preview quick-chat bindings safely in an internal text buffer without launching Rocket League.
* **Crash-Safe Configuration**:
  * Saved in human-readable JSON at `%APPDATA%\Chatter\config.json`.
  * Atomic file writes (`.tmp` flush + `.bak` rotation) ensure no corruption on sudden shutdown.
* **Native GUI**:
  * Rendered with Direct3D 11, Direct2D, and DirectWrite.
  * Dark gaming aesthetic with event-driven redraws (0.00% CPU when minimized or idle in tray).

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
