#pragma once

#include <algorithm>
#include <cmath>

#include "input/RadialSelection.h"
#include "ui/Ui.h"
#include "ui/WheelEditor.h"

namespace chatter::ui {

// The result is a sector index, never a send request. The owner supplies one
// controller snapshot and resets this state on focus loss or a wheel change.
struct WheelPractice {
  enum class Hold { None, Controller, Keyboard, Pointer };
  Hold hold = Hold::None;
  GamepadDeviceId owner = kNoDevice;
  bool ready = false;
  bool released = false;
  RadialSelector selector;

  int selection() const { return selector.sector(); }
  bool holding() const { return hold != Hold::None; }

  void Update(const Context& ui, const Rect& box, const Rect& view, const ControllerDiagnostics& pad,
              const Hotkey& key, const RadialTuning& tuning, uint32_t modifiers) {
    const auto& in = ui.input();
    const bool pointerInside = in.mouseInside && view.contains(in.mouseX, in.mouseY);
    const float radius = 0.48f * std::min(box.w, box.h);
    const WheelGeometry wheel{box.cx(), box.cy(), radius * 0.4f, radius};
    const bool pressed = key.isGamepad()
        ? pad.present && IsPadSubset(key.gamepadButtons, pad.buttons)
        : modifiers == key.mods && (GetAsyncKeyState(static_cast<int>(key.vk)) & 0x8000);
    if (!ui.interactive() || in.rightPressed ||
        (hold == Hold::Controller && (!pad.present || pad.instanceId != owner))) {
      *this = {};
      return;
    }
    // A key carried into practice or held across Alt+Tab must come up first.
    if (!ready) {
      ready = !pressed && !in.leftDown;
      return;
    }
    if (!holding()) {
      if (pressed) {
        hold = key.isGamepad() ? Hold::Controller : Hold::Keyboard;
        owner = pad.instanceId;
      } else if (in.leftPressed && pointerInside &&
                 std::hypot(in.mouseX - wheel.cx, in.mouseY - wheel.cy) <= radius) {
        hold = Hold::Pointer;
      } else {
        return;
      }
      selector.Reset();
      selector.Configure(MakeSelectionConfig(tuning));
      released = false;
    }
    if (hold == Hold::Controller) {
      if (pressed) {
        const bool left = tuning.stick == RadialStick::Left;
        const auto sample = selector.Update(left ? pad.leftX : pad.rightX,
                                            left ? pad.leftY : pad.rightY);
        if (!sample.armed) {
          const uint32_t buttons = pad.buttons & ~key.gamepadButtons;
          const float x = float(bool(buttons & Pad::DPadRight)) - float(bool(buttons & Pad::DPadLeft));
          const float y = float(bool(buttons & Pad::DPadDown)) - float(bool(buttons & Pad::DPadUp));
          if (x || y) selector.Set(RadialSectorForAngle(RadialAngleDeg(x, y)));
        }
        return;
      }
      // Match the game: release commits the last highlighted sector, even if
      // the stick has already sprung back to the middle in this sample.
    } else {
      selector.Set(pointerInside ? SectorAtPoint(wheel, in.mouseX, in.mouseY) : kWheelNoSector);
      if (hold == Hold::Pointer ? in.leftDown : pressed && !in.leftReleased) return;
    }
    hold = Hold::None;
    released = true;
    ready = !pressed;
  }
};

}  // namespace chatter::ui
