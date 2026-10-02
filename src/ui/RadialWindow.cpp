#include "ui/RadialWindow.h"

#include <cmath>
#include <algorithm>

#include "app/App.h"
#include "ui/RadialInput.h"
#include "core/Logger.h"
#include "input/KeyNames.h"
#include "core/StringUtil.h"

namespace chatter::ui {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr COLORREF kKeyColor = RGB(12, 14, 18);
constexpr UINT_PTR kInputTimer = 101;
constexpr UINT_PTR kPreviewTimer = 102;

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
  // The highlighted sector now belongs to a different slot, so the locked preview no
  // longer describes what a release would send.
  OnSectorChanged(selectedSegment_, selectedSegment_);
  if (rumbleEnabled_) app_.hotkeys().RumbleGamepad(RumbleEvent::WheelChange);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::PrevPage() {
  if (totalPages_ <= 1) return;
  currentPage_ = (currentPage_ + totalPages_ - 1) % totalPages_;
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
  lastMagnitude_ = 0.0f;
  ApplySelectionTuning();
  // A stale lock from a previous interaction would make the first preview show the wrong
  // line, so every open starts from a clean slate.
  app_.chat().ReleaseAllPreviews();
  previewSlotId_ = 0;
  preview_ = {};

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
  posX = std::clamp(posX, static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right - winWidth_));
  posY = std::clamp(posY, static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom - winHeight_));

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
  }

  InvalidateRect(hwnd_, nullptr, FALSE);
}

void RadialWindow::Hide() {
  if (!visible_) return;
  visible_ = false;
  KillTimer(hwnd_, kInputTimer);
  KillTimer(hwnd_, kPreviewTimer);
  ShowWindow(hwnd_, SW_HIDE);
  // Nothing was sent, so no lock may survive into the next interaction.
  app_.chat().ReleaseAllPreviews();
  previewSlotId_ = 0;
  preview_ = {};
  selector_.Reset();
  app_.hotkeys().ClearRadialOwner();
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
  lastMagnitude_ = sample.magnitude;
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
  // Hand the lock to Trigger() rather than letting Hide() drop it: the whole point is
  // that the line the user read in the hub is the line that gets typed.
  const uint32_t locked = previewSlotId_;
  previewSlotId_ = 0;

  visible_ = false;
  KillTimer(hwnd_, kInputTimer);
  KillTimer(hwnd_, kPreviewTimer);
  ShowWindow(hwnd_, SW_HIDE);
  selector_.Reset();
  app_.hotkeys().ClearRadialOwner();

  if (!preview && slotId != 0) {
    const auto result = app_.chat().Trigger(slotId, TriggerSource::Radial);
    // Confirm feedback only once the message is genuinely on its way; a refused
    // activation must not feel like a success.
    if (result.accepted && rumbleEnabled_) app_.hotkeys().RumbleGamepad(RumbleEvent::Confirm);
  } else if (locked != 0) {
    app_.chat().ReleasePreview(locked);
  }
  // Any lock for a sector the user passed through but did not send.
  app_.chat().ReleaseAllPreviews();
  preview_ = {};
}

