#include "ui/RadialWindow.h"

#include <cmath>
#include <algorithm>

#include "app/App.h"
#include "ui/RadialInput.h"
#include "ui/WheelEditor.h"
#include "core/Logger.h"
#include "input/KeyNames.h"
#include "core/StringUtil.h"
#include "net/UsageAnalytics.h"

namespace chatter::ui {

namespace {
constexpr COLORREF kKeyColor = RGB(12, 14, 18);
constexpr UINT_PTR kInputTimer = 101;
constexpr UINT_PTR kPreviewTimer = 102;
constexpr UINT_PTR kMotionTimer = 103;

constexpr double kOpenMs = 150;
constexpr double kCancelMs = 140;
constexpr double kSentMs = 430;
constexpr double kBlockedMs = 900;

// D-pad fallback: the wheel has always been steerable without the analog stick, and a
// diagonal press has to resolve to the diagonal sector rather than to whichever cardinal
// was polled first.
int SectorFromDPad(uint32_t buttons) {
  const bool up = (buttons & Pad::DPadUp) != 0;
  const bool down = (buttons & Pad::DPadDown) != 0;
  const bool left = (buttons & Pad::DPadLeft) != 0;
  const bool right = (buttons & Pad::DPadRight) != 0;
  if (up) return right ? 1 : (left ? 7 : 0);
  if (down) return right ? 3 : (left ? 5 : 4);
  if (right) return 2;
  if (left) return 6;
  return kRadialNoSector;
}
}  // namespace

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
      wc.lpszClassName, L"Bindly Radial Menu", WS_POPUP,
      0, 0, winWidth_, winHeight_,
      nullptr, nullptr, instance, this);

  if (!hwnd_) return false;

  SetOpacity(0);
  EnsureResources();
  return true;
}

