# Bindly 1.7.0 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

## What's new

- **New look:** Home shows what needs attention, and Settings has five searchable sections. Press F1 for help with a problem.
- **Easier setup:** Pick your wheel button, practice without sending anything, then send one real chat. If you close it partway, it picks up where you left off.
- **Send check:** If a chat doesn't show up in the game, Bindly helps you match your chat keys or slow down typing. Run it anytime from **Settings → General → Send check**.
- **Favorites wheel:** After you send three different lines, the ones you use most get their own wheel. With two or more wheels, press LB or L1 on the first one to open it.
- **More controllers:** If your controller has no left stick button, setup picks one it does have.
- **My wheels:** Edit messages beside the wheel, choose a starter layout and undo changes.
- **Colors:** Click a controller part to pick its color. Save looks for each layout, or change the app and in-game wheel in Settings → Appearance.
- **Window sizing:** Maximized windows keep controls inside the monitor's work area. Narrow windows use a compact sidebar.
- **Profiles and Community:** Favorite the profiles you switch to most, undo deleting a profile, and see your past installs in Community.

Your profiles, messages, skins and settings carry over.

## Privacy

With the Stats API enabled, Bindly looks up opponents’ public player IDs through your configured rank provider (default `mmr.kmdw.dev`). **Settings → Privacy → Compare my MMR** also sends your player ID to that provider. This is off by default. Turn it on only if you want to compare your own MMR.

**Usage analytics are on by default.** Turn off **Settings → Privacy → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. A report also says whether it is the first from your PC that day, week or month, so active installs can be counted without an ID. Only the date of the last counted report is saved, on your PC. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Bindly.exe** and **Bindly.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Bindly.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

**From 1.6.0,** select the red **Update** button in the sidebar. Bindly checks the download against GitHub's published checksum, then restarts. It must be in a folder you can write to. From 1.7.0 on, choose **Settings → General → Update now**.

**From an older version,** exit any running copy from the notification area, open **Bindly.exe** and delete the old **Chatter.exe**. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Try a message in Practice and exit practice before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
