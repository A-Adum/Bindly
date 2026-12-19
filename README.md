# Chatter 1.1

A native Windows desktop companion that provides a fully customizable external quick-chat system for Rocket League, with full support for **Controllers (Xbox / PlayStation / Switch / PC Gamepads)**, **Keyboards**, and **Mouse buttons**.

## Download

Grab **`Chatter.exe`** from the [latest release](https://github.com/A-Adum/ChatPad/releases/latest) and run it. It is a single self-contained executable: no installer, no DLLs, nothing to build.

---

## What It Is & How It Works

Chatter is **100% external** to Rocket League:
* **No game injection**: Does not inject DLLs into Rocket League.
* **No function hooking**: Does not hook game functions.
* **No memory access**: Does not read or write game memory.
* **No game file modifications**: Game files are left untouched.
* **No BakkesMod requirement**: Works standalone.
* **No anti-cheat bypass**: Rocket League is treated like any standard foreground Windows application.

Quick chats are sent from the radial wheel: hold the radial activation chord, tilt the stick or D-pad to a
segment, and release. Only the control actions (radial activation, next/previous profile, emergency cancel)
and the in-game chat channel keys are individually bindable, so a profile can hold far more messages than a
keyboard could ever bind. When a message is selected:
1. **Foreground Verification**: Confirms `RocketLeague.exe` is the currently active foreground application.
2. **Chat Opener**: Sends the configured in-game chat key (default `T` for All Chat, `Y` for Team Chat).
3. **Pacing Delay**: Waits a configurable delay (`chatOpenDelayMs`).
4. **Unicode Typing**: Types the message character-by-character using Windows `SendInput` (`KEYEVENTF_UNICODE` for full emoji and international character support).
5. **Send Delay**: Waits a configurable delay (`sendDelayMs`).
6. **Enter**: Sends the Return key to submit the message.

If window focus changes away from Rocket League at any point during typing, the operation immediately aborts to prevent text leakage into other programs.

---

## Chatter 1.1 Features

* **Named Radial Wheels**:
  * Wheels are real pages, not an implicit `index / 8`: name them (`Compliments`, `Callouts`, `Salt`), reorder whole pages, and see the active wheel's name in the overlay.
  * 8 sectors per wheel, unlimited wheels. Add as many messages as you like without ever running out of free keys or conflicting with driving controls.
* **Message Variants**:
  * A slot holds several interchangeable phrasings; one is picked per send and never repeats the previous line.
  * Saying the exact same thing every time is what makes an external chat tool obvious — this avoids it without any extra input.
* **Button mapping** (Input & testing): Press a controller button or choose it from the list, then select a keyboard key or mouse button. Use **Record key** for keys not shown. Turn on **Enable button mappings** to use them across profiles. **Clear** removes the selected assignment.
  * Each button has an **Action**: **Hold** (key down while held), **Tap** (one key press of a set length, 1–1000 ms, per button press), **Toggle** (press to hold the key, press again to release) or **Turbo** (repeated presses of a set length at a set interval while held). Timed presses use a high-resolution timer, so a 1 ms tap stays 1 ms. A game that samples key state once per frame can miss a very short tap; raise the press length if one does not register.
  * Mappings only work with Rocket League focused and pause in Test mode, during chat sends and while the wheel is open; a toggled key is released when focus leaves the game. Chatter controls take priority. Release and press again after a pause.
  * The original controller action still reaches the game. Unbind it in Rocket League if both actions fire. The mapping switch is independent of Quick chat.
* **Dedicated Visual Controller Binding Editor** (for the four control binds):
  * Interactive vector controller diagram for Xbox and PlayStation controllers.
  * Visual button lighting on physical controller button presses.
  * Point-and-click chord construction, chord conflict detection, and recommended preset layouts.
  * Controller naming style toggle (Xbox: `A, B, X, Y, LB, RB, View` vs PlayStation: `Cross, Circle, Square, Triangle, L1, R1, Share`).
* **Deterministic Chord Resolution**:
  * A short (≈50 ms) window resolves overlapping chords, so `Back` never fires when you meant `Back + RB`.
  * Per-controller state keyed by SDL instance ID, analog trigger hysteresis, and radial ownership locked to the controller that opened the wheel.
* **Profile-Switch Bindings**:
  * Configurable binds (default: `Back + RB` / `Back + LB`) to cycle active profiles in-match with instant UI toast and tray feedback.
* **External Radial Quick-Chat Wheel Overlay**:
  * The wheel editor and overlay share an eight-segment layout. The center shows your selected message before you release, and unavailable slots show why they cannot send.
  * Choose **Preview wheel** to check size and placement without sending a chat.
  * Hold activation button (default: touchpad), tilt the stick (default: left stick) or D-pad towards any of the wheel's 8 sectors, and release to send. Bumpers flip between named wheels. Xbox controllers have no touchpad: bind another button under Settings.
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
  * Real-time metrics for Rocket League focus, controller connectivity, control binds, and session stats.
  * Live typing progression (Opening chat, Typing X/Y, Pre-send wait, Sending, Cooldown).
  * Privacy-focused recent activity history (no message contents logged).
* **Crash-Safe Configuration**:
  * Saved in human-readable JSON at `%APPDATA%\Chatter\config.json`.
  * Automatic migration from older `ChatPad` folders if present.
  * Atomic file writes (`.tmp` flush + `.bak` rotation) ensure zero corruption on sudden power loss.
* **Native GUI**:
  * Switch profiles and turn quick chat on or off in the footer from any page.
  * In **Settings**, use **Find a setting** to filter by section, title or description. Choose an accent under **Appearance**.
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
* The SDL2 2.30.12 static library, which is not committed: copy `x86_64-w64-mingw32/lib/libSDL2.a` from [`SDL2-devel-2.30.12-mingw.tar.gz`](https://github.com/libsdl-org/SDL/releases/tag/release-2.30.12) into `third_party\sdl2\lib\`.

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

### Releasing
Every push to `main` is built and tested by `.github/workflows/build.yml`. To publish a release, bump the version (`CMakeLists.txt`, `res/Chatter.rc`, `src/net/UpdateChecker.h`/`.cpp`) and push a matching tag, e.g. `git tag v1.1.0 && git push origin v1.1.0`. The workflow attaches `Chatter.exe` to the release.

---

## License
MIT License.
