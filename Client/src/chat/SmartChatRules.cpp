#include "chat/SmartChatRules.h"
#include <algorithm>

namespace chatter {
bool SmartRuleMatches(const SmartChatRule& rule, const SmartChatContext& context) {
  if (rule.playlistId && context.playlistId != rule.playlistId) return false;
  const auto atLeast = [&](int stat) { return context.hasOpponent && stat >= 0 && stat >= rule.value; };
  const auto atMost = [&](int stat) { return context.hasOpponent && stat >= 0 && stat <= rule.value; };
  switch (rule.condition) {
    case SmartRuleCondition::Always: return true;
    case SmartRuleCondition::Playlist: return context.playlistId > 0 && context.playlistId == rule.value;
    case SmartRuleCondition::RankAvailable: return context.hasOpponent && context.hasRank;
    case SmartRuleCondition::RankUnavailable: return context.hasOpponent && !context.hasRank;
    case SmartRuleCondition::MmrAtLeast: return atLeast(context.mmr);
    case SmartRuleCondition::MmrAtMost: return atMost(context.mmr);
    case SmartRuleCondition::TierAtLeast: return atLeast(context.tier);
    case SmartRuleCondition::TierAtMost: return atMost(context.tier);
    case SmartRuleCondition::ScoreAtMost: return atMost(context.score);
    case SmartRuleCondition::ShotsAtLeast: return atLeast(context.shots);
    case SmartRuleCondition::SavesAtMost: return atMost(context.saves);
    case SmartRuleCondition::TouchesAtMost: return atMost(context.touches);
    case SmartRuleCondition::MoreDemosThanGoals:
      return context.hasOpponent && context.goals >= 0 && context.demos > context.goals;
    case SmartRuleCondition::AccuracyAtMost: return atMost(context.accuracy);
    case SmartRuleCondition::CrossbarHitsAtLeast: return atLeast(context.crossbarHits);
    case SmartRuleCondition::GoalsAtLeast: return atLeast(context.goals);
    case SmartRuleCondition::Count: break;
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
