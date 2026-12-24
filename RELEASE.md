# Bindly 1.4.0 for Windows x64

> [!WARNING]
> **Unsigned Windows build.** Windows may show “Unknown publisher.” A checksum verifies the file, not the publisher. If you require a verified publisher, wait for a signed release.

## What's new

- **Community:** Search, filter, sort by downloads and star favorites. Preview every wheel and message or try a controller skin on either layout before installing. Browsing and installing require no account.
- **Installed:** Packs become new active profiles. Switch or remove them here. Duplicate a profile before removing it if you want to keep your edits. Skins are saved separately for Xbox and PlayStation.
- **Publish:** Sign in with a bindly.org email code, preview your active profile or original PNG and submit it for staff approval. Use **Preview → Report** to flag community uploads without signing in.
- **Animations:** The wheel eases open, glides between sectors and confirms a send before fading out. A blocked chat now says why. Menus, tabs, pop-ups and controls animate too. Turn off **Animation effects** in Windows to disable all of it.
- **Chat reliability:** Balanced timing allows more time for chat to open. Bindly waits for held modifiers and reports failed sends without retrying an entire message.

## Privacy

Favorites and installed profiles stay in your configuration. Community downloads count toward popularity without a device ID. Only the content you explicitly submit goes to moderators; approved uploads are public. Reports are private. Community sign-in is not saved to disk.

**Usage analytics are on by default.** Turn off **Settings → Diagnostics & backup → Share usage analytics** to stop future reports. Your existing choice is preserved when updating.

Reports include session duration, app version, feature usage, configuration counts and chat outcomes by channel. They exclude chat text, keystrokes, names, account details and persistent device IDs. [Session statistics](https://bindly.org/docs/safety.html#usage-analytics) expire within 90 days.

## Install or update

Download **Chatter.exe** and **Chatter.exe.sha256** from this release. In PowerShell, run `Get-FileHash .\Chatter.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run the file if the hashes differ.

Exit any running copy from the notification area before replacing the executable. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Rehearse in Test mode before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
