#include "ui/ControllerOverlay.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

#include "app/App.h"
#include "ui/ControllerArt.h"
#include "ui/MainWindow.h"
#include "ui/Motion.h"
#include "ui/Renderer.h"
#include "ui/Theme.h"

namespace chatter::ui {
namespace {
constexpr UINT_PTR kOverlayTimer = 1;
constexpr UINT kLiveMs = 16, kHiddenMs = 200;
constexpr double kEffectMs = 30;  // every second live tick, to leave the GPU to the game
constexpr int kRange = 10000;
constexpr int kBarHeight = 44;

bool GameBounds(HWND game, RECT& bounds) {
  POINT origin{};
  if (!game || !IsWindowVisible(game) || IsIconic(game) || !GetClientRect(game, &bounds) ||
      IsRectEmpty(&bounds) || !ClientToScreen(game, &origin)) return false;
  OffsetRect(&bounds, origin.x, origin.y);
  return true;
}

bool SameInput(const ControllerDiagnostics& a, const ControllerDiagnostics& b, int width) {
  // Compare with the last painted sample, not the last poll: slow movement
  // accumulates, but idle jitter under half a pixel doesn't cause uploads.
  // The 460-unit drawing uses 10 units of stick travel and 38 of trigger fill.
  const float halfPixel = 230.f / width;
  const float stick = halfPixel / 10.f, trigger = halfPixel * (32767.f / 38.f);
  return a.buttons == b.buttons &&
         std::abs(a.rawLt - b.rawLt) < trigger && std::abs(a.rawRt - b.rawRt) < trigger &&
         std::abs(a.leftX - b.leftX) < stick && std::abs(a.leftY - b.leftY) < stick &&
         std::abs(a.rightX - b.rightX) < stick && std::abs(a.rightY - b.rightY) < stick;
}

D2D1_RECT_F Box(const RECT& r) {
  return D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top),
                     static_cast<float>(r.right), static_cast<float>(r.bottom));
}
}  // namespace

// A top-down premultiplied BGRA DIB is both the D2D destination and the layered
// window's source. Moving the window doesn't require another draw or upload.
struct ControllerOverlay::Surface {
  struct Frame {
    int width, height, padTop, padHeight, barTop, style;
    AppTheme theme;
    int surfaceTheme, customAccent;
    bool reduceMotion;
    ControllerColors colors;
    uint64_t textureRevision;
    SkinEffect effect;
    int effectSpeed;
    Hit hover = Hit::None;
    Hit pressed = Hit::None;

    bool operator==(const Frame&) const = default;
    RECT ToolbarBounds() const {
      // At full height the toolbar shares the artwork's bounding box.
      // Center it between the shoulders or grips, keeping the same drag limits.
      const bool overlaps = barTop < padTop + padHeight && barTop + kBarHeight > padTop;
      const int w = overlaps ? std::clamp(width / 3, 156, 282) : width;
      const int left = (width - w) / 2;
      return {left, barTop, left + w, barTop + kBarHeight};
    }
    RECT Button(Hit action) const {
      const int right = ToolbarBounds().right - (action == Hit::Done ? 6 : 74);
      return {right - 62, barTop + 6, right, barTop + kBarHeight - 6};
    }
    Hit HitTest(POINT pt) const {
      if (barTop < 0 || pt.x < 0 || pt.x >= width || pt.y < 0 || pt.y >= height) return Hit::None;
      for (Hit action : {Hit::Done, Hit::Cancel}) {
        const RECT button = Button(action);
        if (PtInRect(&button, pt)) return action;
      }
      return Hit::Move;
    }
  };

  Frame frame{};
  ControllerDiagnostics input;
  POINT origin{};
  double painted = 0;
  HDC dc = nullptr;
  HBITMAP bitmap = nullptr;
  HGDIOBJ original = nullptr;
  ComPtr<ID2D1Factory> factory;
  ComPtr<IDWriteFactory> write;
  ComPtr<ID2D1DCRenderTarget> target;
  ComPtr<ID2D1SolidColorBrush> brush;
  ComPtr<IDWriteTextFormat> font;
  ControllerArt art;

  ~Surface() {
    art = {};
    brush.reset();
    target.reset();
    if (original) SelectObject(dc, original);
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
  }

