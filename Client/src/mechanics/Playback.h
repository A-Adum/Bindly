// Bindly - Flipkit mechanics trainer: timed chord playback. Private builds only (BINDLY_FLIPKIT).
//
// A sequence is a list of complete chords, each held for a fixed time. Deadlines are
// absolute, so a late wake never replays a backlog of presses, and every key this code
// pressed is released again even when the run is cancelled or throws.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace chatter::mechanics {

struct InputStep {
  int ms = 0;
  std::vector<int> keys;  // Complete chord, including keys held across the previous boundary.
};

struct PlaybackResult {
  bool ok = false;
  const wchar_t* message = L"";
  bool fatal = false;  // Trying again is not safe or cannot help.
  int key = 0;         // The held control that blocked playback.
  int lateMs = 0;
};

namespace playback {
using Micros = std::int64_t;
using Keys = std::array<bool, 256>;
struct Change {
  int vk;
  bool down;
};
constexpr unsigned kMaxChord = 16;
constexpr unsigned kMaxChanges = 2 * kMaxChord;
constexpr PlaybackResult Lag(Micros late) { return {false, L"Timing slipped.", false, 0, int(late / 1000)}; }
constexpr PlaybackResult AlreadyHeld(int key) { return {false, L"Release your controls first.", false, key}; }

// Keep ownership of sent downs. Even after cancellation the matching ups must be sent.
template <class Device>
class Held {
 public:
  explicit Held(Device& d) : device_(d) {}
  Held(const Held&) = delete;
  Held& operator=(const Held&) = delete;
  ~Held() { Release(); }

  PlaybackResult Transition(const Keys& next, const std::function<bool()>& allowed, Micros latest) {
    Change changes[kMaxChanges];
    unsigned n = 0;
    for (int k = 1; k < 255; ++k)
      if (owned_[k] && !next[k]) changes[n++] = {k, false};
    for (int k = 1; k < 255; ++k) {
      if (next[k] && !owned_[k]) {
        if (device_.down(k)) return AlreadyHeld(k);
        changes[n++] = {k, true};
      }
    }
    if (!allowed()) return {false, L"Stopped before the next input."};
    if (const Micros late = device_.now() - latest; late > 0) return Lag(late);
    if (!n) return {true, L""};
    const unsigned sent = device_.send(changes, n);
    for (unsigned i = 0; i < sent && i < n; ++i) owned_[changes[i].vk] = changes[i].down;
    if (sent != n) return {false, L"Windows did not accept all inputs. Playback stopped.", true};
    return {true, L""};
  }

  bool Release() noexcept {
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
      Change ups[kMaxChord];
      unsigned n = 0;
      for (int k = 1; k < 255; ++k)
        if (owned_[k]) ups[n++] = {k, false};
      if (!n) return true;
      const unsigned sent = device_.send(ups, n);
      for (unsigned i = 0; i < sent && i < n; ++i) owned_[ups[i].vk] = false;
      if (sent == n) return true;
      if (attempt < 2) device_.wait(1000);
    }
    return false;
  }

 private:
  Device& device_;
  Keys owned_{};
};

// Device: prepare(vk) -> bool, down(vk) -> bool, send(const Change*, unsigned) -> unsigned,
// now() -> Micros, wait(Micros).
template <class Device>
PlaybackResult Run(Device& device, const std::vector<InputStep>& steps, const std::function<bool()>& allowed) {
  constexpr PlaybackResult invalid{false, L"Invalid timing or key binding.", true};
  constexpr PlaybackResult stopped{false, L"Playback stopped."};
  if (steps.empty() || steps.size() > 20 || !allowed) return invalid;
  if (!allowed()) return stopped;
  int total = 0;
  Keys used{};
  std::array<Keys, 20> chords{};
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const auto& step = steps[i];
    if (step.ms < 10 || step.ms > 1500 || step.keys.size() > kMaxChord) return invalid;
    total += step.ms;
    if (total > 5000) return invalid;
    for (int k : step.keys) {
      if (k <= 0 || k >= 255 || chords[i][k]) return invalid;
      if (!used[k] && !device.prepare(k)) return invalid;
      chords[i][k] = used[k] = true;
    }
  }
  for (int k = 1; k < 255; ++k)
    if (used[k] && device.down(k)) return AlreadyHeld(k);

  Held<Device> held(device);
  PlaybackResult result{true, L"Sequence complete."};
  Micros deadline = device.now();
  for (std::size_t i = 0; i < steps.size(); ++i) {
    // Absolute deadlines. Never play a backlog of missed presses.
    const Micros duration = steps[i].ms * 1000LL;
    const Micros latest = deadline + (duration < 20000 ? duration / 2 : 10000);
    const auto transition = held.Transition(chords[i], allowed, latest);
    if (!transition.ok) {
      result = transition;
      break;
    }
    if (const Micros late = device.now() - latest; late > 0) {
      result = Lag(late);
      break;
    }
    deadline += duration;
    for (;;) {
      if (!allowed()) {
        result = stopped;
        break;
      }
      const Micros remaining = deadline - device.now();
      if (remaining < -10000) {
        result = Lag(-remaining);
        break;
      }
      if (remaining <= 0) break;
      device.wait(remaining < 2000 ? remaining : 2000);
    }
    if (!result.ok) break;
  }
  if (!held.Release()) return {false, L"Windows blocked a release. Tap and release the affected controls.", true};
  return result;
}
}  // namespace playback

// SendInput with scan codes and a high-resolution waitable timer.
PlaybackResult PlaySequence(const std::vector<InputStep>& steps, const std::function<bool()>& allowed);

}  // namespace chatter::mechanics
