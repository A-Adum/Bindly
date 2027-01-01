# Bindly 1.8.0 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

## What's new

- **Instant chat (optional):** Send lines straight to the game without opening the chat box or typing. Bindly asks once after you update, and it stays off unless you choose Yes.
- **Queue again automatically (optional):** Bindly can press Rocket League's requeue key once when an online match ends. Turn it on in **Settings** under **After a match**. Off by default. Pressing keys for you can break Epic's rules.

## Before you turn on instant chat

> [!WARNING]
> **Instant chat modifies a Rocket League file, `TAGame.upk`.** This can break Epic's rules and could get your account banned. Use it at your own risk. If you choose No, Bindly keeps typing as before and never touches your game files.

- Bindly installs the change while Rocket League is closed and keeps a copy of the original file.
- After a game update, Bindly types until it can reapply the change.
- To undo it, turn off **Settings → Instant chat** and close Rocket League. Bindly restores the original file, so do this before you delete Bindly.
- Don't use it together with Hebnix, which changes the same part of the game.
- If your game folder needs administrator access, instant chat can't be installed and Bindly keeps typing.

Your profiles, messages, skins and settings carry over.

## Privacy

With the Stats API enabled, Bindly looks up opponents’ public player IDs through your configured rank provider (default `mmr.kmdw.dev`). **Settings → Privacy → Compare my MMR** also sends your player ID to that provider. This is off by default. Turn it on only if you want to compare your own MMR.

**Usage analytics are on by default.** Turn off **Settings → Privacy → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. A report also says whether it is the first from your PC that day, week or month, so active installs can be counted without an ID. Only the date of the last counted report is saved, on your PC. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Bindly.exe** and **Bindly.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Bindly.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

**From 1.7.0,** choose **Settings → General → Update now**. **From 1.6.0,** select the red **Update** button in the sidebar. Bindly checks the download against GitHub's published checksum, then restarts. It must be in a folder you can write to.

**From an older version,** exit any running copy from the notification area, open **Bindly.exe** and delete the old **Chatter.exe**. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Try a message in Practice and exit practice before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
