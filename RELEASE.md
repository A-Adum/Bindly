# Bindly 1.2.2 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

**Join Discord** is now in the sidebar, below **Preview wheel**. It opens the [Bindly Discord](https://discord.gg/P55K2KwMmy) in your browser. Complete verification in **#verify** to access guides, shared chat packs and private support tickets. Joining is optional.

**Usage analytics are on by default.** Turn off **Settings → Diagnostics & backup → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Chatter.exe** and **Chatter.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Chatter.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

Exit any running copy from the notification area before replacing the executable. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Rehearse in Test mode before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
