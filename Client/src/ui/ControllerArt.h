#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <memory>

#include "config/ControllerSkin.h"
#include "input/GamepadDefs.h"

namespace chatter::ui {

struct ControllerTexture;

enum class SkinPart { Shell, Fade, Trim, Buttons, Sticks, Shoulders, Center, Lights, Live, Selected, Count };

// Where an animated effect is in its cycle. While `moving` is false it holds a still frame.
struct SkinMotion {
  SkinEffect effect = SkinEffect::None;
  double seconds = 0;
  bool moving = false;

  // Honors the Windows animation setting.
  static SkinMotion Now(SkinEffect effect, int speed);
};

// Each window keeps its own target-bound artwork. HitTest takes coordinates in
// the same space as bounds, before the render target's current transform.
class ControllerArt {
 public:
  ControllerArt();
  ~ControllerArt();
  ControllerArt(ControllerArt&&) noexcept;
  ControllerArt& operator=(ControllerArt&&) noexcept;

  bool Draw(ID2D1RenderTarget* rt, IDWriteFactory* dw, D2D1_RECT_F bounds, int style,
            const ControllerColors& colors, const ControllerTexture& texture, const ControllerDiagnostics& input,
            uint32_t selected = 0, uint32_t hovered = 0, const SkinMotion& motion = {});
  // True until the rings from recent presses have been painted away.
  bool Rippling(double seconds) const;
  static uint32_t HitTest(D2D1_RECT_F bounds, int style, float x, float y);
  // Call after Draw. Uses the same paths, crop and control layout as the live artwork.
  SkinPart HighlightPart(D2D1_RECT_F bounds, int style, float x, float y, D2D1_COLOR_F accent);

 private:
  struct Resources;
  std::unique_ptr<Resources> resources_;
};

}  // namespace chatter::ui
