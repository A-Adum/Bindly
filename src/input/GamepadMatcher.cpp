#include "input/GamepadMatcher.h"

namespace chatter {

GamepadMatcher::GamepadMatcher(std::vector<GamepadBind> binds)
    : binds_(std::move(binds)) {}

void GamepadMatcher::SetBindings(std::vector<GamepadBind> binds) {
  binds_ = std::move(binds);
}

void GamepadMatcher::Clear() {
  binds_.clear();
}

const GamepadBind* GamepadMatcher::FindExactMatch(uint32_t buttons) const {
  if (buttons == 0) return nullptr;
  for (const auto& b : binds_) {
    if (b.buttons == buttons) {
      return &b;
    }
  }
  return nullptr;
}

bool GamepadMatcher::HasSupersetBinding(uint32_t buttons) const {
  if (buttons == 0) return false;
  const int count = CountPadBits(buttons);
  for (const auto& b : binds_) {
    if ((buttons & b.buttons) == buttons && CountPadBits(b.buttons) > count) {
      return true;
    }
  }
  return false;
}

bool GamepadMatcher::IsPrefixOfAnyBinding(uint32_t buttons) const {
  if (buttons == 0) return false;
  for (const auto& b : binds_) {
    if ((buttons & b.buttons) == buttons) {
      return true;
    }
  }
  return false;
}

const GamepadBind* GamepadMatcher::FindBestMatch(uint32_t heldButtons) const {
  if (heldButtons == 0) return nullptr;
  const GamepadBind* best = nullptr;
  int bestCount = 0;

  for (const auto& b : binds_) {
    if ((heldButtons & b.buttons) == b.buttons) {
      const int count = CountPadBits(b.buttons);
      if (count > bestCount) {
        best = &b;
        bestCount = count;
      } else if (count == bestCount && best != nullptr) {
        // If tied in bit count, prefer an exact match over a partial subset
        if (b.buttons == heldButtons && best->buttons != heldButtons) {
          best = &b;
        }
      }
    }
  }

  return best;
}

std::vector<std::pair<GamepadBind, GamepadBind>> GamepadMatcher::FindConflicts() const {
  std::vector<std::pair<GamepadBind, GamepadBind>> conflicts;
  for (size_t i = 0; i < binds_.size(); ++i) {
    for (size_t j = i + 1; j < binds_.size(); ++j) {
      if (binds_[i].buttons == binds_[j].buttons) {
        conflicts.emplace_back(binds_[i], binds_[j]);
      }
    }
  }
  return conflicts;
}

}  // namespace chatter
