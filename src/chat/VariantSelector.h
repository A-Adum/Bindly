// Chatter - per-slot message variant selection state.
//
// `PickMessageVariant` in config/Model.h is the stateless Random policy. Random alone
// still clusters: over ten sends a four-variant slot can easily use one line five times.
// ShuffleBag fixes that by construction - every variant is used exactly once per bag, so
// the worst case between two uses of the same line is bounded - and OrderedCycle is the
// deterministic option for users who authored their variants as a sequence.
//
// Randomness is injected as a callback so every mode is testable without touching a RNG,
// and state is keyed per slot id (never per wheel or sector) so moving a message between
// wheels does not restart its bag.
#pragma once

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include "config/Model.h"

namespace chatter {

class VariantSelector {
 public:
  // `roll(n)` must return a value in [0, n) for n >= 1.
  using RollFn = std::function<int(int)>;

  // `candidates` are indices into the slot's message list, in authored order, non-empty.
  // Editing a slot changes its candidate set; the per-slot state is rebuilt when that
  // happens rather than indexing into a list that no longer exists.
  size_t Next(uint32_t slotId, VariantMode mode, const std::vector<size_t>& candidates,
              const RollFn& roll);

  // The last index handed out for this slot, or kNoPreviousVariant.
  size_t Previous(uint32_t slotId) const;
  // How many variants remain in the current bag (ShuffleBag only; 0 otherwise).
  size_t BagRemaining(uint32_t slotId) const;

  void Forget(uint32_t slotId);
  void Clear();

 private:
  struct SlotState {
    VariantMode         mode = VariantMode::ShuffleBag;
    std::vector<size_t> candidates;  // the set this state was built for
    std::vector<size_t> bag;         // remaining picks, consumed from the back
    size_t              cursor = 0;  // OrderedCycle position
    size_t              previous = kNoPreviousVariant;
  };

  SlotState& StateFor(uint32_t slotId, VariantMode mode, const std::vector<size_t>& candidates);
  static void Refill(SlotState& st, const RollFn& roll);

  std::unordered_map<uint32_t, SlotState> states_;
};

}  // namespace chatter