  bool Initialize(const Frame& f) {
    dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = f.width;
    info.bmiHeader.biHeight = -f.height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap) return false;
    original = SelectObject(dc, bitmap);
    if (!original) return false;

    const RECT rect{0, 0, f.width, f.height};
    const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                 nullptr, factory.putVoid())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(write.put()))) ||
        FAILED(factory->CreateDCRenderTarget(&props, target.put())) ||
        FAILED(target->BindDC(dc, &rect))) return false;
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    if (f.barTop < 0) return true;
    if (FAILED(target->CreateSolidColorBrush(theme::kText, brush.put())) ||
        FAILED(write->CreateTextFormat(theme::kFontUiFallback, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13, L"", font.put()))) return false;
    font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
  }

  void Toolbar(const Frame& f) {
    const float y = static_cast<float>(f.barTop);
    const auto bar = Box(f.ToolbarBounds());
    const float barWidth = bar.right - bar.left;
    brush->SetColor(theme::kSurface);
    target->FillRoundedRectangle(D2D1::RoundedRect(bar, 11, 11), brush.get());
    auto label = [&](std::wstring_view text, D2D1_RECT_F rect, D2D1_COLOR_F color) {
      brush->SetColor(color);
      target->DrawTextW(text.data(), static_cast<UINT32>(text.size()), font.get(), rect, brush.get());
    };
    brush->SetColor(theme::kTextDim);
    for (int i = 0; i < 6; ++i) {
      const auto p = D2D1::Point2F(bar.left + 10.f + 5.f * (i % 2), y + 17.f + 5.f * (i / 2));
      target->FillEllipse(D2D1::Ellipse(p, 1.5f, 1.5f), brush.get());
    }
    if (barWidth >= 210) {
      label(barWidth >= 260 ? L"Drag to move" : L"Drag",
            D2D1::RectF(bar.left + 20, y, bar.right - 136, bar.bottom), theme::kText);
    }
    for (Hit action : {Hit::Cancel, Hit::Done}) {
      const bool done = action == Hit::Done;
      const bool hot = f.hover == action;
      const bool down = hot && f.pressed == action;
      const auto rect = Box(f.Button(action));
      brush->SetColor(done ? (down ? theme::kAccentPress : hot ? theme::kAccentHover : theme::kAccent)
                           : (down ? theme::kInput : hot ? theme::kBorderStrong : theme::kBorder));
      target->FillRoundedRectangle(D2D1::RoundedRect(rect, 7, 7), brush.get());
      label(done ? L"Done" : L"Cancel", rect, done ? theme::kTextOnAccent : theme::kText);
    }
  }

  bool Present(HWND hwnd, POINT position, const Frame& next, const ControllerTexture& texture,
               ControllerDiagnostics&& pad) {
    const auto motion = SkinMotion::Now(next.effect, next.effectSpeed);
    const double now = NowMs();
    const bool reactive = next.effect == SkinEffect::Ripple || next.effect == SkinEffect::Echo;
    const bool due = motion.moving && now - painted >= kEffectMs &&
                     (!reactive || art.Rippling(motion.seconds));
    if (!due && frame == next && SameInput(input, pad, next.width)) {
      if (position.x == origin.x && position.y == origin.y) return true;
      if (!SetWindowPos(hwnd, nullptr, position.x, position.y, 0, 0,
                        SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE)) return false;
    } else {
      const RECT bounds{0, next.padTop, next.width, next.padTop + next.padHeight};
      target->BeginDraw();
      target->Clear(Rgb(0, 0));
      if (next.barTop >= 0) {
        // Nonzero alpha makes the gaps around the grips draggable, too.
        brush->SetColor(WithAlpha(theme::kBackground, .55f));
        target->FillRoundedRectangle(D2D1::RoundedRect(Box(bounds), 12, 12), brush.get());
      }
      const bool drawn = art.Draw(target.get(), write.get(), Box(bounds), next.style, next.colors, texture, pad,
                                  0, 0, motion);
      if (next.barTop >= 0) Toolbar(next);
      if (FAILED(target->EndDraw()) || !drawn) return false;

      POINT source{};
      SIZE size{next.width, next.height};
      BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
      if (!UpdateLayeredWindow(hwnd, nullptr, &position, &size, dc, &source, 0, &blend, ULW_ALPHA)) return false;
      frame = next;
      input = std::move(pad);
      painted = now;
    }
    origin = position;
    return true;
  }
};

