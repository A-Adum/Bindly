#ifndef BINDLY_INPUT_TEST
#error This test requires the offline InputSender backend.
#endif
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include <tuple>
#include <vector>
#include "input/InputSender.h"

namespace {
struct Result { UINT accepted; DWORD error; };
struct Desktop {
  uint64_t now = 0;
  int held = 0;
  uint64_t releaseAt = 0;
  bool focused = true;
  bool capsLock = false;
  bool loseFocusOnSend = false;
  uint64_t loseFocusAt = 0;
  uint64_t cancelAt = 0;
  std::vector<Result> results;
  std::vector<std::vector<INPUT>> batches;
} desktop;
std::atomic<bool> cancelled{false};
const auto target = reinterpret_cast<HWND>(&desktop);

void Reset(chatter::InputSender& sender) {
  desktop = {};
  cancelled = false;
  sender.SetTarget(target, &cancelled);
}
}

namespace chatter::input_api {
HKL Layout(HWND) { return nullptr; }
bool Foreground(HWND window) { return window == target && desktop.focused; }
bool Down(int vk) { return vk == desktop.held && desktop.now < desktop.releaseAt; }
bool CapsLock() { return desktop.capsLock; }
wchar_t WithCapsLock(UINT vk, bool shift, HKL) {
  if (vk == 'A') return shift ? L'a' : L'A';
  if (vk == '1') return shift ? L'!' : L'1';
  return 0;
}
UINT Scan(UINT vk, HKL) { return vk; }
SHORT Map(wchar_t ch, HKL) {
  if (ch == L'a') return 'A';
  if (ch == L'A') return 0x100 | 'A';
  if (ch == L'1') return '1';
  if (ch == L'!') return 0x100 | '1';
  if (ch == L'^') return 0x100 | '6';  // a dead key
  if (ch == L'@') return 0x600 | 'Q';  // AltGr layout
  return -1;
}
uint64_t Now() { return desktop.now; }
void Pause(DWORD ms) {
  assert(ms > 0);
  desktop.now += ms;
  assert(desktop.now <= 1000);
  if (desktop.loseFocusAt && desktop.now >= desktop.loseFocusAt) desktop.focused = false;
  if (desktop.cancelAt && desktop.now >= desktop.cancelAt) cancelled = true;
}
UINT Send(UINT count, INPUT* events) {
  const size_t index = desktop.batches.size();
  desktop.batches.emplace_back(events, events + count);
  if (desktop.loseFocusOnSend) desktop.focused = false;
  if (index >= desktop.results.size()) return count;
  const auto result = desktop.results[index];
  assert(result.accepted <= count);
  SetLastError(result.error);
  return result.accepted;
}
}