void RadialWindow::Paint() {
  // A previous frame may have discarded the device; rebuild before bailing out, or the
  // overlay would stay blank for the rest of the session.
  if (!rt_) EnsureResources();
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
  ComPtr<ID2D1SolidColorBrush> brushWarning;

  rt_->CreateSolidColorBrush(theme::kSurface, brushSurface.put());
  rt_->CreateSolidColorBrush(theme::kCard, brushCard.put());
  rt_->CreateSolidColorBrush(theme::kBorderStrong, brushBorder.put());
  rt_->CreateSolidColorBrush(theme::kAccent, brushAccent.put());
  rt_->CreateSolidColorBrush(theme::kAccentSoft, brushAccentSoft.put());
  rt_->CreateSolidColorBrush(theme::kText, brushText.put());
  rt_->CreateSolidColorBrush(theme::kTextDim, brushTextDim.put());
  rt_->CreateSolidColorBrush(theme::kWarning, brushWarning.put());

  // Every draw call below dereferences these. A lost or resized-away device fails brush
  // creation while still handing back a live-looking render target, and D2D faults on a
  // null brush - which is how rapid open/close churn turned into a crash.
  if (!brushSurface || !brushCard || !brushBorder || !brushAccent || !brushAccentSoft ||
      !brushText || !brushTextDim || !brushWarning || !formatTitle_ || !formatBody_ ||
      !formatSmall_ || !formatHint_) {
    LogWarn(L"radial", L"Overlay draw resources unavailable; rebuilding");
    rt_->EndDraw();
    DiscardResources();
    return;
  }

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

    const auto sector = static_cast<size_t>(i);
    const auto* slot = (wheel && sector < wheel->slots.size()) ? &wheel->slots[sector] : nullptr;
    const SectorStatus status = StatusFor(i);
    const bool isSelected = status.selected;
    const bool onCooldown = status.state == SectorState::Cooldown;

    // Five distinct looks, deliberately quiet: a selected sector gets the accent, a
    // cooling one is dimmed with a warning edge, disabled and empty stay recessive.
    if (isSelected) {
      rt_->FillRoundedRectangle(rrect, brushAccentSoft.get());
      rt_->DrawRoundedRectangle(rrect, onCooldown ? brushWarning.get() : brushAccent.get(),
                                2.0f * scale);
    } else {
      rt_->FillRoundedRectangle(rrect, brushCard.get());
      rt_->DrawRoundedRectangle(rrect, onCooldown ? brushWarning.get() : brushBorder.get(),
                                1.0f * scale);
    }

    if (slot) {
      // A cooling or disabled sector reads dim even when selected: the user has to be
      // able to tell at a glance why a release will not send.
      auto* nameBrush = (status.state == SectorState::Available) ? brushText.get()
                                                                : brushTextDim.get();
      std::wstring name = slot->name;
      if (name.size() > 13) name = name.substr(0, 12) + L"…";

      D2D1_RECT_F textRect = D2D1::RectF(
          rrect.rect.left + 4 * scale, rrect.rect.top + 5 * scale,
          rrect.rect.right - 4 * scale, rrect.rect.top + 28 * scale);
      rt_->DrawTextW(name.c_str(), static_cast<UINT32>(name.size()),
                     formatSmall_.get(), textRect, nameBrush);

      // Second line: the cooldown countdown replaces the channel/variant caption while
      // one is running, because that is the only thing the user needs at that moment.
      std::wstring sub;
      if (onCooldown) {
        sub = L"⏱ " + FormatCooldown(status.cooldownRemainingMs);
      } else {
        sub = ChannelShortName(slot->channel);
        if (slot->variantCount() > 1)
          sub += L" · " + std::to_wstring(slot->variantCount()) + L" lines";
      }
      D2D1_RECT_F subRect = D2D1::RectF(
          rrect.rect.left + 4 * scale, rrect.rect.top + 28 * scale,
          rrect.rect.right - 4 * scale, rrect.rect.bottom - 4 * scale);
      rt_->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()),
                     formatHint_.get(), subRect,
                     onCooldown ? brushWarning.get()
                                : (isSelected ? brushAccent.get() : brushTextDim.get()));

      // A thin progress bar along the card's bottom edge: cheap, readable, and it does
      // not add another shape to the wheel's silhouette.
      if (onCooldown && status.cooldownProgress > 0.0f) {
        const float barW = (rrect.rect.right - rrect.rect.left - 8 * scale) * status.cooldownProgress;
        D2D1_RECT_F bar = D2D1::RectF(rrect.rect.left + 4 * scale, rrect.rect.bottom - 4 * scale,
                                      rrect.rect.left + 4 * scale + barW, rrect.rect.bottom - 2 * scale);
        rt_->FillRectangle(bar, brushWarning.get());
      }
    } else {
      // Empty sector: name the position so the wheel still reads as eight slots.
      const std::wstring empty = RadialSectorName(sector);
      D2D1_RECT_F emptyRect = D2D1::RectF(
          rrect.rect.left, rrect.rect.top + 14 * scale,
          rrect.rect.right, rrect.rect.bottom);
      rt_->DrawTextW(empty.c_str(), static_cast<UINT32>(empty.size()),
                     formatHint_.get(), emptyRect, brushTextDim.get());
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
  } else if (selectedSegment_ != kRadialNoSector && SlotAt(selectedSegment_)) {
    const auto& slot = *SlotAt(selectedSegment_);
    const SectorStatus status = StatusFor(selectedSegment_);

    std::wstring slotName = slot.name;
    if (slotName.size() > 22) slotName = slotName.substr(0, 21) + L"…";
    D2D1_RECT_F titleRect = D2D1::RectF(cx - 78 * scale, cy - 52 * scale, cx + 78 * scale, cy - 30 * scale);
    rt_->DrawTextW(slotName.c_str(), static_cast<UINT32>(slotName.size()),
                   formatSmall_.get(), titleRect,
                   status.state == SectorState::Cooldown ? brushWarning.get() : brushAccent.get());

    // The exact outgoing line, quoted, resolved once on sector entry and locked. This is
    // the whole promise of the overlay: what is on screen is what gets typed.
    std::wstring body = preview_.valid ? L"\u201C" + preview_.text + L"\u201D"
                                       : (preview_.unavailableReason.empty() ? slot.primaryMessage()
                                                                            : preview_.unavailableReason);
    if (body.size() > 76) body = body.substr(0, 75) + L"…";
    D2D1_RECT_F bodyRect = D2D1::RectF(cx - 80 * scale, cy - 28 * scale, cx + 80 * scale, cy + 22 * scale);
    ComPtr<IDWriteTextLayout> layout;
    if (dwriteFactory_ &&
        SUCCEEDED(dwriteFactory_->CreateTextLayout(
            body.c_str(), static_cast<UINT32>(body.size()), formatBody_.get(),
            bodyRect.right - bodyRect.left, bodyRect.bottom - bodyRect.top, layout.put())) &&
        layout) {
      // Wrapped, so a full sentence stays readable instead of being cut to 18 characters.
      layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
      rt_->DrawTextLayout(D2D1::Point2F(bodyRect.left, bodyRect.top), layout.get(),
                          status.state == SectorState::Available ? brushText.get()
                                                                 : brushTextDim.get());
    } else {
      rt_->DrawTextW(body.c_str(), static_cast<UINT32>(body.size()),
                     formatBody_.get(), bodyRect, brushText.get());
    }

    // The footer says exactly what a release will do, including why it will not send.
    std::wstring hint;
    auto* hintBrush = brushTextDim.get();
    switch (status.state) {
      case SectorState::Cooldown:
        hint = L"Cooling down · " + FormatCooldown(status.cooldownRemainingMs);
        hintBrush = brushWarning.get();
        break;
      case SectorState::Disabled:
        hint = slot.hasMessage() ? L"Disabled — will not send" : L"No message — will not send";
        hintBrush = brushWarning.get();
        break;
      default:
        if (!preview_.valid && !preview_.unavailableReason.empty()) {
          hint = L"Cannot send · check Stats API / rank source";
          hintBrush = brushWarning.get();
        } else {
          hint = preview_.variantCount > 1
                     ? L"Release to send · variant " + std::to_wstring(preview_.variantIndex + 1) +
                           L" of " + std::to_wstring(preview_.variantCount)
                     : std::wstring(L"Release to send");
        }
        break;
    }
    D2D1_RECT_F hintRect = D2D1::RectF(cx - 80 * scale, cy + 26 * scale, cx + 80 * scale, cy + 48 * scale);
    rt_->DrawTextW(hint.c_str(), static_cast<UINT32>(hint.size()),
                   formatHint_.get(), hintRect, hintBrush);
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
      // The hint names the buttons the user actually configured, not a hardcoded pair.
      const uint32_t nextMask = NextWheelButtons();
      const uint32_t prevMask = PrevWheelButtons();
      std::wstring flipHint;
      if (nextMask != 0 || prevMask != 0) {
        const int style = isPS ? 1 : 0;
        flipHint = L"[";
        flipHint += prevMask != 0 ? GamepadButtonDisplay(prevMask, style) : L"—";
        flipHint += L" / ";
        flipHint += nextMask != 0 ? GamepadButtonDisplay(nextMask, style) : L"—";
        flipHint += L"] to flip";
      } else {
        flipHint = L"No wheel navigation bound";
      }
      D2D1_RECT_F pRect = D2D1::RectF(cx - 75 * scale, cy - 14 * scale, cx + 75 * scale, cy + 8 * scale);
      rt_->DrawTextW(pageStr.c_str(), static_cast<UINT32>(pageStr.size()),
                     formatSmall_.get(), pRect, brushAccent.get());

      D2D1_RECT_F fRect = D2D1::RectF(cx - 78 * scale, cy + 12 * scale, cx + 78 * scale, cy + 32 * scale);
      rt_->DrawTextW(flipHint.c_str(), static_cast<UINT32>(flipHint.size()),
                     formatHint_.get(), fRect,
                     (nextMask == 0 && prevMask == 0) ? brushWarning.get() : brushTextDim.get());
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
