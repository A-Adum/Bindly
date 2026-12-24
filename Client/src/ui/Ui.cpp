#include "ui/Ui.h"
#include "config/Model.h"
#include "input/KeyNames.h"
#include "ui/ControllerTextures.h"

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
constexpr float kModalDim = 0.66f;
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
    wheel_ = {};
    controller_ = {};
    modalShot_.reset();
    brushes_.clear();
    pickerWhite_.reset(); pickerBlack_.reset(); pickerHue_.reset();
    formats_.clear();
    rendererGeneration_ = renderer.deviceGeneration();
  }
  renderer_ = &renderer;
  rt_ = renderer.rt();
  in_ = input;
  auto size = renderer.sizeDip();
  bounds_ = {0, 0, size.width, size.height};
  scale_ = renderer.scale();
  repaint_ = mouseConsumed_ = focusSeen_ = dropdownSeen_ = tooltipPending_ = false;
  hot_ = interactionOwner_ = 0;
  inert_ = 0;
  cursor_ = Cursor::Arrow;
  hoverTooltip_.clear();
  clipStack_.clear();
  scrollStack_.clear();
  scrollViews_.clear();
  deferred_.clear();
  frameMs_ = GetTickCount64();
  // The first frame after an idle spell must not swallow the whole transition, and extra
  // frames from fast mouse input must not speed it up.
  const double now = NowMs();
  dt_ = static_cast<float>(std::min(now - frameTime_, moving_ ? 50.0 : 16.0));
  frameTime_ = now;
  ++frame_;
  motion_ = MotionEnabled();
  moving_ = dropdownPainted_ = false;
  inputEvent_ = in_.leftPressed || in_.leftReleased || !in_.keys.empty();
  fx_.clear();
  modals_.clear();
  // Blended colours and one-off ids accumulate; both caches rebuild on demand.
  if (brushes_.size() > 512) brushes_.clear();
  if (anims_.size() > 2048) std::erase_if(anims_, [this](const auto& a) { return a.second.frame + 1 < frame_; });
  if (in_.leftPressed || in_.rightPressed) tabFocus_ = false;
  for (const auto& key : in_.keys) {
    if (key.vk == VK_TAB && !(key.mods & ~Mod::Shift)) {
      openDropdown_ = 0;
      MoveFocus((key.mods & Mod::Shift) != 0);
    }
  }
  tabStops_.clear();
  focusRect_ = {};
  if (openDropdown_ && in_.leftPressed &&
      !dropdownAnchor_.contains(in_.mouseX, in_.mouseY) &&
      !dropdownPopup_.contains(in_.mouseX, in_.mouseY)) {
    openDropdown_ = 0;
    in_.leftPressed = in_.leftReleased = false;
    mouseConsumed_ = true;
    active_ = 0;
  }
}

Context::AnimState& Context::Track(Id id, float initial, bool* advance) {
  auto& state = anims_[id];
  // A repeated id in one frame reads the first caller's value, so two callers that
  // disagree cannot keep each other animating forever.
  *advance = state.frame != frame_;
  if (state.frame + 1 < frame_) state.value = initial;
  state.frame = frame_;
  return state;
}
float Context::Animate(Id id, float target, float ms, float from) {
  bool advance = false;
  auto& state = Track(id, from < 0 ? target : from, &advance);
  if (advance) {
    state.value = motion_ ? Approach(state.value, target, dt_ / ms) : target;
    if (state.value != target) { moving_ = true; RequestRepaint(); }
  }
  return state.value;
}
float Context::Glide(Id id, float target, float epsilon) {
  bool advance = false;
  auto& state = Track(id, target, &advance);
  if (advance) {
    state.value += (target - state.value) * (1.0f - std::exp(-dt_ / 48.0f));
    if (!motion_ || std::abs(target - state.value) < epsilon) state.value = target;
    else { moving_ = true; RequestRepaint(); }
  }
  return state.value;
}
size_t Context::BeginFx(float opacity, float dx, float dy, float zoom, float cx, float cy) {
  const size_t depth = fx_.size();
  if (!rt_) return depth;
  FxState fx{{}, opacity < 1.0f, clipStack_.size()};
  rt_->GetTransform(&fx.transform);
  if (fx.layer) rt_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                     D2D1::IdentityMatrix(), std::max(0.0f, opacity)), nullptr);
  rt_->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom, D2D1::Point2F(cx, cy)) *
                    D2D1::Matrix3x2F::Translation(dx, dy) * fx.transform);
  fx_.push_back(fx);
  return depth;
}
void Context::EndFx(size_t depth) {
  while (fx_.size() > depth) {
    // Layers and clips must unwind in order, even past a page that returned early.
    while (clipStack_.size() > fx_.back().clips) PopClip();
    rt_->SetTransform(fx_.back().transform);
    if (fx_.back().layer) rt_->PopLayer();
    fx_.pop_back();
  }
}
size_t Context::Enter(Id id, float dx, float dy) {
  const float t = EaseOut(Animate(id, 1, 200, 0));
  return BeginFx(t, dx * (1 - t), dy * (1 - t));
}

