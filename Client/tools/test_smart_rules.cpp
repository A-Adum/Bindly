// Cross-platform checks for the pure SmartChatRules layer.
// Build with C++20 and link src/chat/SmartChatRules.cpp and src/config/Model.cpp.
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

  using Condition = SmartRuleCondition;
  SmartChatContext live{11, true};  // No rank: live stats are independent.
  const auto matches = [&](Condition condition, int threshold) {
    return SmartRuleMatches({condition, threshold, 11, {}}, live);
  };
  for (auto condition : {Condition::ScoreAtMost, Condition::ShotsAtLeast, Condition::SavesAtMost,
                         Condition::TouchesAtMost, Condition::MoreDemosThanGoals, Condition::AccuracyAtMost,
                         Condition::CrossbarHitsAtLeast, Condition::GoalsAtLeast})
    assert(!matches(condition, 0));

  live.score = 95;
  live.goals = 0;
  live.shots = 3;
  live.saves = 0;
  live.touches = 5;
  live.demos = 1;
  live.accuracy = 0;
  live.crossbarHits = 2;
  assert(matches(Condition::ScoreAtMost, 95) && !matches(Condition::ScoreAtMost, 94));
  assert(matches(Condition::ShotsAtLeast, 3) && !matches(Condition::ShotsAtLeast, 4));
  assert(matches(Condition::SavesAtMost, 0));
  assert(matches(Condition::TouchesAtMost, 5) && !matches(Condition::TouchesAtMost, 4));
  assert(matches(Condition::AccuracyAtMost, 0));
  assert(matches(Condition::CrossbarHitsAtLeast, 2) && !matches(Condition::CrossbarHitsAtLeast, 3));
  assert(matches(Condition::MoreDemosThanGoals, 0));
  live.goals = -1;
  assert(!matches(Condition::MoreDemosThanGoals, 0));
  live.goals = 1;
  assert(!matches(Condition::MoreDemosThanGoals, 0));
  assert(matches(Condition::GoalsAtLeast, 1) && !matches(Condition::GoalsAtLeast, 2));
  live.demos = -1;
  assert(!matches(Condition::MoreDemosThanGoals, 0));

  // A rule-only sector has no message until its stat is known and in range.
  slot.smartRules = {{Condition::AccuracyAtMost, 25, 11, {L"{accuracy}% on {shots} shots"}}};
  live.shots = 0;
  live.accuracy = -1;
  assert(SmartRuleMessages(slot, SelectSmartRule(slot, live)).empty());
  live.shots = 4;
  live.accuracy = 25;
  assert(SelectSmartRule(slot, live) == 0);
  live.accuracy = 26;
  assert(SmartRuleMessages(slot, SelectSmartRule(slot, live)).empty());
  live.accuracy = 25;
  live.playlistId = 13;
  assert(SelectSmartRule(slot, live) == kFallbackSmartRule);
  live.playlistId = 11;
  live.hasOpponent = false;
  assert(SelectSmartRule(slot, live) == kFallbackSmartRule);
  std::cout << "SmartChatRules: checks passed\n";
}
