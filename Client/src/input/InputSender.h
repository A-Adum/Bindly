// SendInput only. Each batch contains balanced down/up events and targets one
// validated foreground window. Windows does not offer atomic focus + SendInput.
#pragma once
#include <windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include "config/Model.h"
namespace chatter {
#ifdef BINDLY_INPUT_TEST
// Link-time substitutes: the offline test cannot dispatch to the desktop.
namespace input_api {
  HKL Layout(HWND target);
  bool Foreground(HWND target);
  bool Down(int vk);
  bool CapsLock();
  wchar_t WithCapsLock(UINT vk, bool shift, HKL layout);
  UINT Scan(UINT vk, HKL layout);
  SHORT Map(wchar_t ch, HKL layout);
  uint64_t Now();
  void Pause(DWORD ms);
  UINT Send(UINT count, INPUT* events);
}
#endif
// Build one mapping edge without sending it. Mouse buttons use mouse events,
// never virtual-key keyboard packets.
INPUT MappingInput(uint32_t vk, bool down, HKL layout);

class InputSender {
 public:
  ~InputSender();
  void SetTypingMode(TypingMode mode) { mode_ = mode; }
  TypingMode typingMode() const { return mode_; }
  void SetTarget(HWND target, const std::atomic<bool>* cancel);
  bool TapKey(uint32_t vk, uint32_t mods = Mod::None);
  size_t TypeCodePoint(std::wstring_view text, size_t index);
  void ReleaseHeldModifiers();
  const std::wstring& lastError() const { return lastError_; }
  void ClearError() { lastError_.clear(); outcome_ = Outcome::Other; }
  bool CanRetry() const { return outcome_ == Outcome::Rejected && Safe(); }
  bool ModifierBlocked() const { return outcome_ == Outcome::ModifierBlocked; }
  bool SafetyAborted() const { return outcome_ == Outcome::Unsafe; }
  unsigned ModifierWaitMs() const { return modifierWaitMs_; }
  bool UsedUnicode() const { return usedUnicode_; }
  uint32_t errorCount() const { return errorCount_; }
  static bool LayoutCanType(wchar_t ch);
  static bool PhysicalModifiersDown();
 private:
  bool Safe() const;
  bool Dispatch(INPUT* events, UINT count, int tapKey = 0);
  bool Unicode(const wchar_t* units, UINT count);

  HWND target_ = nullptr;
  HKL layout_ = nullptr;
  const std::atomic<bool>* cancel_ = nullptr;
  TypingMode mode_ = TypingMode::Auto;
  std::array<INPUT, 16> held_{};
  UINT heldCount_ = 0;
  enum class Outcome { Other, Rejected, ModifierBlocked, Unsafe, CleanupFailed };
  Outcome outcome_ = Outcome::Other;
  unsigned modifierWaitMs_ = 0;
  bool usedUnicode_ = false;
  std::wstring lastError_;
  uint32_t errorCount_ = 0;
};
}
