#include "ui/Pages.h"

#include <algorithm>
#include "core/PathUtil.h"

namespace chatter::ui {
void AboutPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(36), L"About Chatter", {FontRole::Title});
  ui.Text(area.CutTop(30), L"A small, external quick-chat companion for Rocket League.", {FontRole::Body, theme::kTextDim});
  area.CutTop(14);
  const std::wstring configPath = ConfigPath();
  const std::wstring logPath = LogPath();
  const std::wstring exePath = ExecutablePath();
  struct Section { const wchar_t* title; std::wstring text; };
  const Section sections[] = {
      {L"External input, not game integration",
       L"Chatter is a standalone native Windows application. A deliberate configured hotkey opens your chosen chat channel, types your message, then presses Enter through Windows SendInput. It does not inject code, hook Rocket League, inspect or modify game memory, or read or edit game files."},
      {L"Foreground safety is mandatory",
       L"Real output requires RocketLeague.exe to be the foreground application. Chatter checks focus during output and aborts if it changes. It never brings the game forward or sends into a background game window. Cooldowns and the emergency cancel bind help prevent unwanted repeated messages."},
      {L"What Chatter cannot know",
       L"There is no game-state or chat-box access. Chatter cannot tell whether you are in a match, menu, replay, or an already-open chat box, and it cannot verify that a message arrived. Only activate a bind when the game is ready for chat. Configure the channel keys to match your in-game settings."},
      {L"Compatibility and rules",
       L"Keyboard layouts, game input handling, elevated processes and Windows security can affect synthetic input. Auto mode uses layout-aware keys with Unicode fallback; some game characters may still be unsupported. Test mode proves local sequencing, not game compatibility. Chatter is not affiliated with Psyonix or Epic Games and makes no anti-cheat or account-safety guarantees. Follow the game and tournament rules."},
      {L"Hotkeys and privacy",
       L"Keyboard shortcuts use Windows global hotkey registration. Extra mouse-button binds use an external Windows mouse hook; a temporary capture hook exists only while you explicitly set a bind. None of these hooks run inside the game. Raw captured keystrokes are not logged. Configuration and diagnostics are local; configuration contains your saved message text."},
      {L"Internal test mode",
       L"Enable it deliberately on the Test page. Hotkeys and Simulate buttons then write only to Chatter’s internal test buffer, without synthetic keyboard input or clipboard use. Dashboard cards open editors and never send messages. Turn test mode off before using hotkeys in the game."},
      {L"Version and local files",
       L"Chatter 1.0.0 · Native C++20 / Win32\nConfiguration schema: " + std::to_wstring(ctx.config.config().version) +
       L"\n\nConfiguration (UTF-8 JSON)\n" + configPath + L"\n\nDiagnostic log\n" + logPath +
       L"\n\nProfile import/export folder\n" + ProfilesDir() + L"\n\nExecutable\n" + exePath}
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
