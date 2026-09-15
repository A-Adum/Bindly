#include "ui/RadialWindow.h"

#include <cmath>
#include <algorithm>

#include "app/App.h"
#include "ui/RadialInput.h"
#include "core/Logger.h"
#include "core/StringUtil.h"

namespace chatter::ui {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr COLORREF kKeyColor = RGB(12, 14, 18);
constexpr UINT_PTR kInputTimer = 101;
constexpr UINT_PTR kPreviewTimer = 102;
}

RadialWindow::RadialWindow(App& app) : app_(app) {}

RadialWindow::~RadialWindow() {
  Destroy();
}

bool RadialWindow::Create(HINSTANCE instance) {
  if (hwnd_) return true;
  instance_ = instance;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = L"Chatter.RadialWindow";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassExW(&wc);

  hwnd_ = CreateWindowExW(
      WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
      wc.lpszClassName, L"Chatter Radial Menu", WS_POPUP,
      0, 0, winWidth_, winHeight_,
      nullptr, nullptr, instance, this);

  if (!hwnd_) return false;

  SetLayeredWindowAttributes(hwnd_, kKeyColor, 250, LWA_COLORKEY | LWA_ALPHA);
  EnsureResources();
  return true;
}

void RadialWindow::Destroy() {
  if (hwnd_) {
    KillTimer(hwnd_, kInputTimer);
    KillTimer(hwnd_, kPreviewTimer);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  DiscardResources();
}

void RadialWindow::EnsureResources() {
  if (!d2dFactory_) {
    D2D1_FACTORY_OPTIONS options{};
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), &options, d2dFactory_.putVoid());
  }
  if (!dwriteFactory_) {
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwriteFactory_.put()));
  }

  if (d2dFactory_ && hwnd_ && !rt_) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    UINT32 w = std::max<UINT32>(100, rc.right - rc.left);
    UINT32 h = std::max<UINT32>(100, rc.bottom - rc.top);
    D2D1_SIZE_U size = D2D1::SizeU(w, h);
    D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    D2D1_HWND_RENDER_TARGET_PROPERTIES hrtp = D2D1::HwndRenderTargetProperties(hwnd_, size);
    d2dFactory_->CreateHwndRenderTarget(rtp, hrtp, rt_.put());
  }

  if (dwriteFactory_ && !formatTitle_) {
    dwriteFactory_->CreateTextFormat(
        theme::kFontUi, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 15.0f, L"en-us", formatTitle_.put());
    dwriteFactory_->CreateTextFormat(
        theme::kFontUi, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"en-us", formatBody_.put());
    dwriteFactory_->CreateTextFormat(
        theme::kFontUi, nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"en-us", formatSmall_.put());
    dwriteFactory_->CreateTextFormat(
        theme::kFontUi, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 10.5f, L"en-us", formatHint_.put());

    if (formatTitle_) formatTitle_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    if (formatBody_) formatBody_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    if (formatSmall_) formatSmall_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    if (formatHint_) formatHint_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
  }
}

void RadialWindow::DiscardResources() {
  rt_.reset();
  formatTitle_.reset();
  formatBody_.reset();
  formatSmall_.reset();
  formatHint_.reset();
}

