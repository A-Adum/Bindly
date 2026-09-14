#include "config/Model.h"

namespace chatter {
const wchar_t* ChannelShortName(ChatChannel c) {
  switch (c) { case ChatChannel::Team: return L"Team"; case ChatChannel::Party: return L"Party"; default: return L"All"; }
}
const wchar_t* ChannelDisplayName(ChatChannel c) {
  switch (c) { case ChatChannel::Team: return L"Team Chat"; case ChatChannel::Party: return L"Party Chat"; default: return L"All Chat"; }
}
const wchar_t* TypingModeName(TypingMode m) {
  switch (m) { case TypingMode::Unicode: return L"Unicode"; case TypingMode::VirtualKey: return L"Virtual Key"; default: return L"Auto (layout-aware)"; }
}
std::wstring RadialPositionLabel(size_t slotIndex) {
  static const wchar_t* kSectors[kRadialSectorCount] = {
    L"Up", L"Up-Right", L"Right", L"Down-Right",
    L"Down", L"Down-Left", L"Left", L"Up-Left"
  };
  return L"Wheel " + std::to_wstring(slotIndex / kRadialSectorCount + 1) + L" · " +
         kSectors[slotIndex % kRadialSectorCount];
}
Config MakeDefaultConfig() {
  Config c;
  const wchar_t* profileNames[] = {L"Default", L"Ranked", L"Casual", L"Tournament", L"Funny", L"Team"};
  const wchar_t* messages[] = {
    L"Nice shot!", L"Great pass!", L"Thanks!", L"No problem.",
    L"Sorry!", L"What a save!", L"Good luck, have fun!", L"Well played!",
    L"I got it!", L"Defending...", L"Need boost!", L"Take the shot!",
    L"Centering!", L"All yours.", L"One more game?", L"Good game!"
  };
  for (size_t p = 0; p < 6; ++p) {
    Profile profile;
    profile.id = L"stock-" + std::to_wstring(p + 1);
    profile.name = profileNames[p];
    profile.slots.reserve(kDefaultSlotCount);
    for (int i = 0; i < kDefaultSlotCount; ++i) {
      QuickChatSlot slot;
      slot.id = static_cast<uint32_t>(i + 1);
      slot.name = messages[i];
      slot.message = messages[i];
      slot.channel = p == 5 || (i >= 8 && i <= 13) ? ChatChannel::Team : ChatChannel::All;
      profile.slots.push_back(std::move(slot));
    }
    if (p == 1) profile.slots[14].message = L"Let's stay focused. We've got this!";
    if (p == 2) profile.slots[14].message = L"Just here for some fun!";
    if (p == 3) profile.slots[14].message = L"Good luck in the next round!";
    if (p == 4) profile.slots[14].message = L"Calculated. Mostly.";
    if (p == 5) profile.slots[14].message = L"Let's rotate and keep it simple.";
    profile.nextSlotId = kDefaultSlotCount + 1;
    c.profiles.push_back(std::move(profile));
  }
  c.activeProfileId = c.profiles.front().id;
  return c;
}
}  // namespace chatter
