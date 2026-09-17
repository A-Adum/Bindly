#include "chat/VariantSelector.h"

#include <algorithm>

namespace chatter {

VariantSelector::SlotState& VariantSelector::StateFor(uint32_t slotId, VariantMode mode,
                                                     const std::vector<size_t>& candidates) {
  auto& st = states_[slotId];
  // A mode change or an edited variant list invalidates the bag and the cycle cursor, but
  // never `previous`: avoiding an immediate verbatim repeat still matters across an edit.
  if (st.candidates != candidates || st.mode != mode) {
    st.mode = mode;
    st.candidates = candidates;
    st.bag.clear();
    st.cursor = 0;
  }
  return st;
}

void VariantSelector::Refill(SlotState& st, const RollFn& roll) {
  st.bag = st.candidates;
  // Fisher-Yates over the injected roll; the bag is consumed from the back.
  for (size_t i = st.bag.size(); i > 1; --i) {
    const auto j = static_cast<size_t>(roll(static_cast<int>(i)));
    std::swap(st.bag[i - 1], st.bag[j < i ? j : i - 1]);
  }
  // A fresh bag whose first pick equals the last pick of the previous bag is the one
  // repeat a shuffle bag cannot rule out by construction, so trade it away explicitly.
  if (st.bag.size() > 1 && st.bag.back() == st.previous)
    std::swap(st.bag.back(), st.bag.front());
}

size_t VariantSelector::Next(uint32_t slotId, VariantMode mode,
                             const std::vector<size_t>& candidates, const RollFn& roll) {
  if (candidates.empty()) return 0;
  auto& st = StateFor(slotId, mode, candidates);

  size_t chosen = candidates.front();
  switch (mode) {
    case VariantMode::OrderedCycle:
      if (st.cursor >= candidates.size()) st.cursor = 0;
      chosen = candidates[st.cursor];
      st.cursor = (st.cursor + 1) % candidates.size();
      break;

    case VariantMode::ShuffleBag:
      if (st.bag.empty()) Refill(st, roll);
      chosen = st.bag.back();
      st.bag.pop_back();
      break;

    case VariantMode::Random:
    default: {
      const auto r = static_cast<size_t>(roll(static_cast<int>(candidates.size())));
      chosen = PickMessageVariant(candidates, st.previous, r);
      break;
    }
  }

  st.previous = chosen;
  return chosen;
}

size_t VariantSelector::Previous(uint32_t slotId) const {
  const auto found = states_.find(slotId);
  return found == states_.end() ? kNoPreviousVariant : found->second.previous;
}

size_t VariantSelector::BagRemaining(uint32_t slotId) const {
  const auto found = states_.find(slotId);
  if (found == states_.end() || found->second.mode != VariantMode::ShuffleBag) return 0;
  return found->second.bag.size();
}

void VariantSelector::Forget(uint32_t slotId) { states_.erase(slotId); }
void VariantSelector::Clear() { states_.clear(); }

}  // namespace chatter
