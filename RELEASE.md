# Bindly 1.3.0 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

## What's new

- **Controller skins:** Choose Xbox or PlayStation, then **Controller → Import skin**. A still PNG up to 2048 × 2048 and 4 MiB appears in the controller preview, binding editor and live overlay. Each layout remembers its own image locally. **Remove skin** restores the built-in design without deleting the original download.
- **Community library:** Click **Browse community** in Controller or Profiles to [preview and download approved packs and skins](https://bindly.org/community#market). Submit your own work with `/market submit` on [Discord](https://discord.gg/P55K2KwMmy). Every version needs staff approval. Use `/market report` with the item ID to flag a download.
- **Wheel controls:** New setups use the left-stick click (LS / L3). Hold to open, tilt to select, release to send. Updates keep your existing binding. See [Xbox and Switch wheel setup](https://bindly.org/docs/troubleshooting#controller-wheel).

## Privacy

**Usage analytics are on by default.** Turn off **Settings → Diagnostics & backup → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Chatter.exe** and **Chatter.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Chatter.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

Exit any running copy from the notification area before replacing the executable. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Rehearse in Test mode before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
