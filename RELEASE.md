# Bindly 1.5.0 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

## What's new

- **Two new wheels:** In Quick Chats → Wheel, choose **Add rank roasts** or **Add live stats**. Each adds eight editable all-chat slots to your current profile without replacing any existing wheels.
- **Conditional messages:** Call out three or more shots without a goal, more demos than goals, a crossbar hit or a low score. Change the rules yourself. Missing stats are not treated as zero.
- **Live placeholders:** Mix rank and MMR with points, goals, shots, assists, saves, touches, demos, shooting accuracy, observed crossbar hits, car, team score, clock and last goal speed. See the slot editor for the complete list.
- **Nine new opponent targets:** Highest or lowest score, most shots without scoring, fewest touches, most demos, last scorer, last crossbar hitter, largest MMR gap from you and lowest shooting accuracy.
- **Preview before sending:** Nothing sends automatically. If the selected opponent or line changes before you release, reselect the sector to preview it again.

Enable Rocket League’s [Stats API](https://www.rocketleague.com/developer/stats-api) with `PacketSendRate=5` and TCP `Port=49123` before starting the game. Live stats work without a rank provider. Rank and MMR messages require a successful lookup. Use Bindly 1.5.0 or later to open shared files with new targets or rules.

## Privacy

With the Stats API enabled, Bindly looks up opponents’ public player IDs through your configured rank provider (default `mmr.kmdw.dev`). **Settings → Live stats & privacy → Compare my MMR** also sends your player ID to that provider. This is off by default. Turn it on only if you want to compare your own MMR.

**Usage analytics are on by default.** Turn off **Settings → Diagnostics & backup → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Chatter.exe** and **Chatter.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Chatter.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

Exit any running copy from the notification area before replacing the executable. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Rehearse in Test mode before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
