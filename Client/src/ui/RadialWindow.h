#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "chat/QuickChatManager.h"
#include "input/RadialSelection.h"
#include "ui/RadialPresentation.h"
#include "ui/Renderer.h"
#include "ui/WheelArt.h"

namespace chatter {
class App;
}

namespace chatter::ui {

class RadialWindow {
 public:
  explicit RadialWindow(App& app);
  ~RadialWindow();

  bool Create(HINSTANCE instance);
  void Destroy();

  void Show(HWND gameWindow, bool previewMode = false);
  void Hide();
  // Read by the mechanics worker thread in Flipkit builds, hence atomic.
  bool IsOpen() const { return visible_.load(std::memory_order_relaxed); }
  bool isPreview() const { return previewMode_; }

  void NextPage();
  void PrevPage();
  void UpdateInput();
  void CloseAndTrigger();

  HWND hwnd() const { return hwnd_; }
 private:
  static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
  LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);

  void Paint();
  void ApplyAppearance(const RadialAppearance& style);
  void PositionWindow();
  void MovePreview(bool release);
  void ReleasePointer();
  void SelectPointer(float x, float y);
  void EnsureResources();
  void DiscardResources();
  // How the wheel leaves the screen. By then the interaction is over: IsOpen() is false,
  // the message is already queued and the window lets clicks through.
  enum class Exit { None, Cancel, Sent, Blocked };
  void BeginExit(Exit exit, std::wstring reason = {});
  void FinishExit();
  void SetOpacity(float opacity);
  void SetClickThrough(bool on);
  // Pointer position -> sector, used only for mouse interaction with the overlay.
  int  SectorFromPointer(float x, float y) const;
  // Applies the settings/profile-resolved tuning to the selector. Cheap; called on Show.
  void ApplySelectionTuning();
  // Publishes a sector change: releases the previous sector's variant lock, resolves and
  // locks the new one, and requests haptic feedback.
  void OnSectorChanged(int previous, int current);
  // Resolved wheel navigation for the current profile.
  uint32_t NextWheelButtons() const;
  uint32_t PrevWheelButtons() const;
  uint32_t ConfirmButtons() const;
  const QuickChatWheel* CurrentWheel() const;
  const QuickChatSlot*  SlotAt(int sector) const;
  SectorStatus StatusFor(int sector) const;

  App&                         app_;
  HWND                         hwnd_ = nullptr;
  HINSTANCE                    instance_ = nullptr;
  std::atomic<bool>            visible_{false};
  bool                         previewMode_ = false;
  bool                         practice_ = false;
  HWND                         previewOwner_ = nullptr;
  uint64_t                     previewUntil_ = 0;
  uint64_t                     previewRevision_ = 0;
  std::wstring                 previewProfile_;
  RECT                         target_{}, work_{};
  POINT                        anchor_{}, grab_{}, dragStart_{}, dragPosition_{};
  bool                         held_ = false;
  bool                         dragged_ = false;
  bool                         liveClick_ = false;
  int                          pointerSector_ = kRadialNoSector;
  RadialAppearance             appearance_{};
  struct {
    WheelPaint paint;
    D2D1_COLOR_F text{}, muted{}, selected{}, hub{}, hint{}, accent{}, warning{}, success{};
    std::array<D2D1_COLOR_F, 3> channels{};
  } colors_;
  int                          selectedSegment_ = -1; // -1 = centered / none, 0..7
  int                          currentPage_ = 0;
  int                          totalPages_ = 1;
  uint32_t                     prevButtons_ = 0;
  // Opened from a posted message, so the first frames can land before the activation
  // chord or its owning device is observable. See ui/RadialInput.h for the rules.
  bool                         sawChordHeld_ = false;
  uint64_t                     openedAtMs_ = 0;
  float                        currentScale_ = 1.0f;
  int                          winWidth_ = 540;
  int                          winHeight_ = 540;
  ComPtr<ID2D1Factory>         d2dFactory_;
  ComPtr<IDWriteFactory>       dwriteFactory_;
  ComPtr<ID2D1HwndRenderTarget> rt_;
  WheelArt                     art_;
  ComPtr<IDWriteTextFormat>    formatTitle_;
  ComPtr<IDWriteTextFormat>    formatBody_;
  ComPtr<IDWriteTextFormat>    formatSmall_;
  ComPtr<IDWriteTextFormat>    formatHint_;
  // Selection lives in a dedicated hysteresis-aware component: the overlay only feeds it
  // stick samples and renders the result.
  RadialSelector               selector_;
  // The exact line a release would send, resolved once per sector entry and locked by
  // QuickChatManager so the preview can never differ from what gets typed.
  MessagePreview               preview_{};
  uint32_t                     previewSlotId_ = 0;
  // Cooldown readout, refreshed on the input tick rather than per draw call.
  CooldownInfo                 globalCooldown_{};
  bool                         showCooldowns_ = true;
  bool                         rumbleEnabled_ = false;
  // ---- motion (presentation only; times are NowMs()) ----
  bool                         motion_ = true;
  bool                         moving_ = false;       // the motion timer is running
  Exit                         exit_ = Exit::None;
  std::wstring                 exitReason_;
  double                       openedAt_ = 0;
  double                       exitAt_ = 0;
  double                       hubAt_ = 0;            // hub text last changed
  double                       pageAt_ = 0;           // wheel last flipped
  double                       paintedAt_ = 0;
  float                        pageDirection_ = 1.0f;
  float                        opacity_ = 0.0f;       // animation factor before user opacity
  float                        opacityFrom_ = 0.0f;   // where the current phase started
  float                        zoom_ = 1.0f;
  float                        zoomFrom_ = 1.0f;
  std::array<float, kRadialSectorCount> glow_{};
  // Frozen on close, so a send does not flip its own sector to "cooldown" on the way out.
  std::array<SectorStatus, kRadialSectorCount> status_{};
  std::array<uint32_t, kRadialSectorCount> favorites_{};  // fixed while the wheel is open
};

}  // namespace chatter::ui
