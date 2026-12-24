#include "ui/Pages.h"

#include <algorithm>
#include <bit>
#include <initializer_list>

#include "input/KeyNames.h"

namespace chatter::ui {
namespace {
struct Keycap {
  uint8_t vk;
  const wchar_t* label;
  float units = 1;
};

// A new key keeps the button's action settings; clearing forgets them.
void Assign(PageContext ctx, size_t index, uint32_t vk) {
  auto& action = ctx.config.settings().buttonMap[index];
  if (action.vk == vk) return;
  if (vk) action.vk = static_cast<uint8_t>(vk);
  else action = {};
  ctx.host.ConfigChanged(true);
}

// Fine steps where short presses matter, coarse ones further up.
int MsStep(int value) { return value < 10 ? 1 : value < 50 ? 5 : value < 200 ? 10 : 50; }

std::wstring ModeLabel(const ButtonAction& action) {
  switch (action.mode) {
    case MappingMode::Hold: return {};
    case MappingMode::Tap: return L" · Tap " + std::to_wstring(action.pressMs) + L" ms";
    case MappingMode::Toggle: return L" · Toggle";
    case MappingMode::Turbo: return L" · Turbo";
  }
  return {};
}
}  // namespace

void MappingPage::Draw(Context& ui, const Rect& body, PageContext& ctx, CalibrationPage& controller) {
  Rect area = body.inset(theme::kPagePadding);
  if (!controller.DrawTabs(ui, area, ctx, true)) return;
  auto& settings = ctx.config.settings();
  const auto& map = settings.buttonMap;
  const int style = settings.controllerNamingStyle;
  Rect enable = ui.FieldRow(area.CutTop(54), L"Send a key when I press a controller button",
      ctx.chat.testMode() ? L"Paused in Practice. Bindly won't send any keys or clicks."
                          : L"Only in Rocket League. Pauses while the wheel is open or a message is sending.", 42);
  if (ui.Toggle(Hash("map.enabled"), enable, &settings.mappingsEnabled)) ctx.host.ConfigChanged(true);
  area.CutTop(12);
  Rect list = area.CutLeft(std::min(278.0f, area.w * .30f));
  area.CutLeft(14);
  ui.VLine(area.x, area.y, area.bottom());
  area.CutLeft(16);

  ui.SectionHeading(list.CutTop(24), L"Controller button");
  ui.Text(list.CutTop(18), L"Press a button or select one below.", {FontRole::Small, theme::kTextDim});
  list.CutTop(8);
  constexpr float rowHeight = 34;
  constexpr auto scrollId = Hash("map.buttons");
  const auto buttons = ctx.hotkeys.GamepadButtons();
  const auto pressed = buttons & ~previous_;
  previous_ = buttons;
  if (std::has_single_bit(pressed) && !ctx.host.capturingBind() && !ctx.game.IsForeground()) {
    const auto it = std::find(kMappingButtons.begin(), kMappingButtons.end(), pressed);
    if (it != kMappingButtons.end()) {
      selected_ = static_cast<size_t>(it - kMappingButtons.begin());
      ui.ScrollTo(scrollId, std::max(0.0f, selected_ * rowHeight - list.h * .5f));
    }
  }
  const float offset = ui.BeginScroll(scrollId, list, rowHeight * map.size());
  for (size_t i = 0; i < map.size(); ++i) {
    Rect row{list.x, list.y + rowHeight * i - offset, list.w - 12, rowHeight - 2};
    if (row.bottom() < list.y || row.y > list.bottom()) continue;
    const auto bit = kMappingButtons[i];
    if (ui.Button(Id2("map.source", bit), row, L"", {.variant = ButtonVariant::Ghost, .active = i == selected_}))
      selected_ = i;
    ui.FillCircle(row.x + 10, row.cy(), 3, (buttons & bit) ? theme::kSuccess : theme::kBorderStrong);
    Rect text = row.insetLTRB(21, 0, 9, 0);
    Rect dest = text.CutRight(text.w * .51f);
    ui.Text(text, GamepadButtonSingleName(bit, style), {FontRole::BodyStrong, i == selected_ ? theme::kAccentText : theme::kText});
    ui.Text(dest, map[i].vk ? VkDisplayName(map[i].vk) + ModeLabel(map[i]) : L"—",
            {FontRole::SmallStrong, map[i].vk ? theme::kText : theme::kTextMuted, Align::Right});
  }
  ui.EndScroll();

  const uint32_t source = kMappingButtons[selected_];
  auto& action = settings.buttonMap[selected_];
  const auto current = action.vk;
  // The keyboard must remain reachable at minimum height and at high DPI.
  const float editorH = (action.mode == MappingMode::Tap || action.mode == MappingMode::Turbo) ? 554.0f : 516.0f;
  const float scroll = ui.BeginScroll(Hash("map.assignment"), area, editorH);
  area = {area.x, area.y - scroll, area.w - (area.h < editorH ? 12 : 0), editorH};
  Rect summary = area.CutTop(34);
  if (ui.Button(Hash("map.clear"), summary.CutRight(68).centeredV(28), L"Clear",
                {.variant = ButtonVariant::Outline, .enabled = current != 0})) Assign(ctx, selected_, 0);
  summary.CutRight(8);
  if (ui.Button(Hash("map.capture"), summary.CutRight(108).centeredV(28), L"Record key")) {
    ctx.host.BeginBindCapture([ctx, index = selected_](bool ok, Hotkey key) {
      if (!ok) return;
      if (key.isGamepad() || key.mods || VkStorageName(key.vk).empty()) {
        ctx.host.Toast(L"Press one keyboard key, or choose a button on screen.", ToastKind::Warning);
        return;
      }
      Assign(ctx, index, key.vk);
    });
  }
  const auto assignment = GamepadButtonSingleName(source, style) + L"   →   " +
                          (current ? VkDisplayName(current) : L"Unassigned");
  ui.Text(summary, assignment, {FontRole::Heading, theme::kText});
  const auto& status = ctx.hotkeys.status();
  const bool reserved = std::any_of(status.begin(), status.end(), [&](const auto& s) {
    return s.registered && (s.key == Hotkey{InputDevice::Gamepad, 0, 0, source} ||
                            (current && s.key == Hotkey{current}));
  });
  area.CutTop(6);
  static const std::vector<std::wstring> modes{L"Hold", L"Tap", L"Toggle", L"Turbo"};
  Rect modeRow = area.CutTop(38);
  ui.Text(modeRow.CutLeft(80).centeredV(28), L"Action", {FontRole::BodyStrong});
  int mode = static_cast<int>(action.mode);
  if (ui.Segmented(Hash("map.mode"), modeRow.CutLeft(std::min(320.0f, modeRow.w)).centeredV(32), &mode,
                   modes, current != 0)) {
    action.mode = static_cast<MappingMode>(mode);
    ClampButtonAction(action);
    ctx.host.ConfigChanged(true);
  }
  const bool timed = action.mode == MappingMode::Tap || action.mode == MappingMode::Turbo;
  if (timed) {
    Rect timing = area.CutTop(38);
    ui.Text(timing.CutLeft(80).centeredV(28), L"Press for", {FontRole::BodyStrong});
    int press = action.pressMs;
    if (ui.Stepper(Hash("map.press"), timing.CutLeft(130).centeredV(30), &press, kMinMappingPressMs,
                   kMaxMappingPressMs, MsStep(press), L" ms", current != 0)) {
      action.pressMs = static_cast<uint16_t>(press);
      ClampButtonAction(action);
      ctx.host.ConfigChanged(true);
    }
    if (action.mode == MappingMode::Turbo) {
      timing.CutLeft(18);
      ui.Text(timing.CutLeft(48).centeredV(28), L"Every", {FontRole::BodyStrong});
      int interval = action.intervalMs;
      if (ui.Stepper(Hash("map.interval"), timing.CutLeft(130).centeredV(30), &interval,
                     action.pressMs + 1, kMaxMappingIntervalMs, MsStep(interval), L" ms", current != 0)) {
        action.intervalMs = static_cast<uint16_t>(interval);
        ClampButtonAction(action);
        ctx.host.ConfigChanged(true);
      }
    }
  }
  std::wstring help;
  switch (action.mode) {
    case MappingMode::Hold: help = L"Hold to press, release to let go."; break;
    case MappingMode::Tap:
      help = L"Each button press sends one " + std::to_wstring(action.pressMs) +
             L" ms key press, however long you hold."; break;
    case MappingMode::Toggle: help = L"First press holds the key down, the next press releases it."; break;
    case MappingMode::Turbo:
      help = L"While held, presses the key for " + std::to_wstring(action.pressMs) + L" ms every " +
             std::to_wstring(action.intervalMs) + L" ms."; break;
  }
  ui.Text(area.CutTop(38), reserved ? L"Bindly already uses this button or key. Change the shortcut in Settings first."
                                   : help + L" Changes save automatically.",
          {FontRole::Small, reserved ? theme::kWarning : theme::kTextDim, Align::Left, true, true});

  auto row = [&](std::initializer_list<Keycap> keys) {
    constexpr float gap = 4;
    Rect strip = area.CutTop(36).centeredV(31);
    float units = 0;
    for (const auto& key : keys) units += key.units;
    const float unit = (strip.w + gap) / units;
    for (const auto& key : keys) {
      const float width = unit * key.units;
      Rect r{strip.x, strip.y, width - gap, strip.h};
      strip.x += width;
      const bool compact = r.w < 72;
      if (ui.Button(Id2("map.key", key.vk), r, compact ? L"" : key.label,
                    {.active = current == key.vk, .radius = 5, .tooltip = key.label}))
        Assign(ctx, selected_, key.vk);
      if (compact) ui.Text(r, key.label, {FontRole::SmallStrong, theme::kText, Align::Center});
    }
  };
  area.CutTop(12);
  ui.SectionHeading(area.CutTop(26), L"Mouse buttons");
  row({{VK_LBUTTON,L"Left click"}, {VK_RBUTTON,L"Right click"}, {VK_MBUTTON,L"Middle"},
       {VK_XBUTTON1,L"Mouse 4"}, {VK_XBUTTON2,L"Mouse 5"}});
  area.CutTop(14);
  ui.SectionHeading(area.CutTop(26), L"Keyboard");
  row({{VK_ESCAPE,L"Esc",1.3f}, {VK_F1,L"F1"}, {VK_F2,L"F2"}, {VK_F3,L"F3"}, {VK_F4,L"F4"},
       {VK_F5,L"F5"}, {VK_F6,L"F6"}, {VK_F7,L"F7"}, {VK_F8,L"F8"}, {VK_F9,L"F9"},
       {VK_F10,L"F10"}, {VK_F11,L"F11"}, {VK_F12,L"F12"}});
  row({{'1',L"1"}, {'2',L"2"}, {'3',L"3"}, {'4',L"4"}, {'5',L"5"}, {'6',L"6"}, {'7',L"7"},
       {'8',L"8"}, {'9',L"9"}, {'0',L"0"}, {VK_BACK,L"Backspace",2.5f}});
  row({{VK_TAB,L"Tab",1.5f}, {'Q',L"Q"}, {'W',L"W"}, {'E',L"E"}, {'R',L"R"}, {'T',L"T"},
       {'Y',L"Y"}, {'U',L"U"}, {'I',L"I"}, {'O',L"O"}, {'P',L"P"}, {VK_DELETE,L"Del",1.2f}});
  row({{VK_CAPITAL,L"Caps",1.6f}, {'A',L"A"}, {'S',L"S"}, {'D',L"D"}, {'F',L"F"}, {'G',L"G"},
       {'H',L"H"}, {'J',L"J"}, {'K',L"K"}, {'L',L"L"}, {VK_RETURN,L"Enter",2.1f}});
  row({{VK_LSHIFT,L"L Shift",2}, {'Z',L"Z"}, {'X',L"X"}, {'C',L"C"}, {'V',L"V"}, {'B',L"B"},
       {'N',L"N"}, {'M',L"M"}, {VK_RSHIFT,L"R Shift",2}, {VK_UP,L"↑"}});
  row({{VK_LCONTROL,L"L Ctrl",1.5f}, {VK_LMENU,L"L Alt",1.4f}, {VK_SPACE,L"Space",3.1f},
       {VK_RMENU,L"R Alt",1.4f}, {VK_RCONTROL,L"R Ctrl",1.5f}, {VK_LEFT,L"←"}, {VK_DOWN,L"↓"}, {VK_RIGHT,L"→"}});
  area.CutTop(12);
  ui.Text(area.CutTop(32), L"The original controller input still reaches the game. Unbind it there if both actions fire.",
          {FontRole::Small, theme::kTextDim, Align::Left, false, true});
  ui.EndScroll();
}
}  // namespace chatter::ui
