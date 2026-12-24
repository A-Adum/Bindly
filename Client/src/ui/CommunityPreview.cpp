#include "ui/CommunityPreview.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "chat/SmartChatRules.h"
#include "game/OpponentContext.h"
#include "game/Playlists.h"
#include "ui/ControllerTextures.h"
#include "ui/WheelEditor.h"

namespace chatter::ui {
namespace {
constexpr Id kMessages = Hash("community.preview.messages");
constexpr float kGutter = 32;

std::wstring RuleCaption(size_t index, const SmartChatRule& rule) {
  std::wstring text = L"Rule " + std::to_wstring(index + 1) + L"  ·  ";
  switch (rule.condition) {
    case SmartRuleCondition::Always: text += L"Always"; break;
    case SmartRuleCondition::Playlist: text += game::PlaylistName(rule.value); break;
    case SmartRuleCondition::RankAvailable: text += L"Rank available"; break;
    case SmartRuleCondition::RankUnavailable: text += L"Rank unavailable"; break;
    case SmartRuleCondition::MmrAtLeast: text += L"MMR ≥ " + std::to_wstring(rule.value); break;
    case SmartRuleCondition::MmrAtMost: text += L"MMR ≤ " + std::to_wstring(rule.value); break;
    case SmartRuleCondition::TierAtLeast: text += game::OpponentContext::RankNameFromTier(rule.value) + L" or higher"; break;
    case SmartRuleCondition::TierAtMost: text += game::OpponentContext::RankNameFromTier(rule.value) + L" or lower"; break;
    case SmartRuleCondition::ScoreAtMost: text += L"Score ≤ " + std::to_wstring(rule.value) + L" pts"; break;
    case SmartRuleCondition::ShotsAtLeast: text += L"Shots ≥ " + std::to_wstring(rule.value); break;
    case SmartRuleCondition::SavesAtMost: text += L"Saves ≤ " + std::to_wstring(rule.value); break;
    case SmartRuleCondition::TouchesAtMost: text += L"Touches ≤ " + std::to_wstring(rule.value); break;
    case SmartRuleCondition::MoreDemosThanGoals: text += L"More demos than goals"; break;
    case SmartRuleCondition::AccuracyAtMost: text += L"Accuracy ≤ " + std::to_wstring(rule.value) + L"%"; break;
    case SmartRuleCondition::CrossbarHitsAtLeast: text += L"Crossbar hits ≥ " + std::to_wstring(rule.value); break;
    case SmartRuleCondition::GoalsAtLeast: text += L"Goals ≥ " + std::to_wstring(rule.value); break;
    case SmartRuleCondition::Count: break;
  }
  if (rule.playlistId) text += L"  ·  Only in " + game::PlaylistName(rule.playlistId);
  return text;
}
}  // namespace

void CommunityPreview::Reset() { *this = CommunityPreview{}; }

FontRole CommunityPreview::Row::Font() const {
  if (kind == Kind::Name) return FontRole::BodyStrong;
  if (kind == Kind::Message) return FontRole::Body;
  return kind == Kind::Detail ? FontRole::Small : FontRole::SmallStrong;
}

std::wstring_view CommunityPreview::Row::Text(const QuickChatWheel& wheel) const {
  const auto& slot = wheel.slots[sector];
  if (kind == Kind::Name) return slot.name;
  if (kind == Kind::Message) return SmartRuleMessages(slot, rule)[variant];
  return caption;
}

void CommunityPreview::SelectWheel(const Profile& profile, size_t index) {
  wheel_ = index;
  selected_ = 0;
  page_ = L"Wheel " + std::to_wstring(index + 1) + L" of " + std::to_wstring(profile.wheels.size());
  width_ = 0;
  rows_.clear();
  size_t count = 0;
  const auto& slots = profile.wheels[index].slots;
  for (size_t i = 0; i < slots.size(); ++i) {
    const auto& slot = slots[i];
    rows_.push_back({Row::Kind::Name, i, {}});
    std::wstring channel = ChannelShortName(slot.channel);
    channel += L"  ·  " + RadialSectorName(i);
    if (!slot.enabled) channel += L"  ·  Disabled";
    rows_.push_back({Row::Kind::Channel, i, std::move(channel)});
    if (slot.opponentTarget != OpponentTarget::None)
      rows_.push_back({Row::Kind::Detail, i, OpponentTargetName(slot.opponentTarget)});

    auto messages = [&](size_t rule) {
      const auto& pool = SmartRuleMessages(slot, rule);
      count += pool.size();
      if (pool.empty()) rows_.push_back({Row::Kind::Detail, i, L"No messages"});
      for (size_t m = 0; m < pool.size(); ++m)
        rows_.push_back({Row::Kind::Message, i, {}, rule, m});
    };
    for (size_t r = 0; r < slot.smartRules.size(); ++r) {
      rows_.push_back({Row::Kind::Rule, i, RuleCaption(r, slot.smartRules[r])});
      messages(r);
    }
    if (!slot.smartRules.empty() && slot.primaryMessage().empty()) {
      rows_.push_back({Row::Kind::Detail, i, L"No fallback · requires a matching rule"});
    } else {
      if (!slot.smartRules.empty()) rows_.push_back({Row::Kind::Rule, i, L"Fallback"});
      messages(kFallbackSmartRule);
    }
  }
  messageCount_ = std::to_wstring(count);
}

void CommunityPreview::Layout(Context& ui, const QuickChatWheel& wheel, float width) {
  // Measure only on wheel or width changes. On reflow, anchor the first visible row
  // rather than keeping an absolute offset into a differently wrapped conversation.
  float y = 0, anchor = 0;
  for (auto& row : rows_) {
    if (row.kind == Row::Kind::Name) {
      if (row.sector) y += 17;
      slotTops_[row.sector] = y;
    } else if (row.kind == Row::Kind::Rule) {
      y += 5;
    }
    const float height = std::ceil(ui.Measure(row.Text(wheel), row.Font(), width, true).height) + 4;
    if (width_ > 0 && row.top <= scroll_)
      anchor = y + (scroll_ - row.top) * height / row.height;
    row.top = y;
    row.height = height;
    y += height;
  }
  contentHeight_ = y + 4;
  width_ = width;
  ui.ScrollTo(kMessages, anchor);
}

void CommunityPreview::Jump(Context& ui, size_t sector) {
  selected_ = sector;
  ui.ScrollTo(kMessages, slotTops_[sector]);
}

size_t CommunityPreview::DrawMessages(Context& ui, Rect view, const QuickChatWheel& wheel) {
  const float width = view.w - kGutter - 12;
  if (width != width_) Layout(ui, wheel, width);
  for (size_t i = 0; i < wheel.slots.size(); ++i) {
    const auto key = static_cast<uint32_t>(i + 1);
    if (ui.ConsumeKey('0' + key) || ui.ConsumeKey(VK_NUMPAD0 + key)) Jump(ui, i);
  }
  if (ui.ConsumeKey(VK_DOWN)) Jump(ui, (selected_ + 1) % wheel.slots.size());
  if (ui.ConsumeKey(VK_UP)) Jump(ui, (selected_ + wheel.slots.size() - 1) % wheel.slots.size());
  if (ui.ConsumeKey(VK_PRIOR)) ui.ScrollTo(kMessages, scroll_ - view.h + 24);
  if (ui.ConsumeKey(VK_NEXT)) ui.ScrollTo(kMessages, scroll_ + view.h - 24);
  scroll_ = ui.BeginScroll(kMessages, view, contentHeight_);
  const auto& in = ui.input();
  const bool inside = ui.interactive() && in.mouseInside && view.contains(in.mouseX, in.mouseY);
  size_t hovered = kWheelNone;
  for (const auto& row : rows_) {
    Rect line{view.x + kGutter, view.y + row.top - scroll_, width, row.height};
    if (line.bottom() <= view.y) continue;
    if (line.y >= view.bottom() + 9) break;
    if (inside && in.mouseY >= line.y && in.mouseY < line.bottom()) {
      hovered = row.sector;
      if (in.leftPressed && in.mouseX < line.right()) selected_ = row.sector;
    }
    const auto& slot = wheel.slots[row.sector];
    const auto channel = theme::ChannelColor(slot.channel);
    auto color = theme::kTextDim;
    switch (row.kind) {
      case Row::Kind::Name:
        if (row.sector) ui.HLine(view.x, line.right(), line.y - 8);
        ui.Badge({view.x, line.y + 1, 24, 20}, std::to_wstring(row.sector + 1),
                 selected_ == row.sector ? theme::kAccent : WithAlpha(channel, 0.14f),
                 selected_ == row.sector ? theme::kTextOnAccent : channel);
        color = theme::kText;
        break;
      case Row::Kind::Channel: color = slot.enabled ? channel : theme::kWarning; break;
      case Row::Kind::Detail: break;
      case Row::Kind::Rule: color = theme::kAccentText; break;
      case Row::Kind::Message:
        ui.FillCircle(view.x + 12, line.y + 10, 1.8f, theme::kTextMuted);
        color = slot.enabled ? theme::kText : theme::kTextDim;
        break;
    }
    ui.Text(line, row.Text(wheel), {row.Font(), color, Align::Left, true, true, false});
  }
  ui.EndScroll();
  return hovered;
}

void CommunityPreview::DrawWheel(Context& ui, Rect area, const QuickChatWheel& wheel, size_t hovered) {
  const auto g = ComputeWheelGeometry({area.x + 3, area.y + 3, area.w - 6, area.h - 6});
  const auto& in = ui.input();
  if (ui.interactive() && in.mouseInside && area.contains(in.mouseX, in.mouseY)) {
    const int sector = SectorAtPoint(g, in.mouseX, in.mouseY);
    if (sector >= 0 && static_cast<size_t>(sector) < wheel.slots.size()) {
      hovered = static_cast<size_t>(sector);
      if (in.leftPressed) Jump(ui, hovered);
    }
  }
  if (hovered == kWheelNone) hovered = selected_;
  WheelArt::Sectors sectors{};
  for (size_t i = 0; i < wheel.slots.size(); ++i) {
    const auto& slot = wheel.slots[i];
    sectors[i] = {true, slot.enabled && slot.hasMessage(), i == hovered, false};
  }
  ui.Wheel(g.cx, g.cy, g.outerRadius, sectors);
  for (size_t i = 0; i < wheel.slots.size(); ++i) {
    const auto& slot = wheel.slots[i];
    const auto cell = SectorCardBox(g, static_cast<int>(i));
    const bool showName = cell.w >= 66;
    Rect label = Rect{cell.x, cell.y, cell.w, cell.h}.centeredV(40);
    const Id id = Id2("community.preview.sector", i);
    if (ui.Button(id, label, L"", {.variant = ButtonVariant::Ghost, .tooltip = slot.name.c_str()}))
      Jump(ui, i);
    ui.Text(label.CutTop(showName ? 20.0f : label.h), std::to_wstring(i + 1),
            {FontRole::BodyStrong, slot.enabled ? theme::ChannelColor(slot.channel) : theme::kTextDim, Align::Center});
    if (showName) ui.Text(label, slot.name, {FontRole::Small, theme::kTextDim, Align::Center});
  }
  const float half = g.hubRadius * 0.9f;
  Rect hub{g.cx - half, g.cy - 20, 2 * half, 40};
  ui.Text(hub.CutTop(22), messageCount_, {FontRole::Heading, theme::kText, Align::Center});
  ui.Text(hub, messageCount_ == L"1" ? L"message" : L"messages", {FontRole::Small, theme::kTextDim, Align::Center});
}

void CommunityPreview::DrawPack(Context& ui, Rect area, const Profile& profile) {
  if (area.empty()) return;
  if (profile.wheels.empty()) {
    ui.EmptyState(area, icon::kChat, L"No wheels in this pack", L"");
    return;
  }
  ui.PushClip(area);
  Rect header = area.CutTop(40);
  Rect next = header.CutRight(40);
  Rect page = header.CutRight(124);
  Rect back = header.CutRight(40);
  size_t index = wheel_;
  if (ui.IconButton(Hash("community.preview.previous"), back, icon::kLeft,
                    {.enabled = index > 0, .tooltip = L"Previous wheel (Left arrow)"}) ||
      (index > 0 && ui.ConsumeKey(VK_LEFT))) --index;
  if (ui.IconButton(Hash("community.preview.next"), next, icon::kRight,
                    {.enabled = index + 1 < profile.wheels.size(), .tooltip = L"Next wheel (Right arrow)"}) ||
      (index + 1 < profile.wheels.size() && ui.ConsumeKey(VK_RIGHT))) ++index;
  if (page_.empty() || index != wheel_) SelectWheel(profile, index);
  const auto& wheel = profile.wheels[wheel_];
  ui.Text(header.CutLeft(header.w * 0.5f), wheel.name, {FontRole::Heading, theme::kText});
  ui.Text(header, L"Pick a slice or press its number", {FontRole::Body, theme::kTextDim, Align::Center});
  ui.Text(page, page_, {FontRole::BodyStrong, theme::kTextDim, Align::Center});
  area.CutTop(10);
  Rect diagram = area.CutLeft(std::min(std::floor(area.w * 0.49f), area.h));
  area.CutLeft(20);
  size_t hovered = kWheelNone;
  if (wheel.slots.empty()) ui.EmptyState(area, icon::kChat, L"No slots on this wheel", L"");
  else hovered = DrawMessages(ui, area, wheel);
  DrawWheel(ui, diagram, wheel, hovered);
  ui.PopClip();
}

void CommunityPreview::DrawSkin(Context& ui, Rect area, const ControllerTexture& image) {
  static const std::vector<std::wstring> styles{
      L"Full PNG", kControllerNames[kXbox], kControllerNames[kDualSense], kControllerNames[kDualShock4]};
  Rect bar = area.CutTop(40);
  if (ui.Dropdown(Hash("community.preview.style"), bar.CutLeft(220), &view_, styles)) zoom_ = 100;
  bar.CutLeft(12);
  DrawImage(ui, area, bar, image, view_ - 1);
}

void CommunityPreview::DrawSkin(Context& ui, Rect area, const ControllerTexture& image, int style) {
  static const std::vector<std::wstring> modes{L"Controller", L"Full PNG"};
  Rect bar = area.CutTop(40);
  if (ui.Segmented(Hash("community.preview.mode"), bar.CutLeft(220), &view_, modes)) zoom_ = 100;
  bar.CutLeft(12);
  DrawImage(ui, area, bar, image, view_ == 0 ? style : -1);
}

void CommunityPreview::DrawImage(Context& ui, Rect area, Rect bar, const ControllerTexture& image, int style) {
  area.CutTop(8);
  if (area.empty()) return;
  Rect reset = bar.CutRight(72);
  bar.CutRight(8);
  Rect slider = bar.CutRight(180);
  if (zoom_ > 100) ui.Text(bar, L"Drag or use arrow keys", {FontRole::Small, theme::kTextDim});
  else ui.Text(bar, std::to_wstring(image.width) + L" × " + std::to_wstring(image.height) + L" px",
               {FontRole::Body, theme::kTextDim});
  ui.Slider(Hash("community.preview.zoom"), slider, &zoom_, 100, 220, L"%");
  if (ui.Button(Hash("community.preview.fit"), reset, L"Fit", {.enabled = zoom_ != 100, .tooltip = L"Reset zoom (0)"}) ||
      ui.ConsumeKey('0')) zoom_ = 100;
  ui.Panel(area);
  ui.PushClip(area);
  const auto& in = ui.input();
  if (zoom_ == 100 || !ui.interactive() || !in.leftDown) dragging_ = false;
  if (zoom_ > 100 && ui.interactive()) {
    if (in.leftPressed && in.mouseInside && area.contains(in.mouseX, in.mouseY)) {
      grabX_ = in.mouseX - panX_;
      grabY_ = in.mouseY - panY_;
      dragging_ = true;
    }
    if (dragging_) {
      panX_ = in.mouseX - grabX_;
      panY_ = in.mouseY - grabY_;
    }
    if (ui.ConsumeKey(VK_LEFT)) panX_ += 32;
    if (ui.ConsumeKey(VK_RIGHT)) panX_ -= 32;
    if (ui.ConsumeKey(VK_UP)) panY_ += 32;
    if (ui.ConsumeKey(VK_DOWN)) panY_ -= 32;
  }
  bool painted = false;
  if (image.pixels) {
    const float w = style < 0 ? static_cast<float>(image.width) : 460.f;
    const float h = style < 0 ? static_cast<float>(image.height) : 300.f;
    const Rect canvas = area.inset(10);
    const float scale = std::min(canvas.w / w, canvas.h / h) * (zoom_ / 100.f);
    const float dx = std::max(0.f, (w * scale - canvas.w) / 2);
    const float dy = std::max(0.f, (h * scale - canvas.h) / 2);
    panX_ = std::clamp(panX_, -dx, dx);
    panY_ = std::clamp(panY_, -dy, dy);
    const Rect target{canvas.cx() - w * scale / 2 + panX_, canvas.cy() - h * scale / 2 + panY_, w * scale, h * scale};
    painted = style < 0 ? ui.ImagePreview(fullImage_, target, image) : ui.ControllerPreview(skin_, target, style, image);
  }
  if (!painted) ui.EmptyState(area, icon::kWarning, L"Skin preview unavailable", L"");
  ui.PopClip();
}

}  // namespace chatter::ui
