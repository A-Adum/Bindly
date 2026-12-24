#include "ui/Pages.h"

#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include "core/PathUtil.h"

namespace chatter::ui {
void AboutPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  ui.SectionHeading(area.CutTop(26), L"Bindly   /   " BINDLY_VERSION_STRING);
  ui.Text(area.CutTop(22), L"External quick chat for Rocket League on Windows.", {FontRole::Body, theme::kTextDim});
  area.CutTop(10);
  Rect toolbar = area.CutTop(28);
  if (ui.Button(Hash("about.tour"), toolbar.CutLeft(110), L"Welcome tour", {.variant = ButtonVariant::Outline})) {
    ctx.host.ShowOnboarding();
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.updates"), toolbar.CutLeft(130), L"Check for updates", {.variant = ButtonVariant::Outline})) {
    ctx.updates.CheckForUpdatesAsync(true);
    ctx.host.NavigateTo(PageId::Settings);
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.github"), toolbar.CutLeft(110), L"Release notes", {.variant = ButtonVariant::Outline})) {
    ctx.updates.OpenDownloadPage();
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.log"), toolbar.CutLeft(80), L"Open log", {.variant = ButtonVariant::Outline})) {
    ShellExecuteW(nullptr, L"open", LogPath().c_str(), nullptr, nullptr, SW_SHOW);
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.cfg"), toolbar.CutLeft(90), L"Data folder", {.variant = ButtonVariant::Outline})) {
    ShellExecuteW(nullptr, L"open", AppDataDir().c_str(), nullptr, nullptr, SW_SHOW);
  }
  area.CutTop(12);

  const std::wstring configPath = ConfigPath();
  const std::wstring logPath = LogPath();
  const std::wstring exePath = ExecutablePath();
  struct Section { const wchar_t* title; std::wstring text; };
  const Section sections[] = {
      {L"External input, not game integration",
       L"Bindly is a standalone native Windows application. A deliberate radial menu selection opens your chosen chat channel, types your message, then presses Enter through Windows SendInput. It does not inject code, hook Rocket League, inspect or modify game memory, or read or edit game files."},
      {L"Foreground safety is mandatory",
       L"Real output requires RocketLeague.exe to be the foreground application. Bindly checks focus during output and aborts if it changes. It never brings the game forward or sends into a background game window. Cooldowns and the emergency cancel bind help prevent unwanted repeated messages."},
      {L"What Bindly cannot know",
       L"Bindly cannot see whether the chat box is already open or verify that a message arrived. Only open the radial menu when the game is ready for chat. Configure the channel keys to match your in-game settings."},
      {L"Compatibility and rules",
       L"Keyboard layouts, game input handling, elevated processes and Windows security can affect synthetic input. Auto mode uses layout-aware keys with Unicode fallback; some game characters may still be unsupported. Test mode proves local sequencing, not game compatibility. Bindly is not affiliated with Psyonix or Epic Games and makes no anti-cheat or account-safety guarantees. Follow the game and tournament rules."},
      {L"Hotkeys and privacy",
       L"Keyboard shortcuts use Windows global hotkey registration. Extra mouse-button binds use an external Windows mouse hook; a temporary capture hook exists only while you explicitly set a bind. None of these hooks run inside the game. Raw captured keystrokes are not logged. The local configuration contains your saved message text."},
      {L"Optional usage analytics",
       L"On by default. Turn off Share usage analytics in Settings → Diagnostics & backup. Bindly sends session duration, version, feature and configuration counts, connection indicators and totals for send time, failure stages and retries to bindly.org. A random ID links reports only for the current run and changes if you opt out and back in. Reports exclude messages, names, account details, logs and persistent identifiers. Turning it off stops future reports. Previous statistics expire within 90 days."},
      {L"Internal test mode",
       L"Enable it deliberately on the Test page. The radial menu and Simulate buttons then write only to Bindly’s internal test buffer, without synthetic keyboard input or clipboard use. Dashboard cards open editors and never send messages. Turn test mode off before sending in the game."},
      {L"Version and local files",
       L"Bindly · Native C++20 / Win32\nConfiguration schema: Version " + std::to_wstring(ctx.config.config().version) +
       L"\n\nOfficial GitHub Repository\n" + net::UpdateChecker::RepositoryUrl() + L"\n\nConfiguration (UTF-8 JSON)\n" + configPath +
       L"\n\nDiagnostic log\n" + logPath + L"\n\nProfile import/export folder\n" + ProfilesDir() +
       L"\n\nExecutable\n" + exePath}
  };
  const float textWidth = std::max(1.0f, area.w - 10);
  float height = 0;
  std::vector<float> heights;
  for (const auto& section : sections) {
    const float h = ui.Measure(section.text, FontRole::Body, textWidth, true).height + 50;
    heights.push_back(h); height += h + 14;
  }
  const float offset = ui.BeginScroll(Hash("about.scroll"), area, height);
  float y = area.y - offset;
  size_t index = 0;
  for (const auto& section : sections) {
    Rect card{area.x, y, area.w - 10, heights[index]};
    ui.HLine(card.x, card.right(), card.y);
    Rect inner = card.inset(0, 6);
    ui.Text(inner.CutTop(30), section.title, {FontRole::Heading});
    inner.CutTop(4);
    ui.Text(inner, section.text, {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
    y += heights[index++] + 14;
  }
  ui.EndScroll();
}
}  // namespace chatter::ui
