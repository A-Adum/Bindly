// Chatter - Generic gamepad binding matcher and chord analysis.
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "input/GamepadDefs.h"

namespace chatter {

class GamepadMatcher {
 public:
  GamepadMatcher() = default;
  explicit GamepadMatcher(std::vector<GamepadBind> binds);

  void SetBindings(std::vector<GamepadBind> binds);
  void Clear();

  // Returns exact match for these buttons, or nullptr if none.
  const GamepadBind* FindExactMatch(uint32_t buttons) const;

  // Returns true if buttons is a strict subset of any configured binding with more buttons.
  // This indicates ambiguity (a larger chord could potentially be formed).
  bool HasSupersetBinding(uint32_t buttons) const;

  // Returns true if buttons is a subset of any configured binding (including exact matches).
  bool IsPrefixOfAnyBinding(uint32_t buttons) const;

  // Finds the most specific configured binding satisfied by heldButtons.
  // Prioritizes bindings requiring the most buttons (greatest bit count);
  // ties broken by exact match then insertion order.
  const GamepadBind* FindBestMatch(uint32_t heldButtons) const;

  // Finds pairs of conflicting bindings (identical button chords).
  std::vector<std::pair<GamepadBind, GamepadBind>> FindConflicts() const;

  const std::vector<GamepadBind>& bindings() const { return binds_; }
  size_t size() const { return binds_.size(); }
  bool empty() const { return binds_.empty(); }

 private:
  std::vector<GamepadBind> binds_;
};

}  // namespace chatter
