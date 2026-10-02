#include "chat/SmartChatRules.h"
#include <algorithm>

namespace chatter {
bool SmartRuleMatches(const SmartChatRule& rule, const SmartChatContext& context) {
  if (rule.playlistId && context.playlistId != rule.playlistId) return false;
  switch (rule.condition) {
    case SmartRuleCondition::Always: return true;
    case SmartRuleCondition::Playlist: return context.playlistId > 0 && context.playlistId == rule.value;
    case SmartRuleCondition::RankAvailable: return context.hasOpponent && context.hasRank;
    case SmartRuleCondition::RankUnavailable: return context.hasOpponent && !context.hasRank;
    case SmartRuleCondition::MmrAtLeast: return context.hasOpponent && context.mmr >= 0 && context.mmr >= rule.value;
    case SmartRuleCondition::MmrAtMost: return context.hasOpponent && context.mmr >= 0 && context.mmr <= rule.value;
    case SmartRuleCondition::TierAtLeast: return context.hasOpponent && context.tier >= 0 && context.tier >= rule.value;
    case SmartRuleCondition::TierAtMost: return context.hasOpponent && context.tier >= 0 && context.tier <= rule.value;
  }
  return false;  // Corrupt/unknown condition must never become an unconditional rule.
}

size_t SelectSmartRule(const QuickChatSlot& slot, const SmartChatContext& context) {
  for (size_t i = 0; i < slot.smartRules.size(); ++i) {
    const auto& rule = slot.smartRules[i];
    if (SmartRuleMatches(rule, context) &&
        std::any_of(rule.messages.begin(), rule.messages.end(),
                    [](const std::wstring& s) { return !s.empty(); }))
      return i;
  }
  return kFallbackSmartRule;
}

const std::vector<std::wstring>& SmartRuleMessages(const QuickChatSlot& slot, size_t ruleIndex) {
  return ruleIndex < slot.smartRules.size() ? slot.smartRules[ruleIndex].messages : slot.messages;
}
}  // namespace chatter
