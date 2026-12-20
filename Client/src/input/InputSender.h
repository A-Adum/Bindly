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
  void ClearError() { lastError_.clear(); }
  uint32_t errorCount() const { return errorCount_; }
  static bool LayoutCanType(wchar_t ch);
  static bool PhysicalModifiersDown();
 private:
  bool Safe() const;
  bool Dispatch(INPUT* events, UINT count);
  bool Unicode(const wchar_t* units, UINT count);

  HWND target_ = nullptr;
  HKL layout_ = nullptr;
  const std::atomic<bool>* cancel_ = nullptr;
  TypingMode mode_ = TypingMode::Auto;
  std::array<INPUT, 16> held_{};
  UINT heldCount_ = 0;
  std::wstring lastError_;
  uint32_t errorCount_ = 0;
};
}