void RadialWindow::Destroy() {
  if (hwnd_) {
    KillTimer(hwnd_, kInputTimer);
    KillTimer(hwnd_, kPreviewTimer);
    KillTimer(hwnd_, kMotionTimer);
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
    rtp.dpiX = rtp.dpiY = 96;
    d2dFactory_->CreateHwndRenderTarget(rtp, hrtp, rt_.put());
  }

  if (dwriteFactory_ && !formatTitle_) {
    auto format = [&](ComPtr<IDWriteTextFormat>& target, float size, DWRITE_FONT_WEIGHT weight, bool wrap) {
      if (FAILED(dwriteFactory_->CreateTextFormat(theme::kFontUiFallback, nullptr, weight,
             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", target.put()))) return;
      target->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
      target->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      target->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
      ComPtr<IDWriteInlineObject> ellipsis;
      if (SUCCEEDED(dwriteFactory_->CreateEllipsisTrimmingSign(target.get(), ellipsis.put()))) {
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        target->SetTrimming(&trim, ellipsis.get());
      }
    };
    format(formatTitle_, 19, DWRITE_FONT_WEIGHT_BOLD, false);
    format(formatBody_, 14, DWRITE_FONT_WEIGHT_NORMAL, true);
    format(formatSmall_, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
    format(formatHint_, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false);
  }
}

void RadialWindow::DiscardResources() {
  art_ = {};
  rt_.reset();
  formatTitle_.reset();
  formatBody_.reset();
  formatSmall_.reset();
  formatHint_.reset();
}

void RadialWindow::NextPage() {
  if (totalPages_ <= 1) return;
  currentPage_ = (currentPage_ + 1) % totalPages_;
  pageAt_ = NowMs();
  pageDirection_ = 1;
  // The highlighted sector now belongs to a different slot, so the locked preview no
  // longer describes what a release would send.
  OnSectorChanged(selectedSegment_, selectedSegment_);
  if (rumbleEnabled_) app_.hotkeys().RumbleGamepad(RumbleEvent::WheelChange);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::PrevPage() {
  if (totalPages_ <= 1) return;
  currentPage_ = (currentPage_ + totalPages_ - 1) % totalPages_;
  pageAt_ = NowMs();
  pageDirection_ = -1;
  OnSectorChanged(selectedSegment_, selectedSegment_);
  if (rumbleEnabled_) app_.hotkeys().RumbleGamepad(RumbleEvent::WheelChange);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::ApplySelectionTuning() {
  const auto tuning = ResolveRadialTuning(app_.config().settings(), app_.config().activeProfile());
  selector_.Configure(MakeSelectionConfig(tuning));
  selector_.Reset();
}

uint32_t RadialWindow::NextWheelButtons() const {
  return ResolveRadialNextButtons(app_.config().settings(), app_.config().activeProfile());
}
uint32_t RadialWindow::PrevWheelButtons() const {
  return ResolveRadialPrevButtons(app_.config().settings(), app_.config().activeProfile());
}
uint32_t RadialWindow::ConfirmButtons() const {
  return app_.config().settings().radialConfirmButtons;
}

const QuickChatWheel* RadialWindow::CurrentWheel() const {
  const auto* profile = app_.config().activeProfile();
  const auto page = static_cast<size_t>(currentPage_);
  if (!profile || page >= profile->wheels.size()) return nullptr;
  return &profile->wheels[page];
}

const QuickChatSlot* RadialWindow::SlotAt(int sector) const {
  const auto* wheel = CurrentWheel();
  if (!wheel || sector < 0) return nullptr;
  const auto index = static_cast<size_t>(sector);
  return index < wheel->slots.size() ? &wheel->slots[index] : nullptr;
}

SectorStatus RadialWindow::StatusFor(int sector) const {
  SectorInputs in;
  in.selected = selectedSegment_ == sector;
  const auto* slot = SlotAt(sector);
  if (slot) {
    in.hasSlot = true;
    in.enabled = slot->enabled;
    in.hasMessage = slot->hasMessage();
    // Cooldowns are only worth surfacing for a slot that could otherwise send, and only
    // when the user asked for them.
    if (showCooldowns_ && in.enabled && in.hasMessage) {
      const auto slotCd = app_.chat().SlotCooldown(slot->id);
      in.slotCooldownRemainingMs = slotCd.remainingMs;
      in.slotCooldownTotalMs = slotCd.totalMs;
      in.globalCooldownRemainingMs = globalCooldown_.remainingMs;
      in.globalCooldownTotalMs = globalCooldown_.totalMs;
    }
  }
  return ComputeSectorStatus(in);
}

void RadialWindow::OnSectorChanged(int previous, int current) {
  // The previous sector's variant lock is released so re-entering it later can pick a
  // different line, which is what the variant modes are for.
  if (previewSlotId_ != 0) app_.chat().ReleasePreview(previewSlotId_);
  previewSlotId_ = 0;
  preview_ = {};
  hubAt_ = NowMs();

  const auto* slot = SlotAt(current);
  if (slot && slot->enabled && slot->hasMessage()) {
    // Resolve exactly once on entry and lock it: the hub must show the line that will be
    // typed, not a fresh roll every frame.
    preview_ = app_.chat().PreviewSlot(slot->id);
    if (preview_.valid) previewSlotId_ = slot->id;
  }
  if (rumbleEnabled_ && current != kRadialNoSector && current != previous)
    app_.hotkeys().RumbleGamepad(RumbleEvent::SectorChange);
}

void RadialWindow::Show(HWND gameWindow, bool previewMode) {
  if (!hwnd_) return;

  const auto& s = app_.config().settings();
  const auto* profile = app_.config().activeProfile();

  theme::ApplyTheme(s.appTheme);
  previewMode_ = previewMode;
  selectedSegment_ = kRadialNoSector;
  totalPages_ = std::max<int>(1, profile ? static_cast<int>(profile->wheels.size()) : 1);
  // A profile may pin which wheel the overlay opens on; the default is still the first.
  currentPage_ = std::clamp(ResolveRadialStartWheel(s, profile), 0, totalPages_ - 1);
  prevButtons_ = app_.hotkeys().GamepadButtons();
  sawChordHeld_ = false;
  openedAtMs_ = GetTickCount64();
  visible_ = true;
  showCooldowns_ = s.radialShowCooldowns;
  rumbleEnabled_ = s.rumbleEnabled;
  globalCooldown_ = app_.chat().GlobalCooldown();
  ApplySelectionTuning();
  // A stale lock from a previous interaction would make the first preview show the wrong
  // line, so every open starts from a clean slate.
  app_.chat().ReleaseAllPreviews();
  previewSlotId_ = 0;
  preview_ = {};

  // Reopening during an exit picks up from the opacity already on screen.
  motion_ = MotionEnabled();
  exit_ = Exit::None;
  openedAt_ = NowMs();
  hubAt_ = pageAt_ = 0;
  opacityFrom_ = opacity_;
  glow_.fill(0);
  SetClickThrough(false);

  // Size and placement can be overridden per profile.
  const float scale = std::clamp(ResolveRadialScalePercent(s, profile), 60, 200) / 100.0f;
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

  // Position Mode offsets. Both the anchor and the pixel nudge can be overridden per
  // profile, so a "match chat" layout and a "corner" layout can coexist.
  switch (ResolveRadialPositionMode(s, profile)) {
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

  int posX = anchorX + ResolveRadialOffsetX(s, profile) - winWidth_ / 2;
  int posY = anchorY + ResolveRadialOffsetY(s, profile) - winHeight_ / 2;

  // Clamp to monitor work area
  HMONITOR mon = MonitorFromRect(&targetRc, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(mon, &mi);
  posX = std::clamp(posX, static_cast<int>(mi.rcWork.left), static_cast<int>(std::max(mi.rcWork.left, mi.rcWork.right - winWidth_)));
  posY = std::clamp(posY, static_cast<int>(mi.rcWork.top), static_cast<int>(std::max(mi.rcWork.top, mi.rcWork.bottom - winHeight_)));

  SetWindowPos(hwnd_, HWND_TOPMOST, posX, posY, winWidth_, winHeight_,
               SWP_NOACTIVATE | SWP_SHOWWINDOW);

  EnsureResources();
  if (rt_) {
    // Resize fails on a lost device, and every later draw call on it fails too. Drop the
    // target so the next frame builds a fresh one instead of drawing through a dead one.
    if (FAILED(rt_->Resize(D2D1::SizeU(winWidth_, winHeight_)))) {
      DiscardResources();
      EnsureResources();
    }
  }

  SetTimer(hwnd_, kInputTimer, 16, nullptr);
  if (previewMode_) {
    SetTimer(hwnd_, kPreviewTimer, 4500, nullptr);
  } else {
    KillTimer(hwnd_, kPreviewTimer);
    UsageAnalytics::Get().Open();
  }

  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::Hide() {
  if (!visible_) return;
  visible_ = false;
  KillTimer(hwnd_, kInputTimer);
  KillTimer(hwnd_, kPreviewTimer);
  // Nothing was sent, so no lock may survive into the next interaction.
  app_.chat().ReleaseAllPreviews();
  previewSlotId_ = 0;
  selector_.Reset();
  app_.hotkeys().ClearRadialOwner();
  BeginExit(Exit::Cancel);
}

void RadialWindow::SetOpacity(float opacity) {
  opacity_ = opacity;
  SetLayeredWindowAttributes(hwnd_, kKeyColor, static_cast<BYTE>(250 * Clamp01(opacity) + 0.5f),
                             LWA_COLORKEY | LWA_ALPHA);
}

void RadialWindow::SetClickThrough(bool on) {
  const LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
  const LONG_PTR wanted = on ? style | WS_EX_TRANSPARENT : style & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
  if (wanted != style) SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, wanted);
}

void RadialWindow::BeginExit(Exit exit, std::wstring reason) {
  if (!motion_) { FinishExit(); return; }
  exit_ = exit;
  exitReason_ = std::move(reason);
  exitAt_ = NowMs();
  opacityFrom_ = opacity_;
  zoomFrom_ = zoom_;
  SetClickThrough(true);
  if (!moving_) moving_ = SetTimer(hwnd_, kMotionTimer, 10, nullptr) != 0;
  if (!moving_) { FinishExit(); return; }  // never leave a wheel stuck on screen
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::FinishExit() {
  exit_ = Exit::None;
  if (moving_) { KillTimer(hwnd_, kMotionTimer); moving_ = false; }
  ShowWindow(hwnd_, SW_HIDE);
  SetOpacity(0);
  preview_ = {};
}

int RadialWindow::SectorFromPointer(float x, float y) const {
  return RadialSectorForAngle(RadialAngleDeg(x, y));
}

void RadialWindow::UpdateInput() {
  if (!visible_) return;

  const auto stick = app_.hotkeys().GamepadStick();
  const uint32_t buttons = app_.hotkeys().GamepadButtons();
  const uint32_t newlyPressed = buttons & ~prevButtons_;
  prevButtons_ = buttons;

  // Wheel navigation is configurable and treated as a *set*: any listed button acts on
  // its own. The shipped defaults are the previously hardcoded RB/RT and LB/LT.
  if (const uint32_t next = NextWheelButtons(); next != 0 && (newlyPressed & next) != 0) {
    NextPage();
  } else if (const uint32_t prev = PrevWheelButtons(); prev != 0 && (newlyPressed & prev) != 0) {
    PrevPage();
  }

  const auto& radialKey = app_.config().settings().radialHotkey;
  RadialInputSnapshot snap;
  snap.previewMode = previewMode_;
  snap.chordIsGamepad = radialKey.isGamepad();
  snap.chordHeld = snap.chordIsGamepad && radialKey.gamepadButtons != 0 &&
                   (buttons & radialKey.gamepadButtons) == radialKey.gamepadButtons;
  snap.sawChordHeld = sawChordHeld_;
  snap.elapsedMs = GetTickCount64() - openedAtMs_;
  if (snap.chordHeld) sawChordHeld_ = true;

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

  // Optional press-to-send, for users who would rather confirm than release. Release
  // remains the primary path and is never disabled.
  if (const uint32_t confirm = ConfirmButtons();
      confirm != 0 && (newlyPressed & confirm) != 0 && selectedSegment_ != kRadialNoSector) {
    CloseAndTrigger();
    return;
  }

  const int prev = selectedSegment_;
  const auto tuning = ResolveRadialTuning(app_.config().settings(), app_.config().activeProfile());
  const bool useLeft = tuning.stick == RadialStick::Left;
  const float sx = useLeft ? stick.leftX : stick.rightX;
  const float sy = useLeft ? stick.leftY : stick.rightY;

  // Hysteresis, snap assist, enter/exit deadzones and the 0/360 seam all live in the
  // selector. The overlay only supplies samples.
  const RadialSample sample = selector_.Update(sx, sy);
  if (sample.armed) {
    selectedSegment_ = sample.sector;
  } else if (const int dpad = SectorFromDPad(buttons); dpad != kRadialNoSector) {
    // D-pad wins only while the stick is centred, and goes through the selector so the
    // two input paths cannot disagree about the current sector.
    selector_.Set(dpad);
    selectedSegment_ = dpad;
  } else {
    selectedSegment_ = kRadialNoSector;
  }

  if (selectedSegment_ != prev) {
    OnSectorChanged(prev, selectedSegment_);
    InvalidateRect(hwnd_, nullptr, FALSE);
  } else if (showCooldowns_) {
    // A cooldown countdown has to tick even when nothing else changed, but only while
    // something is actually counting down.
    const auto global = app_.chat().GlobalCooldown();
    const bool wasCounting = globalCooldown_.remainingMs > 0;
    globalCooldown_ = global;
    const auto status = StatusFor(selectedSegment_);
    if (global.remainingMs > 0 || wasCounting || status.state == SectorState::Cooldown)
      InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void RadialWindow::CloseAndTrigger() {
  const int choice = selectedSegment_;
  const bool preview = previewMode_;
  // Resolve the slot before Hide(), which tears down the preview lock bookkeeping.
  const auto* slot = SlotAt(choice);
  const uint32_t slotId = (slot && slot->enabled && slot->hasMessage()) ? slot->id : 0;
  // Hand the lock to Trigger() rather than dropping it here: the whole point is
  // that the line the user read in the hub is the line that gets typed.
  const uint32_t locked = previewSlotId_;
  previewSlotId_ = 0;

  visible_ = false;
  KillTimer(hwnd_, kInputTimer);
  KillTimer(hwnd_, kPreviewTimer);
  selector_.Reset();
  app_.hotkeys().ClearRadialOwner();

  // The message is queued before anything animates, so motion never delays a send.
  Exit exit = Exit::Cancel;
  std::wstring reason;
  if (!preview && slotId != 0) {
    const auto result = app_.chat().Trigger(slotId, TriggerSource::Radial);
    exit = result.accepted ? Exit::Sent : Exit::Blocked;
    if (!result.accepted) {
      reason = result.cooldownRemainingMs > 0 ? L"On cooldown for " + FormatCooldown(result.cooldownRemainingMs)
                                              : std::wstring(BlockReasonText(result.reason));
    }
    // Confirm feedback only once the message is genuinely on its way; a refused
    // activation must not feel like a success.
    if (result.accepted && rumbleEnabled_) app_.hotkeys().RumbleGamepad(RumbleEvent::Confirm);
  } else if (locked != 0) {
    app_.chat().ReleasePreview(locked);
  }
  // Any lock for a sector the user passed through but did not send.
  app_.chat().ReleaseAllPreviews();
  BeginExit(exit, std::move(reason));
}

void RadialWindow::Paint() {
  // A previous frame may have discarded the device; rebuild before bailing out, or the
  // overlay would stay blank for the rest of the session.
  if (!visible_ && exit_ == Exit::None) return;
  if (!rt_) EnsureResources();
  if (!rt_) return;

  const double now = NowMs();
  const float step = static_cast<float>(std::min(now - paintedAt_, moving_ ? 50.0 : 16.0));
  paintedAt_ = now;
  // The first frame counts as one step in, so opening never shows a blank frame.
  const float open = motion_ ? EaseOut(Progress(now + 16, openedAt_, kOpenMs)) : 1.0f;
  const float hubIn = motion_ ? EaseOut(Progress(now + 16, hubAt_, 130)) : 1.0f;
  const float pageIn = motion_ ? EaseOut(Progress(now + 16, pageAt_, 170)) : 1.0f;
  const double leaving = now - exitAt_;
  float opacity = std::max(opacityFrom_, open), flash = 0, shake = 0;
  zoom_ = 0.9f + 0.1f * open;
  switch (exit_) {
    case Exit::None: break;
    case Exit::Cancel: {
      const float t = Smooth(Progress(now, exitAt_, kCancelMs));
      opacity = opacityFrom_ * (1 - t);
      zoom_ = zoomFrom_ - 0.06f * t;
      break;
    }
    // A flick can send before the wheel has finished opening, so these two complete the
    // entrance first instead of jumping to full size.
    case Exit::Sent: {
      const float in = EaseOut(Progress(now, exitAt_, 70));
      const float out = Smooth(Progress(now, exitAt_ + 210, kSentMs - 210));
      opacity = Lerp(opacityFrom_, 1, in) * (1 - out);
      zoom_ = Lerp(zoomFrom_, 1, in) + 0.05f * out;
      flash = EaseOut(Progress(now, exitAt_, 80)) * (1 - Smooth(Progress(now, exitAt_ + 100, 260)));
      break;
    }
    case Exit::Blocked: {
      const float in = EaseOut(Progress(now, exitAt_, 70));
      opacity = Lerp(opacityFrom_, 1, in) * (1 - Smooth(Progress(now, exitAt_ + kBlockedMs - 200, 200)));
      zoom_ = Lerp(zoomFrom_, 1, in);
      shake = 8.0f * static_cast<float>(std::sin(leaving / 26.0) * std::exp(-leaving / 110.0));
      break;
    }
  }

  rt_->BeginDraw();
  // Clear with key color -> 100% transparent through Windows colorkey
  rt_->Clear(D2D1::ColorF(12.0f / 255.0f, 14.0f / 255.0f, 18.0f / 255.0f, 1.0f));

  // Draw in a fixed coordinate space. Geometry, type and the mouse distances scale together.
  constexpr float center = 270, radius = 240;
  rt_->SetTransform(D2D1::Matrix3x2F::Scale(zoom_, zoom_, D2D1::Point2F(center, center)) *
                    D2D1::Matrix3x2F::Translation(shake, 0) *
                    D2D1::Matrix3x2F::Scale(currentScale_, currentScale_));
  WheelArt::Sectors segments{};
  auto& status = status_;
  bool settling = false;
  for (size_t i = 0; i < segments.size(); ++i) {
    if (visible_) status[i] = StatusFor(static_cast<int>(i));
    const auto state = status[i].state;
    const float target = status[i].selected ? 1.0f : 0.0f;
    glow_[i] = motion_ ? Approach(glow_[i], target, step / 90) : target;
    settling |= glow_[i] != target;
    segments[i] = {state != SectorState::Empty, state == SectorState::Available,
                   status[i].selected, state == SectorState::Cooldown, Smooth(glow_[i]),
                   status[i].selected ? flash : 0.0f};
  }
  if (!formatTitle_ || !formatBody_ || !formatSmall_ || !formatHint_ ||
      !art_.Draw(rt_.get(), center, center, radius, segments)) {
    LogWarn(L"radial", L"Overlay resources unavailable; rebuilding");
    rt_->EndDraw();
    DiscardResources();
    return;
  }
  if (exit_ == Exit::Sent) {
    // A ring runs from the hub out to the rim as the message goes.
    const float t = EaseOut(Progress(now, exitAt_, 320));
    const auto ring = D2D1::Ellipse(D2D1::Point2F(center, center), Lerp(100, 236, t), Lerp(100, 236, t));
    rt_->DrawEllipse(ring, art_.Brush(WithAlpha(theme::kAccentText, 0.85f * (1 - t))), 3);
  }
  // Text fades and slides with whichever part of the wheel just changed.
  float textAlpha = 0.15f + 0.85f * pageIn, slideX = 22 * pageDirection_ * (1 - pageIn), slideY = 0;
  auto label = [&](float x, float y, float w, float h, std::wstring_view value,
                   IDWriteTextFormat* format, D2D1_COLOR_F color) {
    if (value.empty()) return;
    x += slideX; y += slideY; color.a *= textAlpha;
    const auto box = D2D1::RectF(x - w/2, y - h/2, x + w/2, y + h/2);
    rt_->DrawTextW(value.data(), static_cast<UINT32>(value.size()), format, box,
                   art_.Brush(color), D2D1_DRAW_TEXT_OPTIONS_CLIP);
  };
  const auto geometry = ComputeWheelGeometry({center-radius, center-radius, 2*radius, 2*radius});
  for (size_t i = 0; i < segments.size(); ++i) {
    const int index = static_cast<int>(i);
    float x, y;
    SectorCardCenter(geometry, index, &x, &y);
    const auto* slot = SlotAt(index);
    if (!slot) {
      label(x, y, 94, 22, RadialSectorName(i), formatSmall_.get(), theme::kTextMuted);
      continue;
    }
    const auto& sector = segments[i];
    label(x, y - 10, 104, 38, slot->name, formatSmall_.get(),
          sector.available ? theme::kText : theme::kTextDim);
    if (sector.cooling) {
      label(x, y + 17, 92, 18, FormatCooldown(status[i].cooldownRemainingMs), formatHint_.get(), theme::kWarning);
      const float left = x - 30;
      rt_->FillRectangle(D2D1::RectF(left, y+28, left+60*status[i].cooldownProgress, y+31), art_.Brush(theme::kWarning));
    } else if (!sector.available) {
      label(x, y + 17, 94, 18, slot->enabled ? L"No message" : L"Disabled", formatHint_.get(), theme::kTextDim);
    } else {
      std::wstring detail = ChannelShortName(slot->channel);
      if (slot->variantCount() > 1) detail += L"  ·  " + std::to_wstring(slot->variantCount());
      label(x, y + 17, 96, 18, detail, formatHint_.get(),
            sector.selected ? theme::kText : theme::ChannelColor(slot->channel));
    }
  }

  const auto* wheel = CurrentWheel();
  const auto* slot = SlotAt(selectedSegment_);
  const std::wstring_view name = wheel && !wheel->name.empty() ? std::wstring_view(wheel->name) : L"Quick chat";
  textAlpha = 0.3f + 0.7f * hubIn;
  slideY = 5 * (1 - hubIn);
  if (slot && exit_ == Exit::Sent) {
    // The tick draws itself: a short stroke down, then the long one up.
    const float t = EaseOut(Progress(now, exitAt_, 200));
    const auto a = D2D1::Point2F(center-15, center-52), b = D2D1::Point2F(center-4, center-41),
               c = D2D1::Point2F(center+17, center-64);
    const float down = Clamp01(t / 0.35f), up = Clamp01((t - 0.35f) / 0.65f);
    auto* ink = art_.Brush(theme::kSuccess);
    rt_->DrawLine(a, D2D1::Point2F(Lerp(a.x, b.x, down), Lerp(a.y, b.y, down)), ink, 4);
    if (up > 0) rt_->DrawLine(b, D2D1::Point2F(Lerp(b.x, c.x, up), Lerp(b.y, c.y, up)), ink, 4);
    label(center, center-5, 174, 68, preview_.valid ? preview_.text : slot->primaryMessage(),
          formatBody_.get(), theme::kText);
    label(center, center+47, 158, 22, app_.chat().testMode() ? L"Simulating" : L"Sending",
          formatHint_.get(), theme::kSuccess);
  } else if (slot && exit_ == Exit::Blocked) {
    label(center, center-46, 156, 24, L"Not sent", formatTitle_.get(), theme::kWarning);
    label(center, center+6, 170, 68, exitReason_, formatBody_.get(), theme::kText);
  } else if (slot && !previewMode_) {
    const auto& state = status[static_cast<size_t>(selectedSegment_)];
    label(center, center-56, 146, 22, ChannelDisplayName(slot->channel), formatSmall_.get(), theme::kAccentText);
    // Use the locked variant, never a second roll or a fallback from a different rule.
    const auto& message = preview_.valid ? preview_.text : !preview_.unavailableReason.empty()
                              ? preview_.unavailableReason : slot->primaryMessage();
    label(center, center-5, 174, 68, message, formatBody_.get(), theme::kText);
    std::wstring action;
    auto color = theme::kWarning;
    if (state.state == SectorState::Cooldown) action = L"Wait " + FormatCooldown(state.cooldownRemainingMs);
    else if (state.state == SectorState::Disabled) action = slot->hasMessage() ? L"Disabled" : L"No message";
    else if (!preview_.valid && !preview_.unavailableReason.empty()) action = L"Check opponent data";
    else {
      color = theme::kTextDim;
      action = app_.chat().testMode() ? L"Release to simulate" : L"Release to send";
      if (preview_.variantCount > 1) action += L"  ·  " + std::to_wstring(preview_.variantIndex + 1) +
                                              L"/" + std::to_wstring(preview_.variantCount);
    }
    label(center, center+47, 158, 22, action, formatHint_.get(), color);
  } else {
    const bool empty = !previewMode_ && selectedSegment_ != kRadialNoSector;
    const std::wstring page = previewMode_ ? L"Preview" : empty ? L"Empty sector" :
        L"Wheel " + std::to_wstring(currentPage_+1) + L" / " + std::to_wstring(totalPages_);
    label(center, center-43, 156, 22, page, formatSmall_.get(), empty ? theme::kWarning : theme::kAccentText);
    label(center, center-10, 178, 28, name, formatTitle_.get(), theme::kText);
    if (previewMode_) {
      label(center, center+28, 164, 22, L"Click to close", formatBody_.get(), theme::kTextDim);
    } else {
      label(center, center+18, 170, 22, empty ? L"Nothing to send" : L"Tilt stick to select", formatBody_.get(), theme::kTextDim);
      std::wstring hint = L"Center to cancel";
      if (totalPages_ > 1) {
        const uint32_t prev = PrevWheelButtons(), next = NextWheelButtons();
        const int style = app_.config().settings().controllerNamingStyle;
        if (prev || next) {
          hint = prev ? GamepadButtonDisplay(prev, style) : L"—";
          hint += L"   /   ";
          hint += next ? GamepadButtonDisplay(next, style) : L"—";
        } else hint = L"No navigation bound";
      }
      label(center, center+46, 154, 20, hint, formatHint_.get(), theme::kTextDim);
    }
  }
  rt_->SetTransform(D2D1::Matrix3x2F::Identity());
  HRESULT hr = rt_->EndDraw();
  if (hr == D2DERR_RECREATE_TARGET) {
    DiscardResources();
  }
  // After the frame lands, so a fresh opacity never reveals the previous picture.
  if (opacity != opacity_) SetOpacity(opacity);
  const bool moving = exit_ != Exit::None || open < 1 || hubIn < 1 || pageIn < 1 || settling;
  if (moving && !moving_) moving_ = SetTimer(hwnd_, kMotionTimer, 10, nullptr) != 0;
  else if (!moving && moving_) { KillTimer(hwnd_, kMotionTimer); moving_ = false; }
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
      } else if (wp == kMotionTimer) {
        const double length = exit_ == Exit::Sent ? kSentMs : exit_ == Exit::Blocked ? kBlockedMs : kCancelMs;
        if (exit_ != Exit::None && NowMs() - exitAt_ >= length) FinishExit();
        else InvalidateRect(w, nullptr, FALSE);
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
        const float mx = static_cast<float>(static_cast<short>(LOWORD(lp))) - winWidth_ * 0.5f;
        const float my = static_cast<float>(static_cast<short>(HIWORD(lp))) - winHeight_ * 0.5f;
        const float mag = std::sqrt(mx * mx + my * my);
        const float scale = currentScale_;
        if (mag > 50.0f * scale && mag < 270.0f * scale) {
          const int sec = SectorFromPointer(mx, my);
          // Through the selector, so the preview lock and the highlight cannot disagree
          // when the user mixes mouse and stick.
          if (selector_.Set(sec)) {
            const int prev = selectedSegment_;
            selectedSegment_ = sec;
            OnSectorChanged(prev, sec);
            InvalidateRect(w, nullptr, FALSE);
          }
        }
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      // A click already queued when the wheel closed must not send a second message.
      if (visible_) CloseAndTrigger();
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
