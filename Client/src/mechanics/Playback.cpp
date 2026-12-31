#include "mechanics/Playback.h"

#include <windows.h>
#include <mmsystem.h>

#include <chrono>

namespace chatter::mechanics {
namespace {

class WinInput {
 public:
  WinInput() {
    // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION is missing from some older SDK headers.
    timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002u, TIMER_MODIFY_STATE | SYNCHRONIZE);
    if (!timer_) Fallback();
  }
  WinInput(const WinInput&) = delete;
  WinInput& operator=(const WinInput&) = delete;
  ~WinInput() {
    if (timer_) CloseHandle(timer_);
    if (fineSleep_) timeEndPeriod(1);
  }

  bool prepare(int k) {
    INPUT& d = press_[k];
    INPUT& u = lift_[k];
    if (k == VK_LBUTTON || k == VK_RBUTTON || k == VK_MBUTTON || k == VK_XBUTTON1 || k == VK_XBUTTON2) {
      d.type = u.type = INPUT_MOUSE;
      if (k == VK_LBUTTON) {
        d.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        u.mi.dwFlags = MOUSEEVENTF_LEFTUP;
      } else if (k == VK_RBUTTON) {
        d.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
        u.mi.dwFlags = MOUSEEVENTF_RIGHTUP;
      } else if (k == VK_MBUTTON) {
        d.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN;
        u.mi.dwFlags = MOUSEEVENTF_MIDDLEUP;
      } else {
        d.mi.dwFlags = MOUSEEVENTF_XDOWN;
        u.mi.dwFlags = MOUSEEVENTF_XUP;
        d.mi.mouseData = u.mi.mouseData = k == VK_XBUTTON1 ? XBUTTON1 : XBUTTON2;
      }
      return true;
    }
    const UINT scan = MapVirtualKeyExW(static_cast<UINT>(k), MAPVK_VK_TO_VSC_EX, layout_);
    if (!(scan & 0xff) || ((scan >> 8) && (scan >> 8) != 0xe0)) return false;
    d.type = INPUT_KEYBOARD;
    d.ki.wScan = static_cast<WORD>(scan & 0xff);
    d.ki.dwFlags = KEYEVENTF_SCANCODE;
    if ((scan >> 8) == 0xe0) d.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    u = d;
    u.ki.dwFlags |= KEYEVENTF_KEYUP;
    return true;
  }

  bool down(int k) const { return (GetAsyncKeyState(k) & 0x8000) != 0; }

  unsigned send(const playback::Change* changes, unsigned n) noexcept {
    INPUT events[playback::kMaxChanges];
    for (unsigned i = 0; i < n; ++i) events[i] = (changes[i].down ? press_ : lift_)[changes[i].vk];
    return SendInput(n, events, sizeof(INPUT));
  }

  playback::Micros now() const {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
  }

  void wait(playback::Micros us) noexcept {
    if (timer_) {
      LARGE_INTEGER due;
      due.QuadPart = -10 * us;  // Negative relative interval in 100 ns units.
      if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE) &&
          WaitForSingleObject(timer_, 15) == WAIT_OBJECT_0)
        return;
      Fallback();
    }
    Sleep(1);
  }

 private:
  void Fallback() noexcept {
    if (timer_) {
      CloseHandle(timer_);
      timer_ = nullptr;
    }
    if (!fineSleep_) fineSleep_ = timeBeginPeriod(1) == TIMERR_NOERROR;
  }

  // Both events are built up front so a keyboard layout change cannot change the release code.
  std::array<INPUT, 256> press_{}, lift_{};
  HKL layout_ = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
  HANDLE timer_ = nullptr;
  bool fineSleep_ = false;
};

}  // namespace

PlaybackResult PlaySequence(const std::vector<InputStep>& steps, const std::function<bool()>& allowed) {
  WinInput device;
  return playback::Run(device, steps, allowed);
}

}  // namespace chatter::mechanics