void Context::EndFrame() {
  EndFx();
  while (!clipStack_.empty()) PopClip();
  // Deferred work must own all its data. In particular dropdowns never capture callers.
  for (size_t i = 0; i < deferred_.size(); ++i) {
    auto draw = std::move(deferred_[i]);
    draw();
    EndFx();
  }
  deferred_.clear();
  while (!clipStack_.empty()) PopClip();
  UpdateModalExit();
  if (keyboardFocus() && focusSeen_ && !focusRect_.empty()) {
    PushClip(focusClip_);
    StrokeRound(focusRect_.inset(1), theme::kRadiusControl, theme::kAccentText, 2);
    PopClip();
  }
  DrawDropdownExit();
  DrawTooltip();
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
  float size = 14.0f;
  DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
  const wchar_t* family = theme::kFontUi;
  const wchar_t* fallback = theme::kFontUiFallback;
  switch (role) {
    case FontRole::BodyStrong: weight = DWRITE_FONT_WEIGHT_SEMI_BOLD; break;
    case FontRole::Small: size = 12.5f; break;
    case FontRole::SmallStrong:
    case FontRole::Caption: size = 12.5f; weight = DWRITE_FONT_WEIGHT_SEMI_BOLD; break;
    case FontRole::Title: size = 22; weight = DWRITE_FONT_WEIGHT_BOLD; family = theme::kFontDisplay; break;
    case FontRole::Heading: size = 16; weight = DWRITE_FONT_WEIGHT_SEMI_BOLD; family = theme::kFontDisplay; break;
    case FontRole::Large: size = 26; weight = DWRITE_FONT_WEIGHT_SEMI_BOLD; family = theme::kFontDisplay; break;
    case FontRole::Nav: size = 14; weight = DWRITE_FONT_WEIGHT_SEMI_BOLD; break;
    case FontRole::Mono: size = 12.5f; family = theme::kFontMono; fallback = L"Consolas"; break;
    case FontRole::MonoSmall: size = 11; family = theme::kFontMono; fallback = L"Consolas"; break;
    case FontRole::Icon: size = 14; family = theme::kFontIcon; fallback = theme::kFontIconFallback; break;
    case FontRole::IconSmall: size = 11; family = theme::kFontIcon; fallback = theme::kFontIconFallback; break;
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
  if (FAILED(renderer_->dwrite()->CreateTextFormat(family, nullptr, weight,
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
      advanced->SetCharacterSpacing(0.1f, 0.1f, 0, {0, static_cast<UINT32>(text.size())});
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
  if (!rt_ || r.empty() || text.empty() || (!clipStack_.empty() && r.intersect(clipStack_.back()).empty())) return;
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
bool Context::ConsumeKey(uint32_t vk, uint32_t mods) {
  if (!interactive() || focusIsText_) return false;
  auto it = std::find_if(in_.keys.begin(), in_.keys.end(), [&](const KeyPress& key) {
    return key.vk == vk && key.mods == mods;
  });
  if (it == in_.keys.end()) return false;
  in_.keys.erase(it);
  RequestRepaint();
  return true;
}

void Context::MoveFocus(bool backward) {
  if (tabStops_.empty()) return;
  const auto count = tabStops_.size();
  auto current = std::find_if(tabStops_.begin(), tabStops_.end(), [&](TabStop s) { return s.id == focus_; });
  const size_t index = current == tabStops_.end() ? (backward ? count - 1 : 0)
      : (static_cast<size_t>(current - tabStops_.begin()) + (backward ? count - 1 : 1)) % count;
  const auto next = tabStops_[index];
  SetFocus(next.id, next.text);
  tabFocus_ = revealFocus_ = true;
}

void Context::RegisterTabStop(Id id, const Rect& r, bool text) {
  if (r.empty() || inert_) return;
  tabStops_.push_back({id, text});
  if (focus_ != id) return;
  focusSeen_ = true;
  focusRect_ = r;
  focusClip_ = clipStack_.empty() ? bounds_ : clipStack_.back();
  if (revealFocus_ && !scrollStack_.empty()) {
    const Rect& view = scrollViews_.back();
    auto& st = scrollStates_[scrollStack_.back()];
    if (r.y < view.y || r.bottom() > view.bottom()) {
      const float delta = r.y < view.y ? r.y - view.y - 4 : r.bottom() - view.bottom() + 4;
      st.shown = st.offset = std::clamp(st.shown + delta, 0.0f, std::max(0.0f, st.content - st.view));
      RequestRepaint();
    }
  }
  revealFocus_ = false;
}

bool Context::Clicked(Id id, const Rect& r, bool enabled) {
  if (!enabled || inert_ || r.empty()) return false;
  RegisterTabStop(id, r, false);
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

void Context::Controller(const Rect& area, int style, const ControllerSkin& skin, const ControllerTexture& texture,
                         const ControllerDiagnostics& input, uint32_t* selection) {
  if (!rt_ || area.empty() || (!clipStack_.empty() && area.intersect(clipStack_.back()).empty())) return;
  const auto bounds = area.d2d();
  const auto hovered = selection && Hovered(area)
      ? ControllerArt::HitTest(bounds, style, in_.mouseX, in_.mouseY) : 0u;
  if (hovered) {
    if (Clicked(Id2("pad.btn", hovered), area, true)) *selection ^= hovered;
    SetTooltip({in_.mouseX, in_.mouseY, 1, 1}, GamepadButtonSingleName(hovered, style).c_str());
  }
  controller_.Draw(rt_, renderer_->dwrite(), bounds, style, skin.Colors(style), texture, input,
                   selection ? *selection : 0, hovered, SkinMotion::Now(skin.effect, skin.effectSpeed));
}

bool Context::ImagePreview(ImageCache& cache, const Rect& destination, const ControllerTexture& image) {
  if (!rt_ || destination.empty() || !image.pixels) return false;
  if (!cache.bitmap || cache.generation != renderer_->deviceGeneration()) {
    const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    if (FAILED(rt_->CreateBitmap({image.width, image.height}, image.pixels.get(), image.width * 4,
                                 D2D1::BitmapProperties(format, 96, 96), cache.bitmap.put()))) return false;
    cache.generation = renderer_->deviceGeneration();
  }
  rt_->DrawBitmap(cache.bitmap.get(), destination.d2d());
  return true;
}

void Context::Wheel(float x, float y, float radius, WheelArt::Sectors sectors) {
  if (!rt_) return;
  // More than one wheel can be on screen, so the position is part of the key.
  const uint64_t place = static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(y) << 3;
  for (size_t i = 0; i < sectors.size(); ++i)
    sectors[i].glow = Smooth(Animate(Id2("wheel.glow", place | i), sectors[i].selected ? 1.0f : 0.0f, 120));
  wheel_.Draw(rt_, x, y, radius, sectors);
}

bool Context::Button(Id id, const Rect& r, std::wstring_view label, const ButtonOpts& opts) {
  if (r.empty()) return false;
  bool clicked = Clicked(id,r,opts.enabled);
  const bool over = opts.enabled && Hovered(r);
  const float hover = Hover(id,over);
  const float press = Smooth(Animate(Id2("press",id),over && Pressed(id) ? 1.0f : 0.0f,80));
  auto blend = [&](const D2D1_COLOR_F& rest, const D2D1_COLOR_F& hot, const D2D1_COLOR_F& down) {
    return Mix(Mix(rest,hot,hover),down,press);
  };
  D2D1_COLOR_F fill = Rgb(0,0), stroke = Rgb(0,0), fg = theme::kText;
  float radius = opts.radius;
  switch (opts.variant) {
    case ButtonVariant::Primary:
      fill = blend(theme::kAccent,theme::kAccentHover,theme::kAccentPress);
      fg = theme::kTextOnAccent;
      break;
    case ButtonVariant::Danger:
      fill = blend(theme::kDangerSoft,Opacity(theme::kDanger,0.24f),Opacity(theme::kDanger,0.32f));
      fg = theme::kDanger;
      break;
    case ButtonVariant::Success:
      fill = blend(theme::kSuccessSoft,Opacity(theme::kSuccess,0.24f),Opacity(theme::kSuccess,0.32f));
      fg = theme::kSuccess;
      break;
    case ButtonVariant::Ghost:
      fill = opts.active ? theme::kAccentSoft : blend(Rgb(0,0),theme::kHover,Rgb(0xFFFFFF,0.08f));
      fg = opts.active ? theme::kAccentText : Mix(theme::kTextDim,theme::kText,hover);
      break;
    case ButtonVariant::Outline:
      fill = opts.active ? theme::kAccentFill : blend(theme::kSurface,theme::kCardHover,theme::kCardActive);
      stroke = opts.active ? theme::kAccent : Mix(theme::kBorderStrong,Rgb(0x5A5F68),hover);
      break;
    case ButtonVariant::Secondary:
    default:
      fill = opts.active ? theme::kAccentFill : blend(theme::kSurface,theme::kCardHover,theme::kCardActive);
      stroke = opts.active ? theme::kAccent : theme::kBorderStrong;
      break;
  }
  if (!opts.enabled) { fill = Opacity(fill,0.45f); stroke = Opacity(stroke,0.45f); fg = theme::kTextMuted; }
  // Square caption buttons fill their slot edge to edge and only change colour.
  const Rect body = radius > 0 ? r.inset(press) : r;
  if (fill.a > 0) FillRound(body,radius,fill);
  if (stroke.a > 0) StrokeRound(body.inset(0.5f),radius,stroke);
  const FontRole font = r.h < 26 ? FontRole::SmallStrong : FontRole::BodyStrong;
  Rect content = r.inset(r.w < 48 ? 2.0f : 7.0f,0);
  if (opts.icon) {
    const FontRole iconFont = r.h < 26 ? FontRole::IconSmall : FontRole::Icon;
    float labelWidth = label.empty() ? 0.0f : Measure(label,font).width;
    float glyph = r.h < 26 ? 12.0f : 16.0f;
    float total = label.empty() ? glyph : std::min(content.w, glyph + 7 + labelWidth);
    float x = opts.align == Align::Center ? r.cx() - total/2 : opts.align == Align::Right ? content.right()-total : content.x;
    Text({x,r.y,glyph,r.h},opts.icon,{iconFont,fg,Align::Center});
    content.x = x + glyph + 7; content.w = std::max(0.0f,r.right()-8-content.x);
  }
  if (!label.empty()) Text(content,label,{font,fg,opts.icon ? Align::Left : opts.align});
  if (Hovered(r)) {
    if (opts.tooltip) SetTooltip(r,opts.tooltip);
    else if (!label.empty() && Measure(label,font).width > content.w) {
      hoverTooltip_.assign(label); hoverTooltipAnchor_ = r;
    }
  }
  return clicked;
}
bool Context::IconButton(Id id, const Rect& r, const wchar_t* glyph, const ButtonOpts& opts) {
  ButtonOpts copy = opts; copy.icon = glyph;
  return Button(id,r,L"",copy);
}
bool Context::Card(Id id, const Rect& r, bool clickable, bool selected, const D2D1_COLOR_F* tint) {
  bool clicked = clickable && Clicked(id,r,true);
  const float hover = Hover(id,clickable && Hovered(r));
  const float on = Smooth(Animate(Id2("card.on",id),selected ? 1.0f : 0.0f,140));
  FillRound(r,theme::kRadiusCard,Mix(Mix(theme::kCard,theme::kCardHover,hover),theme::kCardActive,on));
  StrokeRound(r.inset(0.5f),theme::kRadiusCard,
              Mix(Mix(theme::kBorder,theme::kBorderStrong,hover),tint ? *tint : theme::kAccent,on));
  if (tint && !selected) FillRound(r.inset(1), theme::kRadiusCard, Opacity(*tint, 0.06f));
  return clicked;
}
bool Context::Toggle(Id id, const Rect& r, bool* value, bool enabled) {
  if (!value || r.empty()) return false;
  bool changed = Clicked(id,r,enabled);
  if (changed) *value = !*value;
  const float hover = Hover(id,enabled && Hovered(r));
  const float on = Smooth(Animate(Id2("toggle",id),*value ? 1.0f : 0.0f,160));
  Rect track{r.right()-42,r.cy()-11,42,22};
  const auto fill = Mix(Mix(theme::kToggleOff,Rgb(0x45484F),hover),Mix(theme::kAccent,theme::kAccentHover,hover),on);
  FillRound(track,11,Opacity(fill, enabled ? 1.0f : 0.4f));
  // The knob stretches while it travels, widest halfway across.
  const float stretch = 12.0f*on*(1-on);
  const float knob = Lerp(track.x+11,track.right()-11,on);
  FillRound({knob-7.5f-stretch,track.cy()-7.5f,15+2*stretch,15},7.5f,
            Opacity(Mix(theme::kKnobOff,theme::kTextOnAccent,on), enabled ? 1.0f : 0.5f));
  return changed;
}
bool Context::Slider(Id id, const Rect& r, int* value, int minV, int maxV,
                     std::wstring_view suffix, bool enabled) {
  if (!value || r.empty() || minV >= maxV) return false;
  const int before = *value;
  Rect bar = r;
  const Rect label = bar.CutRight(r.w >= 150 ? 62 : 0);
  const Rect track = bar.inset(9, 0).centeredV(5);
  const bool hover = enabled && Hovered(bar);
  if (enabled && !inert_) {
    RegisterTabStop(id, bar, false);
    if (hover && in_.leftPressed) {
      SetFocus(id, false);
      active_ = id;
      in_.leftPressed = false;
      mouseConsumed_ = true;
    }
    if (hover || Pressed(id)) cursor_ = Cursor::Hand;
    if (Pressed(id) && (in_.leftDown || in_.leftReleased) && track.w > 0) {
      *value = minV + static_cast<int>(std::lround(Clamp01((in_.mouseX - track.x) / track.w) * (maxV - minV)));
      if (in_.leftReleased) { in_.leftReleased = false; active_ = 0; }
    }
    if (HasFocus(id)) {
      if (ConsumeKey(VK_LEFT) || ConsumeKey(VK_DOWN)) *value = std::max(minV, *value - 1);
      if (ConsumeKey(VK_RIGHT) || ConsumeKey(VK_UP)) *value = std::min(maxV, *value + 1);
      if (ConsumeKey(VK_HOME)) *value = minV;
      if (ConsumeKey(VK_END)) *value = maxV;
    }
  }
  const float t = Clamp01(float(*value - minV) / (maxV - minV));
  const auto color = enabled ? theme::kAccent : theme::kKnobOff;
  FillRound(track, 3, theme::kToggleOff);
  FillRound(track.withW(t * track.w), 3, color);
  const float x = track.x + t * track.w;
  FillCircle(x, track.cy(), hover || Pressed(id) ? 9 : 8, theme::kText);
  FillCircle(x, track.cy(), 6, color);
  if (!label.empty()) Text(label, std::to_wstring(*value).append(suffix),
                           {FontRole::BodyStrong, theme::kText, Align::Right});
  if (before != *value) RequestRepaint();
  return before != *value;
}

bool Context::Checkbox(Id id, const Rect& r, bool* value, std::wstring_view label, bool enabled) {
  if (!value || r.empty()) return false;
  bool changed = Clicked(id,r,enabled);
  if (changed) *value = !*value;
  const float hover = Hover(id,enabled && Hovered(r));
  const float on = Smooth(Animate(Id2("check",id),*value ? 1.0f : 0.0f,130));
  Rect box{r.x,r.cy()-8,16,16};
  FillRound(box,4,theme::kInput);
  StrokeRound(box.inset(0.5f),4,Mix(theme::kBorderStrong,Rgb(0x5A5F68),hover));
  if (on > 0) {
    FillRound(box.inset(8*(1-on)),4,Opacity(theme::kAccent,enabled ? 1.0f : 0.4f));
    Text(box,icon::kCheck,{FontRole::IconSmall,Opacity(theme::kTextOnAccent,on),Align::Center});
  }
  Text({r.x+25,r.y,std::max(0.0f,r.w-25),r.h},label,{FontRole::Body,enabled ? theme::kText : theme::kTextMuted});
  return changed;
}

void Context::SetFocus(Id id, bool text) {
  if (focus_ != id || focusIsText_ != text) { focusChangedMs_ = frameMs_; RequestRepaint(); }
  focus_ = id; focusIsText_ = text; focusSeen_ = true;
}
void Context::ClearFocus() {
  if (focus_) RequestRepaint();
  focus_ = 0; focusIsText_ = false;
  tabFocus_ = revealFocus_ = false;
  openDropdown_ = 0;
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
  if (opts.icon) inner = inner.insetLTRB(20,0,0,0);
  st.layoutWidth = std::max(1.0f,inner.w);
  bool hover = opts.enabled && Hovered(r);
  if (opts.enabled) RegisterTabStop(id, r, true);
  if (hover) { cursor_ = Cursor::Text; if (opts.tooltip) SetTooltip(r,opts.tooltip); }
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
  const bool focused = HasFocus(id) && !inert_;
  const float hot = Hover(id,hover);
  const float lit = Smooth(Animate(Id2("text.focus",id),focused ? 1.0f : 0.0f,130));
  FillRound(r,theme::kRadiusControl,Mix(theme::kInput,theme::kInputHover,std::max(hot,lit)));
  StrokeRound(r.inset(0.5f),theme::kRadiusControl,Mix(Mix(theme::kBorderStrong,Rgb(0x5A5F68),hot),theme::kAccent,lit));
  if (opts.icon) Text({r.x+8,r.y,18,opts.multiline ? 30.0f : r.h},opts.icon,{FontRole::IconSmall,focused ? theme::kText : theme::kTextMuted,Align::Center});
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
  if (!index || r.empty()) return false;
  bool changed=false;
  Id previousOwner=interactionOwner_;
  interactionOwner_=id;
  bool wasOpen=openDropdown_==id;
  if (wasOpen) dropdownSeen_=true;
  std::wstring_view label = *index>=0 && static_cast<size_t>(*index)<items.size() ? std::wstring_view(items[*index]) : L"Select…";
  const bool usable = enabled && !items.empty();
  if (Clicked(id,r,usable)) {
    openDropdown_=wasOpen ? 0 : id;
    dropdownScroll_=static_cast<float>(std::max(0,*index-3));
    dropdownSeen_=true; RequestRepaint();
  }
  {
    const bool open = openDropdown_==id;
    const float hover = Hover(id,usable && Hovered(r));
    const float lit = Smooth(Animate(Id2("drop.lit",id),open ? 1.0f : 0.0f,130));
    FillRound(r,theme::kRadiusControl,Opacity(Mix(theme::kInput,theme::kInputHover,std::max(hover,lit)),usable ? 1.0f : 0.5f));
    StrokeRound(r.inset(0.5f),theme::kRadiusControl,Mix(Mix(theme::kBorderStrong,Rgb(0x5A5F68),hover),theme::kAccent,lit));
    Text({r.x+10,r.y,std::max(0.0f,r.w-36),r.h},label,{FontRole::Body,usable ? theme::kText : theme::kTextMuted});
    Text({r.right()-26,r.y,18,r.h},open ? icon::kUp : icon::kDown,{FontRole::IconSmall,theme::kTextDim,Align::Center});
  }
  if (openDropdown_==id && enabled && !inert_ && !items.empty()) {
    dropdownSeen_=true;
    constexpr float row=30;
    float below=bounds_.bottom()-r.bottom()-8,above=r.y-bounds_.y-8;
    const int count=static_cast<int>(items.size());
    const int rows=std::min(count,8);
    bool upward=below<rows*row && above>below;
    int visible=std::clamp(static_cast<int>((upward ? above : below)/row),1,rows);
    const int maxScroll=count-visible;
    Rect popup{std::clamp(r.x,bounds_.x,std::max(bounds_.x,bounds_.right()-r.w)),upward ? r.y-visible*row-8 : r.bottom()+8,std::min(r.w,bounds_.w),visible*row};
    dropdownAnchor_=r; dropdownPopup_=popup;
    // Popup hit testing deliberately ignores the content clip. Interaction is completed
    // here while index/items still belong to the caller; only paint data is deferred.
    bool over=in_.mouseInside && popup.contains(in_.mouseX,in_.mouseY);
    if (over && in_.wheel!=0) {
      dropdownScroll_-=in_.wheel*3;
      in_.wheel=0; mouseConsumed_=true;
    }
    dropdownScroll_=std::clamp(dropdownScroll_,0.0f,static_cast<float>(maxScroll));
    int first=static_cast<int>(std::round(dropdownScroll_));
    int hovered=over ? first+std::clamp(static_cast<int>((in_.mouseY-popup.y)/row),0,visible-1) : -1;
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
        if (next!=*index) {
          *index=next; changed=true;
          first=std::clamp(next-visible/2,0,maxScroll);
          dropdownScroll_=static_cast<float>(first);
        }
      }
      in_.keys.clear(); in_.chars.clear();
    }
    if (openDropdown_==id) {
      std::vector<std::wstring> labels(items.begin()+first,items.begin()+first+visible);
      int selected=*index;
      bool canUp=first>0,canDown=first+visible<static_cast<int>(items.size());
      dropdownShift_=upward ? 8.0f : -8.0f;
      dropdownPaint_=[this,popup,labels=std::move(labels),first,selected,hovered,canUp,canDown] {
        Rect frame=popup.inset(-4);
        Shadow(frame,8,12,0.4f);
        FillRound(frame,8,theme::kSurfaceRaised);
        StrokeRound(frame.inset(0.5f),8,theme::kBorderStrong);
        for (size_t n=0;n<labels.size();++n) {
          Rect item{popup.x,popup.y+static_cast<float>(n)*30,popup.w,30};
          int position=first+static_cast<int>(n);
          if (position==hovered) FillRound(item.inset(0,1),5,theme::kHover);
          if (position==selected) Text({item.right()-26,item.y,18,item.h},icon::kCheck,{FontRole::IconSmall,theme::kAccentText,Align::Center});
          Text({item.x+10,item.y,item.w-40,item.h},labels[n],{FontRole::Body,position==selected ? theme::kText : theme::kTextDim});
        }
        if (canUp) Text({popup.cx()-9,popup.y-4,18,10},icon::kUp,{FontRole::IconSmall,theme::kTextMuted,Align::Center});
        if (canDown) Text({popup.cx()-9,popup.bottom()-6,18,10},icon::kDown,{FontRole::IconSmall,theme::kTextMuted,Align::Center});
      };
      Defer([this,id] {
        const size_t depth=Enter(Id2("drop.open",id),0,dropdownShift_);
        dropdownPaint_();
        EndFx(depth);
        dropdownPainted_=true;
      });
    }
  }
  interactionOwner_=previousOwner;
  return changed;
}

bool Context::Stepper(Id id, const Rect& r, int* value, int minV, int maxV, int step,
                       std::wstring_view suffix, bool enabled) {
  if (!value || r.empty() || minV>maxV) return false;
  bool changed=false;
  float width=std::min(28.0f,r.w/3);
  FillRound(r,theme::kRadiusControl,theme::kInput);
  StrokeRound(r.inset(0.5f),theme::kRadiusControl,theme::kBorderStrong);
  ButtonOpts opts; opts.variant=ButtonVariant::Ghost;
  opts.enabled=enabled && *value>minV;
  if (Button(Id2("step.minus",id),{r.x+1,r.y+1,width-1,r.h-2},L"−",opts)) {
    int64_t v=static_cast<int64_t>(*value)-std::max(1,step);
    *value=static_cast<int>(std::clamp(v,static_cast<int64_t>(minV),static_cast<int64_t>(maxV))); changed=true;
  }
  opts.enabled=enabled && *value<maxV;
  if (Button(Id2("step.plus",id),{r.right()-width,r.y+1,width-1,r.h-2},L"+",opts)) {
    int64_t v=static_cast<int64_t>(*value)+std::max(1,step);
    *value=static_cast<int>(std::clamp(v,static_cast<int64_t>(minV),static_cast<int64_t>(maxV))); changed=true;
  }
  std::wstring label=std::to_wstring(*value); label.append(suffix);
  Text({r.x+width,r.y,r.w-2*width,r.h},label,{FontRole::Body,enabled ? theme::kText : theme::kTextMuted,Align::Center});
  return changed;
}
bool Context::Segmented(Id id, const Rect& r, int* index, const std::vector<std::wstring>& items, bool enabled) {
  if (!index || items.empty()) return false;
  bool changed=false;
  FillRound(r,theme::kRadiusControl,theme::kInput);
  StrokeRound(r.inset(0.5f),theme::kRadiusControl,theme::kBorderStrong);
  const float w=r.w/static_cast<float>(items.size());
  if (*index>=0 && static_cast<size_t>(*index)<items.size()) {
    const float at=Glide(Id2("seg.pill",id),static_cast<float>(*index),0.004f);
    const Rect pill=Rect{r.x+w*at,r.y,w,r.h}.inset(3);
    FillRound(pill,theme::kRadiusControl-2,theme::kAccentFill);
    StrokeRound(pill.inset(0.5f),theme::kRadiusControl-2,theme::kAccent);
  }
  for (size_t i=0;i<items.size();++i) {
    Rect seg{r.x+w*static_cast<float>(i),r.y,w,r.h};
    const Id segId=Id2("seg",id ^ (static_cast<uint64_t>(i)*0x9E3779B97F4A7C15ull));
    const bool selected=*index==static_cast<int>(i);
    if (Clicked(segId,seg,enabled) && !selected) { *index=static_cast<int>(i); changed=true; RequestRepaint(); }
    const bool on=*index==static_cast<int>(i);
    const float hover=Hover(segId,enabled && !on && Hovered(seg));
    if (hover>0) FillRound(seg.inset(3),theme::kRadiusControl-2,Opacity(theme::kHover,hover));
    if (enabled && Hovered(seg) && Measure(items[i], FontRole::BodyStrong).width > seg.w - 12)
      SetTooltip(seg, items[i].c_str());
    const float lit=std::max(hover,Smooth(Animate(Id2("seg.text",segId),on ? 1.0f : 0.0f,130)));
    Text(seg.inset(6,0),items[i],{r.h<26 ? FontRole::SmallStrong : FontRole::BodyStrong,
         enabled ? Mix(theme::kTextDim,theme::kText,lit) : theme::kTextMuted,Align::Center});
  }
  return changed;
}
void Context::Badge(const Rect& r, std::wstring_view text, const D2D1_COLOR_F& bg,
                     const D2D1_COLOR_F& fg, FontRole font) {
  FillRound(r,std::min(r.h*0.5f,5.0f),bg); Text(r.inset(6,0),text,{font,fg,Align::Center});
}
float Context::BadgeWidth(std::wstring_view text, FontRole font) const {
  return const_cast<Context*>(this)->Measure(text,font).width+16;
}
void Context::ProgressBar(const Rect& r, float t, const D2D1_COLOR_F& fill) {
  FillRound(r,r.h/2,theme::kToggleOff);
  t=std::clamp(t,0.0f,1.0f);
  if (t>0) FillRound(r.withW(r.w*t),r.h/2,fill);
}
void Context::NavHighlight() {
  if (navTarget_.empty()) return;
  Rect pill=navTarget_;
  pill.y=Glide(Hash("nav.pill"),navTarget_.y,0.3f);
  FillRound(pill,theme::kRadiusControl,theme::kAccentFill);
}
bool Context::NavItem(Id id, const Rect& r, const wchar_t* glyph, std::wstring_view label,
                       bool active, std::wstring_view trailingBadge) {
  bool clicked=Clicked(id,r,true);
  const float hover=Hover(id,!active && Hovered(r));
  if (active && (navTarget_.y!=r.y || navTarget_.x!=r.x || navTarget_.w!=r.w)) {
    navTarget_=r;
    RequestRepaint();  // the pill was already drawn this frame
  }
  if (hover>0) FillRound(r,theme::kRadiusControl,Opacity(theme::kHover,hover));
  Rect content=r.insetLTRB(10,0,8,0);
  const D2D1_COLOR_F fg=active ? theme::kText : Mix(theme::kTextDim,theme::kText,hover);
  if (glyph && r.w < 70) {
    Icon(r, glyph, active ? theme::kAccentText : fg);
    if (Hovered(r)) { hoverTooltip_.assign(label); hoverTooltipAnchor_ = r; }
    return clicked;
  }
  if (glyph) {
    Text({content.x,r.y,16,r.h},glyph,{FontRole::Icon,active ? theme::kAccentText : fg,Align::Center});
    content=content.insetLTRB(26,0,0,0);
  }
  if (!trailingBadge.empty()) {
    float width=BadgeWidth(trailingBadge);
    Badge({r.right()-width-8,r.cy()-9,width,18},trailingBadge,theme::kWarningSoft,theme::kWarning);
    content.w=std::max(0.0f,content.w-width-8);
  }
  Text(content,label,{FontRole::Nav,fg});
  return clicked;
}
void Context::SectionLabel(const Rect& r, std::wstring_view text) {
  Text(r,text,{FontRole::Caption,theme::kTextDim});
}
void Context::SectionHeading(const Rect& r, std::wstring_view text) {
  Text(r,text,{FontRole::Heading,theme::kText});
}
Rect Context::FieldRow(const Rect& r, std::wstring_view title, std::wstring_view description,
                        float controlWidth, bool divider) {
  Rect control{r.right()-controlWidth,r.cy()-theme::kControlHeight*0.5f,controlWidth,theme::kControlHeight};
  Rect content{r.x,r.y,std::max(0.0f,control.x-r.x-16),r.h};
  if (description.empty()) Text(content,title,{FontRole::BodyStrong,theme::kText});
  else {
    if (Hovered(content)) {
      hoverTooltip_.assign(description);
      hoverTooltipAnchor_=content;
    }
    const float block=36.0f;
    const float top=r.cy()-block*0.5f;
    Text({content.x,top,content.w,19},title,{FontRole::BodyStrong,theme::kText});
    Text({content.x,top+19,content.w,17},description,{FontRole::Small,theme::kTextDim});
  }
  if (divider) HLine(r.x,r.right(),r.bottom()-0.5f);
  return control;
}
Rect Context::SettingRow(const Rect& r, std::wstring_view title, std::wstring_view description,
                          float controlWidth) {
  Panel(r);
  return FieldRow(r.inset(14,0),title,description,controlWidth,false);
}
void Context::Panel(const Rect& r, bool raised) {
  FillRound(r,theme::kRadiusCard,raised ? theme::kSurfaceRaised : theme::kSurface);
  StrokeRound(r.inset(0.5f),theme::kRadiusCard,theme::kBorder);
}
void Context::HLine(float x0, float x1, float y, const D2D1_COLOR_F& c) {
  const float px=1.0f/std::max(1.0f,scale_);
  FillRect({x0,y-px*0.5f,x1-x0,px},c);
}
void Context::VLine(float x, float y0, float y1, const D2D1_COLOR_F& c) {
  const float px=1.0f/std::max(1.0f,scale_);
  FillRect({x-px*0.5f,y0,px,y1-y0},c);
}
void Context::Shadow(const Rect& r, float radius, float spread, float alpha) {
  constexpr int kLayers=6;
  for (int i=kLayers;i>=1;--i) {
    const float t=static_cast<float>(i)/kLayers;
    const float grow=spread*t;
    FillRound(r.offset(0,spread*0.35f*t).inset(-grow),radius+grow,Rgb(0x000000,alpha/kLayers*(1.15f-t)));
  }
}
void Context::StatusDot(float cx, float cy, const D2D1_COLOR_F& color, float radius) {
  FillCircle(cx,cy,radius+3,Opacity(color,0.18f));
  FillCircle(cx,cy,radius,color);
}
void Context::Icon(const Rect& r, const wchar_t* glyph, const D2D1_COLOR_F& color, FontRole font) {
  if (glyph) Text(r,glyph,{font,color,Align::Center});
}
void Context::EmptyState(const Rect& r, const wchar_t* glyph, std::wstring_view title,
                          std::wstring_view body) {
  const float block=(glyph ? 40.0f : 0.0f)+24+(body.empty() ? 0.0f : 40.0f);
  float y=r.cy()-block*0.5f;
  if (glyph) { Text({r.x,y,r.w,30},glyph,{FontRole::IconLarge,theme::kTextMuted,Align::Center}); y+=40; }
  Text({r.x,y,r.w,22},title,{FontRole::BodyStrong,theme::kText,Align::Center}); y+=24;
  if (!body.empty()) Text({r.x+24,y,std::max(0.0f,r.w-48),38},body,{FontRole::Small,theme::kTextDim,Align::Center,false,true,true});
}
Rect Context::Modal(const Rect& bounds, float width, float height, std::wstring_view title,
                     std::wstring_view subtitle) {
  const Id id=Id2("modal",static_cast<uint64_t>(width)<<16 | static_cast<uint64_t>(height));
  const float t=EaseOut(Animate(id,1,200,0));
  DimBackground(kModalDim*t);
  width=std::min(width,bounds.w-32); height=std::min(height,bounds.h-32);
  Rect card{std::floor(bounds.cx()-width*0.5f),std::floor(bounds.cy()-height*0.5f),width,height};
  modals_.push_back({id,card,clipStack_.empty() ? bounds_ : clipStack_.back()});
  // Tab stays inside the topmost dialog, even when title-bar controls work.
  tabStops_.clear();
  // Covers whatever the caller draws into the card; unwound with the page or overlay.
  BeginFx(t,0,14*(1-t),0.97f+0.03f*t,card.cx(),card.cy());
  Shadow(card,10,22,0.5f);
  FillRound(card,10,theme::kSurfaceRaised);
  StrokeRound(card.inset(0.5f),10,theme::kBorderStrong);
  Rect inner=card.inset(22,20);
  if (!title.empty()) {
    Text(inner.CutTop(26),title,{FontRole::Title,theme::kText});
    if (!subtitle.empty()) Text(inner.CutTop(20),subtitle,{FontRole::Small,theme::kTextDim});
    inner.CutTop(14);
  }
  return inner;
}
void Context::CaptureModal(const Rect& card) {
  // Copy whole pixels; the ghost is drawn back at exactly the same place.
  const Rect area=card.intersect(bounds_);
  const auto left=static_cast<UINT32>(area.x*scale_), top=static_cast<UINT32>(area.y*scale_);
  const auto right=static_cast<UINT32>(area.right()*scale_), bottom=static_cast<UINT32>(area.bottom()*scale_);
  if (!rt_ || right<=left || bottom<=top) return;
  const D2D1_SIZE_U size{right-left,bottom-top};
  if (modalShot_) {
    const auto have=modalShot_->GetPixelSize();
    if (have.width!=size.width || have.height!=size.height) modalShot_.reset();
  }
  if (!modalShot_ && FAILED(rt_->CreateBitmap(size,D2D1::BitmapProperties(rt_->GetPixelFormat(),96*scale_,96*scale_),
                                              modalShot_.put()))) return;
  const D2D1_POINT_2U origin{0,0};
  const D2D1_RECT_U source{left,top,right,bottom};
  if (FAILED(modalShot_->CopyFromRenderTarget(&origin,rt_,&source))) { modalShot_.reset(); return; }
  modalShotRect_={left/scale_,top/scale_,size.width/scale_,size.height/scale_};
}
void Context::UpdateModalExit() {
  if (!modals_.empty()) {
    lastModal_=modals_.back();
    // The frame that closes a modal may have stopped drawing it halfway.
    if (motion_ && inputEvent_) RequestRepaint();
    else if (motion_) CaptureModal(lastModal_.card);
    return;
  }
  if (!lastModal_.id) return;
  const float t=modalShot_ ? Smooth(Animate(Hash("modal.exit"),0,150,1)) : 0.0f;
  ComPtr<ID2D1BitmapBrush> brush;
  if (t<=0 || FAILED(rt_->CreateBitmapBrush(modalShot_.get(),brush.put()))) {
    lastModal_={}; modalShot_.reset();
    return;
  }
  FillRect(lastModal_.dim,Rgb(0x07080A,kModalDim*0.85f*t));
  const Rect& card=modalShotRect_;
  BeginFx(t,0,10*(1-t),0.97f+0.03f*t,card.cx(),card.cy());
  Shadow(card,10,22,0.5f);
  brush->SetTransform(D2D1::Matrix3x2F::Translation(card.x,card.y));
  rt_->FillRoundedRectangle(D2D1::RoundedRect(card.d2d(),10,10),brush.get());
  EndFx();
}
void Context::DrawDropdownExit() {
  if (dropdownPainted_ || !dropdownPaint_) return;
  const float t=Smooth(Animate(Hash("drop.exit"),0,110,1));
  if (t<=0) { dropdownPaint_=nullptr; return; }
  BeginFx(t,0,dropdownShift_*(1-t));
  dropdownPaint_();
  EndFx();
}
void Context::SetTooltip(const Rect& anchor, const wchar_t* text) {
  if (!text || !*text) return;
  hoverTooltip_=text;
  hoverTooltipAnchor_=anchor;
}
void Context::DrawTooltip() {
  if (hoverTooltip_.empty() || in_.leftDown) { shownTooltip_.clear(); return; }
  if (hoverTooltip_!=shownTooltip_) { shownTooltip_=hoverTooltip_; tooltipSinceMs_=frameMs_; }
  if (frameMs_-tooltipSinceMs_<450) { tooltipPending_=true; return; }
  const auto size=Measure(hoverTooltip_,FontRole::Small,320,true);
  Rect box{0,0,std::ceil(size.width)+20,std::ceil(size.height)+12};
  box.x=std::clamp(hoverTooltipAnchor_.cx()-box.w*0.5f,bounds_.x+6,std::max(bounds_.x+6,bounds_.right()-box.w-6));
  box.y=hoverTooltipAnchor_.bottom()+6;
  if (box.bottom()>bounds_.bottom()-6) box.y=hoverTooltipAnchor_.y-box.h-6;
  Enter(Hash("tooltip"),0,-4);
  Shadow(box,6,8,0.35f);
  FillRound(box,6,Rgb(0x2B2E35));
  StrokeRound(box.inset(0.5f),6,theme::kBorderStrong);
  Text(box.inset(10,6),hoverTooltip_,{FontRole::Small,theme::kText,Align::Left,false,true,false});
  EndFx();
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
  // Wheel and ScrollTo glide; a dragged thumb stays under the pointer.
  const bool fresh=st.frame+1<frame_;
  st.frame=frame_;
  st.shown=std::clamp(st.shown,0.0f,maxOffset);
  st.shown+=(st.offset-st.shown)*(1.0f-std::exp(-dt_/55.0f));
  if (fresh || !motion_ || st.dragging || std::abs(st.offset-st.shown)<0.5f) st.shown=st.offset;
  else { moving_=true; RequestRepaint(); }
  scrollStack_.push_back(id); scrollViews_.push_back(view);
  PushClip(view);
  // Whole pixels keep text crisp while it moves.
  return std::round(st.shown*scale_)/scale_;
}
void Context::DrawScrollbar(const Rect& view, ScrollState& st, Id id) {
  float maxOffset=std::max(0.0f,st.content-st.view);
  if (maxOffset<=0 || view.h<=0) { st.dragging=false; return; }
  Rect track{view.right()-11,view.y+2,11,std::max(0.0f,view.h-4)};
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
  Rect track{view.right()-11,view.y+2,11,view.h-4};
  float height=std::min(track.h,std::max(24.0f,track.h*st.view/st.content));
  Rect thumb{track.x,track.y+(track.h-height)*st.shown/(st.content-st.view),track.w,height};
  const bool hot=st.dragging || Hovered(track);
  FillRound(thumb.inset(hot ? 1.0f : 2.5f, 0), 4, Opacity(theme::kTextDim, hot ? 0.86f : 0.48f));
}
void Context::ScrollTo(Id id, float offset) { scrollStates_[id].offset=std::max(0.0f,offset); RequestRepaint(); }
void Context::BeginInert() {
  ++inert_;
}
void Context::EndInert() { if (inert_>0) --inert_; }
void Context::DimBackground(float alpha) { FillRect(bounds_,Rgb(0x07080A,std::clamp(alpha*0.85f,0.0f,1.0f))); }
void Context::Defer(std::function<void()> fn) { deferred_.push_back(std::move(fn)); }

}  // namespace chatter::ui
