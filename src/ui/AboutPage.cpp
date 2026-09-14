#include "ui/Pages.h"

#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include "core/PathUtil.h"

namespace chatter::ui {
void AboutPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(36), L"About Chatter", {FontRole::Title});
  ui.Text(area.CutTop(28), L"A lightweight, fully external quick-chat companion for Rocket League.", {FontRole::Body, theme::kTextDim});
  area.CutTop(10);

  // Quick action toolbar
  Rect toolbar = area.CutTop(34);
  if (ui.Button(Hash("about.tour"), toolbar.CutLeft(110), L"Welcome Tour")) {
    ctx.host.ShowOnboarding();
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.updates"), toolbar.CutLeft(130), L"Check for Updates")) {
    ctx.updates.CheckForUpdatesAsync(true);
    ctx.host.NavigateTo(PageId::Settings);
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.github"), toolbar.CutLeft(110), L"Release Notes")) {
    ctx.updates.OpenDownloadPage();
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.log"), toolbar.CutLeft(80), L"Open Log")) {
    ShellExecuteW(nullptr, L"open", LogPath().c_str(), nullptr, nullptr, SW_SHOW);
  }
  toolbar.CutLeft(8);
  if (ui.Button(Hash("about.cfg"), toolbar.CutLeft(90), L"Config Dir")) {
    ShellExecuteW(nullptr, L"open", AppDataDir().c_str(), nullptr, nullptr, SW_SHOW);
  }
  area.CutTop(12);

  const std::wstring configPath = ConfigPath();
  const std::wstring logPath = LogPath();
  const std::wstring exePath = ExecutablePath();
  struct Section { const wchar_t* title; std::wstring text; };
  const Section sections[] = {
      {L"External input, not game integration",
       L"Chatter is a standalone native Windows application. A deliberate radial menu selection opens your chosen chat channel, types your message, then presses Enter through Windows SendInput. It does not inject code, hook Rocket League, inspect or modify game memory, or read or edit game files."},
      {L"Foreground safety is mandatory",
       L"Real output requires RocketLeague.exe to be the foreground application. Chatter checks focus during output and aborts if it changes. It never brings the game forward or sends into a background game window. Cooldowns and the emergency cancel bind help prevent unwanted repeated messages."},
      {L"What Chatter cannot know",
       L"There is no game-state or chat-box access. Chatter cannot tell whether you are in a match, menu, replay, or an already-open chat box, and it cannot verify that a message arrived. Only open the radial menu when the game is ready for chat. Configure the channel keys to match your in-game settings."},
      {L"Compatibility and rules",
       L"Keyboard layouts, game input handling, elevated processes and Windows security can affect synthetic input. Auto mode uses layout-aware keys with Unicode fallback; some game characters may still be unsupported. Test mode proves local sequencing, not game compatibility. Chatter is not affiliated with Psyonix or Epic Games and makes no anti-cheat or account-safety guarantees. Follow the game and tournament rules."},
      {L"Hotkeys and privacy",
       L"Keyboard shortcuts use Windows global hotkey registration. Extra mouse-button binds use an external Windows mouse hook; a temporary capture hook exists only while you explicitly set a bind. None of these hooks run inside the game. Raw captured keystrokes are not logged. Configuration and diagnostics are local; configuration contains your saved message text."},
      {L"Internal test mode",
       L"Enable it deliberately on the Test page. The radial menu and Simulate buttons then write only to Chatter’s internal test buffer, without synthetic keyboard input or clipboard use. Dashboard cards open editors and never send messages. Turn test mode off before sending in the game."},
      {L"What's new in Chatter 1.1",
       L"• Canonical Controller Binding Identity: Fully fixed controller chord hashing and equality bug where different bindings collapsed to the same ID.\n"
       L"• Thread-Safe Gamepad Callbacks: Gamepad polling now posts custom messages to the UI message loop, preventing background-thread UI access.\n"
       L"• Visual Controller Binding Editor: Interactive vector diagram for Xbox and PlayStation layouts with live button glow and recommended presets.\n"
       L"• In-Match Profile-Switch Bindings: Configurable hotkeys (default Back + RB / Back + LB) with instant toast notifications.\n"
       L"• Multi-Page Radial Quick-Chat Wheel: Access all chats in your profile with in-flight bumper paging [LB / RB], custom scaling (60%–200%), and screen position anchors.\n"
       L"• 5 Modern Theme Presets: Electric Cyan, Midnight Nebula, Cyber Mint, Sunset Ember, and Stealth Onyx.\n"
       L"• Timing Presets: Fast, Balanced, and Compatibility presets, with advanced timing parameters supporting 0 ms character delays.\n"
       L"• Live Dashboard & Session Activity: Real-time game focus, controller connectivity, live typing progress bar, and privacy-first session history.\n"
       L"• Isolated Test Bench: Test typing, emojis, and timing safely without launching Rocket League or activating cooldowns.\n"
       L"• Diagnostics & Full Backup: One-click diagnostics report, full JSON configuration export/import with automatic .bak safety backups.\n"
       L"• GitHub Release Integration: Asynchronous update checking against https://github.com/A-Adum/ChatPad."},
      {L"Version and local files",
       L"Chatter 1.1.0 · Native C++20 / Win32\nConfiguration schema: Version " + std::to_wstring(ctx.config.config().version) +
       L"\n\nOfficial GitHub Repository\nhttps://github.com/A-Adum/ChatPad\n\nConfiguration (UTF-8 JSON)\n" + configPath +
       L"\n\nDiagnostic log\n" + logPath + L"\n\nProfile import/export folder\n" + ProfilesDir() +
       L"\n\nExecutable\n" + exePath}
  };
  const float textWidth = std::max(1.0f, area.w - 50);
  float height = 0;
  std::vector<float> heights;
  for (const auto& section : sections) {
    const float h = ui.Measure(section.text, FontRole::Body, textWidth, true).height + 82;
    heights.push_back(h); height += h + 14;
  }
  const float offset = ui.BeginScroll(Hash("about.scroll"), area, height);
  float y = area.y - offset;
  size_t index = 0;
  for (const auto& section : sections) {
    Rect card{area.x, y, area.w - 10, heights[index]};
    ui.Card(Id2("about.section", index), card, false);
    Rect inner = card.inset(20);
    ui.Text(inner.CutTop(30), section.title, {FontRole::Heading});
    inner.CutTop(12);
    ui.Text(inner, section.text, {FontRole::Body, theme::kTextDim, Align::Left, false, true, false});
    y += heights[index++] + 14;
  }
  ui.EndScroll();
}
}  // namespace chatter::ui
