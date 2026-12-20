# Bindly 1.2.0 for Windows x64

- Set up the wheel, cancel and profile binds, chat keys and selection stick on first launch. Existing users can rerun setup from Settings.
- Click buttons on an Xbox or PlayStation controller to build a chord. The binding editor distinguishes your selection from held inputs.
- Show live inputs with **Controller → Show over Rocket League**. Click **Position overlay**, drag the preview, then click **Save position**. Use Borderless or Windowed display mode. Customize the layout, size, colors and shell, including the transparent Ghost design.
- Use Button mapping to configure controller inputs. Opponent chats support rank-based rules and a random target. Optional rank lookups send public player IDs to a third-party service when the game’s Stats API is enabled.
- Profiles, quick chats and settings are local. No sign-in is needed. The update check reports an unavailable release instead of saying the app is up to date.

## Install or update

Download **Chatter.exe** and **Chatter.exe.sha256** from this release. Check that Windows reports a valid digital signature. In PowerShell, run `Get-FileHash .\Chatter.exe -Algorithm SHA256` and compare the hash with the checksum file. Do not run a file if the signature or hash check fails.

Exit any running copy from the notification area before replacing the executable. No installer or administrator access is needed. Settings remain in `%APPDATA%\Chatter`; export a backup before upgrading. Rehearse in Test mode before playing.

Bindly is independent of Epic Games and Psyonix. Check [Rocket League’s third-party software rules](https://www.epicgames.com/help/en-US/c-202300000001622/a202300000015983) and any tournament restrictions before use. Compatibility is not an endorsement or a guarantee of future approval.
