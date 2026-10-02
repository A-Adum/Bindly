// Cross-platform checks for the pure SmartChatRules layer.
// Build with C++20 and link src/chat/SmartChatRules.cpp (requires no Windows headers).
#include <cassert>
#include <iostream>
#include "chat/SmartChatRules.h"
using namespace chatter;
int main() {
  QuickChatSlot slot;
  slot.messages = {L"fallback"};
  SmartChatRule ssl{SmartRuleCondition::TierAtLeast,22,11,{L"ssl 1",L"ssl 2"}};
  SmartChatRule diamond{SmartRuleCondition::TierAtMost,15,11,{L"diamond"}};
  SmartChatRule missing{SmartRuleCondition::RankUnavailable,0,0,{L"rank pending"}};
  SmartChatRule mmr{SmartRuleCondition::MmrAtLeast,1000,0,{L"1000+"}};
  slot.smartRules = {ssl, diamond, missing, mmr};
  assert(SelectSmartRule(slot, {11,true,true,3002,22}) == 0);
  assert(SelectSmartRule(slot, {11,true,true,900,13}) == 1);
  assert(SelectSmartRule(slot, {11,true,false,-1,-1}) == 2);
  assert(SelectSmartRule(slot, {13,true,true,1300,17}) == 3);
  assert(SelectSmartRule(slot, {13,true,true,850,17}) == kFallbackSmartRule);
  assert(SelectSmartRule(slot, {11,false,false,-1,-1}) == kFallbackSmartRule);
  assert(SmartRuleMessages(slot, kFallbackSmartRule) == slot.messages);
  assert(SmartRuleMessages(slot, 0).size() == 2);
  assert(slot.hasMessage());
  slot.messages.clear();
  assert(slot.hasMessage());
  slot.smartRules.clear();
  assert(!slot.hasMessage());
  assert(SmartRuleMatches({SmartRuleCondition::Playlist,10,0,{L"x"}}, {10}));
  assert(!SmartRuleMatches({SmartRuleCondition::Playlist,10,0,{L"x"}}, {11}));
  assert(!SmartRuleMatches({SmartRuleCondition::RankUnavailable,0,0,{L"x"}}, {11}));
  assert(!SmartRuleMatches({static_cast<SmartRuleCondition>(999),0,0,{L"x"}}, {11,true,true,1000,20}));
  std::cout << "SmartChatRules: 15 checks passed\n";
}
