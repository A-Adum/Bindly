// Bindly - Flipkit mechanics trainer page. Private builds only (BINDLY_FLIPKIT).
#include "ui/Pages.h"

#ifdef BINDLY_FLIPKIT

#include <windows.h>

#include <algorithm>
#include <bit>

#include "input/KeyNames.h"
#include "mechanics/Mechanics.h"

namespace chatter::ui {
namespace mk = chatter::mechanics;
namespace {

constexpr float kListWidth = 214;
constexpr float kMoveRow = 56;
constexpr float kStepRow = 36;
constexpr float kTimelineHeight = 184;
constexpr float kInspectorHeight = 268;
constexpr uint64_t kPreviewSlowdown = 4;  // quarter speed
constexpr uint32_t kMouseButtons[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};

TextStyle Style(FontRole font, D2D1_COLOR_F color = theme::kText, Align align = Align::Left) {
  return {font, color, align, true, false, true};
}
TextStyle Wrapped(FontRole font, D2D1_COLOR_F color = theme::kTextDim) {
  return {font, color, Align::Left, false, true, false};
}

D2D1_COLOR_F LaneColor(int action) {
  if (action == mk::Jump) return theme::kTeam;
  if (action == mk::Boost) return theme::kAll;
  if (action == mk::RollLeft || action == mk::RollRight) return theme::kParty;
  return theme::kAccent;
}

bool IsMouse(uint32_t vk) {
  return std::find(std::begin(kMouseButtons), std::end(kMouseButtons), vk) != std::end(kMouseButtons);
}

bool Down(uint32_t vk) { return (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0; }

std::wstring TriggerSummary(const mk::Move& m, int naming) {
  const std::wstring left = mk::TriggerLabel(m.trigger[0], naming);
  if (!m.mirror) return left.empty() ? L"Unbound" : left;
  const std::wstring right = mk::TriggerLabel(m.trigger[1], naming);
  if (left.empty() && right.empty()) return L"Unbound";
  return L"L " + (left.empty() ? std::wstring(L"\u2014") : left) + L"   \u00b7   R " +
         (right.empty() ? std::wstring(L"\u2014") : right);
}

float WrappedHeight(Context& ui, std::wstring_view text, FontRole font, float width) {
  return ui.Measure(text, font, width, true).height + 4;
}

}  // namespace

void MechanicsPage::OnLeave() {
  previewing_ = false;
  if (modal_ == Modal::Capture) modal_ = Modal::None;
}

void MechanicsPage::Pick(size_t index) {
  index_ = index;
  side_ = 0;
  selected_ = 0;
  previewing_ = false;
}

void MechanicsPage::OpenModal(Context& ui, Modal modal) {
  modal_ = modal;
  warning_.clear();
  previewing_ = false;
  ui.ClearFocus();
  ui.RequestRepaint();
}

void MechanicsPage::OpenCapture(Context& ui, int listen, mk::Trainer& trainer) {
  (void)trainer;
  listen_ = listen;
  for (uint32_t vk = 1; vk < 256; ++vk) heldAtOpen_[vk] = Down(vk);
  padAtOpen_ = ~0u;  // the first poll records what is already held
  OpenModal(ui, Modal::Capture);
}

void MechanicsPage::SetDuration(int ms, PageContext& ctx, mk::Trainer& trainer) {
  auto& move = trainer.config().moves[index_];
  auto& step = move.steps[static_cast<size_t>(selected_)];
  const int limit = std::min(mk::kMaxStepMs, mk::kMaxSequenceMs - mk::SequenceMs(move) + step.ms);
  if (ms < mk::kMinStepMs || ms > limit) {
    ctx.host.Toast(L"This step can last 10 to " + std::to_wstring(limit) + L" ms.", ToastKind::Warning);
    return;
  }
  if (ms == step.ms) return;
  step.ms = ms;
  trainer.Changed();
}

// ----------------------------------------------------------------- frame --

void MechanicsPage::Draw(Context& ui, const Rect& body, PageContext& ctx, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  index_ = std::min(index_, cfg.moves.size() - 1);
  const bool modal = modalOpen();
  if (modal) ui.BeginInert();
  Rect area = body.inset(theme::kPagePadding);
  DrawHeader(ui, area, ctx, trainer);
  if (!modal && tab_ == 0 && !ui.keyboardFocus()) {
    auto& move = cfg.moves[index_];
    if (ui.ConsumeKey(VK_UP)) selected_ = std::max(0, selected_ - 1), previewing_ = false;
    if (ui.ConsumeKey(VK_DOWN)) selected_ = std::min(int(move.steps.size()) - 1, selected_ + 1), previewing_ = false;
    if (ui.ConsumeKey(VK_LEFT)) SetDuration(move.steps[static_cast<size_t>(selected_)].ms - 1, ctx, trainer);
    if (ui.ConsumeKey(VK_RIGHT)) SetDuration(move.steps[static_cast<size_t>(selected_)].ms + 1, ctx, trainer);
    if (ui.ConsumeKey(VK_SPACE)) {
      previewing_ = !previewing_;
      previewStart_ = GetTickCount64();
    }
  }
  switch (tab_) {
    case 0: DrawEditor(ui, area, ctx, trainer); break;
    case 1: DrawBinds(ui, area, trainer); break;
    default: DrawSetup(ui, area, ctx, trainer); break;
  }
  if (modal) {
    ui.EndInert();
    DrawModal(ui, body, ctx, trainer);
  }
}

void MechanicsPage::DrawHeader(Context& ui, Rect& area, PageContext& ctx, mk::Trainer& trainer) {
  const mk::RunInfo info = trainer.Status();
  Rect bar = area.CutTop(theme::kControlHeight + 4);
  static const std::vector<std::wstring> tabs = {L"Mechanics", L"Game binds", L"Setup"};
  if (ui.Segmented(Hash("mech.tabs"), bar.CutLeft(std::min(330.0f, bar.w * 0.45f)), &tab_, tabs)) {
    previewing_ = false;
    ui.ClearFocus();
  }
  Rect arm = bar.CutRight(150);
  if (ui.Button(Hash("mech.arm"), arm, info.armed ? L"Disarm" : L"Arm session",
                {.variant = info.armed ? ButtonVariant::Danger : ButtonVariant::Primary,
                 .icon = info.armed ? icon::kStop : icon::kBolt,
                 .tooltip = info.armed ? L"Stop playback (F12 works in game)" : L"Allow playback in Free Play or online matches"})) {
    if (info.armed) trainer.Disarm();
    else OpenModal(ui, Modal::Arm);
  }
  bar.CutRight(12);
  const D2D1_COLOR_F dot = info.armed ? (info.ready ? theme::kSuccess : theme::kWarning) : theme::kTextMuted;
  Rect state = bar.CutRight(std::min(220.0f, std::max(0.0f, bar.w - 8)));
  ui.StatusDot(state.x + 6, state.cy(), dot);
  ui.Text(state.insetLTRB(18, 0, 0, 0), info.armed ? (info.ready ? L"Ready" : L"Waiting") : L"Disarmed",
          Style(FontRole::BodyStrong));
  area.CutTop(6);
  const bool fault = trainer.saveFault();
  // Bindly's own shortcuts can change after a trigger was set, or arrive with an import.
  const std::wstring conflict = info.armed ? std::wstring() : mk::BindlyConflicts(trainer.config(), ctx.config.settings());
  ui.Text(area.CutTop(20),
          fault               ? std::wstring(L"Changes couldn't be saved to mechanics.json. Check the Bindly log.")
          : !conflict.empty() ? conflict + L" Pick another trigger before arming."
                              : info.state + L"   \u00b7   " + info.last,
          Style(FontRole::Small, fault || !conflict.empty() ? theme::kWarning : theme::kTextDim));
  area.CutTop(8);
  if (!trainer.notice().empty()) {
    const float width = area.w - 140;
    const float height = std::max(44.0f, WrappedHeight(ui, trainer.notice(), FontRole::Small, width) + 20);
    Rect banner = area.CutTop(height);
    ui.FillRound(banner, theme::kRadiusCard, theme::kWarningSoft);
    Rect inner = banner.inset(12, 10);
    if (ui.Button(Hash("mech.notice"), inner.CutRight(96).centeredV(theme::kControlHeight), L"Dismiss",
                  {.variant = ButtonVariant::Ghost}))
      trainer.ClearNotice();
    ui.Text(inner, trainer.notice(), Wrapped(FontRole::Small, theme::kText));
    area.CutTop(10);
  }
}

// ---------------------------------------------------------------- editor --

void MechanicsPage::DrawMoveList(Context& ui, Rect area, PageContext& ctx, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  const int naming = ctx.config.settings().controllerNamingStyle;
  Rect add = area.CutBottom(40);
  if (ui.Button(Hash("mech.new"), add, L"New sequence",
                {.enabled = cfg.moves.size() < mk::kMaxMoves, .icon = icon::kAdd,
                 .tooltip = L"Up to four custom sequences"})) {
    const size_t index = cfg.moves.size();
    cfg.moves.push_back(mk::CustomMove(index));
    Pick(index);
    trainer.Changed();
  }
  area.CutBottom(8);
  const float y = area.y - ui.BeginScroll(Hash("mech.moves"), area, kMoveRow * cfg.moves.size());
  for (size_t i = 0; i < cfg.moves.size(); ++i) {
    const auto& m = cfg.moves[i];
    Rect row{area.x, y + kMoveRow * i, area.w - 10, kMoveRow - 4};
    if (ui.Card(Id2("mech.move", i), row, true, i == index_)) Pick(i);
    Rect text = row.inset(12, 8);
    ui.Text(text.CutTop(20), m.name, Style(FontRole::BodyStrong, i == index_ ? theme::kAccentText : theme::kText));
    ui.Text(text, TriggerSummary(m, naming), Style(FontRole::Small, theme::kTextDim));
  }
  ui.EndScroll();
}

void MechanicsPage::DrawEditor(Context& ui, Rect area, PageContext& ctx, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  DrawMoveList(ui, area.CutLeft(kListWidth), ctx, trainer);
  area.CutLeft(16);
  auto& move = cfg.moves[index_];
  if (!move.mirror) side_ = 0;
  selected_ = std::clamp(selected_, 0, int(move.steps.size()) - 1);
  const int total = mk::SequenceMs(move);
  int previewAt = -1;
  if (previewing_) {
    previewAt = int((GetTickCount64() - previewStart_) / kPreviewSlowdown);
    if (previewAt >= total) {
      previewing_ = false;
      selected_ = 0;
      previewAt = -1;
    } else {
      int t = previewAt;
      for (size_t j = 0; j < move.steps.size(); ++j) {
        if (t < move.steps[j].ms) {
          selected_ = int(j);
          break;
        }
        t -= move.steps[j].ms;
      }
      ui.RequestRepaint();
    }
  }
  const float width = area.w - 14;
  const float noteWidth = width - 32;
  const float notesHeight = 86 + WrappedHeight(ui, move.setup, FontRole::Small, noteWidth) +
                            WrappedHeight(ui, move.tip, FontRole::Small, noteWidth);
  const float stepsHeight = 70 + kStepRow * move.steps.size();  // insets, heading row and gap
  const float content = 58 + 48 + kTimelineHeight + 14 + stepsHeight + 14 + kInspectorHeight + 14 + notesHeight;
  const float top = area.y - ui.BeginScroll(Hash("mech.editor"), area, content);
  Rect col{area.x, top, width, content};

  ui.Text(col.CutTop(30), move.name, Style(FontRole::Title));
  ui.Text(col.CutTop(22), move.description, Style(FontRole::Small, theme::kTextDim));
  col.CutTop(6);

  // Side, trigger and preview.
  Rect row = col.CutTop(theme::kControlHeight + 4);
  const int naming = ctx.config.settings().controllerNamingStyle;
  if (move.mirror) {
    static const std::vector<std::wstring> sides = {L"Left", L"Right"};
    if (ui.Segmented(Hash("mech.side"), row.CutLeft(150), &side_, sides)) previewing_ = false;
    row.CutLeft(10);
  }
  const Hotkey& trigger = move.trigger[static_cast<size_t>(side_)];
  if (ui.Button(Hash("mech.trigger"), row.CutLeft(180),
                trigger.valid() ? L"Trigger   " + mk::TriggerLabel(trigger, naming) : std::wstring(L"Set trigger"),
                {.variant = trigger.valid() ? ButtonVariant::Secondary : ButtonVariant::Primary,
                 .icon = icon::kKeyboard,
                 .tooltip = L"A spare key, mouse button or controller button"}))
    OpenCapture(ui, -1, trainer);
  if (trigger.valid()) {
    row.CutLeft(6);
    if (ui.IconButton(Hash("mech.trigger.clear"), row.CutLeft(theme::kControlHeight + 4), icon::kClose,
                      {.variant = ButtonVariant::Ghost, .tooltip = L"Clear this trigger"})) {
      move.trigger[static_cast<size_t>(side_)] = {};
      trainer.Changed();
    }
  }
  if (ui.Button(Hash("mech.preview"), row.CutRight(150), previewing_ ? L"Stop preview" : L"Preview  0.25\u00d7",
                {.icon = previewing_ ? icon::kStop : icon::kPlay,
                 .tooltip = L"Animates the timeline here. Nothing is sent (Space)"})) {
    previewing_ = !previewing_;
    previewStart_ = GetTickCount64();
  }
  col.CutTop(12);

  DrawTimeline(ui, col.CutTop(kTimelineHeight), area, move, previewAt);
  col.CutTop(14);
  DrawSteps(ui, col.CutTop(stepsHeight), ctx, trainer);
  col.CutTop(14);
  DrawInspector(ui, col.CutTop(kInspectorHeight), ctx, trainer);
  col.CutTop(14);

  Rect notes = col.CutTop(notesHeight);
  ui.Panel(notes);
  notes = notes.inset(16, 14);
  ui.Text(notes.CutTop(20), L"STARTING POSITION", Style(FontRole::Caption, theme::kSuccess));
  ui.Text(notes.CutTop(WrappedHeight(ui, move.setup, FontRole::Small, notes.w)), move.setup, Wrapped(FontRole::Small));
  notes.CutTop(10);
  ui.Text(notes.CutTop(20), L"TUNING TIP", Style(FontRole::Caption, theme::kWarning));
  ui.Text(notes, move.tip, Wrapped(FontRole::Small));
  ui.EndScroll();
}

void MechanicsPage::DrawTimeline(Context& ui, Rect area, const Rect& view, const mk::Move& move, int previewAt) {
  ui.Panel(area);
  Rect inner = area.inset(16, 12);
  const int total = std::max(1, mk::SequenceMs(move));
  Rect title = inner.CutTop(24);
  ui.Text(title, L"Input timeline", Style(FontRole::Heading));
  ui.Text(title, std::to_wstring(mk::SequenceMs(move)) + L" ms", Style(FontRole::Mono, theme::kTextDim, Align::Right));
  inner.CutTop(8);
  Rect axis = inner.CutBottom(18);
  constexpr float labelWidth = 92;
  Rect lanesArea = inner;
  Rect plot = lanesArea;
  plot.CutLeft(labelWidth);
  const auto x = [&](int ms) { return plot.x + plot.w * float(ms) / float(total); };

  int used = 0;
  for (const auto& s : move.steps) used |= mk::Mirrored(s.mask, side_ != 0);
  const int lanes = std::popcount(static_cast<unsigned>(used));

  // Step columns: the selection, and a click target for each step.
  const auto& in = ui.input();
  int start = 0;
  for (size_t j = 0; j < move.steps.size(); ++j) {
    const Rect column{x(start), plot.y, std::max(1.0f, x(start + move.steps[j].ms) - x(start)), plot.h};
    if (int(j) == selected_) ui.FillRect(column, theme::kAccentSoft);
    else if (column.contains(in.mouseX, in.mouseY) && view.contains(in.mouseX, in.mouseY)) ui.FillRect(column, theme::kHover);
    if (in.leftPressed && ui.interactive() && column.contains(in.mouseX, in.mouseY) && view.contains(in.mouseX, in.mouseY)) {
      selected_ = int(j);
      previewing_ = false;
      ui.RequestRepaint();
    }
    start += move.steps[j].ms;
  }
  for (int q = 0; q <= 4; ++q) {
    const float at = plot.x + plot.w * q / 4.0f;
    ui.VLine(at, plot.y, plot.bottom(), theme::kDivider);
    const Rect label{q == 0 ? at : q == 4 ? at - 70 : at - 35, axis.y, 70, axis.h};
    ui.Text(label, std::to_wstring((total * q + 2) / 4) + (q == 4 ? L" ms" : L""),
            Style(FontRole::MonoSmall, theme::kTextMuted, q == 0 ? Align::Left : q == 4 ? Align::Right : Align::Center));
  }
  if (!lanes) {
    ui.Text(plot, L"Select a held control to start.", Style(FontRole::Body, theme::kTextDim, Align::Center));
  } else {
    const float rowHeight = std::min(26.0f, lanesArea.h / lanes);
    float y = lanesArea.y + (lanesArea.h - rowHeight * lanes) / 2;
    for (int a = 0; a < mk::kActionCount; ++a) {
      if (!(used & (1 << a))) continue;
      ui.Text({lanesArea.x, y, labelWidth - 8, rowHeight}, mk::ActionLabel(a), Style(FontRole::Small, theme::kTextDim));
      ui.HLine(plot.x, plot.right(), y + rowHeight / 2, theme::kDivider);
      int t = 0;
      for (const auto& s : move.steps) {
        if (mk::Mirrored(s.mask, side_ != 0) & (1 << a)) {
          const float h = std::min(12.0f, rowHeight - 6);
          const float w = std::max(2.0f, x(t + s.ms) - x(t) - 1);
          ui.FillRound({x(t), y + (rowHeight - h) / 2, w, h}, std::min(w / 2, 3.0f), LaneColor(a));
        }
        t += s.ms;
      }
      y += rowHeight;
    }
  }
  // Playhead: the preview position, or the start of the selected step.
  int head = 0;
  for (int j = 0; j < selected_; ++j) head += move.steps[static_cast<size_t>(j)].ms;
  const float px = x(previewAt >= 0 ? previewAt : head);
  ui.Line(px, plot.y, px, plot.bottom(), theme::kText, 1.5f);
}

void MechanicsPage::DrawSteps(Context& ui, Rect area, PageContext& ctx, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  auto& move = cfg.moves[index_];
  const bool custom = index_ >= mk::kFactoryMoves;
  ui.Panel(area);
  Rect inner = area.inset(16, 12);
  Rect head = inner.CutTop(theme::kControlHeight);
  ui.Text(head.CutLeft(70), L"Steps", Style(FontRole::Heading));
  ui.Text(head.CutLeft(90), std::to_wstring(move.steps.size()) + (move.steps.size() == 1 ? L" step" : L" steps"),
          Style(FontRole::Small, theme::kTextMuted));
  if (ui.Button(Hash("mech.reset"), head.CutRight(96), custom ? L"Delete" : L"Reset",
                {.variant = custom ? ButtonVariant::Danger : ButtonVariant::Secondary,
                 .tooltip = custom ? L"Delete this sequence and its triggers"
                                   : L"Restore the built-in timings. Triggers stay assigned"}))
    OpenModal(ui, Modal::Reset);
  if (custom) {
    head.CutRight(8);
    if (ui.Button(Hash("mech.drop"), head.CutRight(96), L"Remove", {.enabled = move.steps.size() > 1})) {
      const mk::Move before = move;
      move.steps.erase(move.steps.begin() + selected_);
      for (size_t j = 0; j < move.steps.size(); ++j) move.steps[j].name = mk::StepName(j);
      if (!mk::Validate(cfg).empty()) {
        move = before;
        ctx.host.Toast(L"Clear the trigger before removing the last control.", ToastKind::Warning);
      } else {
        selected_ = std::min(selected_, int(move.steps.size()) - 1);
        trainer.Changed();
      }
    }
    head.CutRight(8);
    const bool room = move.steps.size() < mk::kMaxSteps && mk::SequenceMs(move) + mk::kMinStepMs <= mk::kMaxSequenceMs;
    if (ui.Button(Hash("mech.add"), head.CutRight(80), L"Add",
                  {.enabled = room, .icon = icon::kAdd, .tooltip = L"Up to 20 steps and 5 seconds"})) {
      move.steps.push_back({mk::StepName(move.steps.size()), std::min(80, mk::kMaxSequenceMs - mk::SequenceMs(move)), 0});
      selected_ = int(move.steps.size()) - 1;
      trainer.Changed();
    }
  }
  inner.CutTop(10);
  const auto& binds = cfg.binds;
  for (size_t j = 0; j < move.steps.size(); ++j) {
    const auto& s = move.steps[j];
    const bool selected = int(j) == selected_;
    Rect r = inner.CutTop(kStepRow - 2);
    inner.CutTop(2);
    if (ui.Card(Id2("mech.step", j), r, true, selected)) {
      selected_ = int(j);
      previewing_ = false;
    }
    Rect line = r.inset(10, 0);
    ui.Text(line.CutLeft(30), (j < 9 ? L"0" : L"") + std::to_wstring(j + 1),
            Style(FontRole::Mono, selected ? theme::kAccentText : theme::kTextMuted));
    ui.Text(line.CutRight(76), std::to_wstring(s.ms) + L" ms", Style(FontRole::Mono, theme::kTextDim, Align::Right));
    ui.Text(line.CutLeft(std::min(150.0f, line.w * 0.35f)), s.name, Style(FontRole::BodyStrong));
    const int mask = mk::Mirrored(s.mask, side_ != 0);
    if (!mask) ui.Text(line, L"Release", Style(FontRole::Small, theme::kTextMuted));
    float bx = line.x;
    for (int a = 0; a < mk::kActionCount; ++a) {
      if (!(mask & (1 << a))) continue;
      const std::wstring label = VkDisplayName(binds[a]);
      const float w = ui.BadgeWidth(label);
      if (bx + w > line.right()) {
        ui.Text({bx, line.y, 20, line.h}, L"\u2026", Style(FontRole::Small, theme::kTextDim));
        break;
      }
      ui.Badge({bx, line.cy() - 10, w, 20}, label, selected ? theme::kAccentSoft : theme::kInput,
               selected ? theme::kText : theme::kTextDim);
      bx += w + 5;
    }
  }
}

void MechanicsPage::DrawInspector(Context& ui, Rect area, PageContext& ctx, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  auto& move = cfg.moves[index_];
  auto& step = move.steps[static_cast<size_t>(selected_)];
  ui.Panel(area);
  Rect inner = area.inset(16, 12);
  Rect head = inner.CutTop(26);
  ui.Text(head, step.name, Style(FontRole::Heading));
  ui.Text(head, L"STEP " + std::to_wstring(selected_ + 1) + L" / " + std::to_wstring(move.steps.size()),
          Style(FontRole::Caption, theme::kTextMuted, Align::Right));
  inner.CutTop(8);
  ui.Text(inner.CutTop(18), L"DURATION", Style(FontRole::Caption, theme::kTextMuted));
  Rect duration = inner.CutTop(theme::kControlHeight + 2);
  if (ui.Button(Hash("mech.minus8"), duration.CutLeft(52), L"\u22128", {.tooltip = L"8 ms shorter"}))
    SetDuration(step.ms - 8, ctx, trainer);
  duration.CutLeft(6);
  const int limit = std::min(mk::kMaxStepMs, mk::kMaxSequenceMs - mk::SequenceMs(move) + step.ms);
  int ms = step.ms;
  if (ui.Stepper(Hash("mech.ms"), duration.CutLeft(170), &ms, mk::kMinStepMs, limit, 1, L" ms")) SetDuration(ms, ctx, trainer);
  duration.CutLeft(6);
  if (ui.Button(Hash("mech.plus8"), duration.CutLeft(52), L"+8", {.tooltip = L"8 ms longer"}))
    SetDuration(step.ms + 8, ctx, trainer);
  ui.Text(duration.insetLTRB(14, 0, 0, 0), L"\u2190 \u2192 keys adjust by 1 ms",
          Style(FontRole::Small, theme::kTextMuted));
  inner.CutTop(14);
  ui.Text(inner.CutTop(18), L"HELD CONTROLS", Style(FontRole::Caption, theme::kTextMuted));
  const int mask = mk::Mirrored(step.mask, side_ != 0);
  const float cell = (inner.w - 16) / 3;
  for (int a = 0; a < mk::kActionCount; ++a) {
    const Rect r{inner.x + (a % 3) * (cell + 8), inner.y + (a / 3) * (theme::kControlHeight + 8), cell,
                 theme::kControlHeight + 2};
    const bool held = (mask & (1 << a)) != 0;
    const std::wstring tip = std::wstring(mk::ActionTitle(a)) + L": " + VkDisplayName(cfg.binds[a]);
    if (ui.Button(Id2("mech.hold", static_cast<uint64_t>(a)), r, mk::ActionLabel(a),
                  {.variant = held ? ButtonVariant::Primary : ButtonVariant::Secondary, .active = held,
                   .tooltip = tip.c_str()})) {
      step.mask ^= mk::Mirrored(1 << a, side_ != 0);
      if (!mk::Validate(cfg).empty()) {
        step.mask ^= mk::Mirrored(1 << a, side_ != 0);
        ctx.host.Toast(L"Clear the trigger before removing the last control.", ToastKind::Warning);
      } else {
        trainer.Changed();
      }
    }
  }
}

// ----------------------------------------------------------------- binds --

void MechanicsPage::DrawBinds(Context& ui, Rect area, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  constexpr float cardHeight = 118;
  const float noteWidth = std::min(area.w - 14, 1000.0f) - 36;
  const wchar_t* note =
      L"Match every action to your keyboard and mouse binds in Rocket League, even if you play on a controller: "
      L"playback presses these keys. Use separate directional air roll keys. Set Keyboard Input Acceleration Time "
      L"to zero and turn off Keyboard Aerial Safety for the built-in timings. Clear any in-game action that shares a "
      L"trigger, including Free Play shortcuts.";
  const float noteHeight = 50 + WrappedHeight(ui, note, FontRole::Small, noteWidth);
  const float content = 44 + 3 * (cardHeight + 12) + noteHeight;
  const float top = area.y - ui.BeginScroll(Hash("mech.binds"), area, content);
  Rect col{area.x, top, std::min(area.w - 14, 1000.0f), content};
  Rect head = col.CutTop(theme::kControlHeight + 4);
  ui.Text(head, L"Keys Bindly presses for each game action. Changes save here only.",
          Style(FontRole::Body, theme::kTextDim));
  if (ui.Button(Hash("mech.binds.reset"), head.CutRight(150), L"Reset defaults", {.icon = icon::kRefresh}))
    OpenModal(ui, Modal::RestoreBinds);
  col.CutTop(8);
  const float cell = (col.w - 24) / 3;
  for (int a = 0; a < mk::kActionCount; ++a) {
    const Rect card{col.x + (a % 3) * (cell + 12), col.y + (a / 3) * (cardHeight + 12), cell, cardHeight};
    ui.Panel(card);
    Rect inner = card.inset(16, 14);
    ui.Text(inner.CutTop(18), L"0" + std::to_wstring(a + 1) + L"  /  " + mk::ActionLabel(a),
            Style(FontRole::Caption, theme::kTextMuted));
    ui.Text(inner.CutTop(26), mk::ActionTitle(a), Style(FontRole::BodyStrong));
    inner.CutTop(4);
    if (ui.Button(Id2("mech.bind", static_cast<uint64_t>(a)), inner.CutTop(theme::kControlHeight + 2),
                  VkDisplayName(cfg.binds[a]), {.icon = icon::kKeyboard, .tooltip = L"Press the key Rocket League uses"}))
      OpenCapture(ui, a, trainer);
  }
  col.CutTop(3 * (cardHeight + 12));
  Rect panel = col.CutTop(noteHeight);
  ui.Panel(panel);
  panel = panel.inset(18, 14);
  ui.Text(panel.CutTop(24), L"Before you start", Style(FontRole::Heading, theme::kSuccess));
  ui.Text(panel, note, Wrapped(FontRole::Small));
  ui.EndScroll();
}

// ----------------------------------------------------------------- setup --

void MechanicsPage::DrawSetup(Context& ui, Rect area, PageContext& ctx, mk::Trainer& trainer) {
  struct Section {
    const wchar_t* title;
    const wchar_t* text;
  };
  static const Section sections[] = {
      {L"1. Match your controls",
       L"Open Game binds and match all nine actions to your keyboard and mouse binds in Rocket League. Playback "
       L"always presses those keys, even when a controller button starts it. Controller triggers listen to Bindly's "
       L"active controller (Settings \u2192 Chat & controls). Check stick drift and deadzones on the Controller page."},
      {L"2. Pick a move and a trigger",
       L"Assign an unused key, mouse button or controller button to each side of a move. The trigger also reaches the "
       L"game, so clear conflicts first. Keys 1 to 5 spawn the ball in Free Play, and the D-pad and L1 move it. "
       L"Bindly refuses triggers it already uses itself, such as your wheel button or chat keys."},
      {L"3. Arm in Free Play or a match",
       L"Enter Training \u2192 Free Play on a standard arena, an Online Free Play session, or an online match while "
       L"the Stats API is running. Choose Arm session, confirm, then return to the game. Wait for the countdown or let "
       L"the car settle and release every control. A tap plays one sequence; hold the trigger to repeat it until "
       L"you let go."},
      {L"4. Stop and tune",
       L"F12 stops a running move without disarming, and so does Bindly's emergency cancel shortcut. Switching away "
       L"cancels a running move. Editing anything applies to the armed session immediately. Only Disarm or closing "
       L"Bindly turns playback off. Tune a step 8 ms at a time; Reset restores a built-in move and keeps its "
       L"triggers."},
      {L"Free Play and online matches",
       L"This is a private practice build. Playback presses gameplay keys for you, which Epic's rules can treat as a "
       L"macro. Offline Free Play is safest with the official offline launch option: Steam's launch option without "
       L"Easy Anti-Cheat, or Launch without EAC from the Epic Games Launcher's \u22ef menu. Online Free Play and online "
       L"matches always run with Easy Anti-Cheat active, and automated input may put your account at risk. Menus, "
       L"matchmaking and offline matches stay locked."},
      {L"Why playback stays locked",
       L"Bindly only plays while RocketLeague.exe is in front and the current session's Launch.log (Documents\\My "
       L"Games\\Rocket League\\TAGame\\Logs) shows local Free Play, or the Stats API reports an Online Free Play "
       L"session or an online match that hasn't ended. The game writes its log in blocks, so local detection can take "
       L"a few seconds after the arena loads. Online sessions need the Stats API (PacketSendRate above 0, see Test). "
       L"Missing, old or unfamiliar records keep playback off: reload Free Play on a standard arena. Menus, "
       L"matchmaking, offline matches and the end of a match lock it; it unlocks by itself when Free Play or the next "
       L"online match starts, without arming again. Every arm, detection, move and cancel is written to the Bindly log "
       L"with the reason. Nothing reads or changes game memory or files."},
  };
  const float width = std::min(area.w - 14, 1000.0f);
  constexpr float kickoffHeight = 176;
  float content = 56 + kickoffHeight + 12;
  float heights[std::size(sections)];
  for (size_t i = 0; i < std::size(sections); ++i) {
    heights[i] = 30 + WrappedHeight(ui, sections[i].text, FontRole::Body, width - 36) + 24;
    content += heights[i] + 12;
  }
  const float top = area.y - ui.BeginScroll(Hash("mech.setup"), area, content);
  Rect col{area.x, top, width, content};
  Rect actions = col.CutTop(theme::kControlHeight + 4);
  if (ui.Button(Hash("mech.import"), actions.CutLeft(220), L"Import Flipkit settings", {.icon = icon::kImport})) {
    std::wstring path;
    if (ctx.host.PickFile(false, L"Import Flipkit settings", L"Flipkit.settings", &path, FileKind::FlipkitSettings)) {
      importPath_ = std::move(path);
      OpenModal(ui, Modal::Import);
    }
  }
  actions.CutLeft(10);
  if (ui.Button(Hash("mech.log"), actions.CutLeft(170), L"Open Bindly log", {.icon = icon::kOpen}))
    ctx.host.NavigateTo(PageId::About);
  ui.Text(actions.insetLTRB(14, 0, 0, 0), L"Saved to " + mk::Trainer::StoragePath(),
          Style(FontRole::Small, theme::kTextMuted));
  col.CutTop(20);
  {
    Rect card = col.CutTop(kickoffHeight);
    col.CutTop(12);
    ui.Panel(card);
    Rect inner = card.inset(18, 12);
    auto& cfg = trainer.config();
    bool changed = false;
    if (ui.Toggle(Hash("mech.kickoff"), ui.FieldRow(inner.CutTop(58), L"Kickoff bot",
                    L"Play a mechanic automatically when each round starts (Stats API RoundStarted).", 54),
                  &cfg.kickoffBot))
      changed = true;
    inner.CutTop(8);
    Rect row = inner.CutTop(theme::kControlHeight + 4);
    ui.Text(row.CutLeft(88), L"Mechanic", Style(FontRole::Small, theme::kTextDim));
    std::vector<std::wstring> names;
    names.reserve(cfg.moves.size());
    for (const auto& m : cfg.moves) names.push_back(m.name);
    int move = std::clamp(cfg.kickoffMove, 0, int(cfg.moves.size()) - 1);
    if (ui.Dropdown(Hash("mech.kickoff.move"), row.CutLeft(230), &move, names, cfg.kickoffBot)) {
      cfg.kickoffMove = move;
      if (!cfg.moves[move].mirror) cfg.kickoffRight = false;
      changed = true;
    }
    row.CutLeft(12);
    if (cfg.moves[move].mirror) {
      static const std::vector<std::wstring> sides = {L"Left", L"Right"};
      int side = cfg.kickoffRight ? 1 : 0;
      if (ui.Segmented(Hash("mech.kickoff.side"), row.CutLeft(150), &side, sides, cfg.kickoffBot)) {
        cfg.kickoffRight = side != 0;
        changed = true;
      }
    }
    ui.Text(inner, L"Fires once when the countdown ends; needs the Stats API and an armed session.",
            Style(FontRole::Small, theme::kTextMuted));
    if (changed) trainer.Changed();
  }
  for (size_t i = 0; i < std::size(sections); ++i) {
    Rect card = col.CutTop(heights[i]);
    col.CutTop(12);
    const bool warning = i == 4;
    if (warning) ui.FillRound(card, theme::kRadiusCard, theme::kWarningSoft);
    else ui.Panel(card);
    card = card.inset(18, 12);
    ui.Text(card.CutTop(26), sections[i].title, Style(FontRole::Heading, warning ? theme::kWarning : theme::kText));
    ui.Text(card, sections[i].text, Wrapped(FontRole::Body, warning ? theme::kText : theme::kTextDim));
  }
  ui.EndScroll();
}

// ---------------------------------------------------------------- modals --

void MechanicsPage::Assign(const Hotkey& key, PageContext& ctx, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  mk::MechanicsConfig next = cfg;
  if (listen_ < 0) {
    if (!mk::ValidTrigger(key)) {
      warning_ = L"Use a letter, number, arrow, F1 to F11, a mouse button or a controller button.";
      return;
    }
    if (auto why = mk::BindlyConflict(key, ctx.config.settings()); !why.empty()) {
      warning_ = mk::TriggerLabel(key, ctx.config.settings().controllerNamingStyle) + L" can't be a trigger. " + why;
      return;
    }
    next.moves[index_].trigger[static_cast<size_t>(side_)] = key;
  } else {
    if (key.isGamepad() || !mk::ValidBindKey(key.vk)) {
      warning_ = L"Use the keyboard key or mouse button Rocket League has for this action.";
      return;
    }
    next.binds[static_cast<size_t>(listen_)] = key.vk;
  }
  if (auto why = mk::Validate(next); !why.empty()) {
    warning_ = why;
    return;
  }
  cfg = std::move(next);
  modal_ = Modal::None;
  trainer.Changed();
  ctx.host.Toast(listen_ < 0 ? L"Trigger saved." : L"Game bind saved.", ToastKind::Success);
}

void MechanicsPage::PollCapture(Context& ui, const Rect& box, PageContext& ctx, mk::Trainer& trainer) {
  ui.RequestRepaint();  // keys are polled, not delivered as messages
  const auto& in = ui.input();
  const bool overBox = box.contains(in.mouseX, in.mouseY);
  for (uint32_t vk = 1; vk < 256; ++vk) {
    const bool down = Down(vk);
    if (!down) {
      heldAtOpen_[vk] = false;
      continue;
    }
    if (heldAtOpen_[vk]) continue;
    heldAtOpen_[vk] = true;
    // A click elsewhere in the dialog is a button press, not a binding.
    if (IsMouse(vk) && !overBox) continue;
    const bool candidate = listen_ < 0 ? mk::ValidTriggerKey(vk) : mk::ValidBindKey(vk);
    if (!candidate) continue;
    Assign(Hotkey(vk), ctx, trainer);
    return;
  }
  if (listen_ >= 0) return;
  const uint32_t pad = ctx.hotkeys.GamepadButtons();
  if (padAtOpen_ == ~0u) padAtOpen_ = pad;
  const uint32_t pressed = pad & ~padAtOpen_;
  padAtOpen_ = pad;
  if (pressed && std::popcount(pressed) == 1) Assign(Hotkey(InputDevice::Gamepad, 0, 0, pressed), ctx, trainer);
}

void MechanicsPage::DrawModal(Context& ui, const Rect& body, PageContext& ctx, mk::Trainer& trainer) {
  auto& cfg = trainer.config();
  auto& move = cfg.moves[index_];
  if (ui.ConsumeKey(VK_ESCAPE)) {
    modal_ = Modal::None;
    ui.RequestRepaint();
    return;
  }
  const bool custom = index_ >= mk::kFactoryMoves;
  std::wstring title, subtitle, body1, confirm;
  bool danger = false;
  switch (modal_) {
    case Modal::Arm:
      title = L"Arm playback?";
      body1 = L"Use only in Free Play or online matches. Close menus, wait for play to resume and release all movement "
              L"controls before tapping a trigger. A tap plays one sequence; holding the trigger repeats it until you "
              L"let go. F12 stops the current move; only Disarm or closing Bindly turns playback off.\n\nLeaving Free "
              L"Play, matchmaking, offline matches and "
              L"the end of a match lock playback until an allowed session starts. The foreground and session checks "
              L"are best effort. This tool is unofficial and automated input can break Epic's rules.";
      confirm = L"I understand";
      break;
    case Modal::Reset:
      title = custom ? L"Delete " + move.name + L"?" : L"Reset " + move.name + L"?";
      body1 = custom ? L"This permanently removes the sequence and its triggers."
                     : L"This restores the original timings and held controls for both sides. Your triggers stay "
                       L"assigned.";
      confirm = custom ? L"Delete sequence" : L"Reset move";
      danger = custom;
      break;
    case Modal::RestoreBinds:
      title = L"Restore default game binds?";
      body1 = L"W A S D, Q and E, Space to jump, left Shift to boost and right mouse to slide. Triggers that use one "
              L"of these keys are cleared.";
      confirm = L"Restore defaults";
      break;
    case Modal::Import:
      title = L"Import Flipkit settings?";
      body1 = L"Your mechanics, timings, triggers and game binds are replaced with the ones in this file.\n\n" +
              importPath_;
      confirm = L"Import";
      break;
    case Modal::Capture:
      title = listen_ < 0 ? L"Set trigger for " + move.name + (move.mirror ? (side_ ? L" (right)" : L" (left)") : L"")
                          : std::wstring(mk::ActionTitle(listen_));
      subtitle = listen_ < 0 ? L"Press a spare key or controller button, or click here with a mouse button."
                             : L"Press the key Rocket League uses, or click here with the mouse button.";
      break;
    case Modal::None: return;
  }
  Rect inner = ui.Modal(body, 520, modal_ == Modal::Capture ? 300 : 320, title, subtitle);
  Rect buttons = inner.CutBottom(theme::kControlHeight + 4);
  if (modal_ == Modal::Capture) {
    Rect live = inner.CutTop(72);
    ui.FillRound(live, theme::kRadiusControl, theme::kInput);
    ui.StrokeRound(live.inset(0.5f), theme::kRadiusControl, theme::kBorderStrong);
    const int pads = ctx.hotkeys.ConnectedGamepadCount();
    ui.Text(live.withH(46).offset(0, 6),
            listen_ >= 0 ? L"Press a key, or click here\u2026"
            : pads       ? L"Press a key or controller button\u2026"
                         : L"Press a key. No controller found.",
            Style(FontRole::Heading, theme::kAccentText, Align::Center));
    ui.Text({live.x, live.y + 44, live.w, 20}, L"Esc cancels", Style(FontRole::Small, theme::kTextMuted, Align::Center));
    inner.CutTop(10);
    ui.Text(inner, warning_, Wrapped(FontRole::Small, theme::kWarning));
    if (ui.Button(Hash("mech.modal.cancel"), buttons.CutRight(112), L"Cancel")) {
      modal_ = Modal::None;
      return;
    }
    if (listen_ < 0 && move.trigger[static_cast<size_t>(side_)].valid()) {
      if (ui.Button(Hash("mech.modal.clear"), buttons.CutLeft(140), L"Clear trigger", {.variant = ButtonVariant::Danger})) {
        move.trigger[static_cast<size_t>(side_)] = {};
        modal_ = Modal::None;
        trainer.Changed();
        return;
      }
    }
    PollCapture(ui, live, ctx, trainer);
    return;
  }
  ui.Text(inner.CutTop(std::min(inner.h - 40, WrappedHeight(ui, body1, FontRole::Body, inner.w) + 6)), body1,
          Wrapped(FontRole::Body));
  ui.Text(inner, warning_, Wrapped(FontRole::Small, theme::kWarning));
  if (ui.Button(Hash("mech.modal.cancel"), buttons.CutLeft(112), L"Cancel")) {
    modal_ = Modal::None;
    return;
  }
  if (!ui.Button(Hash("mech.modal.confirm"), buttons.CutRight(220), confirm,
                 {.variant = danger ? ButtonVariant::Danger : ButtonVariant::Primary}))
    return;
  switch (modal_) {
    case Modal::Arm:
      if (!trainer.Arm(ctx.config.settings(), &warning_)) return;
      ctx.host.Toast(L"Armed. Switch to Rocket League in Free Play or a match.", ToastKind::Success);
      break;
    case Modal::Reset:
      if (custom) {
        cfg.moves.erase(cfg.moves.begin() + static_cast<std::ptrdiff_t>(index_));
        for (size_t i = mk::kFactoryMoves; i < cfg.moves.size(); ++i) cfg.moves[i].name = mk::CustomMove(i).name;
        Pick(std::min(index_, cfg.moves.size() - 1));
      } else {
        move.steps = mk::FactoryMoves()[index_].steps;
        selected_ = 0;
      }
      trainer.Changed();
      break;
    case Modal::RestoreBinds:
      cfg.binds = mk::kDefaultBinds;
      for (auto& m : cfg.moves)
        for (auto& t : m.trigger)
          if (t.valid() && !t.isGamepad() &&
              std::find(mk::kDefaultBinds.begin(), mk::kDefaultBinds.end(), t.vk) != mk::kDefaultBinds.end())
            t = {};
      trainer.Changed();
      break;
    case Modal::Import: {
      std::vector<std::wstring> notes;
      if (!trainer.Import(importPath_, &notes, &warning_)) return;
      Pick(0);
      std::wstring text = L"Flipkit settings imported.";
      for (const auto& note : notes) text += L" " + note;
      ctx.host.Toast(text, ToastKind::Success);
      break;
    }
    case Modal::Capture:
    case Modal::None: break;
  }
  modal_ = Modal::None;
  ui.ClearFocus();
}

}  // namespace chatter::ui

#endif  // BINDLY_FLIPKIT
