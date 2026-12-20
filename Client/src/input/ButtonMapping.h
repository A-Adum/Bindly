#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "input/GamepadDefs.h"

namespace chatter {

// Polling side. Only edges from one controller can start a mapping. A held
// button never re-arms after capture, a focus change, or a different pad taking over.
class MappingSource {
 public:
  template<class Publish>
  void Update(GamepadDeviceId device, uint32_t buttons, uint32_t pressed,
              bool resolving, bool blocked, Publish publish) {
    if (device != device_ || blocked) {
      pending_ = 0;
      PublishIfChanged(0, publish);
      device_ = device;
      if (blocked || !HasDevice(device)) return;
    }
    pending_ |= pressed;
    if (resolving) {
      PublishIfChanged(held_ & buttons, publish);
      return;
    }
    // A short, unclaimed tap may have ended inside the chord window.
    PublishIfChanged((held_ & buttons) | pending_, publish);
    pending_ = 0;
    PublishIfChanged(held_ & buttons, publish);
  }

 private:
  template<class Publish>
  void PublishIfChanged(uint32_t next, Publish& publish) {
    if (held_ != next && publish(next)) held_ = next;
  }
  GamepadDeviceId device_ = kNoDevice;
  uint32_t held_ = 0;
  uint32_t pending_ = 0;
};

// Output timeline. Times are microseconds on any monotonic clock. Multiple sources may
// share a destination. Own only accepted downs; a rejected down (e.g. the physical key was
// already held) never gets an up and is only retried on that source's next press edge.
class MappingOutputs {
 public:
  static constexpr uint64_t kNoDeadline = UINT64_MAX;
  static constexpr uint64_t kRetryUs = 50'000;

  // Feed the current mapped buttons. Call again (same buttons) at the returned deadline
  // to run timed edges. allowed=false releases every key and resets toggles and timers.
  template<class Emit>
  uint64_t Update(const ButtonMap& map, uint32_t buttons, bool allowed, uint64_t now, Emit emit) {
    const uint32_t pressed = allowed ? buttons & ~previous_ : 0;
    previous_ = buttons;
    std::array<bool, kMappingButtons.size()> press{};  // down attempts due now
    for (size_t i = 0; i < map.size(); ++i) {
      auto& s = sources_[i];
      const auto& action = map[i];
      if (!allowed || !action.vk) { s = {}; continue; }
      const bool edge = pressed & kMappingButtons[i];
      const bool held = buttons & kMappingButtons[i];
      const uint64_t pressUs = uint64_t{action.pressMs} * 1000;
      switch (action.mode) {
        case MappingMode::Hold:
          if (edge) s.on = press[i] = true;
          else if (!held) s.on = false;
          break;
        case MappingMode::Tap:
          if (edge) { s.until = now + pressUs; press[i] = true; }
          s.on = now < s.until;
          break;
        case MappingMode::Toggle:
          if (edge) s.on = press[i] = !s.on;
          break;
        case MappingMode::Turbo: {
          if (edge) { s.start = now; s.cycle = 0; s.active = true; press[i] = true; }
          else if (!held) s.active = false;
          if (!s.active) { s.on = false; break; }
          const uint64_t period = uint64_t{action.intervalMs} * 1000;
          const uint64_t cycle = (now - s.start) / period;
          s.on = (now - s.start) % period < pressUs;
          // A late wake-up that skipped a whole down window simply skips that press.
          if (cycle != s.cycle) { s.cycle = cycle; press[i] = s.on; }
          break;
        }
      }
    }
    auto timed = [&](size_t i) {
      return map[i].mode == MappingMode::Tap || map[i].mode == MappingMode::Turbo;
    };
    bool retry = false;
    for (size_t k = count_; k > 0; --k) {
      const auto vk = held_[k-1];
      bool wanted = false, repress = false;
      for (size_t i = 0; i < map.size(); ++i) {
        if (map[i].vk != vk) continue;
        wanted |= sources_[i].on;
        repress |= press[i] && timed(i);  // a new tap/turbo press needs a fresh down edge
      }
      if (wanted && !repress) continue;
      if (emit(vk, false)) held_[k-1] = held_[--count_];
      else retry = true;
    }
    for (size_t i = 0; i < map.size(); ++i) {
      const auto vk = map[i].vk;
      if (!press[i]) continue;
      auto end = held_.begin() + count_;
      if (std::find(held_.begin(), end, vk) == end && count_ < held_.size() && emit(vk, true))
        held_[count_++] = vk;
    }
    uint64_t next = retry ? now + kRetryUs : kNoDeadline;
    for (size_t i = 0; i < map.size(); ++i) {
      const auto& s = sources_[i];
      if (map[i].mode == MappingMode::Tap && s.on) next = std::min(next, s.until);
      if (map[i].mode == MappingMode::Turbo && s.active) {
        const uint64_t period = uint64_t{map[i].intervalMs} * 1000;
        const uint64_t pressUs = uint64_t{map[i].pressMs} * 1000;
        const uint64_t phase = (now - s.start) % period;
        next = std::min(next, now + (phase < pressUs ? pressUs - phase : period - phase));
      }
    }
    return next;
  }
  uint32_t buttons() const { return previous_; }
  bool holding() const { return count_ != 0; }

 private:
  struct Source {
    bool on = false;       // wants its key down now
    bool active = false;   // Turbo: button still held since its press edge
    uint64_t until = 0;    // Tap: release time
    uint64_t start = 0;    // Turbo: phase origin
    uint64_t cycle = 0;    // Turbo: last cycle that pressed
  };
  uint32_t previous_ = 0;
  std::array<Source, kMappingButtons.size()> sources_{};
  std::array<uint8_t, kMappingButtons.size()> held_{};
  size_t count_ = 0;
};

}  // namespace chatter
