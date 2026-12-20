#include "input/GamepadState.h"

namespace chatter {

const wchar_t* GamepadInputStateName(GamepadInputState state) {
  switch (state) {
    case GamepadInputState::Idle:          return L"Idle";
    case GamepadInputState::ChordBuilding: return L"ChordBuilding";
    case GamepadInputState::Resolved:      return L"Resolved";
    case GamepadInputState::Held:          return L"Held";
    default:                               return L"Unknown";
  }
}

GamepadStateMachine::GamepadStateMachine(uint32_t chordWindowMs)
    : chordWindowMs_(chordWindowMs) {}

void GamepadStateMachine::Reset() {
  state_ = GamepadInputState::Idle;
  chordStartTime_ = {};
  pendingChord_ = 0;
  peakChord_ = 0;
  resolvedChord_ = 0;
  resolvedBind_ = {};
}

GamepadResolutionEvent GamepadStateMachine::Update(
    uint32_t currentButtons,
    std::chrono::steady_clock::time_point now,
    const GamepadMatcher& matcher) {
  GamepadResolutionEvent event;

  switch (state_) {
    case GamepadInputState::Idle: {
      if (currentButtons == 0) {
        return event;
      }
      // Button(s) pressed from Idle
      pendingChord_ = currentButtons;
      peakChord_ = currentButtons;

      // If this button set is a strict subset of any configured binding with more buttons,
      // it is ambiguous: wait for the chord resolution window.
      if (matcher.HasSupersetBinding(currentButtons)) {
        state_ = GamepadInputState::ChordBuilding;
        chordStartTime_ = now;
      } else {
        // Unambiguous! No larger chord exists that includes this button set.
        const auto* match = matcher.FindExactMatch(currentButtons);
        if (match == nullptr) {
          match = matcher.FindBestMatch(currentButtons);
        }
        if (match != nullptr) {
          state_ = GamepadInputState::Resolved;
          resolvedChord_ = match->buttons;
          resolvedBind_ = *match;
          event.fired = true;
          event.binding = *match;
          event.timedOut = false;
        } else {
          // Unbound button(s) held
          state_ = GamepadInputState::Held;
        }
      }
      break;
    }

    case GamepadInputState::ChordBuilding: {
      if (currentButtons == 0) {
        // All buttons released before chord window expired!
        // Resolve the best match for the peak chord formed during this tap/press.
        const auto* match = matcher.FindBestMatch(peakChord_);
        if (match != nullptr) {
          event.fired = true;
          event.binding = *match;
          event.timedOut = false;
          event.heldAtFire = false;  // chord already released
        }
        state_ = GamepadInputState::Idle;
        pendingChord_ = 0;
        peakChord_ = 0;
        return event;
      }

      // Check if newly added buttons appeared
      const uint32_t newButtons = currentButtons & ~pendingChord_;
      if (newButtons != 0) {
        pendingChord_ = currentButtons;
        peakChord_ |= currentButtons;

        // Check if the expanded chord still has superset bindings (e.g. 3-level chord)
        if (matcher.HasSupersetBinding(currentButtons)) {
          // Still ambiguous: extend/reset window for the next button
          chordStartTime_ = now;
        } else {
          // No larger superset exists! Resolve immediately if there's a match
          const auto* match = matcher.FindExactMatch(currentButtons);
          if (match == nullptr) {
            match = matcher.FindBestMatch(currentButtons);
          }
          if (match != nullptr) {
            state_ = GamepadInputState::Resolved;
            resolvedChord_ = match->buttons;
            resolvedBind_ = *match;
            event.fired = true;
            event.binding = *match;
            event.timedOut = false;
            return event;
          } else {
            // Unbound chord held
            state_ = GamepadInputState::Held;
            return event;
          }
        }
      }

      // Check if chord resolution timeout expired
      const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - chordStartTime_).count();
      if (elapsed >= static_cast<int64_t>(chordWindowMs_)) {
        // Ambiguity window expired: resolve the best matching subset binding
        const auto* match = matcher.FindBestMatch(pendingChord_);
        if (match == nullptr) {
          match = matcher.FindBestMatch(peakChord_);
        }
        if (match != nullptr) {
          state_ = GamepadInputState::Resolved;
          resolvedChord_ = match->buttons;
          resolvedBind_ = *match;
          event.fired = true;
          event.binding = *match;
          event.timedOut = true;
        } else {
          state_ = GamepadInputState::Held;
        }
      }
      break;
    }

    case GamepadInputState::Resolved: {
      if ((currentButtons & resolvedChord_) == 0) {
        // The chord buttons that fired this resolution have been released.
        if (currentButtons == 0) {
          state_ = GamepadInputState::Idle;
          pendingChord_ = 0;
          peakChord_ = 0;
        } else {
          // Other buttons (e.g. throttle, steering) remain held. Transition to Held
          // so pressing a binding button again re-evaluates instead of getting stuck.
          state_ = GamepadInputState::Held;
          pendingChord_ = currentButtons;
          peakChord_ = currentButtons;
        }
        resolvedChord_ = 0;
        resolvedBind_ = {};
      }
      // While any buttons remain held, prevent duplicate activation
      break;
    }

    case GamepadInputState::Held: {
      if (currentButtons == 0) {
        state_ = GamepadInputState::Idle;
        pendingChord_ = 0;
        peakChord_ = 0;
      } else {
        // If additional buttons are pressed while held, evaluate new combination
        const uint32_t newButtons = currentButtons & ~pendingChord_;
        if (newButtons != 0) {
          pendingChord_ = currentButtons;
          peakChord_ |= currentButtons;

          if (matcher.HasSupersetBinding(currentButtons)) {
            state_ = GamepadInputState::ChordBuilding;
            chordStartTime_ = now;
          } else {
            const auto* match = matcher.FindExactMatch(currentButtons);
            if (match == nullptr) {
              match = matcher.FindBestMatch(currentButtons);
            }
            if (match != nullptr) {
              state_ = GamepadInputState::Resolved;
              resolvedChord_ = match->buttons;
              resolvedBind_ = *match;
              event.fired = true;
              event.binding = *match;
              event.timedOut = false;
            }
          }
        }
      }
      break;
    }
  }

  return event;
}

}  // namespace chatter
