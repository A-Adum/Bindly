// Chatter - pure rule matching; no Windows, IO, or automatic sends.
#pragma once
#include <cstddef>
#include "config/Model.h"

namespace chatter {
constexpr size_t kFallbackSmartRule = static_cast<size_t>(-1);
struct SmartChatContext {
  int playlistId = 0;
  bool hasOpponent = false;
  bool hasRank = false;
  int mmr = -1;
  int tier = -1;
};

bool SmartRuleMatches(const SmartChatRule& rule, const SmartChatContext& context);
size_t SelectSmartRule(const QuickChatSlot& slot, const SmartChatContext& context);
const std::vector<std::wstring>& SmartRuleMessages(const QuickChatSlot& slot, size_t ruleIndex);
}  // namespace chatter