void RadialWindow::NextPage() {
  if (totalPages_ <= 1) return;
  currentPage_ = (currentPage_ + 1) % totalPages_;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::PrevPage() {
  if (totalPages_ <= 1) return;
  currentPage_ = (currentPage_ + totalPages_ - 1) % totalPages_;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::Show(HWND gameWindow, bool previewMode) {
  if (!hwnd_) return;

  const auto& s = app_.config().settings();
  const auto* profile = app_.config().activeProfile();

  previewMode_ = previewMode;
  selectedSegment_ = -1;
  currentPage_ = 0;
  totalPages_ = std::max<int>(1, profile ? static_cast<int>(profile->wheels.size()) : 1);
  prevButtons_ = app_.hotkeys().GamepadButtons();
  sawChordHeld_ = false;
  openedAtMs_ = GetTickCount64();
  visible_ = true;

  // Compute scaled size
  float scale = std::clamp(s.radialScalePercent, 60, 200) / 100.0f;
  currentScale_ = scale;
  winWidth_ = static_cast<int>(540.0f * scale);
  winHeight_ = static_cast<int>(540.0f * scale);

  // Compute target bounding rect
  RECT targetRc{};
  if (gameWindow && IsWindow(gameWindow)) {
    GetWindowRect(gameWindow, &targetRc);
  } else {
    POINT pt{}; GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hMon, &mi);
    targetRc = mi.rcWork;
  }

  int anchorX = (targetRc.left + targetRc.right) / 2;
  int anchorY = (targetRc.top + targetRc.bottom) / 2;

  // Position Mode offsets
  switch (s.radialPositionMode) {
    case 1: // Top-Center
      anchorY = targetRc.top + winHeight_ / 2 + 50;
      break;
    case 2: // Bottom-Center
      anchorY = targetRc.bottom - winHeight_ / 2 - 50;
      break;
    case 3: // Left
      anchorX = targetRc.left + winWidth_ / 2 + 50;
      break;
    case 4: // Right
      anchorX = targetRc.right - winWidth_ / 2 - 50;
      break;
    case 5: // Custom
    case 0: // Center
    default:
      break;
  }

  int posX = anchorX + s.radialOffsetX - winWidth_ / 2;
  int posY = anchorY + s.radialOffsetY - winHeight_ / 2;

  // Clamp to monitor work area
  HMONITOR mon = MonitorFromRect(&targetRc, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(mon, &mi);
  posX = std::clamp(posX, static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right - winWidth_));
  posY = std::clamp(posY, static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom - winHeight_));

  SetWindowPos(hwnd_, HWND_TOPMOST, posX, posY, winWidth_, winHeight_,
               SWP_NOACTIVATE | SWP_SHOWWINDOW);

  EnsureResources();
  if (rt_) {
    rt_->Resize(D2D1::SizeU(winWidth_, winHeight_));
  }

  SetTimer(hwnd_, kInputTimer, 16, nullptr);
  if (previewMode_) {
    SetTimer(hwnd_, kPreviewTimer, 4500, nullptr);
  } else {
    KillTimer(hwnd_, kPreviewTimer);
  }

  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::Hide() {
  if (!visible_) return;
  visible_ = false;
  KillTimer(hwnd_, kInputTimer);
  KillTimer(hwnd_, kPreviewTimer);
  ShowWindow(hwnd_, SW_HIDE);
  app_.hotkeys().ClearRadialOwner();
}

int RadialWindow::CalculateSector(float x, float y) const {
  float ang = std::atan2(y, x) * 180.0f / kPi;
  float cw = ang + 90.0f;
  if (cw < 0.0f) cw += 360.0f;
  return static_cast<int>((cw + 22.5f) / 45.0f) % 8;
}

void RadialWindow::UpdateInput() {
  if (!visible_) return;

  auto stick = app_.hotkeys().GamepadStick();
  uint32_t buttons = app_.hotkeys().GamepadButtons();

  // Page flipping via Bumpers (LB / RB) or Triggers (LT / RT)
  uint32_t newlyPressed = buttons & ~prevButtons_;
  if (newlyPressed & (Pad::RB | Pad::RT)) {
    NextPage();
  } else if (newlyPressed & (Pad::LB | Pad::LT)) {
    PrevPage();
  }
  prevButtons_ = buttons;

  const auto& radialKey = app_.config().settings().radialHotkey;
  RadialInputSnapshot snap;
  snap.previewMode = previewMode_;
  snap.chordIsGamepad = radialKey.isGamepad();
  snap.ownerConnected = app_.hotkeys().IsRadialOwnerConnected();
  snap.chordHeld = snap.chordIsGamepad && radialKey.gamepadButtons != 0 &&
                   (buttons & radialKey.gamepadButtons) == radialKey.gamepadButtons;
  snap.sawChordHeld = sawChordHeld_;
  snap.elapsedMs = GetTickCount64() - openedAtMs_;
  if (snap.chordHeld) sawChordHeld_ = true;

  if (RadialOwnerLost(snap)) {
    LogInfo(L"radial", L"Owning controller lost; cancelling radial interaction");
    Hide();
    return;
  }
  switch (DecideRadial(snap)) {
    case RadialDecision::Send:
      CloseAndTrigger();
      return;
    case RadialDecision::Cancel:
      LogDebug(L"radial", L"Activation chord never held within %llu ms; closing",
               snap.graceMs);
      Hide();
      return;
    case RadialDecision::Keep:
      break;
  }

  int prev = selectedSegment_;
  float rx = stick.rightX;
  float ry = stick.rightY;
  float mag = std::sqrt(rx * rx + ry * ry);

  // Deadzone sensitivity from user settings
  float deadzone = std::clamp(static_cast<float>(app_.config().settings().radialDeadzone) / 32767.0f, 0.10f, 0.75f);

  if (mag > deadzone) {
    selectedSegment_ = CalculateSector(rx, ry);
  } else {
    float lx = stick.leftX;
    float ly = stick.leftY;
    float lmag = std::sqrt(lx * lx + ly * ly);
    if (lmag > deadzone) {
      selectedSegment_ = CalculateSector(lx, ly);
    } else if (buttons & Pad::DPadUp) {
      if (buttons & Pad::DPadRight) selectedSegment_ = 1;
      else if (buttons & Pad::DPadLeft) selectedSegment_ = 7;
      else selectedSegment_ = 0;
    } else if (buttons & Pad::DPadDown) {
      if (buttons & Pad::DPadRight) selectedSegment_ = 3;
      else if (buttons & Pad::DPadLeft) selectedSegment_ = 5;
      else selectedSegment_ = 4;
    } else if (buttons & Pad::DPadRight) {
      selectedSegment_ = 2;
    } else if (buttons & Pad::DPadLeft) {
      selectedSegment_ = 6;
    } else if (mag < 0.15f) {
      selectedSegment_ = -1;
    }
  }

  if (selectedSegment_ != prev) {
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void RadialWindow::CloseAndTrigger() {
  int choice = selectedSegment_;
  Hide();

  if (!previewMode_ && choice >= 0) {
    const auto* profile = app_.config().activeProfile();
    const auto page = static_cast<size_t>(currentPage_);
    const auto sector = static_cast<size_t>(choice);
    if (profile && page < profile->wheels.size() && sector < profile->wheels[page].slots.size()) {
      const auto& slot = profile->wheels[page].slots[sector];
      if (slot.enabled && slot.hasMessage()) {
        app_.chat().Trigger(slot.id, TriggerSource::Radial);
      }
    }
  }
}

void RadialWindow::Paint() {
  if (!rt_) return;

  rt_->BeginDraw();
  // Clear with key color -> 100% transparent through Windows colorkey
  rt_->Clear(D2D1::ColorF(12.0f / 255.0f, 14.0f / 255.0f, 18.0f / 255.0f, 1.0f));

  float cx = winWidth_ * 0.5f;
  float cy = winHeight_ * 0.5f;
  float scale = currentScale_;

  ComPtr<ID2D1SolidColorBrush> brushSurface;
  ComPtr<ID2D1SolidColorBrush> brushCard;
  ComPtr<ID2D1SolidColorBrush> brushBorder;
  ComPtr<ID2D1SolidColorBrush> brushAccent;
  ComPtr<ID2D1SolidColorBrush> brushAccentSoft;
  ComPtr<ID2D1SolidColorBrush> brushText;
  ComPtr<ID2D1SolidColorBrush> brushTextDim;

  rt_->CreateSolidColorBrush(theme::kSurface, brushSurface.put());
  rt_->CreateSolidColorBrush(theme::kCard, brushCard.put());
  rt_->CreateSolidColorBrush(theme::kBorderStrong, brushBorder.put());
  rt_->CreateSolidColorBrush(theme::kAccent, brushAccent.put());
  rt_->CreateSolidColorBrush(theme::kAccentSoft, brushAccentSoft.put());
  rt_->CreateSolidColorBrush(theme::kText, brushText.put());
  rt_->CreateSolidColorBrush(theme::kTextDim, brushTextDim.put());

  const auto* profile = app_.config().activeProfile();
  const bool isPS = (app_.config().settings().controllerNamingStyle == 1);

  // 8 radial segment cards around center (scaled)
  float rRadius = 180.0f * scale;
  float cardW = 122.0f * scale;
  float cardH = 50.0f * scale;

  // The current wheel is the source of truth for this page's eight sectors.
  const auto page = static_cast<size_t>(currentPage_);
  const QuickChatWheel* wheel =
      (profile && page < profile->wheels.size()) ? &profile->wheels[page] : nullptr;

  for (int i = 0; i < 8; ++i) {
    float angleDeg = static_cast<float>(i) * 45.0f - 90.0f;
    float rad = angleDeg * kPi / 180.0f;
    float px = cx + std::cos(rad) * rRadius;
    float py = cy + std::sin(rad) * rRadius;

    D2D1_ROUNDED_RECT rrect = D2D1::RoundedRect(
        D2D1::RectF(px - cardW * 0.5f, py - cardH * 0.5f, px + cardW * 0.5f, py + cardH * 0.5f),
        8.0f * scale, 8.0f * scale);

    const bool isSelected = (selectedSegment_ == i);
    const auto sector = static_cast<size_t>(i);
    const auto* slot = (wheel && sector < wheel->slots.size()) ? &wheel->slots[sector] : nullptr;
    const bool isEnabled = slot && slot->enabled && slot->hasMessage();

    if (isSelected) {
      rt_->FillRoundedRectangle(rrect, brushAccentSoft.get());
      rt_->DrawRoundedRectangle(rrect, brushAccent.get(), 2.0f * scale);
    } else {
      rt_->FillRoundedRectangle(rrect, brushCard.get());
      rt_->DrawRoundedRectangle(rrect, brushBorder.get(), 1.0f * scale);
    }

    if (slot) {
      std::wstring name = slot->name;
      if (name.size() > 13) name = name.substr(0, 12) + L"…";

      D2D1_RECT_F textRect = D2D1::RectF(
          rrect.rect.left + 4 * scale, rrect.rect.top + 5 * scale,
          rrect.rect.right - 4 * scale, rrect.rect.top + 28 * scale);
      rt_->DrawTextW(name.c_str(), static_cast<UINT32>(name.size()),
                     formatSmall_.get(), textRect,
                     isEnabled ? brushText.get() : brushTextDim.get());

      // Variant count tells the user this sector will not repeat itself verbatim.
      std::wstring sub = ChannelShortName(slot->channel);
      if (slot->variantCount() > 1) sub += L" · " + std::to_wstring(slot->variantCount()) + L" lines";
      D2D1_RECT_F subRect = D2D1::RectF(
          rrect.rect.left + 4 * scale, rrect.rect.top + 28 * scale,
          rrect.rect.right - 4 * scale, rrect.rect.bottom - 4 * scale);
      rt_->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()),
                     formatHint_.get(), subRect,
                     isSelected ? brushAccent.get() : brushTextDim.get());
    } else {
      std::wstring empty = L"—";
      D2D1_RECT_F emptyRect = D2D1::RectF(
          rrect.rect.left, rrect.rect.top + 14 * scale,
          rrect.rect.right, rrect.rect.bottom);
      rt_->DrawTextW(empty.c_str(), static_cast<UINT32>(empty.size()),
                     formatSmall_.get(), emptyRect, brushTextDim.get());
    }
  }

  // Draw Center Hub
  float hubRadius = 88.0f * scale;
  D2D1_ELLIPSE hub = D2D1::Ellipse(D2D1::Point2F(cx, cy), hubRadius, hubRadius);
  rt_->FillEllipse(hub, brushSurface.get());
  rt_->DrawEllipse(hub, brushBorder.get(), 2.0f * scale);

  if (previewMode_) {
    std::wstring pTitle = L"PREVIEW MODE";
    D2D1_RECT_F titleRect = D2D1::RectF(cx - 75 * scale, cy - 44 * scale, cx + 75 * scale, cy - 20 * scale);
    rt_->DrawTextW(pTitle.c_str(), static_cast<UINT32>(pTitle.size()),
                   formatTitle_.get(), titleRect, brushAccent.get());

    std::wstring hint = L"Size & Location Test";
    D2D1_RECT_F bodyRect = D2D1::RectF(cx - 75 * scale, cy - 14 * scale, cx + 75 * scale, cy + 12 * scale);
    rt_->DrawTextW(hint.c_str(), static_cast<UINT32>(hint.size()),
                   formatSmall_.get(), bodyRect, brushText.get());

    std::wstring releaseHint = L"Click anywhere to close";
    D2D1_RECT_F hintRect = D2D1::RectF(cx - 75 * scale, cy + 25 * scale, cx + 75 * scale, cy + 45 * scale);
    rt_->DrawTextW(releaseHint.c_str(), static_cast<UINT32>(releaseHint.size()),
                   formatHint_.get(), hintRect, brushTextDim.get());
  } else if (selectedSegment_ >= 0 && wheel) {
    const auto sector = static_cast<size_t>(selectedSegment_);
    if (sector < wheel->slots.size()) {
      const auto& slot = wheel->slots[sector];
      std::wstring slotName = slot.name;
      D2D1_RECT_F titleRect = D2D1::RectF(cx - 75 * scale, cy - 48 * scale, cx + 75 * scale, cy - 24 * scale);
      rt_->DrawTextW(slotName.c_str(), static_cast<UINT32>(slotName.size()),
                     formatSmall_.get(), titleRect, brushAccent.get());

      std::wstring preview = slot.primaryMessage();
      if (preview.size() > 20) preview = preview.substr(0, 18) + L"…";
      D2D1_RECT_F bodyRect = D2D1::RectF(cx - 80 * scale, cy - 20 * scale, cx + 80 * scale, cy + 18 * scale);
      rt_->DrawTextW(preview.c_str(), static_cast<UINT32>(preview.size()),
                     formatBody_.get(), bodyRect, brushText.get());
    }

    std::wstring releaseHint = L"Release to Send";
    D2D1_RECT_F hintRect = D2D1::RectF(cx - 75 * scale, cy + 28 * scale, cx + 75 * scale, cy + 48 * scale);
    rt_->DrawTextW(releaseHint.c_str(), static_cast<UINT32>(releaseHint.size()),
                   formatHint_.get(), hintRect, brushTextDim.get());
  } else {
    // The wheel's own name is the headline: that is the point of naming pages.
    std::wstring pageTitle = wheel && !wheel->name.empty()
                                 ? wheel->name
                                 : (profile ? profile->name : L"Quick Chat");
    D2D1_RECT_F titleRect = D2D1::RectF(cx - 78 * scale, cy - 46 * scale, cx + 78 * scale, cy - 22 * scale);
    rt_->DrawTextW(pageTitle.c_str(), static_cast<UINT32>(pageTitle.size()),
                   formatTitle_.get(), titleRect, brushText.get());

    if (totalPages_ > 1) {
      std::wstring pageStr = L"WHEEL " + std::to_wstring(currentPage_ + 1) + L" OF " + std::to_wstring(totalPages_);
      std::wstring flipHint = isPS ? L"[L1 / R1] to flip" : L"[LB / RB] to flip";
      D2D1_RECT_F pRect = D2D1::RectF(cx - 75 * scale, cy - 14 * scale, cx + 75 * scale, cy + 8 * scale);
      rt_->DrawTextW(pageStr.c_str(), static_cast<UINT32>(pageStr.size()),
                     formatSmall_.get(), pRect, brushAccent.get());

      D2D1_RECT_F fRect = D2D1::RectF(cx - 75 * scale, cy + 12 * scale, cx + 75 * scale, cy + 30 * scale);
      rt_->DrawTextW(flipHint.c_str(), static_cast<UINT32>(flipHint.size()),
                     formatHint_.get(), fRect, brushTextDim.get());
    } else {
      std::wstring hint = L"Tilt stick to select";
      D2D1_RECT_F bodyRect = D2D1::RectF(cx - 75 * scale, cy - 14 * scale, cx + 75 * scale, cy + 12 * scale);
      rt_->DrawTextW(hint.c_str(), static_cast<UINT32>(hint.size()),
                     formatSmall_.get(), bodyRect, brushTextDim.get());

      std::wstring releaseHint = L"Center to Cancel";
      D2D1_RECT_F hintRect = D2D1::RectF(cx - 75 * scale, cy + 25 * scale, cx + 75 * scale, cy + 45 * scale);
      rt_->DrawTextW(releaseHint.c_str(), static_cast<UINT32>(releaseHint.size()),
                     formatHint_.get(), hintRect, brushTextDim.get());
    }
  }

  HRESULT hr = rt_->EndDraw();
  if (hr == D2DERR_RECREATE_TARGET) {
    DiscardResources();
  }
}

LRESULT CALLBACK RadialWindow::WndProcThunk(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
  auto* self = reinterpret_cast<RadialWindow*>(GetWindowLongPtrW(w, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    self = static_cast<RadialWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  return self ? self->WndProc(w, msg, wp, lp) : DefWindowProcW(w, msg, wp, lp);
}

LRESULT RadialWindow::WndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_TIMER:
      if (wp == kInputTimer) {
        UpdateInput();
        return 0;
      } else if (wp == kPreviewTimer) {
        Hide();
        return 0;
      }
      break;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      BeginPaint(w, &ps);
      Paint();
      EndPaint(w, &ps);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_MOUSEWHEEL: {
      if (visible_) {
        if (GET_WHEEL_DELTA_WPARAM(wp) > 0) PrevPage();
        else NextPage();
      }
      return 0;
    }
    case WM_KEYDOWN: {
      if (visible_) {
        if (wp == VK_RIGHT || wp == VK_TAB) NextPage();
        else if (wp == VK_LEFT) PrevPage();
        else if (wp == VK_ESCAPE) Hide();
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (visible_) {
        float mx = static_cast<float>(LOWORD(lp)) - winWidth_ * 0.5f;
        float my = static_cast<float>(HIWORD(lp)) - winHeight_ * 0.5f;
        float mag = std::sqrt(mx * mx + my * my);
        float scale = currentScale_;
        if (mag > 50.0f * scale && mag < 270.0f * scale) {
          int sec = CalculateSector(mx, my);
          if (sec != selectedSegment_) {
            selectedSegment_ = sec;
            InvalidateRect(w, nullptr, FALSE);
          }
        }
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      CloseAndTrigger();
      return 0;
    }
    case WM_RBUTTONUP: {
      Hide();
      return 0;
    }
    case WM_DESTROY:
      return 0;
  }
  return DefWindowProcW(w, msg, wp, lp);
}

}  // namespace chatter::ui
