#include "input/InputSender.h"
#include "core/StringUtil.h"
#include <algorithm>
#include <iterator>
namespace chatter {
#ifndef BINDLY_INPUT_TEST
namespace input_api {
  HKL Layout(HWND target) {
    return GetKeyboardLayout(target ? GetWindowThreadProcessId(target, nullptr) : 0);
  }
  bool Foreground(HWND target) { return IsWindow(target) && GetForegroundWindow() == target; }
  bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
  bool CapsLock() { return (GetKeyState(VK_CAPITAL) & 1) != 0; }
  // The character a key produces while Caps Lock is on, or 0 for none or a dead key.
  wchar_t WithCapsLock(UINT vk, bool shift, HKL layout) {
    BYTE keys[256]{};
    keys[VK_CAPITAL] = 1;
    if (shift) keys[VK_SHIFT] = 0x80;
    wchar_t text[4]{};
    constexpr UINT keepKeyboardState = 4;
    return ToUnicodeEx(vk, MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, layout), keys, text,
                       static_cast<int>(std::size(text)), keepKeyboardState, layout) == 1 ? text[0] : 0;
  }
  UINT Scan(UINT vk, HKL layout) { return MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, layout); }
  SHORT Map(wchar_t ch, HKL layout) { return VkKeyScanExW(ch, layout); }
  uint64_t Now() { return GetTickCount64(); }
  void Pause(DWORD ms) { Sleep(ms); }
  UINT Send(UINT count, INPUT* events) { return SendInput(count, events, sizeof(INPUT)); }
}
#endif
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
  layout_ = input_api::Layout(target);
  modifierWaitMs_ = 0;
  usedUnicode_ = false;
  if (!heldCount_) ClearError();
}
bool InputSender::Safe() const {
  return target_ && input_api::Foreground(target_) &&
      (!cancel_ || !cancel_->load(std::memory_order_acquire));
}
bool InputSender::PhysicalModifiersDown() {
  for (int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
    if (input_api::Down(key)) return true;
  return false;
}
static INPUT Key(uint32_t vk, bool up, HKL layout) {
  INPUT i{}; i.type = INPUT_KEYBOARD;
  i.ki.wVk = static_cast<WORD>(vk);
  UINT scan = input_api::Scan(vk, layout);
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

bool InputSender::Dispatch(INPUT* events, UINT count, int tapKey) {
  if (heldCount_) {
    lastError_ = L"Input aborted: outstanding synthetic key-up cleanup";
    return false;
  }
  // A modifier can appear after the opener, even mid-message. Wait for
  // release instead of synthesizing any key-up for a user's held modifier.
  constexpr unsigned graceMs = 300;
  uint64_t start = 0;
  unsigned elapsed = 0;
  for (;;) {
    // A balanced tap would also release the player's key if already held.
    const bool modifier = PhysicalModifiersDown();
    const bool blocked = modifier || (tapKey && input_api::Down(tapKey));
    if (!Safe()) {
      outcome_ = Outcome::Unsafe;
      lastError_ = L"Input aborted: target lost focus or send cancelled";
      return false;
    }
    if (!blocked) break;
    if (elapsed >= graceMs) {
      if (modifier) outcome_ = Outcome::ModifierBlocked;
      lastError_ = modifier ? L"Input aborted: keyboard modifier still held"
                            : L"Input aborted: requested keyboard key still held";
      return false;
    }
    if (!elapsed) start = input_api::Now();
    input_api::Pause(std::min(4u, graceMs - elapsed));
    const unsigned waited = static_cast<unsigned>(input_api::Now() - start);
    if (modifier) modifierWaitMs_ += waited - elapsed;
    elapsed = waited;
  }
  SetLastError(ERROR_SUCCESS);
  const UINT sent = input_api::Send(count, events);
  if (sent == count) return true;  // All batches are balanced.
  const DWORD error = GetLastError();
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
  ++errorCount_;
  lastError_ = Fmt(L"SendInput accepted %u/%u events (Windows error %lu). Check elevation/UIPI.",
                   sent, count, error);
  if (!sent) outcome_ = Outcome::Rejected;
  ReleaseHeldModifiers();
  return false;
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
  SetLastError(ERROR_SUCCESS);
  const UINT sent = input_api::Send(count, release);
  const DWORD error = GetLastError();
  heldCount_ -= sent;
  if (heldCount_) {
    ++errorCount_;
    if (outcome_ != Outcome::CleanupFailed) {
      outcome_ = Outcome::CleanupFailed;
      lastError_ += Fmt(L" Cleanup accepted %u/%u key-ups (Windows error %lu).", sent, count, error);
    }
  }
}
bool InputSender::TapKey(uint32_t vk, uint32_t mods) {
  outcome_ = Outcome::Other;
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
  return Dispatch(events, n, static_cast<int>(vk));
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
  SHORT mapped = input_api::Map(ch, input_api::Layout(nullptr));
  return mapped != -1 && (HIBYTE(mapped) & ~1) == 0;
}
size_t InputSender::TypeCodePoint(std::wstring_view text, size_t index) {
  outcome_ = Outcome::Other;
  usedUnicode_ = false;
  if (index >= text.size()) return 0;
  wchar_t ch = text[index];
  size_t count = CharLengthAt(text, index);
  if (ch < 0x20 || ch == 0x7F || IsLowSurrogate(ch) ||
      (IsHighSurrogate(ch) && count != 2)) {
    lastError_ = L"Message contains invalid Unicode or control characters"; return 0;
  }
  // Never manufacture AltGr/Ctrl/Alt shortcuts for text. Unicode handles these
  // characters and all supplementary code points without keyboard-layout assumptions.
  if (count == 1 && mode_ != TypingMode::Unicode) {
    SHORT mapped = input_api::Map(ch, layout_);
    if (mapped != -1 && (HIBYTE(mapped) & ~1) == 0) {
      const UINT vk = LOBYTE(mapped);
      bool shift = HIBYTE(mapped) & 1;
      bool typable = true;
      // Rocket League ignores Unicode input, so keep using keys while Caps Lock is on.
      // It swaps Shift for letters only, and which keys count as letters depends on the layout.
      if (input_api::CapsLock() && input_api::WithCapsLock(vk, shift, layout_) != ch) {
        shift = !shift;
        typable = input_api::WithCapsLock(vk, shift, layout_) == ch;
      }
      if (typable) return TapKey(vk, shift ? Mod::Shift : Mod::None) ? count : 0;
    }
  }
  usedUnicode_ = true;
  return Unicode(text.data() + index, static_cast<UINT>(count)) ? count : 0;
}
}
