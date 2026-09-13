#include <algorithm>
#include "ui/Pages.h"
#include "config/Serialize.h"
#include "input/KeyNames.h"

namespace chatter::ui {
void SettingsPage::Draw(Context& ui, const Rect& body, PageContext& ctx) {
  const bool modal = confirmReset_;
  if (modal) ui.BeginInert();
  Rect area = body.inset(theme::kPagePadding);
  ui.Text(area.CutTop(32), L"Settings", {FontRole::Title});
  ui.Text(area.CutTop(30), L"Match your in-game chat keys, then tune timing in the internal test bench.", {FontRole::Body, theme::kTextDim});
  area.CutTop(14);
  auto& settings = ctx.config.settings();
  const float offset = ui.BeginScroll(Hash("settings.scroll"), area, 2492);
  float y = area.y - offset;
  auto section = [&](std::wstring_view title) {
    ui.SectionLabel({area.x, y, area.w - 10, 34}, title); y += 40;
  };
  auto row = [&](std::wstring_view title, std::wstring_view description, float width = 174) {
    Rect control = ui.SettingRow({area.x, y, area.w - 10, 72}, title, description, width);
    y += 82;
    return control.centeredV(32);
  };
  auto toggle = [&](const char* id, const wchar_t* title, const wchar_t* description, bool& value, bool rebind = false) {
    if (ui.Toggle(Hash(id), row(title, description, 44), &value)) ctx.host.ConfigChanged(rebind);
  };
  auto number = [&](const char* id, const wchar_t* title, const wchar_t* description, int& value, int low, int high, int step, const wchar_t* suffix) {
    if (ui.Stepper(Hash(id), row(title, description), &value, low, high, step, suffix)) {
      ClampSettings(settings);
      ctx.host.ConfigChanged(false);
    }
  };
  auto bind = [&](int kind, const wchar_t* title, const wchar_t* description, const Hotkey& key) {
    Rect control = row(title, description, 232);
    ui.Text(control.CutLeft(136), HotkeyDisplay(key), {FontRole::Small, theme::kTextDim});
    control.CutLeft(8);
    if (ui.Button(Id2("settings.bind", kind), control, ctx.host.capturingBind() ? L"Waiting…" : L"Set bind", {.enabled = !ctx.host.capturingBind()})) {
      auto* config = &ctx.config;
      auto* host = &ctx.host;
      ctx.host.BeginBindCapture([config, host, kind](bool captured, Hotkey capturedKey) {
        if (!captured) return;
        auto& model = config->settings();
        if (kind == 4) {
          for (const auto& profile : config->config().profiles) {
            for (const auto& slot : profile.slots) {
              if (slot.bind.valid() && slot.bind == capturedKey) {
                host->Toast(L"Cancel must not share a bind with any slot, including disabled slots.", ToastKind::Warning);
                return;
              }
            }
          }
        }
        if (kind == 1) model.allChatKey = capturedKey;
        else if (kind == 2) model.teamChatKey = capturedKey;
        else if (kind == 3) model.partyChatKey = capturedKey;
        else model.cancelHotkey = capturedKey;
        host->ConfigChanged(true);
      });
    }
  };
  section(L"SAFETY & ACTIVATION");
  toggle("settings.master", L"Enable quick chats", L"Master switch for all user-triggered messages.", settings.quickChatEnabled, true);
  bool foreground = true;
  ui.Toggle(Hash("settings.foreground"), row(L"Require Rocket League foreground · Locked on", L"No background sending. Focus loss cancels output; the app never steals focus.", 44), &foreground, false);
  bind(4, L"Emergency cancel", L"Abort typing and discard queued messages. Escape cancels bind capture.", settings.cancelHotkey);
  number("settings.global", L"Global cooldown", L"Minimum spacing between message activations.", settings.globalCooldownMs, 250, 60000, 50, L" ms");
  number("settings.permessage", L"Per-message cooldown", L"Additional protection against repeating the same slot.", settings.perMessageCooldownMs, 500, 300000, 100, L" ms");
  toggle("settings.queue", L"Queue messages while busy", L"Off is safer: a busy sender rejects additional activations.", settings.queueMessages);
  number("settings.queue.length", L"Maximum queue length", L"Only used when queuing is enabled; no automatic messages.", settings.maxQueueLength, 1, 20, 1, L"");
  number("settings.length", L"Maximum message length", L"Longer messages must be shortened before they can send.", settings.maxMessageLength, 1, 500, 10, L" chars");
  section(L"CONTROLLER SUPPORT");
  int padCount = ctx.hotkeys.ConnectedGamepadCount();
  std::wstring padName = ctx.hotkeys.ConnectedGamepadName();
  std::wstring padStatus;
  if (padCount > 0) {
    padStatus = !padName.empty() ? (padName + L" (Connected)") : (std::to_wstring(padCount) + L" connected");
  } else {
    padStatus = L"No gamepads detected (SDL2 auto-detects PS5/PS4/Xbox/Switch on plug-in)";
  }
  Rect padRow = row(L"Controller status", padStatus.c_str(), 100);
  ui.Badge(padRow, padCount > 0 ? L"Connected" : L"Standby",
           padCount > 0 ? theme::kSuccess : theme::kSurface,
           padCount > 0 ? theme::kTextOnAccent : theme::kTextDim);
  section(L"IN-GAME CHAT KEYS");
  bind(1, L"All chat", L"Must match the All Chat binding in Rocket League.", settings.allChatKey);
  bind(2, L"Team chat", L"Must match the Team Chat binding in Rocket League.", settings.teamChatKey);
  bind(3, L"Party chat", L"Must match the Party Chat binding in Rocket League.", settings.partyChatKey);
  section(L"TYPING & TIMING");
  int typing = settings.typingMode == TypingMode::Unicode ? 1 : 0;
  static const std::vector<std::wstring> modes{L"Auto", L"Unicode"};
  if (ui.Dropdown(Hash("settings.typing"), row(L"Typing mode", L"Auto uses the keyboard layout with Unicode fallback; Unicode sends text directly."), &typing, modes)) {
    settings.typingMode = typing == 1 ? TypingMode::Unicode : TypingMode::Auto;
    ctx.host.ConfigChanged(false);
  }
  number("settings.char", L"Character delay", L"Base pause between characters; slower can be more reliable.", settings.charDelayMs, 0, 1000, 1, L" ms");
  toggle("settings.randomize", L"Randomize typing delay", L"Varies character pacing only; does not automate or evade detection.", settings.randomizeTyping);
  number("settings.jitter", L"Character delay variation", L"Symmetric percentage around the base delay when randomization is enabled.", settings.charJitterPercent, 0, 100, 5, L" %");
  number("settings.open", L"Chat-open delay", L"Wait after pressing the channel key before typing text.", settings.chatOpenDelayMs, 20, 5000, 10, L" ms");
  number("settings.send", L"Pre-send delay", L"Wait after the final character before pressing Enter.", settings.sendDelayMs, 20, 5000, 10, L" ms");
  section(L"WINDOWS & TRAY");
  bool startup = ctx.host.startWithWindowsActive();
  if (ui.Toggle(Hash("settings.startup"), row(L"Start with Windows", L"Launch Chatter when you sign in to this Windows account.", 44), &startup)) {
    ctx.host.ApplyStartWithWindows(startup);
    settings.startWithWindows = ctx.host.startWithWindowsActive();
    ctx.host.ConfigChanged(false);
  }
  toggle("settings.minimized", L"Start minimized", L"Begin in the system tray instead of opening the window.", settings.startMinimized);
  toggle("settings.tray", L"Minimize to tray", L"Keep hotkeys available when the main window is hidden.", settings.minimizeToTray);
  toggle("settings.notify", L"Notify on send", L"Show a tray notification when a message completes.", settings.notifyOnSend);
  section(L"DIAGNOSTICS");
  number("settings.detect", L"Game detection interval", L"Rescan RocketLeague.exe only. Foreground safety is checked during every send.", settings.detectIntervalMs, 100, 10000, 100, L" ms");
  toggle("settings.logging", L"Write diagnostic log", L"Local diagnostics help explain blocked activations and input failures.", settings.logToFile);
  int level = settings.logLevel;
  static const std::vector<std::wstring> levels{L"Trace", L"Debug", L"Info", L"Warning", L"Error"};
  if (ui.Dropdown(Hash("settings.loglevel"), row(L"Log level", L"Select the minimum diagnostic severity written to the local log."), &level, levels)) {
    settings.logLevel = level;
    ctx.host.ConfigChanged(false);
  }
  if (ui.Button(Hash("settings.reset"), {area.x, y + 8, 180, 36}, L"Reset settings…", {.variant = ButtonVariant::Danger})) { confirmReset_ = true; ui.ClearFocus(); }
  ui.EndScroll();
  if (modal) ui.EndInert();
  if (!modal) return;
  ui.DimBackground();
  const float width = std::min(500.0f, body.w - 40);
  Rect dialog{body.cx() - width / 2, body.cy() - 130, width, 260};
  ui.Card(Hash("settings.reset.modal"), dialog, false);
  Rect inner = dialog.inset(24);
  ui.Text(inner.CutTop(38), L"Reset settings?", {FontRole::Heading});
  ui.Text(inner.CutTop(108), L"Restore default timing, chat keys, safety and Windows behavior. Your profiles, slot names, messages and binds are kept. Start with Windows will be turned off.",
          {FontRole::Body, theme::kTextDim, Align::Left, true, true});
  Rect buttons = inner.CutBottom(36);
  if (ui.Button(Hash("settings.reset.cancel"), buttons.CutLeft(110), L"Cancel")) confirmReset_ = false;
  if (ui.Button(Hash("settings.reset.confirm"), buttons.CutRight(152), L"Reset settings", {.variant = ButtonVariant::Danger})) {
    ctx.chat.CancelCurrent(false);
    settings = Settings{};
    ctx.host.ApplyStartWithWindows(false);
    settings.startWithWindows = ctx.host.startWithWindowsActive();
    ClampSettings(settings);
    ctx.host.ConfigChanged(true);
    ctx.host.Toast(L"Settings restored; profiles were preserved.", ToastKind::Success);
    confirmReset_ = false;
    ui.ClearFocus();
  }
}
}  // namespace chatter::ui
