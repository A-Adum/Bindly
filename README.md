![Bindly — Custom quick chat for Rocket League](.github/bindly.svg)

<p align="center">
  <a href="https://github.com/A-Adum/Bindly/releases"><strong>Windows releases</strong></a> &nbsp; · &nbsp;
  <a href="https://bindly.org/#demo">Try the wheel</a> &nbsp; · &nbsp;
  <a href="https://bindly.org/community#market">Community packs and skins</a> &nbsp; · &nbsp;
  <a href="https://discord.gg/P55K2KwMmy">Join Discord</a> &nbsp; · &nbsp;
  <a href="https://github.com/A-Adum/Bindly/issues">Report an issue</a>
</p>

## Hold, aim, release

Build a quick chat wheel with your own lines. Hold a controller button, point the stick at a message, then release to send the exact text shown in the center.

- **Eight slots per wheel.** Switch wheels with the bumpers. Keep separate profiles for doubles, threes, or casual games.
- **Up to 12 lines per slot.** Shuffle through different ways to say the same thing, or cycle through them in order.
- **Pick the audience.** Set each slot to team, all, or party chat. Share a wheel with friends as a pack.

## First game

1. On Windows 10 or 11 x64, get **`Chatter.exe`** from [Bindly releases](https://github.com/A-Adum/Bindly/releases). **1.4.0 is unsigned.** Check the [checksum](RELEASE.md#install-or-update). If you require a verified publisher, wait for a signed release or try the [browser demo](https://bindly.org/#demo).
2. Hold the left stick button (**LS / L3**) to open the wheel. Pick a different button in first-run setup or Settings if you already use it in-game.
3. Match your Rocket League chat keys. The defaults are <kbd>T</kbd> for all, <kbd>Y</kbd> for team, and <kbd>U</kbd> for party.
4. Rehearse in **Test mode** without typing into the game. Turn it off before playing.

In **Controller**, customize the Xbox or PlayStation layout and turn on the live overlay. Choose **Position overlay** to drag it into place. Use Borderless or Windowed mode if exclusive fullscreen hides it.

In **1.4.0**, open **Community** to search approved uploads and official packs. **Preview** shows the wheels, message variants and rules or a controller wearing the skin. **Install** activates a new profile or saves a PNG for one layout. Xbox and PlayStation keep separate images. Star favorites and manage local copies in **Installed**. You can still import downloaded files from Controller or Profiles.

Only **Publish** needs a bindly.org email code. Check the entire active profile or original PNG before sending it for review. Approved submissions are public. Use **Preview → Report** on a community upload to send a private concern to staff without signing in. Community downloads count toward popularity; previews don't.

Bindly sends chat only when you select a message. It uses Windows keyboard input while Rocket League is focused, without injecting code, reading game memory, or modifying game files. Read the [third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983). External software is not officially supported.

Settings and profiles are local. Updates query GitHub. Enabling the game's Stats API can send opponents' public player IDs to `mmr.kmdw.dev` for rank lookups. See [Safety & privacy](https://bindly.org/docs/safety.html). Keep crash dumps and private settings out of public issues.

**Share usage analytics** defaults on starting in 1.2.1, including upgrades. Turn it off in Settings → Diagnostics & backup to stop future reports. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days and exclude chat text, keystrokes, account details and persistent device IDs.

<details>
<summary><strong>Build from source</strong></summary>

Run the commands below inside `Client` on Windows x64. Place the matching [SDL 2.30.12](https://github.com/libsdl-org/SDL/releases/tag/release-2.30.12) library in `Client\third_party\sdl2\lib\` first. The repository includes the headers, not the compiled library.

| Toolchain | SDL library | Command |
| --- | --- | --- |
| MinGW-w64 GCC 13+ | `libSDL2.a` from the x86_64 MinGW package | `build-mingw.bat` |
| Visual Studio 2022 + CMake | `SDL2.lib` for x64 | `build-msvc.bat` |

The MinGW script produces `Client\build\Chatter.exe`. To run the release checks with CMake 3.20+ and Ninja on the MinGW toolchain:

```powershell
cmake -S . -B build/ci -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ -DCMAKE_RC_COMPILER=windres
cmake --build build/ci --parallel
ctest --test-dir build/ci --output-on-failure --no-tests=error
./tools/verify-release.ps1 -Executable build/ci/Chatter.exe
```

GitHub Actions also launches the packaged executable on a fresh Windows runner. CI artifacts are unsigned test builds, not releases.

</details>

<details>
<summary><strong>Publishing a signed release</strong></summary>

[Configure a GitHub environment](https://docs.github.com/en/actions/how-tos/deploy/configure-and-manage-deployments/manage-environments) named `signing` and restrict it to `v*` tags. Require reviewer approval where supported. GitHub Free only supports environments in public repositories. Set up [Microsoft Artifact Signing with OIDC](https://github.com/Azure/artifact-signing-action/blob/v2.0.0/docs/OIDC.md) for `repo:A-Adum/Bindly:environment:signing`. Assign the signer role only on the public-trust certificate profile. Set environment variables `AZURE_CLIENT_ID`, `AZURE_TENANT_ID`, `AZURE_SUBSCRIPTION_ID`, `SIGNING_ENDPOINT`, `SIGNING_ACCOUNT` and `SIGNING_PROFILE` in GitHub's environment settings. Never commit a certificate private key.

Update `Client/src/app/Version.h`, `Client/CMakeLists.txt`, `Client/res/Chatter.manifest` and `RELEASE.md` together. After the main build passes, push the matching `vMAJOR.MINOR.PATCH` tag on that commit. The tag workflow verifies the version, runs tests, signs, verifies trust and timestamp, then publishes the executable, its SHA-256 and license files. Missing signing credentials block publication.

</details>

---

[MIT License](LICENSE) · [Third-party notices](THIRD-PARTY-NOTICES.txt) · Independent project, not affiliated with Psyonix or Epic Games.
