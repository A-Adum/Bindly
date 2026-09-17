#include "ui/Ui.h"
#include "config/Model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <limits>

namespace chatter::ui {
namespace {
bool High(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
bool Low(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }
size_t Previous(std::wstring_view s, size_t p) {
  p = std::min(p, s.size());
  if (p && --p && Low(s[p]) && High(s[p - 1])) --p;
  return p;
}
size_t Next(std::wstring_view s, size_t p) {
  if (p >= s.size()) return s.size();
  return p + ((High(s[p]) && p + 1 < s.size() && Low(s[p + 1])) ? 2 : 1);
}
size_t Boundary(std::wstring_view s, size_t p) {
  p = std::min(p, s.size());
  if (p && p < s.size() && Low(s[p]) && High(s[p - 1])) --p;
  return p;
}
bool CopyClipboard(HWND hwnd, std::wstring_view text) {
  if (!OpenClipboard(hwnd)) return false;
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
  bool result = false;
  if (memory) {
    auto* destination = static_cast<wchar_t*>(GlobalLock(memory));
    if (destination) {
      std::memcpy(destination, text.data(), text.size() * sizeof(wchar_t));
      destination[text.size()] = 0;
      GlobalUnlock(memory);
      if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) result = true;
    }
    if (!result) GlobalFree(memory);
  }
  CloseClipboard();
  return result;
}
std::wstring ReadClipboard(HWND hwnd, size_t limit) {
  std::wstring result;
  if (!OpenClipboard(hwnd)) return result;
  HANDLE memory = GetClipboardData(CF_UNICODETEXT);
  if (memory) {
    size_t count = std::min(GlobalSize(memory) / sizeof(wchar_t), limit);
    const auto* data = static_cast<const wchar_t*>(GlobalLock(memory));
    if (data) {
      size_t n = 0;
      while (n < count && data[n]) ++n;
      result.assign(data, n);
      GlobalUnlock(memory);
    }
  }
  CloseClipboard();
  return result;
}
D2D1_COLOR_F Opacity(D2D1_COLOR_F color, float alpha) { color.a *= alpha; return color; }
}

Rect Rect::intersect(const Rect& o) const {
  float left = std::max(x, o.x), top = std::max(y, o.y);
  return {left, top, std::max(0.0f, std::min(right(), o.right()) - left),
                     std::max(0.0f, std::min(bottom(), o.bottom()) - top)};
}
Rect Rect::CutTop(float n) { n = std::clamp(n, 0.0f, std::max(h, 0.0f)); Rect r{x,y,w,n}; y += n; h -= n; return r; }
Rect Rect::CutBottom(float n) { n = std::clamp(n, 0.0f, std::max(h, 0.0f)); h -= n; return {x,y+h,w,n}; }
Rect Rect::CutLeft(float n) { n = std::clamp(n, 0.0f, std::max(w, 0.0f)); Rect r{x,y,n,h}; x += n; w -= n; return r; }
Rect Rect::CutRight(float n) { n = std::clamp(n, 0.0f, std::max(w, 0.0f)); w -= n; return {x+w,y,n,h}; }

void InputState::ClearTransient() {
  leftPressed = leftReleased = leftDoubleClick = rightPressed = false;
  wheel = 0;
  chars.clear();
  keys.clear();
}

void Context::BeginFrame(Renderer& renderer, const InputState& input) {
  if (renderer_ != &renderer || rendererGeneration_ != renderer.deviceGeneration()) {
    brushes_.clear();
    formats_.clear();
    rendererGeneration_ = renderer.deviceGeneration();
  }
  renderer_ = &renderer;
  rt_ = renderer.rt();
  in_ = input;
  auto size = renderer.sizeDip();
  bounds_ = {0, 0, size.width, size.height};
  scale_ = renderer.scale();
  repaint_ = mouseConsumed_ = focusSeen_ = dropdownSeen_ = false;
  hot_ = interactionOwner_ = 0;
  inert_ = 0;
  cursor_ = Cursor::Arrow;
  hoverTooltip_.clear();
  clipStack_.clear();
  scrollStack_.clear();
  scrollViews_.clear();
  deferred_.clear();
  frameMs_ = GetTickCount64();
  if (openDropdown_ && in_.leftPressed &&
      !dropdownAnchor_.contains(in_.mouseX, in_.mouseY) &&
      !dropdownPopup_.contains(in_.mouseX, in_.mouseY)) {
    openDropdown_ = 0;
    in_.leftPressed = in_.leftReleased = false;
    mouseConsumed_ = true;
    active_ = 0;
  }
}

void Context::EndFrame() {
  while (!clipStack_.empty()) PopClip();
  // Deferred work must own all its data. In particular dropdowns never capture callers.
  auto overlays = std::move(deferred_);
  deferred_.clear();
  for (auto& draw : overlays) draw();
  while (!clipStack_.empty()) PopClip();
  if (in_.leftPressed && !mouseConsumed_) ClearFocus();
  if (focus_ && !focusSeen_) ClearFocus();
  if (openDropdown_ && !dropdownSeen_) { openDropdown_ = 0; RequestRepaint(); }
  if (in_.leftReleased || !in_.leftDown) active_ = 0;
  in_.ClearTransient();
}

IDWriteTextFormat* Context::Format(FontRole role) {
  int key = static_cast<int>(role);
  auto found = formats_.find(key);
  if (found != formats_.end()) return found->second.get();
  if (!renderer_ || !renderer_->dwrite()) return nullptr;
  float size = 13.5f;
  bool strong = false;
  const wchar_t* family = theme::kFontUi;
  const wchar_t* fallback = theme::kFontUiFallback;
  switch (role) {
    case FontRole::BodyStrong: strong = true; break;
    case FontRole::Small: size = 11.5f; break;
    case FontRole::SmallStrong: size = 11.5f; strong = true; break;
    case FontRole::Caption: size = 10.5f; strong = true; break;
    case FontRole::Title: size = 20; strong = true; break;
    case FontRole::Heading: size = 15.5f; strong = true; break;
    case FontRole::Large: size = 27; strong = true; break;
    case FontRole::Mono: size = 12.5f; family = theme::kFontMono; fallback = L"Consolas"; break;
    case FontRole::MonoSmall: size = 11; family = theme::kFontMono; fallback = L"Consolas"; break;
    case FontRole::Icon: size = 15; family = theme::kFontIcon; fallback = theme::kFontIconFallback; break;
    case FontRole::IconSmall: size = 12; family = theme::kFontIcon; fallback = theme::kFontIconFallback; break;
    case FontRole::IconLarge: size = 22; family = theme::kFontIcon; fallback = theme::kFontIconFallback; break;
    default: break;
  }
  ComPtr<IDWriteFontCollection> collection;
  if (SUCCEEDED(renderer_->dwrite()->GetSystemFontCollection(collection.put()))) {
    UINT32 index = 0; BOOL exists = FALSE;
    collection->FindFamilyName(family, &index, &exists);
    if (!exists) family = fallback;
  }
  ComPtr<IDWriteTextFormat> format;
  if (FAILED(renderer_->dwrite()->CreateTextFormat(family, nullptr,
      strong ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", format.put()))) return nullptr;
  format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
  auto* result = format.get();
  formats_.emplace(key, std::move(format));
  return result;
}

ID2D1Brush* Context::Brush(const D2D1_COLOR_F& c) {
  if (!rt_) return nullptr;
  auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
  uint32_t key = channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (channel(c.a) << 24);
  auto it = brushes_.find(key);
  if (it != brushes_.end()) return it->second.get();
  ComPtr<ID2D1SolidColorBrush> brush;
  if (FAILED(rt_->CreateSolidColorBrush(c, brush.put()))) return nullptr;
  auto* result = brush.get();
  brushes_.emplace(key, std::move(brush));
  return result;
}

ComPtr<IDWriteTextLayout> Context::Layout(std::wstring_view text, FontRole font,
                                          float width, float height, bool wrap) {
  ComPtr<IDWriteTextLayout> layout;
  auto* format = Format(font);
  if (!format) return layout;
  if (FAILED(renderer_->dwrite()->CreateTextLayout(text.empty() ? L"" : text.data(),
      static_cast<UINT32>(std::min(text.size(), static_cast<size_t>(UINT32_MAX))), format,
      std::max(1.0f, width), std::max(1.0f, height), layout.put()))) return layout;
  layout->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
  if (font == FontRole::Caption) {
    ComPtr<IDWriteTextLayout1> advanced;
    if (SUCCEEDED(layout->QueryInterface(__uuidof(IDWriteTextLayout1), advanced.putVoid())))
      advanced->SetCharacterSpacing(0.4f, 0.4f, 0, {0, static_cast<UINT32>(text.size())});
  }
  return layout;
}

void Context::FillRect(const Rect& r, const D2D1_COLOR_F& c) {
  if (auto* brush = Brush(c); brush && !r.empty()) rt_->FillRectangle(r.d2d(), brush);
}
void Context::FillRound(const Rect& r, float radius, const D2D1_COLOR_F& c) {
  if (auto* brush = Brush(c); brush && !r.empty()) {
    radius = std::max(0.0f, std::min(radius, std::min(r.w, r.h) / 2));
    rt_->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), brush);
  }
}
void Context::StrokeRound(const Rect& r, float radius, const D2D1_COLOR_F& c, float width) {
  if (auto* brush = Brush(c); brush && !r.empty()) {
    radius = std::max(0.0f, std::min(radius, std::min(r.w, r.h) / 2));
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), brush, width);
  }
}
void Context::FillCircle(float x, float y, float radius, const D2D1_COLOR_F& c) {
  if (auto* brush = Brush(c); brush && radius > 0) rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x,y), radius,radius), brush);
}
void Context::Line(float x0, float y0, float x1, float y1, const D2D1_COLOR_F& c, float width) {
  if (auto* brush = Brush(c)) rt_->DrawLine(D2D1::Point2F(x0,y0), D2D1::Point2F(x1,y1), brush, width);
}
void Context::Ring(float x, float y, float radius, float thickness, float t,
                   const D2D1_COLOR_F& track, const D2D1_COLOR_F& fill) {
  if (!rt_ || radius <= 0) return;
  if (auto* brush = Brush(track)) rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x,y),radius,radius), brush, thickness);
  t = std::clamp(t, 0.0f, 1.0f);
  if (t <= 0) return;
  if (t >= 1) {
    if (auto* brush = Brush(fill)) rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x,y),radius,radius), brush, thickness);
    return;
  }
  ComPtr<ID2D1Factory> factory;
  rt_->GetFactory(factory.put());
  ComPtr<ID2D1PathGeometry> geometry;
  ComPtr<ID2D1GeometrySink> sink;
  if (FAILED(factory->CreatePathGeometry(geometry.put())) || FAILED(geometry->Open(sink.put()))) return;
  constexpr float pi = 3.14159265358979323846f;
  float angle = t * 2 * pi - pi / 2;
  sink->BeginFigure(D2D1::Point2F(x,y-radius), D2D1_FIGURE_BEGIN_HOLLOW);
  sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(x+std::cos(angle)*radius,y+std::sin(angle)*radius),
      D2D1::SizeF(radius,radius), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE,
      t > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
  sink->EndFigure(D2D1_FIGURE_END_OPEN);
  if (SUCCEEDED(sink->Close())) if (auto* brush = Brush(fill)) rt_->DrawGeometry(geometry.get(), brush, thickness);
}

