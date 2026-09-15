#include "config/Model.h"

namespace chatter {
namespace {
const std::wstring kNoMessage;

const wchar_t* const kSectorNames[kRadialSectorCount] = {
  L"Up", L"Up-Right", L"Right", L"Down-Right",
  L"Down", L"Down-Left", L"Left", L"Up-Left"
};
}  // namespace

const std::wstring& QuickChatSlot::primaryMessage() const {
  for (const auto& message : messages) if (!message.empty()) return message;
  return kNoMessage;
}

const wchar_t* ChannelShortName(ChatChannel c) {
  switch (c) { case ChatChannel::Team: return L"Team"; case ChatChannel::Party: return L"Party"; default: return L"All"; }
}
const wchar_t* ChannelDisplayName(ChatChannel c) {
  switch (c) { case ChatChannel::Team: return L"Team Chat"; case ChatChannel::Party: return L"Party Chat"; default: return L"All Chat"; }
}
const wchar_t* TypingModeName(TypingMode m) {
  switch (m) { case TypingMode::Unicode: return L"Unicode"; case TypingMode::VirtualKey: return L"Virtual Key"; default: return L"Auto (layout-aware)"; }
}

size_t PickMessageVariant(const std::vector<size_t>& candidates, size_t previous, size_t roll) {
  if (candidates.empty()) return 0;
  if (candidates.size() == 1) return candidates.front();
  size_t chosen = candidates[roll % candidates.size()];
  if (chosen != previous) return chosen;
  // Step to the next candidate rather than re-rolling, so the caller needs exactly one
  // random number and a repeat is impossible instead of merely unlikely.
  for (size_t i = 0; i < candidates.size(); ++i) {
    if (candidates[i] != chosen) continue;
    return candidates[(i + 1) % candidates.size()];
  }
  return chosen;
}

std::wstring RadialSectorName(size_t sector) {
  return sector < kRadialSectorCount ? kSectorNames[sector] : std::wstring{};
}

std::wstring DefaultWheelName(size_t wheelIndex) {
  return L"Wheel " + std::to_wstring(wheelIndex + 1);
}

std::wstring RadialPositionLabel(const QuickChatWheel& wheel, size_t sector) {
  const std::wstring page = wheel.name.empty() ? L"Wheel" : wheel.name;
  const std::wstring dir = RadialSectorName(sector);
  return dir.empty() ? page : page + L" · " + dir;
}

size_t ProfileSlotCount(const Profile& profile) {
  size_t count = 0;
  for (const auto& wheel : profile.wheels) count += wheel.slots.size();
  return count;
}

QuickChatSlot* FindProfileSlot(Profile& profile, uint32_t slotId) {
  for (auto& wheel : profile.wheels)
    for (auto& slot : wheel.slots)
      if (slot.id == slotId) return &slot;
  return nullptr;
}

const QuickChatSlot* FindProfileSlot(const Profile& profile, uint32_t slotId) {
  for (const auto& wheel : profile.wheels)
    for (const auto& slot : wheel.slots)
      if (slot.id == slotId) return &slot;
  return nullptr;
}

SlotLocation LocateProfileSlot(const Profile& profile, uint32_t slotId) {
  for (size_t w = 0; w < profile.wheels.size(); ++w) {
    const auto& slots = profile.wheels[w].slots;
    for (size_t s = 0; s < slots.size(); ++s)
      if (slots[s].id == slotId) return {true, w, s};
  }
  return {};
}

Config MakeDefaultConfig() {
  Config c;
  const wchar_t* profileNames[] = {L"Default", L"Ranked", L"Casual", L"Tournament", L"Funny", L"Team"};

  // Two stock wheels. Each slot ships with a couple of interchangeable phrasings so the
  // same sector does not emit a byte-identical line every single time it is used.
  struct StockSlot {
    const wchar_t* name;
    const wchar_t* variants[3];
  };
  const wchar_t* wheelNames[2] = {L"Compliments", L"Callouts"};
  const StockSlot stock[2][8] = {
    {
      {L"Nice shot!",           {L"Nice shot!", L"Great shot!", L"What a shot!"}},
      {L"Great pass!",          {L"Great pass!", L"Lovely pass!", nullptr}},
      {L"Thanks!",              {L"Thanks!", L"Cheers!", L"Ty!"}},
      {L"No problem.",          {L"No problem.", L"All good.", L"No worries."}},
      {L"Sorry!",               {L"Sorry!", L"My bad!", L"Apologies!"}},
      {L"What a save!",         {L"What a save!", L"Great save!", nullptr}},
      {L"Good luck, have fun!", {L"Good luck, have fun!", L"glhf!", nullptr}},
      {L"Well played!",         {L"Well played!", L"Nicely played!", L"wp!"}},
    },
    {
      {L"I got it!",       {L"I got it!", L"Mine!", L"I'll take it!"}},
      {L"Defending...",    {L"Defending...", L"Staying back.", L"I'm on defence."}},
      {L"Need boost!",     {L"Need boost!", L"Low on boost.", nullptr}},
      {L"Take the shot!",  {L"Take the shot!", L"It's yours!", L"Go for it!"}},
      {L"Centering!",      {L"Centering!", L"Centering it now!", nullptr}},
      {L"All yours.",      {L"All yours.", L"Go ahead.", nullptr}},
      {L"One more game?",  {L"One more game?", L"Another one?", L"Run it back?"}},
      {L"Good game!",      {L"Good game!", L"gg!", L"Good games!"}},
    },
  };

  for (size_t p = 0; p < 6; ++p) {
    Profile profile;
    profile.id = L"stock-" + std::to_wstring(p + 1);
    profile.name = profileNames[p];
    profile.wheels.reserve(2);
    uint32_t nextId = 1;
    for (size_t w = 0; w < 2; ++w) {
      QuickChatWheel wheel;
      wheel.name = wheelNames[w];
      wheel.slots.reserve(kRadialSectorCount);
      for (size_t s = 0; s < kRadialSectorCount; ++s) {
        QuickChatSlot slot;
        slot.id = nextId++;
        slot.name = stock[w][s].name;
        for (const wchar_t* variant : stock[w][s].variants)
          if (variant) slot.messages.push_back(variant);
        // The Team profile and the callout wheel default to team chat.
        slot.channel = (p == 5 || w == 1) ? ChatChannel::Team : ChatChannel::All;
        wheel.slots.push_back(std::move(slot));
      }
      profile.wheels.push_back(std::move(wheel));
    }
    // Profile flavour on the "One more game?" sector.
    auto& closer = profile.wheels[1].slots[6].messages;
    if (p == 1) closer = {L"Let's stay focused. We've got this!", L"Heads up, we can win this."};
    if (p == 2) closer = {L"Just here for some fun!", L"Chill game, enjoy!"};
    if (p == 3) closer = {L"Good luck in the next round!", L"See you in the bracket!"};
    if (p == 4) closer = {L"Calculated. Mostly.", L"Totally intentional."};
    if (p == 5) closer = {L"Let's rotate and keep it simple.", L"Rotate and reset."};
    profile.nextSlotId = nextId;
    c.profiles.push_back(std::move(profile));
  }
  c.activeProfileId = c.profiles.front().id;
  return c;
}
}  // namespace chatter
