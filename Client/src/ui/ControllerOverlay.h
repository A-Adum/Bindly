// Chatter - UI-thread controller display and non-activating position preview.
#pragma once

#include <windows.h>

#include <memory>

namespace chatter {
class App;
}

namespace chatter::ui {

class ControllerOverlay {
 public:
  explicit ControllerOverlay(App& app);
  ~ControllerOverlay();

  void Sync();
  bool BeginPlacement(HWND owner);
  bool placing() const { return placing_; }
  void EndPlacement(bool save);
  void Destroy();

 private:
  struct Surface;
  enum class Hit { None, Move, Cancel, Done };

  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  bool Create();
  bool SetInterval(UINT ms);
  bool Refresh();
  void DragTo(POINT screen);
  void ReleasePointer();

  App& app_;
  HWND hwnd_ = nullptr;
  UINT interval_ = 0;
  std::unique_ptr<Surface> surface_;

  bool placing_ = false;
  HWND owner_ = nullptr;
  int draftX_ = 0, draftY_ = 0;
  RECT travel_{};  // Screen-space limits of the artwork's top-left corner.
  POINT grab_{};
  Hit pressed_ = Hit::None;
};

}  // namespace chatter::ui