ControllerOverlay::ControllerOverlay(App& app) : app_(app) {}
ControllerOverlay::~ControllerOverlay() { Destroy(); }

bool ControllerOverlay::Create() {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"Chatter.ControllerOverlay";
  wc.lpfnWndProc = WndProc;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
  DWORD flags = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
  if (!placing_) flags |= WS_EX_TRANSPARENT;
  hwnd_ = CreateWindowExW(flags, wc.lpszClassName, L"Bindly Controller", WS_POPUP,
                          0, 0, 0, 0, nullptr, nullptr, wc.hInstance, this);
  return hwnd_ != nullptr;
}

void ControllerOverlay::Destroy() {
  ReleasePointer();
  if (hwnd_) {
    KillTimer(hwnd_, kOverlayTimer);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  interval_ = 0;
  surface_.reset();
  placing_ = false;
  owner_ = nullptr;
}

bool ControllerOverlay::SetInterval(UINT ms) {
  if (interval_ == ms) return true;
  if (!SetTimer(hwnd_, kOverlayTimer, ms, nullptr)) return false;
  interval_ = ms;
  return true;
}

void ControllerOverlay::Sync() {
  if (!placing_ && !app_.config().settings().controllerOverlayEnabled) {
    Destroy();
    return;
  }
  if (!hwnd_ && !Create()) return;
  if (!Refresh()) {
    // Discard a lost target rather than leaving stale button states on screen.
    ShowWindow(hwnd_, SW_HIDE);
    surface_.reset();
    if (placing_) EndPlacement(false);
    else if (!SetInterval(kHiddenMs)) Destroy();
  }
}

bool ControllerOverlay::BeginPlacement(HWND owner) {
  if (placing_) return true;
  Destroy();  // A separate window style accepts clicks only during placement.
  const auto& settings = app_.config().settings();
  draftX_ = settings.controllerOverlayX;
  draftY_ = settings.controllerOverlayY;
  owner_ = owner;
  placing_ = true;
  if (Create() && Refresh()) return true;
  Destroy();
  Sync();
  return false;
}

void ControllerOverlay::EndPlacement(bool save) {
  if (!placing_) return;
  Destroy();
  if (save) {
    auto& config = app_.config();
    config.settings().controllerOverlayX = draftX_;
    config.settings().controllerOverlayY = draftY_;
    config.MarkDirty();
    if (!config.SaveNow()) app_.window().Toast(config.lastError(), ToastKind::Error);
  }
  Sync();
  app_.window().RequestRepaint();
}

void ControllerOverlay::DragTo(POINT screen) {
  auto normalized = [](int pos, int lo, int hi, int previous) {
    if (hi == lo) return previous;
    return MulDiv(std::clamp(pos, lo, hi) - lo, kRange, hi - lo);
  };
  draftX_ = normalized(screen.x - grab_.x, travel_.left, travel_.right, draftX_);
  int top = screen.y - grab_.y;
  // When grabbed by the toolbar, the pointer is outside the artwork. Ease
  // that offset away at the screen edge so the whole travel is still usable.
  const int height = surface_->frame.padHeight;
  if (grab_.y < 0) top = std::min<int>(top, screen.y + (screen.y - travel_.top));
  if (grab_.y >= height) {
    const int bottom = travel_.bottom + height - 1;
    top = std::max<int>(top, travel_.bottom - 2 * (bottom - screen.y));
  }
  draftY_ = normalized(top, travel_.top, travel_.bottom, draftY_);
}

void ControllerOverlay::ReleasePointer() {
  pressed_ = Hit::None;
  if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
}

bool ControllerOverlay::Refresh() {
  const auto& settings = app_.config().settings();
  HWND game = app_.game().Window();
  RECT area{};
  if ((!placing_ && GetForegroundWindow() != game) || !GameBounds(game, area) ||
      (placing_ && (area.right - area.left < 160 || area.bottom - area.top < 105))) {
    if (!placing_) {
      if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
      return SetInterval(kHiddenMs);
    }
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromWindow(owner_, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    area = monitor.rcWork;
  }
  if (!SetInterval(kLiveMs)) return false;
  const int areaWidth = area.right - area.left, areaHeight = area.bottom - area.top;
  const auto [width, height] = Fit(areaWidth, areaHeight, settings.controllerOverlayScale);
  travel_ = {area.left, area.top, area.right - width, area.bottom - height};

  POINT cursor{};
  const bool hasCursor = placing_ && GetCursorPos(&cursor);
  if (pressed_ != Hit::None) {
    // A non-activating background window can't rely on mouse capture outside
    // its bounds. Sample the physical button and cursor until release as well.
    const int key = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    if (!(GetAsyncKeyState(key) & 0x8000)) ReleasePointer();
    else if (pressed_ == Hit::Move && hasCursor) DragTo(cursor);
  }
  const int x = placing_ ? draftX_ : settings.controllerOverlayX;
  const int y = placing_ ? draftY_ : settings.controllerOverlayY;
  const int dx = MulDiv(areaWidth - width, std::clamp(x, 0, kRange), kRange);
  const int dy = MulDiv(areaHeight - height, std::clamp(y, 0, kRange), kRange);
  // Put controls on the side with room. Only the controller counts towards
  // travel, so preview and gameplay reach precisely the same four edges.
  const int extra = placing_ ? std::min(kBarHeight, (areaHeight - height) / 2) : 0;
  const bool above = dy >= (areaHeight - height) / 2;
  const int top = above ? extra : 0;
  const int bar = placing_ ? (above ? 0 : height + extra - kBarHeight) : -1;
  POINT position{area.left + dx, area.top + dy - top};
  const int style = settings.controllerNamingStyle;
  const auto& texture = app_.window().controllerTextures().Get(style);
  const auto& skin = settings.controllerSkins[style];
  Surface::Frame frame{width, height + extra, top, height, bar, style, settings.appTheme,
                       settings.surfaceTheme, settings.customAccent, settings.reduceMotion,
                       skin.Colors(style), texture.revision, skin.effect, skin.effectSpeed};
  if (hasCursor) {
    const Hit hover = frame.HitTest({cursor.x - position.x, cursor.y - position.y});
    if (hover == Hit::Done || hover == Hit::Cancel) {
      frame.hover = hover;
      if (pressed_ == hover) frame.pressed = hover;
    }
  }
  if (!surface_ || surface_->frame.width != width || surface_->frame.height != frame.height) {
    surface_ = std::make_unique<Surface>();
    if (!surface_->Initialize(frame)) return false;
  }
  if (!surface_->Present(hwnd_, position, frame, texture, app_.hotkeys().GamepadDiagnostics())) return false;
  if (!IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  return true;
}

LRESULT CALLBACK ControllerOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
  }
  auto* self = reinterpret_cast<ControllerOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (msg == WM_NCHITTEST) return self->placing_ ? HTCLIENT : HTTRANSPARENT;
  if (msg == WM_CLOSE) { self->EndPlacement(false); return 0; }
  if (msg == WM_TIMER && wp == kOverlayTimer) {
    if (self->placing_ && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) self->EndPlacement(false);
    else self->Sync();
    return 0;
  }
  if (self->placing_ && self->surface_) {
    const auto& frame = self->surface_->frame;
    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
      case WM_SETCURSOR:
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        SetCursor(LoadCursorW(nullptr, frame.HitTest(pt) == Hit::Move ? IDC_SIZEALL : IDC_HAND));
        return TRUE;
      case WM_LBUTTONDOWN:
        self->pressed_ = frame.HitTest(pt);
        self->grab_ = {pt.x, pt.y - frame.padTop};
        SetCapture(hwnd);
        return 0;
      case WM_LBUTTONUP: {
        const Hit action = self->pressed_;
        const bool inside = frame.HitTest(pt) == action;
        self->ReleasePointer();
        if (action == Hit::Move) {
          ClientToScreen(hwnd, &pt);
          self->DragTo(pt);
          self->Sync();
        } else if (inside && (action == Hit::Done || action == Hit::Cancel)) {
          self->EndPlacement(action == Hit::Done);
        }
        return 0;
      }
      case WM_CAPTURECHANGED:
        self->pressed_ = Hit::None;
        return 0;
    }
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace chatter::ui