void Context::Text(const Rect& r, std::wstring_view text, const TextStyle& style) {
  if (!rt_ || r.empty() || text.empty()) return;
  auto layout = Layout(text, style.font, r.w, r.h, style.wrap);
  if (!layout) return;
  layout->SetTextAlignment(style.align == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER :
      style.align == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
  layout->SetParagraphAlignment(style.vcenter ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
  if (style.ellipsis) {
    DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> sign;
    if (SUCCEEDED(renderer_->dwrite()->CreateEllipsisTrimmingSign(Format(style.font), sign.put())))
      layout->SetTrimming(&trimming, sign.get());
  }
  if (auto* brush = Brush(style.color)) rt_->DrawTextLayout(D2D1::Point2F(r.x,r.y), layout.get(), brush,
      D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT | D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
D2D1_SIZE_F Context::Measure(std::wstring_view text, FontRole font, float maxWidth, bool wrap) {
  auto layout = Layout(text, font, maxWidth, 1e6f, wrap);
  DWRITE_TEXT_METRICS metrics{};
  if (layout) layout->GetMetrics(&metrics);
  return D2D1::SizeF(metrics.widthIncludingTrailingWhitespace, metrics.height);
}
void Context::PushClip(const Rect& r) {
  Rect clipped = r.intersect(clipStack_.empty() ? bounds_ : clipStack_.back());
  clipStack_.push_back(clipped);
  if (rt_) rt_->PushAxisAlignedClip(clipped.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}
void Context::PopClip() {
  if (clipStack_.empty()) return;
  if (rt_) rt_->PopAxisAlignedClip();
  clipStack_.pop_back();
}

bool Context::Hovered(const Rect& r) const {
  return inert_ == 0 && (!openDropdown_ || interactionOwner_ == openDropdown_) &&
      in_.mouseInside && r.contains(in_.mouseX,in_.mouseY) &&
      (clipStack_.empty() || clipStack_.back().contains(in_.mouseX,in_.mouseY));
}
bool Context::Clicked(Id id, const Rect& r, bool enabled) {
  if (!enabled || inert_) return false;
  if (focus_ == id) focusSeen_ = true;
  bool hover = Hovered(r);
  if (hover) { hot_ = id; cursor_ = Cursor::Hand; }
  if (hover && in_.leftPressed) {
    active_ = id;
    in_.leftPressed = false;
    mouseConsumed_ = true;
    SetFocus(id, false);
  }
  if (active_ == id && in_.leftReleased) {
    in_.leftReleased = false;
    mouseConsumed_ = true;
    active_ = 0;
    return hover;
  }
  if (focus_ == id && (!openDropdown_ || interactionOwner_ == openDropdown_)) {
    for (auto it = in_.keys.begin(); it != in_.keys.end(); ++it) {
      if (it->vk == VK_SPACE || it->vk == VK_RETURN) { in_.keys.erase(it); return true; }
    }
  }
  return false;
}

bool Context::Button(Id id, const Rect& r, std::wstring_view label, const ButtonOpts& opts) {
  bool clicked = Clicked(id,r,opts.enabled);
  bool hover = opts.enabled && Hovered(r);
  D2D1_COLOR_F color = theme::kCard;
  switch (opts.variant) {
    case ButtonVariant::Primary: color = Pressed(id) ? theme::kAccentPress : hover ? theme::kAccentHover : theme::kAccent; break;
    case ButtonVariant::Danger: color = hover ? Opacity(theme::kDanger,0.85f) : theme::kDangerSoft; break;
    case ButtonVariant::Success: color = hover ? Opacity(theme::kSuccess,0.85f) : theme::kSuccessSoft; break;
    case ButtonVariant::Ghost: color = opts.active ? theme::kAccentSoft : hover ? theme::kCardHover : Rgb(0,0); break;
    default: color = Pressed(id) ? theme::kCardActive : hover ? theme::kCardHover : theme::kCard; break;
  }
  if (!opts.enabled) color = Opacity(color,0.5f);
  FillRound(r,opts.radius,color);
  if (opts.variant == ButtonVariant::Secondary || opts.active || HasFocus(id))
    StrokeRound(r.inset(0.5f),opts.radius,HasFocus(id) ? theme::kAccent : theme::kBorderStrong);
  D2D1_COLOR_F fg = opts.enabled ? theme::kText : theme::kTextMuted;
  Rect content = r.inset(10,0);
  if (opts.icon) {
    float labelWidth = Measure(label,FontRole::BodyStrong).width;
    float total = label.empty() ? 18 : 26 + labelWidth;
    float x = opts.align == Align::Center ? r.cx() - total/2 : opts.align == Align::Right ? content.right()-total : content.x;
    Text({x,r.y,18,r.h},opts.icon,{FontRole::Icon,fg,Align::Center});
    content.x = x + (label.empty() ? 0 : 26); content.w = std::max(0.0f,r.right()-10-content.x);
  }
  Text(content,label,{FontRole::BodyStrong,fg,opts.icon ? Align::Left : opts.align});
  if (hover && opts.tooltip) hoverTooltip_ = opts.tooltip;
  return clicked;
}
bool Context::IconButton(Id id, const Rect& r, const wchar_t* glyph, const ButtonOpts& opts) {
  ButtonOpts copy = opts; copy.icon = glyph;
  return Button(id,r,L"",copy);
}
bool Context::Card(Id id, const Rect& r, bool clickable, bool selected, const D2D1_COLOR_F* tint) {
  bool clicked = clickable && Clicked(id,r,true);
  auto bg = selected ? theme::kCardActive : clickable && Hovered(r) ? theme::kCardHover : theme::kCard;
  FillRound(r,theme::kRadiusCard,bg);
  StrokeRound(r.inset(0.5f),theme::kRadiusCard,selected ? (tint ? *tint : theme::kAccent) : theme::kBorder);
  if (tint) FillRound({r.x+1,r.y+10,3,std::max(0.0f,r.h-20)},1.5f,*tint);
  return clicked;
}
bool Context::Toggle(Id id, const Rect& r, bool* value, bool enabled) {
  if (!value) return false;
  bool changed = Clicked(id,r,enabled);
  if (changed) *value = !*value;
  Rect track{r.right()-38,r.cy()-10,38,20};
  FillRound(track,10,Opacity(*value ? theme::kAccent : theme::kBorderStrong, enabled ? 1.0f : 0.4f));
  FillCircle(*value ? track.right()-10 : track.x+10,track.cy(),7,enabled ? theme::kText : theme::kTextMuted);
  if (HasFocus(id)) StrokeRound(track.inset(-2),12,theme::kAccent);
  return changed;
}
bool Context::Checkbox(Id id, const Rect& r, bool* value, std::wstring_view label, bool enabled) {
  if (!value) return false;
  bool changed = Clicked(id,r,enabled);
  if (changed) *value = !*value;
  Rect box{r.x,r.cy()-9,18,18};
  FillRound(box,4,*value ? Opacity(theme::kAccent,enabled ? 1.0f : 0.4f) : theme::kInput);
  StrokeRound(box,4,HasFocus(id) ? theme::kAccent : theme::kBorderStrong);
  if (*value) Text(box,icon::kCheck,{FontRole::IconSmall,theme::kText,Align::Center});
  Text({r.x+27,r.y,std::max(0.0f,r.w-27),r.h},label,{FontRole::Body,enabled ? theme::kText : theme::kTextMuted});
  return changed;
}

void Context::SetFocus(Id id, bool text) {
  if (focus_ != id || focusIsText_ != text) { focusChangedMs_ = frameMs_; RequestRepaint(); }
  focus_ = id; focusIsText_ = text; focusSeen_ = true;
}
void Context::ClearFocus() {
  if (focus_) RequestRepaint();
  focus_ = 0; focusIsText_ = false;
}
float Context::CaretPhase() const { return ((frameMs_ - focusChangedMs_) / 500) % 2 ? 0.0f : 1.0f; }

bool Context::EditText(Id id, std::wstring* text, const TextBoxOpts& opts, TextState& st) {
  if (!HasFocus(id) || inert_ || !opts.enabled || openDropdown_) return false;
  bool changed = false;
  auto selected = [&] { return std::pair{std::min(st.caret,st.anchor),std::max(st.caret,st.anchor)}; };
  auto erase = [&] {
    auto [a,b] = selected();
    if (a == b) return false;
    text->erase(a,b-a); st.caret = st.anchor = a; changed = true; return true;
  };
  auto insert = [&](std::wstring_view value) {
    std::wstring normalized;
    normalized.reserve(std::min(value.size(),opts.maxLength));
    auto [a,b] = selected();
    size_t remaining = opts.maxLength > text->size()-(b-a) ? opts.maxLength-(text->size()-(b-a)) : 0;
    for (size_t i = 0; i < value.size() && normalized.size() < remaining; ++i) {
      wchar_t c = value[i];
      if (c == L'\r') { if (i+1 < value.size() && value[i+1] == L'\n') ++i; c = L'\n'; }
      if (c == L'\n' && !opts.multiline) c = L' ';
      if ((c < 32 && c != L'\n') || c == 127 || Low(c)) continue;
      if (High(c)) {
        if (i+1 >= value.size() || !Low(value[i+1]) || normalized.size()+2 > remaining) continue;
        normalized.push_back(c); normalized.push_back(value[++i]);
      } else normalized.push_back(c);
    }
    if (normalized.empty()) return;
    text->replace(a,b-a,normalized); st.caret = st.anchor = a+normalized.size(); changed = true;
  };
  auto move = [&](size_t position, bool shift) {
    st.caret = Boundary(*text,position);
    if (!shift) st.anchor = st.caret;
    focusChangedMs_ = frameMs_;
  };
  for (const auto& key : in_.keys) {
    bool ctrl = (key.mods & Mod::Ctrl) != 0, shift = (key.mods & Mod::Shift) != 0;
    auto [a,b] = selected();
    if (ctrl && key.vk == 'A') { st.anchor = 0; st.caret = text->size(); }
    else if (ctrl && (key.vk == 'C' || key.vk == 'X')) {
      if (!opts.password && a != b && CopyClipboard(renderer_->hwnd(),std::wstring_view(*text).substr(a,b-a)) && key.vk == 'X') erase();
      else if (opts.password && key.vk == 'X') erase();
    } else if ((ctrl && key.vk == 'V') || (shift && key.vk == VK_INSERT)) {
      insert(ReadClipboard(renderer_->hwnd(),opts.maxLength + 2));
    } else if (key.vk == VK_BACK) {
      if (!erase() && st.caret) { size_t old = st.caret; st.caret = Previous(*text,st.caret); st.anchor = old; erase(); }
    } else if (key.vk == VK_DELETE) {
      if (!erase() && st.caret < text->size()) { st.anchor = Next(*text,st.caret); erase(); }
    } else if (key.vk == VK_LEFT || key.vk == VK_RIGHT) {
      bool left = key.vk == VK_LEFT;
      size_t p = !shift && a != b ? (left ? a : b) : left ? Previous(*text,st.caret) : Next(*text,st.caret);
      if (ctrl) {
        if (left) { while (p && iswspace((*text)[p])) p = Previous(*text,p); while (p && !iswspace((*text)[Previous(*text,p)])) p = Previous(*text,p); }
        else { while (p < text->size() && !iswspace((*text)[p])) p = Next(*text,p); while (p < text->size() && iswspace((*text)[p])) p = Next(*text,p); }
      }
      move(p,shift);
    } else if (key.vk == VK_HOME || key.vk == VK_END) {
      size_t p = st.caret;
      if (ctrl || !opts.multiline) p = key.vk == VK_HOME ? 0 : text->size();
      else if (key.vk == VK_HOME) { while (p && (*text)[p-1] != L'\n') --p; }
      else { while (p < text->size() && (*text)[p] != L'\n') ++p; }
      move(p,shift);
    } else if (opts.multiline && (key.vk == VK_UP || key.vk == VK_DOWN)) {
      auto layout = Layout(*text,opts.font,st.layoutWidth,1e6f,true);
      FLOAT x=0,y=0; DWRITE_HIT_TEST_METRICS hit{};
      if (layout && SUCCEEDED(layout->HitTestTextPosition(static_cast<UINT32>(st.caret),FALSE,&x,&y,&hit))) {
        BOOL trailing=FALSE,inside=FALSE;
        float targetY = key.vk == VK_UP ? y-hit.height*0.5f : y+hit.height*1.5f;
        layout->HitTestPoint(x,targetY,&trailing,&inside,&hit);
        move(hit.textPosition + (trailing ? hit.length : 0),shift);
      }
    } else if (key.vk == VK_ESCAPE) { ClearFocus(); }
  }
  in_.keys.clear();
  if (HasFocus(id)) {
    std::wstring characters;
    characters.reserve(in_.chars.size()+1);
    for (wchar_t c : in_.chars) {
      if (st.pendingHighSurrogate) {
        if (Low(c)) { characters.push_back(st.pendingHighSurrogate); characters.push_back(c); st.pendingHighSurrogate = 0; continue; }
        st.pendingHighSurrogate = 0;
      }
      if (High(c)) { st.pendingHighSurrogate = c; continue; }
      if (Low(c)) continue;
      if (c == L'\r' || c == L'\n') { if (opts.multiline) characters.push_back(L'\n'); }
      else if (c >= 32 && c != 127) characters.push_back(c);
    }
    insert(characters);
  }
  in_.chars.clear();
  if (changed) { focusChangedMs_ = frameMs_; RequestRepaint(); }
  return changed;
}

bool Context::TextBox(Id id, const Rect& r, std::wstring* text, const TextBoxOpts& opts) {
  if (!text) return false;
  auto& st = textStates_[id];
  st.caret = Boundary(*text,st.caret); st.anchor = Boundary(*text,st.anchor);
  Rect inner = r.inset(10,opts.multiline ? 8.0f : 4.0f);
  st.layoutWidth = std::max(1.0f,inner.w);
  bool hover = opts.enabled && Hovered(r);
  if (HasFocus(id) && opts.enabled && !inert_) focusSeen_ = true;
  if (hover) { cursor_ = Cursor::Text; if (opts.tooltip) hoverTooltip_ = opts.tooltip; }
  std::wstring displayText;
  if (opts.password && !text->empty()) displayText.assign(text->size(), L'\x2022');
  const std::wstring_view shown = opts.password ? std::wstring_view(displayText) : std::wstring_view(*text);
  auto layout = Layout(shown,opts.font,inner.w,1e6f,opts.multiline);
  DWRITE_TEXT_METRICS metrics{};
  if (layout) layout->GetMetrics(&metrics);
  float top = opts.multiline ? inner.y : r.cy()-metrics.height/2;
  auto hitPosition = [&] {
    DWRITE_HIT_TEST_METRICS hit{}; BOOL trailing=FALSE,inside=FALSE;
    if (!layout || FAILED(layout->HitTestPoint(in_.mouseX-inner.x+st.scrollX,in_.mouseY-top+st.scrollY,&trailing,&inside,&hit))) return size_t{0};
    return Boundary(*text,hit.textPosition + (trailing ? hit.length : 0));
  };
  if (hover && (in_.leftPressed || in_.leftDoubleClick)) {
    bool fresh = !HasFocus(id);
    SetFocus(id,true); active_ = id; st.dragging = true;
    size_t p = hitPosition();
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    st.caret = p;
    if (!shift || fresh) st.anchor = p;
    if ((fresh && opts.selectAllOnFocus) || in_.leftDoubleClick) {
      if (fresh && opts.selectAllOnFocus) { st.anchor=0; st.caret=text->size(); }
      else {
        size_t a=p,b=p;
        while (a && !iswspace((*text)[Previous(*text,a)])) a=Previous(*text,a);
        while (b<text->size() && !iswspace((*text)[b])) b=Next(*text,b);
        st.anchor=a; st.caret=b;
      }
      st.dragging=false;
    }
    in_.leftPressed = in_.leftDoubleClick = false; mouseConsumed_=true;
    focusChangedMs_=frameMs_;
  } else if (active_ == id && st.dragging && in_.leftDown && !inert_) {
    st.caret=hitPosition(); focusChangedMs_=frameMs_;
  }
  if (!in_.leftDown || in_.leftReleased) st.dragging=false;
  bool changed = EditText(id,text,opts,st);
  if (changed) {
    if (opts.password) displayText.assign(text->size(), L'\x2022');
    const std::wstring_view updatedShown = opts.password ? std::wstring_view(displayText) : std::wstring_view(*text);
    layout=Layout(updatedShown,opts.font,inner.w,1e6f,opts.multiline);
    if (layout) layout->GetMetrics(&metrics);
  }
  top = opts.multiline ? inner.y : r.cy()-metrics.height/2;
  FLOAT caretX=0,caretY=0; DWRITE_HIT_TEST_METRICS caretHit{};
  if (layout) layout->HitTestTextPosition(static_cast<UINT32>(st.caret),FALSE,&caretX,&caretY,&caretHit);
  if (HasFocus(id)) {
    if (!opts.multiline) {
      if (caretX-st.scrollX > inner.w-2) st.scrollX=caretX-inner.w+2;
      if (caretX-st.scrollX < 0) st.scrollX=caretX;
    } else {
      st.scrollX=0;
      if (caretY+caretHit.height-st.scrollY > inner.h) st.scrollY=caretY+caretHit.height-inner.h;
      if (caretY-st.scrollY < 0) st.scrollY=caretY;
    }
  }
  if (opts.multiline && hover && in_.wheel != 0) {
    st.scrollY -= in_.wheel*36; in_.wheel=0; mouseConsumed_=true;
  }
  st.scrollX=std::clamp(st.scrollX,0.0f,std::max(0.0f,metrics.widthIncludingTrailingWhitespace-inner.w+2));
  st.scrollY=std::clamp(st.scrollY,0.0f,std::max(0.0f,metrics.height-inner.h));
  FillRound(r,theme::kRadiusControl,hover ? theme::kInputHover : theme::kInput);
  StrokeRound(r.inset(0.5f),theme::kRadiusControl,HasFocus(id) && !inert_ ? theme::kAccent : theme::kBorderStrong);
  PushClip(inner);
  float originX=inner.x-st.scrollX,originY=top-st.scrollY;
  if (HasFocus(id) && st.caret != st.anchor && layout && !inert_) {
    UINT32 count=0;
    UINT32 a=static_cast<UINT32>(std::min(st.caret,st.anchor)), n=static_cast<UINT32>(std::max(st.caret,st.anchor)-a);
    layout->HitTestTextRange(a,n,originX,originY,nullptr,0,&count);
    std::vector<DWRITE_HIT_TEST_METRICS> ranges(count);
    if (count && SUCCEEDED(layout->HitTestTextRange(a,n,originX,originY,ranges.data(),count,&count)))
      for (const auto& hit : ranges) FillRect({hit.left,hit.top,hit.width,hit.height},Opacity(theme::kAccent,0.38f));
  }
  if (text->empty()) Text(inner,opts.placeholder,{opts.font,theme::kTextMuted,Align::Left,!opts.multiline,opts.multiline,false});
  else if (layout) if (auto* brush=Brush(opts.enabled ? theme::kText : theme::kTextMuted))
    rt_->DrawTextLayout(D2D1::Point2F(originX,originY),layout.get(),brush,D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
  if (HasFocus(id) && !inert_ && opts.enabled && CaretPhase()>0)
    FillRect({originX+caretX,originY+caretY,1.0f/std::max(1.0f,scale_),std::max(caretHit.height,metrics.height>0 ? std::min(metrics.height,18.0f) : 16.0f)},theme::kText);
  PopClip();
  return changed;
}

bool Context::Dropdown(Id id, const Rect& r, int* index, const std::vector<std::wstring>& items, bool enabled) {
  if (!index) return false;
  bool changed=false;
  Id previousOwner=interactionOwner_;
  interactionOwner_=id;
  bool wasOpen=openDropdown_==id;
  if (wasOpen) dropdownSeen_=true;
  std::wstring_view label = *index>=0 && static_cast<size_t>(*index)<items.size() ? items[*index] : L"Select…";
  ButtonOpts opts; opts.enabled=enabled && !items.empty(); opts.align=Align::Left;
  if (Button(id,r,label,opts)) {
    openDropdown_=wasOpen ? 0 : id;
    dropdownScroll_=std::max(0,*index-3);
    dropdownSeen_=true; RequestRepaint();
  }
  Text({r.right()-26,r.y,18,r.h},icon::kDown,{FontRole::IconSmall,theme::kTextDim,Align::Center});
  if (openDropdown_==id && enabled && !inert_ && !items.empty()) {
    dropdownSeen_=true;
    constexpr float row=30;
    float below=bounds_.bottom()-r.bottom()-8,above=r.y-bounds_.y-8;
    bool upward=below<120 && above>below;
    int visible=std::max(1,std::min(static_cast<int>(items.size()),static_cast<int>(std::max(30.0f,std::min(240.0f,upward ? above : below))/row)));
    dropdownScroll_=std::clamp(dropdownScroll_,0,std::max(0,static_cast<int>(items.size())-visible));
    Rect popup{std::clamp(r.x,bounds_.x,std::max(bounds_.x,bounds_.right()-r.w)),upward ? r.y-visible*row-4 : r.bottom()+4,std::min(r.w,bounds_.w),visible*row};
    dropdownAnchor_=r; dropdownPopup_=popup;
    // Popup hit testing deliberately ignores the content clip. Interaction is completed
    // here while index/items still belong to the caller; only paint data is deferred.
    bool over=in_.mouseInside && popup.contains(in_.mouseX,in_.mouseY);
    if (over && in_.wheel!=0) {
      dropdownScroll_=std::clamp(dropdownScroll_-static_cast<int>(in_.wheel*3),0,std::max(0,static_cast<int>(items.size())-visible));
      in_.wheel=0; mouseConsumed_=true;
    }
    int hovered=over ? dropdownScroll_+std::clamp(static_cast<int>((in_.mouseY-popup.y)/row),0,visible-1) : -1;
    if (over) cursor_=Cursor::Hand;
    if (over && in_.leftPressed) {
      int choice=hovered;
      changed=*index!=choice; *index=choice;
      openDropdown_=0; active_=0;
      in_.leftPressed=in_.leftReleased=false; mouseConsumed_=true; RequestRepaint();
    }
    if (HasFocus(id)) {
      for (const auto& key : in_.keys) {
        int next=*index;
        if (key.vk==VK_ESCAPE || key.vk==VK_RETURN) { openDropdown_=0; RequestRepaint(); }
        else if (key.vk==VK_DOWN) next=std::min(static_cast<int>(items.size())-1,next+1);
        else if (key.vk==VK_UP) next=std::max(0,next-1);
        else if (key.vk==VK_HOME) next=0;
        else if (key.vk==VK_END) next=static_cast<int>(items.size())-1;
        if (next!=*index) { *index=next; changed=true; dropdownScroll_=std::clamp(next-visible/2,0,std::max(0,static_cast<int>(items.size())-visible)); }
      }
      in_.keys.clear(); in_.chars.clear();
    }
    if (openDropdown_==id) {
      std::vector<std::wstring> labels(items.begin()+dropdownScroll_,items.begin()+dropdownScroll_+visible);
      int first=dropdownScroll_,selected=*index;
      bool canUp=first>0,canDown=first+visible<static_cast<int>(items.size());
      Defer([this,popup,labels=std::move(labels),first,selected,hovered,canUp,canDown] {
        FillRound(popup.offset(0,4).inset(-3),8,Rgb(0,0.45f));
        FillRound(popup.inset(-2),7,theme::kSurface);
        StrokeRound(popup.inset(-2),7,theme::kBorderStrong);
        for (size_t n=0;n<labels.size();++n) {
          Rect item{popup.x,popup.y+static_cast<float>(n)*30,popup.w,30};
          int position=first+static_cast<int>(n);
          if (position==hovered || position==selected) FillRound(item.inset(2),4,position==hovered ? theme::kCardHover : theme::kAccentSoft);
          Text(item.inset(10,0),labels[n],{FontRole::Body,position==selected ? theme::kAccent : theme::kText});
        }
        if (canUp) FillRect({popup.x+8,popup.y,popup.w-16,2},theme::kAccent);
        if (canDown) FillRect({popup.x+8,popup.bottom()-2,popup.w-16,2},theme::kAccent);
      });
    }
  }
  interactionOwner_=previousOwner;
  return changed;
}

bool Context::Stepper(Id id, const Rect& r, int* value, int minV, int maxV, int step,
                       std::wstring_view suffix, bool enabled) {
  if (!value || minV>maxV) return false;
  bool changed=false;
  float width=std::min(30.0f,r.w/3);
  FillRound(r,theme::kRadiusControl,theme::kInput);
  ButtonOpts opts; opts.variant=ButtonVariant::Ghost;
  opts.enabled=enabled && *value>minV;
  if (Button(Id2("step.minus",id),{r.x,r.y,width,r.h},L"−",opts)) {
    int64_t v=static_cast<int64_t>(*value)-std::max(1,step);
    *value=static_cast<int>(std::clamp(v,static_cast<int64_t>(minV),static_cast<int64_t>(maxV))); changed=true;
  }
  opts.enabled=enabled && *value<maxV;
  if (Button(Id2("step.plus",id),{r.right()-width,r.y,width,r.h},L"+",opts)) {
    int64_t v=static_cast<int64_t>(*value)+std::max(1,step);
    *value=static_cast<int>(std::clamp(v,static_cast<int64_t>(minV),static_cast<int64_t>(maxV))); changed=true;
  }
  std::wstring label=std::to_wstring(*value); label.append(suffix);
  Text({r.x+width,r.y,r.w-2*width,r.h},label,{FontRole::Mono,enabled ? theme::kText : theme::kTextMuted,Align::Center});
  return changed;
}
void Context::Badge(const Rect& r, std::wstring_view text, const D2D1_COLOR_F& bg,
                     const D2D1_COLOR_F& fg, FontRole font) {
  FillRound(r,theme::kRadiusPill,bg); Text(r.inset(7,0),text,{font,fg,Align::Center});
}
float Context::BadgeWidth(std::wstring_view text, FontRole font) const {
  return const_cast<Context*>(this)->Measure(text,font).width+16;
}
void Context::ProgressBar(const Rect& r, float t, const D2D1_COLOR_F& fill) {
  FillRound(r,r.h/2,theme::kBorder);
  t=std::clamp(t,0.0f,1.0f);
  if (t>0) FillRound(r.withW(r.w*t),r.h/2,fill);
}
bool Context::NavItem(Id id, const Rect& r, const wchar_t* glyph, std::wstring_view label,
                       bool active, std::wstring_view trailingBadge) {
  ButtonOpts opts; opts.variant=ButtonVariant::Ghost; opts.active=active; opts.align=Align::Left; opts.icon=glyph;
  bool clicked=Button(id,r,label,opts);
  if (active) FillRound({r.x,r.y+8,3,r.h-16},1.5f,theme::kAccent);
  if (!trailingBadge.empty()) {
    float width=BadgeWidth(trailingBadge);
    Badge({r.right()-width-8,r.cy()-10,width,20},trailingBadge,theme::kInput,theme::kTextDim);
  }
  return clicked;
}
void Context::SectionLabel(const Rect& r, std::wstring_view text) {
  Text(r,text,{FontRole::Caption,theme::kTextMuted});
}
Rect Context::SettingRow(const Rect& r, std::wstring_view title, std::wstring_view description,
                          float controlWidth) {
  FillRound(r,theme::kRadiusCard,theme::kCard);
  StrokeRound(r.inset(0.5f),theme::kRadiusCard,theme::kBorder);
  Rect control{r.right()-16-controlWidth,r.cy()-16,controlWidth,32};
  Rect content{r.x+16,r.y+10,std::max(0.0f,control.x-r.x-32),r.h-20};
  if (description.empty()) Text(content,title,{FontRole::BodyStrong,theme::kText});
  else {
    Text({content.x,content.y,content.w,22},title,{FontRole::BodyStrong,theme::kText});
    Text({content.x,content.y+24,content.w,std::max(0.0f,content.h-24)},description,{FontRole::Small,theme::kTextDim,Align::Left,false,true,true});
  }
  return control;
}

float Context::BeginScroll(Id id, const Rect& view, float contentHeight) {
  auto& st=scrollStates_[id];
  st.content=std::max(0.0f,contentHeight); st.view=std::max(0.0f,view.h);
  float maxOffset=std::max(0.0f,st.content-st.view);
  if (Hovered(view) && in_.wheel!=0 && maxOffset>0) {
    st.offset-=in_.wheel*42; in_.wheel=0; mouseConsumed_=true;
  }
  st.offset=std::clamp(st.offset,0.0f,maxOffset);
  DrawScrollbar(view,st,id);
  scrollStack_.push_back(id); scrollViews_.push_back(view);
  PushClip(view);
  return st.offset;
}
void Context::DrawScrollbar(const Rect& view, ScrollState& st, Id id) {
  float maxOffset=std::max(0.0f,st.content-st.view);
  if (maxOffset<=0 || view.h<=0) { st.dragging=false; return; }
  Rect track{view.right()-9,view.y+2,7,std::max(0.0f,view.h-4)};
  float thumbHeight=std::min(track.h,std::max(24.0f,track.h*st.view/st.content));
  float travel=track.h-thumbHeight;
  Rect thumb{track.x,track.y+(travel>0 ? st.offset/maxOffset*travel : 0),track.w,thumbHeight};
  Id dragId=Id2("scroll.thumb",id);
  if (Hovered(track) && in_.leftPressed) {
    if (!thumb.contains(in_.mouseX,in_.mouseY)) st.offset=std::clamp((in_.mouseY-track.y-thumbHeight/2)/std::max(1.0f,travel)*maxOffset,0.0f,maxOffset);
    st.dragging=true; st.dragStart=in_.mouseY; st.dragOffset=st.offset;
    active_=dragId; mouseConsumed_=true; in_.leftPressed=false;
  }
  if (st.dragging && active_==dragId && in_.leftDown && !inert_) {
    st.offset=std::clamp(st.dragOffset+(in_.mouseY-st.dragStart)/std::max(1.0f,travel)*maxOffset,0.0f,maxOffset);
    mouseConsumed_=true;
  }
  if (!in_.leftDown || in_.leftReleased) st.dragging=false;
  if (Hovered(track)) cursor_=Cursor::Hand;
}
void Context::EndScroll() {
  if (scrollStack_.empty()) return;
  Id id=scrollStack_.back(); Rect view=scrollViews_.back();
  scrollStack_.pop_back(); scrollViews_.pop_back(); PopClip();
  auto& st=scrollStates_[id];
  if (st.content<=st.view || view.h<=4) return;
  Rect track{view.right()-9,view.y+2,7,view.h-4};
  float height=std::min(track.h,std::max(24.0f,track.h*st.view/st.content));
  Rect thumb{track.x,track.y+(track.h-height)*st.offset/(st.content-st.view),track.w,height};
  FillRound(track,3.5f,Opacity(theme::kInput,0.8f));
  FillRound(thumb,3.5f,st.dragging || Hovered(track) ? theme::kTextMuted : theme::kBorderStrong);
}
void Context::ScrollTo(Id id, float offset) { scrollStates_[id].offset=std::max(0.0f,offset); RequestRepaint(); }
void Context::BeginInert() {
  ++inert_;
  // A newly opened modal owns focus; stale page dropdowns cannot overlay it.
  if (openDropdown_) { openDropdown_=0; RequestRepaint(); }
}
void Context::EndInert() { if (inert_>0) --inert_; }
void Context::DimBackground(float alpha) { FillRect(bounds_,Rgb(0x05070A,std::clamp(alpha,0.0f,1.0f))); }
void Context::Defer(std::function<void()> fn) { deferred_.push_back(std::move(fn)); }

}  // namespace chatter::ui
