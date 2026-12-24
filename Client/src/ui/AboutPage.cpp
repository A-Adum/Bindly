#include "ui/Pages.h"

#include <algorithm>
#include <windows.h>
#include <shellapi.h>

#include "core/PathUtil.h"

namespace chatter::ui {
namespace {

std::wstring UpdateMessage(const net::UpdateInfo& update) {
  using net::UpdateStatus;
  switch (update.status) {
    case UpdateStatus::Checking: return L"Checking GitHub for a new version...";
    case UpdateStatus::UpdateAvailable:
      return update.errorMessage.empty() ? L"Version " + update.latestVersion + L" is available." : update.errorMessage;
    case UpdateStatus::Downloading:
      return L"Downloading version " + update.latestVersion + L"... " + std::to_wstring(update.progress) + L"%";
    case UpdateStatus::Ready: return L"Restarting Bindly to finish installing " + update.latestVersion + L"...";
    case UpdateStatus::UpToDate: return L"You're up to date. Version " BINDLY_VERSION_STRING;
    case UpdateStatus::Failed: return update.errorMessage.empty() ? L"Couldn't reach GitHub. Try again later." : update.errorMessage;
    case UpdateStatus::Idle: return L"Installed version: " BINDLY_VERSION_STRING;
  }
  return {};
}

void ExportBackup(PageContext& ctx) {
  std::wstring path, error;
  if (!ctx.host.PickFile(true, L"Export Bindly backup", L"chatter-backup.json", &path)) return;
  if (ctx.config.ExportFullBackup(path, &error)) ctx.host.Toast(L"Backup saved.", ToastKind::Success);
  else ctx.host.Toast(error.empty() ? L"Couldn't save the backup." : error, ToastKind::Error);
}

void OpenPath(PageContext& ctx, const std::wstring& path) {
  if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOW)) <= 32)
    ctx.host.Toast(L"Windows couldn't open " + path, ToastKind::Error);
}

}  // namespace

void AboutPage::DrawUpdateRow(Context& ui, Rect area, PageContext& ctx, const net::UpdateInfo& update) {
  Rect action = ui.FieldRow(area, L"Bindly updates", UpdateMessage(update), 168);
  if (update.status == net::UpdateStatus::UpdateAvailable) {
    const bool install = !update.sha256.empty() && update.errorMessage.empty();
    if (ui.Button(Hash("settings.update.open"), action, install ? L"Update now" : L"Download page",
                  {.variant = ButtonVariant::Primary, .enabled = !ctx.updates.busy()})) {
      if (install) ctx.updates.InstallAsync();
      else ctx.updates.OpenDownloadPage();
    }
  } else if (ui.Button(Hash("settings.update.check"), action, L"Check for updates", {.enabled = !ctx.updates.busy()})) {
    ctx.updates.CheckForUpdatesAsync(true);
  }
}

void AboutPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const bool importing = modalOpen();
  if (importing) ui.BeginInert();
  Rect area = body.inset(theme::kPagePadding);
  area.w = std::min(area.w, 1000.0f);
  const float width = area.w - 14;
  const float proseWidth = std::min(width, 720.0f);
  const float rowHeight = std::max(theme::kRowHeight, 58.0f);

  struct Note {
    const wchar_t* title;
    std::wstring_view text;
    float height = 0;
  };
  const auto files = L"Configuration format: UTF-8 JSON, version " + std::to_wstring(ctx.config.config().version) +
      L"\nSettings: " + ConfigPath() + L"\nLog: " + LogPath() + L"\nProfiles: " + ProfilesDir() +
      L"\nApplication: " + ExecutablePath() + L"\nSource: " + net::UpdateChecker::RepositoryUrl();
  Note notes[] = {
      {L"How quick chat works",
       L"Hold your wheel button, point to a message and release. Bindly opens the chat channel with your chosen key, types the message and presses Enter. It uses Windows keyboard input. It doesn't run code inside Rocket League or read or change game memory or files."},
      {L"When it's safe to send",
       L"Only use the wheel when Rocket League is ready for chat. Bindly checks that the game is in front and stops typing if you switch windows. It can't tell whether chat is already open or confirm that a message arrived. If you cancel a send, close any open chat box yourself."},
      {L"Practice before a match",
       L"Practice messages stay in Bindly. They don't use your keyboard or clipboard. Check the result there, then leave practice mode before using the wheel in a game. A successful practice run can't confirm that the game accepts your keys."},
      {L"Shortcuts and saved messages",
       L"Bindly registers keyboard shortcuts with Windows. It listens for extra mouse buttons only when you assign them, and captures keys temporarily when you set a shortcut. It doesn't log raw keystrokes. Your settings and backups contain your saved messages."},
      {L"Usage reports",
       L"Usage analytics start on by default. In Settings, open Privacy to see what Bindly sends to bindly.org or to stop future reports. Reports exclude chat text, names, account details, logs and permanent IDs. A random ID links reports for one run. It changes if you turn reporting off and back on. Reports expire within 90 days."},
      {L"Compatibility and game rules",
       L"Keyboard layouts, unsupported characters, Windows permissions and game input settings can affect typing. Auto uses your keyboard layout and falls back to Unicode. Follow the game and tournament rules. Bindly is independent of Psyonix and Epic Games and can't guarantee account safety or anti-cheat compatibility."},
      {L"Local files and source code", files},
  };
  constexpr float intro = 56;
  float height = intro + rowHeight * 4;
  for (auto& note : notes) {
    note.height = ui.Measure(note.text, FontRole::Body, proseWidth, true).height + 4;
    height += 48 + note.height;
  }
  const float scroll = ui.BeginScroll(Hash("about.scroll"), area, height + 16);
  Rect list{area.x, area.y - scroll, width, height};
  Rect header = list.CutTop(intro);
  if (ui.Button(Hash("about.tour"), header.CutRight(156).centeredV(36), L"Run setup again")) ctx.host.ShowOnboarding();
  header.CutRight(10);
  if (ui.Button(Hash("about.github"), header.CutRight(138).centeredV(36), L"Release notes")) ctx.updates.OpenDownloadPage();
  ui.Text(header.CutTop(28), L"Bindly " BINDLY_VERSION_STRING, {FontRole::Title});
  ui.Text(header, L"Quick chat for Rocket League on Windows", {FontRole::Body, theme::kTextDim});
  DrawUpdateRow(ui, list.CutTop(rowHeight), ctx, ctx.updates.GetInfo());

  Rect backups = ui.FieldRow(list.CutTop(rowHeight), L"Backups", L"Save or restore your settings, profiles and messages in one JSON file.", 248);
  if (ui.Button(Hash("settings.backup.export"), backups.CutLeft(120), L"Export backup")) ExportBackup(ctx);
  backups.CutLeft(8);
  if (ui.Button(Hash("settings.backup.import"), backups, L"Import backup") &&
      ctx.host.PickFile(false, L"Choose a Bindly backup", L"chatter-backup.json", &pendingImport_)) {
    ui.ClearFocus();
    ui.RequestRepaint();
  }
  Rect paths = ui.FieldRow(list.CutTop(rowHeight), L"Local files", L"Review the log before sharing it. It may contain personal information.", 300);
  if (ui.Button(Hash("about.log"), paths.CutLeft(90), L"Open log")) OpenPath(ctx, LogPath());
  paths.CutLeft(8);
  if (ui.Button(Hash("about.cfg"), paths.CutLeft(100), L"Data folder")) OpenPath(ctx, AppDataDir());
  paths.CutLeft(8);
  if (ui.Button(Hash("about.profiles"), paths, L"Profiles")) OpenPath(ctx, ProfilesDir());
  Rect support = ui.FieldRow(list.CutTop(rowHeight), L"Support", L"Ask the community or report a problem on GitHub.", 280);
  if (ui.Button(Hash("about.discord"), support.CutLeft(134), L"Join Discord")) OpenPath(ctx, L"https://discord.gg/P55K2KwMmy");
  support.CutLeft(8);
  if (ui.Button(Hash("about.source"), support, L"Visit GitHub")) OpenPath(ctx, net::UpdateChecker::RepositoryUrl());
  for (const auto& note : notes) {
    list.CutTop(18);
    ui.SectionHeading(list.CutTop(30), note.title);
    ui.Text(list.CutTop(note.height).withW(proseWidth), note.text,
            {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
  }
  ui.EndScroll();
  if (!importing) return;
  ui.EndInert();

  Rect dialog = ui.Modal(body, 524, 266, L"Replace your settings and profiles?");
  ui.Text(dialog.CutTop(32), pendingImport_, {FontRole::SmallStrong});
  Rect buttons = dialog.CutBottom(38);
  ui.Text(dialog, L"Import only a file you trust. This replaces your messages, controls and settings. Bindly backs up any existing settings file first. Your choices about usage reports and MMR sharing stay the same.",
          {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
  const bool cancel = ui.Button(Hash("about.import.cancel"), buttons.CutLeft(116), L"Cancel") || ui.ConsumeKey(VK_ESCAPE);
  const bool confirm = ui.Button(Hash("about.import.confirm"), buttons.CutRight(156), L"Import backup", {.variant = ButtonVariant::Danger});
  if (confirm && !cancel) {
    std::wstring error;
    if (ctx.config.ImportFullBackup(pendingImport_, &error)) {
      auto& settings = ctx.config.settings();
      settings.startWithWindows = ctx.host.startWithWindowsActive();
      ctx.hotkeys.SetPreferredController(settings.preferredController);
      ctx.host.ConfigChanged(true);
      ctx.host.Toast(L"Backup imported.", ToastKind::Success);
    } else {
      ctx.host.Toast(error.empty() ? L"Couldn't import the backup." : error, ToastKind::Error);
    }
  }
  if (cancel || confirm) {
    pendingImport_.clear();
    ui.ClearFocus();
    ui.RequestRepaint();
  }
}

}  // namespace chatter::ui