namespace {
using chatter::InputSender;
void TestModifierGrace() {
  InputSender sender;
  for (int modifier : {VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN}) {
    Reset(sender);
    assert(sender.ModifierWaitMs() == 0);
    assert(sender.TapKey('T'));
    desktop.held = modifier;
    desktop.releaseAt = 120;
    assert(sender.TypeCodePoint(L"a", 0) == 1);
    assert(desktop.now >= 120 && desktop.now < 150);
    assert(desktop.batches.size() == 2 && desktop.batches.back().size() == 2);
    assert(desktop.batches.back().front().ki.wVk == 'A');
    desktop.releaseAt = 1000;
    assert(!sender.TapKey(VK_RETURN));
    assert(sender.ModifierBlocked() && !sender.CanRetry() && !sender.SafetyAborted());
    assert(desktop.now >= 400 && desktop.now <= 460);
    assert(sender.ModifierWaitMs() == desktop.now);
    assert(desktop.batches.size() == 2);
  }
}
void TestInterruptedWait() {
  {
    InputSender sender;
    Reset(sender);
    desktop.held = 'A';
    desktop.releaseAt = 1000;
    assert(!sender.TypeCodePoint(L"a", 0) && !sender.CanRetry());
    assert(desktop.batches.empty());
  }
  InputSender sender;
  for (bool cancel : {false, true}) {
    for (int releaseAt : {40, 500}) {
      Reset(sender);
      desktop.held = VK_SHIFT;
      desktop.releaseAt = releaseAt;
      if (cancel) desktop.cancelAt = 40;
      else desktop.loseFocusAt = 40;
      assert(!sender.TypeCodePoint(L"a", 0));
      assert(sender.SafetyAborted() && !sender.CanRetry() && !sender.ModifierBlocked());
      assert(sender.ModifierWaitMs() >= 40 && sender.ModifierWaitMs() < 60);
      assert(desktop.batches.empty());
    }
  }
}
void TestRejection() {
  InputSender sender;
  Reset(sender);
  desktop.results = {{0, 87}};
  assert(!sender.TypeCodePoint(L"a", 0));
  assert(sender.CanRetry() && !sender.UsedUnicode());
  assert(sender.lastError().find(L"0/2") != std::wstring::npos);
  assert(sender.lastError().find(L"87") != std::wstring::npos);
  assert(desktop.batches.size() == 1);
  assert(sender.TypeCodePoint(L"a", 0) == 1);
  assert(!sender.CanRetry() && desktop.batches.size() == 2);
  Reset(sender);
  desktop.results = {{0, 0}};
  desktop.loseFocusOnSend = true;
  assert(!sender.TypeCodePoint(L"a", 0) && !sender.CanRetry());
  assert(desktop.batches.size() == 1);
}
void TestPartialCleanup() {
  InputSender sender;
  Reset(sender);
  desktop.results = {{2, 87}, {1, 5}};
  desktop.loseFocusOnSend = true;
  assert(!sender.TypeCodePoint(L"A", 0));
  assert(!sender.CanRetry() && !sender.UsedUnicode());
  assert(sender.errorCount() == 2);
  for (auto detail : {L"2/4", L"87", L"1/2", L"5"})
    assert(sender.lastError().find(detail) != std::wstring::npos);
  assert(desktop.batches.size() == 2);
  const auto& cleanup = desktop.batches[1];
  assert(cleanup.size() == 2);
  assert(cleanup[0].ki.wVk == 'A' && cleanup[1].ki.wVk == VK_LSHIFT);
  for (const auto& event : cleanup) assert(event.ki.dwFlags & KEYEVENTF_KEYUP);
  sender.ReleaseHeldModifiers();
  assert(desktop.batches.size() == 3 && desktop.batches.back().size() == 1);
  const auto& remaining = desktop.batches.back()[0].ki;
  assert(remaining.wVk == VK_LSHIFT && (remaining.dwFlags & KEYEVENTF_KEYUP));
  assert(!sender.CanRetry());
}
void TestCapsLock() {
  InputSender sender;
  for (bool caps : {false, true}) {
    Reset(sender);
    desktop.capsLock = caps;
    // Caps Lock swaps Shift for letters, but not for digits and punctuation.
    for (auto [text, vk, shift] : {std::tuple{L"a", 'A', caps}, {L"A", 'A', !caps}, {L"1", '1', false}, {L"!", '1', true}}) {
      assert(sender.TypeCodePoint(text, 0) == 1 && !sender.UsedUnicode());
      const auto& batch = desktop.batches.back();
      assert(batch.size() == (shift ? 4 : 2));
      assert(batch[shift ? 1 : 0].ki.wVk == vk);
      if (shift) assert(batch[0].ki.wVk == VK_LSHIFT);
    }
  }
  assert(sender.TypeCodePoint(L"^", 0) == 1 && sender.UsedUnicode());
}
void TestUnicode() {
  InputSender sender;
  Reset(sender);
  for (std::wstring_view text : {L"@", L"\u4E2D", L"\U00010437"}) {
    assert(sender.TypeCodePoint(text, 0) == text.size() && sender.UsedUnicode());
    const auto& batch = desktop.batches.back();
    assert(batch.size() == 2 * text.size());
    for (size_t i = 0; i < batch.size(); ++i) {
      assert(batch[i].ki.wScan == text[i / 2]);
      assert(batch[i].ki.dwFlags == (KEYEVENTF_UNICODE | (i % 2 ? KEYEVENTF_KEYUP : 0)));
    }
  }
  assert(sender.TypeCodePoint(L"a", 0) == 1 && !sender.UsedUnicode());
  Reset(sender);
  desktop.results = {{2, 0}};  // Accepted one balanced UTF-16 unit, not the full pair.
  assert(!sender.TypeCodePoint(L"\U00010437", 0));
  assert(!sender.CanRetry() && sender.UsedUnicode() && desktop.batches.size() == 1);
  Reset(sender);
  desktop.results = {{3, 0}};
  assert(!sender.TypeCodePoint(L"\U00010437", 0) && !sender.CanRetry());
  assert(desktop.batches.size() == 2 && desktop.batches[1].size() == 1);
  const auto& up = desktop.batches[1][0].ki;
  assert(up.wScan == 0xDC37 && up.dwFlags == (KEYEVENTF_UNICODE | KEYEVENTF_KEYUP));
  Reset(sender);
  desktop.results = {{0, 0}};
  assert(!sender.TypeCodePoint(L"\u4E2D", 0) && sender.CanRetry());
  assert(!sender.TypeCodePoint(L"\xD800", 0) && !sender.CanRetry());
  assert(desktop.batches.size() == 1);
}
}

int main() {
  TestModifierGrace();
  TestInterruptedWait();
  TestRejection();
  TestPartialCleanup();
  TestCapsLock();
  TestUnicode();
  std::cout << "InputSender offline checks passed\n";
}
