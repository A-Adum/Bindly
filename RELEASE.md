# Bindly 1.6.0 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

## What's new

- **Update from inside Bindly:** When a new version is out, a red **Update** button appears in the sidebar. One click downloads it, checks it against GitHub's published checksum, and restarts Bindly. Your settings stay.
- **Safe if something goes wrong:** A damaged or incomplete download is never installed, and your current version keeps working.
- **Won't interrupt a game:** Bindly finishes any chat in progress first, and stays in the notification area if Rocket League is in front.
- **Now named Bindly.exe:** The app file used to be called Chatter.exe. **Start with Windows** switches to the new file when you open it.

**Install this version by hand one last time.** Versions before 1.6.0 don't have the button. Exit Bindly, put **Bindly.exe** in the same folder, open it, then delete the old **Chatter.exe**.

## Privacy

With the Stats API enabled, Bindly looks up opponents’ public player IDs through your configured rank provider (default `mmr.kmdw.dev`). **Settings → Live stats & privacy → Compare my MMR** also sends your player ID to that provider. This is off by default. Turn it on only if you want to compare your own MMR.

**Usage analytics are on by default.** Turn off **Settings → Diagnostics & backup → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. A report also says whether it is the first from your PC that day, week or month, so active installs can be counted without an ID. Only the date of the last counted report is saved, on your PC. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Bindly.exe** and **Bindly.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Bindly.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

**From 1.6.0 on,** select **Update** in the sidebar, or **Settings → Updates & welcome tour → Update now**. Bindly must be in a folder you can write to.

**From an older version,** exit any running copy from the notification area, open **Bindly.exe** and delete the old **Chatter.exe**. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Rehearse in Test mode before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
