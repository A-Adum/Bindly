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

1. On Windows 10 or 11 x64, get **`Bindly.exe`** from [Bindly releases](https://github.com/A-Adum/Bindly/releases). **1.7.0 is unsigned.** Check the [checksum](RELEASE.md#install-or-update). If you require a verified publisher, wait for a signed release or try the [browser demo](https://bindly.org/#demo).
2. Follow setup to choose your wheel button. The default is a click of the left stick (**LS / L3**). If your controller doesn't have one, setup picks another button. If you changed Rocket League's chat keys, enter them during setup. The defaults are <kbd>T</kbd> for everyone, <kbd>Y</kbd> for team and <kbd>U</kbd> for party.
3. Hold the button, aim at a message and release. No controller yet? Drag from the center of the practice wheel with your mouse. Practice sends nothing to the game.
4. Finish by sending one real chat in a match. If it doesn't show up, choose **No, it didn't** and setup helps you fix it. You can skip this and run it later from **Settings → General → Send check**.

Keep Bindly running while you play. **Home → Run setup again** lets you revisit your controls without replacing your wheels. After you send three different lines, press **LB / L1** on the first wheel to open **Favorites**, which fills up with the lines you send most.

**Practice** keeps messages inside Bindly, even when you switch pages. Choose **Exit practice** before playing. Press <kbd>F1</kbd> for troubleshooting or <kbd>Ctrl</kbd>+<kbd>F</kbd> to search settings.

## Make it yours

- In **My wheels**, pick a slice, edit the message and choose who sees it. Drag to rearrange, right-click for more actions, or press <kbd>Ctrl</kbd>+<kbd>Z</kbd> to undo. **New wheel** includes starter layouts. **Profiles** manages your sets of wheels. Favorite profiles appear first in the profile switcher.
- In **Controller → Appearance**, click a part of the controller. Drag the hue strip and the color square to pick a color. **Save as** keeps a named copy of the colors, design and effects. Xbox and PlayStation have separate skins. Imported PNG artwork stays separate from saved palettes.
- In **Controller → Overlay**, turn on the live controller and choose **Position overlay** to drag it into place. Use Borderless or Windowed mode if exclusive fullscreen hides it.
- In **Settings → Appearance**, choose an app theme, set an accent color, or adjust the wheel's colors, opacity and text size. **Preview and move** lets you drag the wheel without opening a game.

## Live quick chats

Enable the [Rocket League Stats API](https://www.rocketleague.com/developer/stats-api) before starting the game. In `TAGame\Config\TAStatsAPI.ini` (or `DefaultStatsAPI.ini`), set `PacketSendRate=5` and `Port=49123` under `[TAGame.MatchStatsExporter_TA]`, then restart Rocket League.

In **My wheels → Advanced**, choose **Add rank roasts wheel** for tier-specific lines or **Add live stats wheel** for conditional all-chat messages. Each adds a new wheel without replacing your existing ones. Select a slice and open **Advanced options** to edit targets and rules. For example, target the opponent with the most shots and no goals, set a minimum of three shots and use `{name}, {shots} shots, {goals} goals. Explain.` Leave the fallback blank to send nothing if the rule doesn't match.

| Data | Placeholders |
| --- | --- |
| Player | `{name}` or `{player}`, `{platform}`, `{car}` |
| Rank | `{rank}`, `{rank_short}`, `{rank_full}`, `{division}`, `{mmr}`, `{mmr_gap}` |
| Scoreboard | `{score}` (points), `{goals}`, `{shots}`, `{assists}`, `{saves}`, `{touches}`, `{demos}` |
| Shooting | `{accuracy}%` (rounded goals per shot, unavailable at zero shots), `{crossbar_hits}` (observed this match) |
| Match | `{playlist}`, `{team_score}` (ours-theirs), `{time_left}` (m:ss or OT m:ss), `{goal_speed}` (last goal in km/h) |

Match fields work without a player target. Opponent targets can follow scoreboard leaders, the lowest score, fewest touches, most demos, worst shooting accuracy, last scorer, last crossbar touch or biggest absolute MMR gap from you. Last-event targets stay unavailable if your team made the play. If the previewed line or target changes before release, reselect the sector.

## Community

Open **Community** to search approved uploads and official packs. **Preview** shows the wheels, message variants and rules or a controller wearing the skin. **Install** activates a new profile or saves a PNG for one layout. Xbox and PlayStation keep separate images. Star favorites, find past installs in **Recent**, or preview local copies and check for updates in **Installed**. Controller filters use the upload title and include skins with no layout in the title.

Only **Publish** needs a bindly.org email code. Check the entire active profile or original PNG before sending it for review. Approved submissions are public. Use **Preview → Report** on a community upload to send a private concern to staff without signing in. Community downloads count toward popularity; previews don't.

Bindly sends chat only when you select a message. By default it uses Windows keyboard input while Rocket League is focused, without injecting code, reading game memory, or modifying game files. **Instant chat** is optional and off until you agree to it: it modifies `TAGame.upk` so lines reach the game without typing, reapplies the change after game updates and restores the original when you turn it off in **Settings**. Modifying game files can break Epic's rules and could get your account banned. Read the [third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983). External software is not officially supported.

Settings and profiles are local. Update checks query GitHub. A new version downloads only when you select **Update**. Enabling the game's Stats API can send opponents' public player IDs to the configured rank provider (default `mmr.kmdw.dev`). **Settings → Privacy → Compare my MMR** also sends your player ID for MMR gap comparisons. It is off by default and importing a backup does not enable it. See [Safety & privacy](https://bindly.org/docs/safety.html). Keep crash dumps and private settings out of public issues.

**Share usage analytics** defaults on starting in 1.2.1, including upgrades. Turn it off in Settings → Privacy to stop future reports. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days and exclude chat text, keystrokes, account details and persistent device IDs. Starting in 1.5.1, active installs are counted from first-report-of-the-day, week and month flags, not an ID.

<details>
<summary><strong>Build from source</strong></summary>

Run the commands below inside `Client` on Windows x64. Place the matching [SDL 2.30.12](https://github.com/libsdl-org/SDL/releases/tag/release-2.30.12) library in `Client\third_party\sdl2\lib\` first. The repository includes the headers, not the compiled library. [Rust](https://rustup.rs) is also required for the instant chat patcher.

| Toolchain | SDL library | Command |
| --- | --- | --- |
| MinGW-w64 GCC 13+ | `libSDL2.a` from the x86_64 MinGW package | `build-mingw.bat` |
| Visual Studio 2022 + CMake | `SDL2.lib` for x64 | `build-msvc.bat` |

The MinGW script produces `Client\build\Bindly.exe`. To run the release checks with CMake 3.20+ and Ninja on the MinGW toolchain:

```powershell
cmake -S . -B build/ci -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ -DCMAKE_RC_COMPILER=windres
cmake --build build/ci --parallel
ctest --test-dir build/ci --output-on-failure --no-tests=error
./tools/verify-release.ps1 -Executable build/ci/Bindly.exe
```

GitHub Actions also launches the packaged executable on a fresh Windows runner. CI artifacts are unsigned test builds, not releases.

</details>

<details>
<summary><strong>Publishing a signed release</strong></summary>

[Configure a GitHub environment](https://docs.github.com/en/actions/how-tos/deploy/configure-and-manage-deployments/manage-environments) named `signing` and restrict it to `v*` tags. Require reviewer approval where supported. GitHub Free only supports environments in public repositories. Set up [Microsoft Artifact Signing with OIDC](https://github.com/Azure/artifact-signing-action/blob/v2.0.0/docs/OIDC.md) for `repo:A-Adum@317056908/Bindly@1368093108:environment:signing` (GitHub's immutable subject format, which Azure must match exactly). Assign the signer role only on the public-trust certificate profile. Set environment variables `AZURE_CLIENT_ID`, `AZURE_TENANT_ID`, `AZURE_SUBSCRIPTION_ID`, `SIGNING_ENDPOINT`, `SIGNING_ACCOUNT` and `SIGNING_PROFILE` in GitHub's environment settings. Never commit a certificate private key.

Update `Client/src/app/Version.h`, `Client/CMakeLists.txt`, `Client/res/Chatter.manifest` and `RELEASE.md` together. After the main build passes, push the matching `vMAJOR.MINOR.PATCH` tag on that commit. The tag workflow verifies the version, runs tests, signs, verifies trust and timestamp, then publishes the executable, its SHA-256 and license files. Missing signing credentials block publication.

</details>

---

[MIT License](LICENSE) · [Third-party notices](THIRD-PARTY-NOTICES.txt) · Independent project, not affiliated with Psyonix or Epic Games.
