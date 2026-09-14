#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <cstdint>
#include <memory>
#include <string>

#include "ui/Renderer.h"
#include "ui/Theme.h"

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
  bool IsOpen() const { return visible_; }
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
  void EnsureResources();
  void DiscardResources();
  int  CalculateSector(float x, float y) const;

  App&                         app_;
  HWND                         hwnd_ = nullptr;
  HINSTANCE                    instance_ = nullptr;
  bool                         visible_ = false;
  bool                         previewMode_ = false;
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
  ComPtr<IDWriteTextFormat>    formatTitle_;
  ComPtr<IDWriteTextFormat>    formatBody_;
  ComPtr<IDWriteTextFormat>    formatSmall_;
  ComPtr<IDWriteTextFormat>    formatHint_;

  static constexpr int kWidth = 540;
  static constexpr int kHeight = 540;
};

}  // namespace chatter::ui
