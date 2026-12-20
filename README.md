![Bindly — Custom quick chat for Rocket League](.github/bindly.svg)

<p align="center">
  <a href="https://github.com/A-Adum/ChatPad/releases/latest"><strong>Download for Windows</strong></a> &nbsp; · &nbsp;
  <a href="https://a-adum.github.io/#demo">Try the wheel</a> &nbsp; · &nbsp;
  <a href="https://a-adum.github.io/#packs">Get chat packs</a> &nbsp; · &nbsp;
  <a href="https://github.com/A-Adum/ChatPad/issues">Report an issue</a>
</p>

## Hold, aim, release

Build a quick chat wheel with your own lines. Hold a controller button, point the stick at a message, then release to send the exact text shown in the center.

- **Eight slots per wheel.** Switch wheels with the bumpers. Keep separate profiles for doubles, threes, or casual games.
- **Up to 12 lines per slot.** Shuffle through different ways to say the same thing, or cycle through them in order.
- **Pick the audience.** Set each slot to team, all, or party chat. Share a wheel with friends as a pack.

## First game

1. Run **`Chatter.exe`** from the [latest release](https://github.com/A-Adum/ChatPad/releases/latest) on Windows 10 or 11. No installer or BakkesMod required.
2. In **Settings**, choose a wheel button. The default is the PlayStation touchpad click. On Xbox or Switch, pick another button or chord.
3. Match your Rocket League chat keys. The defaults are <kbd>T</kbd> for all, <kbd>Y</kbd> for team, and <kbd>U</kbd> for party.
4. Rehearse in **Test mode** without typing into the game. Turn it off before playing.

Bindly sends chat only when you select a message. It uses Windows keyboard input while Rocket League is focused, without injecting code, reading game memory, or modifying game files.

<details>
<summary><strong>Build from source</strong></summary>

Use C++20 on Windows. Run the build script from the folder containing `CMakeLists.txt`. Place the matching [SDL 2.30.12](https://github.com/libsdl-org/SDL/releases/tag/release-2.30.12) library in `third_party\sdl2\lib\` first.

| Toolchain | SDL library | Command |
| --- | --- | --- |
| MinGW-w64 GCC 13+ | `libSDL2.a` from the x86_64 MinGW package | `build-mingw.bat` |
| Visual Studio 2022 + CMake | `SDL2.lib` for x64 | `build-msvc.bat` |

The MinGW build produces `build\Chatter.exe`. GitHub Actions builds and runs the smoke tests on pushes to `main` and on pull requests.

</details>

---

MIT License · Independent project, not affiliated with Psyonix or Epic Games.
