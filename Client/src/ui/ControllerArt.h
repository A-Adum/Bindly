#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <memory>

#include "input/GamepadDefs.h"

namespace chatter::ui {

struct ControllerTexture;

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
            uint32_t selected = 0, uint32_t hovered = 0);
  static uint32_t HitTest(D2D1_RECT_F bounds, int style, float x, float y);

 private:
  struct Resources;
  std::unique_ptr<Resources> resources_;
};

}  // namespace chatter::ui
