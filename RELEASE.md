# Bindly 1.5.1 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

## What's new

- **Fixed chats with Caps Lock on:** Chat opened but nothing was typed. Messages now type normally and keep their capitalization.
- **Animated controller skins:** In Controller, choose **RGB**, **Breathe**, **Sweep**, **Aurora**, **Sparkle**, **Embers** or **Ripple**, then a speed. Effects work with every preset, custom colors and imported skins. Turn off **Animation effects** in Windows to keep them still.
- **3D controller:** The overlay’s shell, buttons and sticks look raised, and move when pressed.
- **Team detection:** Live chats no longer mistake a match you are playing for spectating when the game reports car data.

Rank roasts, live stats and new opponent targets arrived in [1.5.0](https://github.com/A-Adum/Bindly/releases/tag/v1.5.0). They need Rocket League’s [Stats API](https://www.rocketleague.com/developer/stats-api) with `PacketSendRate=5` and TCP `Port=49123`, set before starting the game.

## Privacy

With the Stats API enabled, Bindly looks up opponents’ public player IDs through your configured rank provider (default `mmr.kmdw.dev`). **Settings → Live stats & privacy → Compare my MMR** also sends your player ID to that provider. This is off by default. Turn it on only if you want to compare your own MMR.

**Usage analytics are on by default.** Turn off **Settings → Diagnostics & backup → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. **New in 1.5.1:** a report also says whether it is the first from your PC that day, week or month, so active installs can be counted without an ID. Only the date of the last counted report is saved, on your PC. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Chatter.exe** and **Chatter.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Chatter.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

Exit any running copy from the notification area before replacing the executable. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Rehearse in Test mode before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
