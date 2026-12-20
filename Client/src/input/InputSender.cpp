#include "input/InputSender.h"
#include "core/StringUtil.h"
#include <algorithm>
namespace chatter {
namespace {
constexpr ULONG_PTR kInputTag = 0x43485452;
bool SameKey(const INPUT& a, const INPUT& b) {
  return a.ki.wVk == b.ki.wVk && a.ki.wScan == b.ki.wScan &&
      (a.ki.dwFlags & ~KEYEVENTF_KEYUP) == (b.ki.dwFlags & ~KEYEVENTF_KEYUP);
}
}
InputSender::~InputSender() { ReleaseHeldModifiers(); }
void InputSender::SetTarget(HWND target, const std::atomic<bool>* cancel) {
  ReleaseHeldModifiers();
  target_ = target;
  cancel_ = cancel;
  layout_ = GetKeyboardLayout(GetWindowThreadProcessId(target, nullptr));
}
bool InputSender::Safe() const {
  return target_ && IsWindow(target_) && GetForegroundWindow() == target_ &&
      (!cancel_ || !cancel_->load(std::memory_order_acquire));
}
bool InputSender::PhysicalModifiersDown() {
  for (int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
    if (GetAsyncKeyState(key) & 0x8000) return true;
  return false;
}
static INPUT Key(uint32_t vk, bool up, HKL layout) {
  INPUT i{}; i.type = INPUT_KEYBOARD;
  i.ki.wVk = static_cast<WORD>(vk);
  UINT scan = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, layout);
  i.ki.wScan = static_cast<WORD>(scan & 0xFF);
  i.ki.dwFlags = KEYEVENTF_SCANCODE | (up ? KEYEVENTF_KEYUP : 0);
  // Some layouts return bare keypad scan codes for the navigation cluster even
  // with MAPVK_VK_TO_VSC_EX. The dedicated keys always carry the E0 prefix.
  const bool navigation = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE;
  if (navigation || (scan & 0xFF00) == 0xE000) i.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
  if (!i.ki.wScan) { i.ki.dwFlags &= ~KEYEVENTF_SCANCODE; }
  i.ki.dwExtraInfo = kInputTag;
  return i;
}
INPUT MappingInput(uint32_t vk, bool down, HKL layout) {
  INPUT event{};
  event.type = INPUT_MOUSE;
  event.mi.dwExtraInfo = kInputTag;
  switch (vk) {
    case VK_LBUTTON: event.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP; break;
    case VK_RBUTTON: event.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP; break;
    case VK_MBUTTON: event.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP; break;
    case VK_XBUTTON1:
    case VK_XBUTTON2:
      event.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
      event.mi.mouseData = vk == VK_XBUTTON1 ? XBUTTON1 : XBUTTON2;
      break;
    default: return Key(vk, !down, layout);
  }
  return event;
}

bool InputSender::Dispatch(INPUT* events, UINT count) {
  if (!Safe()) {
    lastError_ = Fmt(L"Input aborted: Safe() failed (target=%p, isWin=%d, fg=%p, cancel=%d)",
                     target_, target_ && IsWindow(target_), GetForegroundWindow(),
                     cancel_ ? cancel_->load(std::memory_order_acquire) : 0);
    return false;
  }
  if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) || (GetAsyncKeyState(VK_MENU) & 0x8000)) {
    uint64_t waitUntil = GetTickCount64() + 60;
    while ((GetAsyncKeyState(VK_CONTROL) & 0x8000) || (GetAsyncKeyState(VK_MENU) & 0x8000)) {
      Sleep(4);
      if (GetTickCount64() >= waitUntil) {
        lastError_ = L"Input aborted: Ctrl or Alt is physically held";
        return false;
      }
    }
  }
  SetLastError(ERROR_SUCCESS);
  UINT sent = SendInput(count, events, sizeof(INPUT));
  DWORD error = GetLastError();
  // Account for partially accepted batches; only release keys we actually pressed.
  for (UINT n = 0; n < sent; ++n) {
    if (!(events[n].ki.dwFlags & KEYEVENTF_KEYUP)) {
      if (heldCount_ < held_.size()) held_[heldCount_++] = events[n];
    } else {
      for (UINT j = 0; j < heldCount_; ++j) if (SameKey(held_[j], events[n])) {
        held_[j] = held_[--heldCount_]; break;
      }
    }
  }
  if (sent != count) {
    ++errorCount_;
    lastError_ = Fmt(L"SendInput accepted %u/%u events (Windows error %lu). Check elevation/UIPI.",
                     sent, count, error);
    ReleaseHeldModifiers();
    return false;
  }
  return true;
}
void InputSender::ReleaseHeldModifiers() {
  // Key-ups are the sole permitted cleanup after focus loss. No printable key-down,
  // Escape, Enter, or restoration of a user's physically held modifiers is sent.
  if (!heldCount_) return;
  INPUT release[16]{};
  UINT count = heldCount_;
  for (UINT j = 0; j < count; ++j) {
    release[j] = held_[count - j - 1]; release[j].ki.dwFlags |= KEYEVENTF_KEYUP;
  }
  UINT sent = SendInput(count, release, sizeof(INPUT));
  heldCount_ -= sent;
  if (heldCount_) { ++errorCount_; lastError_ = L"Windows refused input cleanup key-up events"; }
}
bool InputSender::TapKey(uint32_t vk, uint32_t mods) {
  if (!vk || vk > 255 || vk == VK_LBUTTON || vk == VK_RBUTTON ||
      vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2) {
    lastError_ = L"Chat opener must be a keyboard key"; return false;
  }
  INPUT events[10]{}; UINT n = 0;
  const uint32_t bits[] = {Mod::Ctrl, Mod::Alt, Mod::Shift, Mod::Win};
  const uint32_t keys[] = {VK_LCONTROL, VK_LMENU, VK_LSHIFT, VK_LWIN};
  for (int j = 0; j < 4; ++j) if (mods & bits[j]) events[n++] = Key(keys[j], false, layout_);
  events[n++] = Key(vk, false, layout_); events[n++] = Key(vk, true, layout_);
  for (int j = 3; j >= 0; --j) if (mods & bits[j]) events[n++] = Key(keys[j], true, layout_);
  return Dispatch(events, n);
}
bool InputSender::Unicode(const wchar_t* units, UINT count) {
  INPUT events[4]{};
  for (UINT j = 0; j < count; ++j) {
    events[2*j].type = events[2*j+1].type = INPUT_KEYBOARD;
    events[2*j].ki.wScan = events[2*j+1].ki.wScan = units[j];
    events[2*j].ki.dwFlags = KEYEVENTF_UNICODE;
    events[2*j+1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    events[2*j].ki.dwExtraInfo = events[2*j+1].ki.dwExtraInfo = kInputTag;
  }
  return Dispatch(events, count * 2);
}
bool InputSender::LayoutCanType(wchar_t ch) {
  SHORT mapped = VkKeyScanExW(ch, GetKeyboardLayout(0));
  return mapped != -1 && (HIBYTE(mapped) & ~1) == 0;
}
size_t InputSender::TypeCodePoint(std::wstring_view text, size_t index) {
  if (index >= text.size()) return 0;
  wchar_t ch = text[index];
  size_t count = CharLengthAt(text, index);
  if (ch < 0x20 || ch == 0x7F || IsLowSurrogate(ch) ||
      (IsHighSurrogate(ch) && count != 2)) {
    lastError_ = L"Message contains invalid Unicode or control characters"; return 0;
  }
  // Never manufacture AltGr/Ctrl/Alt shortcuts for text. Unicode handles these
  // characters and all supplementary code points without keyboard-layout assumptions.
  if (count == 1 && mode_ != TypingMode::Unicode && !(GetKeyState(VK_CAPITAL) & 1)) {
    SHORT mapped = VkKeyScanExW(ch, layout_);
    if (mapped != -1 && (HIBYTE(mapped) & ~1) == 0) {
      uint32_t mods = (HIBYTE(mapped) & 1) ? Mod::Shift : Mod::None;
      if (TapKey(LOBYTE(mapped), mods)) return count;
    }
  }
  return Unicode(text.data() + index, static_cast<UINT>(count)) ? count : 0;
}
}
