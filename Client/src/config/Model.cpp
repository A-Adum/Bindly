#include "config/Model.h"

#include <algorithm>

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
const wchar_t* VariantModeName(VariantMode m) {
  switch (m) {
    case VariantMode::ShuffleBag: return L"Shuffle bag";
    case VariantMode::OrderedCycle: return L"Ordered cycle";
    default: return L"Random";
  }
}
const wchar_t* OpponentTargetName(OpponentTarget target) {
  switch (target) {
    case OpponentTarget::None: return L"None (fixed text)";
    case OpponentTarget::Opponent1: return L"Opponent 1";
    case OpponentTarget::Opponent2: return L"Opponent 2";
    case OpponentTarget::Opponent3: return L"Opponent 3";
    case OpponentTarget::LowestRanked: return L"Lowest-ranked opponent";
    case OpponentTarget::HighestRanked: return L"Highest-ranked opponent";
    case OpponentTarget::Random: return L"Random opponent";
    case OpponentTarget::LowestScore: return L"Lowest score";
    case OpponentTarget::HighestScore: return L"Highest score";
    case OpponentTarget::MostShotsNoGoals: return L"Most shots without a goal";
    case OpponentTarget::FewestTouches: return L"Fewest ball touches";
    case OpponentTarget::MostDemos: return L"Most demolitions";
    case OpponentTarget::LastScorer: return L"Last goal scorer";
    case OpponentTarget::LastCrossbar: return L"Last to hit the crossbar";
    case OpponentTarget::BiggestRankGap: return L"Biggest MMR gap from you";
    case OpponentTarget::WorstAccuracy: return L"Worst shooting accuracy";
    case OpponentTarget::Count: break;
  }
  return L"None (fixed text)";
}

void ClampButtonAction(ButtonAction& action) {
  if (static_cast<int>(action.mode) >= kMappingModeCount) action.mode = MappingMode::Hold;
  action.pressMs = static_cast<uint16_t>(
      std::clamp<int>(action.pressMs, kMinMappingPressMs, kMaxMappingPressMs));
  action.intervalMs = static_cast<uint16_t>(
      std::clamp<int>(action.intervalMs, action.pressMs + 1, kMaxMappingIntervalMs));
}

const wchar_t* RadialStickName(RadialStick s) {
  return s == RadialStick::Left ? L"Left stick" : L"Right stick";
}

RadialTuning ResolveRadialTuning(const Settings& s, const Profile* profile) {
  if (profile && profile->radial.overrideTuning) return profile->radial.tuning;
  return s.radial;
}
int ResolveRadialScalePercent(const Settings& s, const Profile* profile) {
  if (profile && profile->radial.overrideScale) return profile->radial.scalePercent;
  return s.radialScalePercent;
}
int ResolveRadialPositionMode(const Settings& s, const Profile* profile) {
  if (profile && profile->radial.overridePosition) return profile->radial.positionMode;
  return s.radialPositionMode;
}
int ResolveRadialOffsetX(const Settings& s, const Profile* profile) {
  if (profile && profile->radial.overridePosition) return profile->radial.offsetX;
  return s.radialOffsetX;
}
int ResolveRadialOffsetY(const Settings& s, const Profile* profile) {
  if (profile && profile->radial.overridePosition) return profile->radial.offsetY;
  return s.radialOffsetY;
}
int ResolveRadialStartWheel(const Settings&, const Profile* profile) {
  if (!profile) return 0;
  if (!profile->radial.overrideStartWheel) return 0;
  const int pages = static_cast<int>(profile->wheels.size());
  if (pages <= 0) return 0;
  return profile->radial.startWheel < 0 ? 0 : std::min(profile->radial.startWheel, pages - 1);
}
uint32_t ResolveRadialNextButtons(const Settings& s, const Profile* profile) {
  if (profile && profile->radial.overrideNav) return profile->radial.nextWheelButtons;
  return s.radialNextWheelButtons;
}
uint32_t ResolveRadialPrevButtons(const Settings& s, const Profile* profile) {
  if (profile && profile->radial.overrideNav) return profile->radial.prevWheelButtons;
  return s.radialPrevWheelButtons;
}
VariantMode ResolveVariantMode(const Settings& s, const Profile* profile,
                               const QuickChatSlot* slot) {
  if (slot && slot->variantMode >= 0 && slot->variantMode <= 2)
    return static_cast<VariantMode>(slot->variantMode);
  if (profile && profile->radial.overrideVariantMode) return profile->radial.variantMode;
  return s.variantMode;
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

void RecordFavorite(FavoriteSends& favorites, const Profile& profile, uint32_t slotId) {
  if (!FindProfileSlot(profile, slotId)) return;
  auto& counts = favorites.counts;
  auto& sectors = favorites.sectors;
  std::erase_if(counts, [&](const auto& entry) { return !FindProfileSlot(profile, entry.first); });
  for (auto& id : sectors) if (!counts.contains(id)) id = 0;
  const uint32_t count = ++counts[slotId];
  if (std::find(sectors.begin(), sectors.end(), slotId) != sectors.end()) return;
  auto uses = [&](uint32_t id) { return id ? counts.at(id) : 0u; };
  const auto weakest = std::min_element(sectors.begin(), sectors.end(),
                                        [&](uint32_t a, uint32_t b) { return uses(a) < uses(b); });
  if (count > uses(*weakest)) *weakest = slotId;
}

std::array<uint32_t, kRadialSectorCount> FavoriteSectors(const Config& config, const Profile& profile) {
  const auto found = config.favoriteSends.find(profile.id);
  // With a single wheel, everything is already one hold away.
  if (!config.settings.favoritesWheel || profile.wheels.size() < 2 || found == config.favoriteSends.end()) return {};
  auto sectors = found->second.sectors;
  for (auto& id : sectors) if (id && !FindProfileSlot(profile, id)) id = 0;
  const auto filled = sectors.size() - static_cast<size_t>(std::count(sectors.begin(), sectors.end(), 0u));
  return filled >= kMinFavorites ? sectors : std::array<uint32_t, kRadialSectorCount>{};
}

Config MakeDefaultConfig() {
  Config c;

  struct StockSlotDef {
    const wchar_t* name;
    std::initializer_list<const wchar_t*> variants;
    ChatChannel channel;
    OpponentTarget target;
  };

  struct StockWheelDef {
    const wchar_t* name;
    StockSlotDef slots[kRadialSectorCount];
  };

  struct StockProfileDef {
    const wchar_t* name;
    StockWheelDef wheels[2];
  };

  const StockProfileDef stockProfiles[6] = {
    // Profile 0: Default - balanced starter compliments & tactical callouts
    {
      L"Default",
      {
        {
          L"Compliments",
          {
            {L"Nice shot!",           {L"Nice shot!", L"Great shot!", L"What a shot!"}, ChatChannel::All, OpponentTarget::None},
            {L"Great pass!",          {L"Great pass!", L"Lovely pass!"}, ChatChannel::All, OpponentTarget::None},
            {L"Thanks!",              {L"Thanks!", L"Cheers!", L"Ty!"}, ChatChannel::All, OpponentTarget::None},
            {L"No problem.",          {L"No problem.", L"All good.", L"No worries."}, ChatChannel::All, OpponentTarget::None},
            {L"Sorry!",               {L"Sorry!", L"My bad!", L"Apologies!"}, ChatChannel::All, OpponentTarget::None},
            {L"What a save!",         {L"What a save!", L"Great save!"}, ChatChannel::All, OpponentTarget::None},
            {L"Good luck, have fun!", {L"Good luck, have fun!", L"glhf!"}, ChatChannel::All, OpponentTarget::None},
            {L"Well played!",         {L"Well played!", L"Nicely played!", L"wp!"}, ChatChannel::All, OpponentTarget::None},
          }
        },
        {
          L"Callouts",
          {
            {L"I got it!",            {L"I got it!", L"Mine!", L"I'll take it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Defending...",         {L"Defending...", L"Staying back.", L"I'm on defence."}, ChatChannel::Team, OpponentTarget::None},
            {L"Need boost!",          {L"Need boost!", L"Low on boost."}, ChatChannel::Team, OpponentTarget::None},
            {L"Take the shot!",       {L"Take the shot!", L"It's yours!", L"Go for it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Centering!",           {L"Centering!", L"Centering it now!"}, ChatChannel::Team, OpponentTarget::None},
            {L"All yours.",           {L"All yours.", L"Go ahead."}, ChatChannel::Team, OpponentTarget::None},
            {L"Opponent check",       {L"Watch {name}, they're {rank_short}", L"{name} is their highest at {rank_full}", L"{name} ({rank_short}) pushing"}, ChatChannel::Team, OpponentTarget::HighestRanked},
            {L"Good game!",           {L"Good game!", L"gg!", L"Good games!"}, ChatChannel::All, OpponentTarget::None},
          }
        }
      }
    },
    // Profile 1: Ranked - competitive focus with opponent scouting and rank checks
    {
      L"Ranked",
      {
        {
          L"Team Tactics",
          {
            {L"I got it!",            {L"I got it!", L"Mine!", L"I'll take it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Defending...",         {L"Defending...", L"Staying back.", L"In net."}, ChatChannel::Team, OpponentTarget::None},
            {L"Need boost!",          {L"Need boost!", L"Low on boost.", L"Zero boost."}, ChatChannel::Team, OpponentTarget::None},
            {L"Take the shot!",       {L"Take the shot!", L"It's yours!", L"Go for it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Centering!",           {L"Centering!", L"Centering it now!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Faking.",              {L"Faking.", L"Faking it."}, ChatChannel::Team, OpponentTarget::None},
            {L"Rotating back.",       {L"Rotating back.", L"Back on defense."}, ChatChannel::Team, OpponentTarget::None},
            {L"All yours.",           {L"All yours.", L"Go ahead."}, ChatChannel::Team, OpponentTarget::None},
          }
        },
        {
          L"Opponent Intel",
          {
            {L"Highest Rank",         {L"Highest is {name} ({rank_short} / {mmr} MMR)", L"{name} is their carry at {rank_full}", L"Watch {name}, they're {rank_short}"}, ChatChannel::Team, OpponentTarget::HighestRanked},
            {L"Lowest Rank",          {L"Pressure {name}, lowest ranked ({rank_short})", L"Target {name} ({rank_short})", L"{name} is {mmr} MMR, challenge early"}, ChatChannel::Team, OpponentTarget::LowestRanked},
            {L"Opponent 1",           {L"{name} on {platform} ({rank_short}) is challenging", L"{name} committed forward"}, ChatChannel::Team, OpponentTarget::Opponent1},
            {L"Rank Check",           {L"{name}, you're {rank_short} talking like that?", L"{mmr} MMR and that confident is crazy", L"{name} is {rank_full} btw"}, ChatChannel::All, OpponentTarget::HighestRanked},
            {L"MMR Banter",           {L"{mmr} MMR in {playlist} is tough", L"{name} at {mmr} MMR playing like this?"}, ChatChannel::All, OpponentTarget::LowestRanked},
            {L"Opponent GG",          {L"Gg {name}, well played!", L"Well played {name} ({rank_short})!"}, ChatChannel::All, OpponentTarget::HighestRanked},
            {L"Closer",               {L"Let's stay focused. We've got this!", L"Heads up, we can win this."}, ChatChannel::Team, OpponentTarget::None},
            {L"Good game!",           {L"Good game!", L"gg wp!", L"Well played everyone!"}, ChatChannel::All, OpponentTarget::None},
          }
        }
      }
    },
    // Profile 2: Casual - relaxed, friendly, opponent shoutouts
    {
      L"Casual",
      {
        {
          L"Greetings & Hype",
          {
            {L"Good luck!",           {L"Good luck, have fun!", L"glhf!", L"Good luck everyone!"}, ChatChannel::All, OpponentTarget::None},
            {L"Opponent Shoutout",    {L"Glhf {name}!", L"Good luck {name}!", L"Have a great game {name}!"}, ChatChannel::All, OpponentTarget::Opponent1},
            {L"Nice shot!",           {L"Nice shot!", L"Great shot!", L"What a shot!"}, ChatChannel::All, OpponentTarget::None},
            {L"Great pass!",          {L"Great pass!", L"Lovely pass!"}, ChatChannel::All, OpponentTarget::None},
            {L"Thanks!",              {L"Thanks!", L"Cheers!", L"Ty!"}, ChatChannel::All, OpponentTarget::None},
            {L"No problem.",          {L"No problem.", L"All good.", L"No worries."}, ChatChannel::All, OpponentTarget::None},
            {L"What a save!",         {L"What a save!", L"Great save!", L"Close one!"}, ChatChannel::All, OpponentTarget::None},
            {L"Opponent Respect",     {L"Respect the {rank_short} mechanics {name}!", L"Nice moves {name}!", L"Wp {name}!"}, ChatChannel::All, OpponentTarget::HighestRanked},
          }
        },
        {
          L"Casual Callouts",
          {
            {L"I got it!",            {L"I got it!", L"Mine!", L"I'll take it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Defending...",         {L"Defending...", L"Staying back.", L"I'm on defence."}, ChatChannel::Team, OpponentTarget::None},
            {L"Need boost!",          {L"Need boost!", L"Low on boost."}, ChatChannel::Team, OpponentTarget::None},
            {L"Take the shot!",       {L"Take the shot!", L"It's yours!", L"Go for it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Centering!",           {L"Centering!", L"Centering it now!"}, ChatChannel::Team, OpponentTarget::None},
            {L"All yours.",           {L"All yours.", L"Go ahead."}, ChatChannel::Team, OpponentTarget::None},
            {L"One more game?",       {L"Just here for some fun!", L"Chill game, enjoy!"}, ChatChannel::All, OpponentTarget::None},
            {L"Good game!",           {L"Good game!", L"gg!", L"Fun game!"}, ChatChannel::All, OpponentTarget::None},
          }
        }
      }
    },
    // Profile 3: Tournament - bracket awareness, scouting carries, and team clears
    {
      L"Tournament",
      {
        {
          L"Bracket Callouts",
          {
            {L"I got it!",            {L"I got it!", L"Mine!", L"I'll take it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Defending...",         {L"Defending...", L"Staying back.", L"In net."}, ChatChannel::Team, OpponentTarget::None},
            {L"Need boost!",          {L"Need boost!", L"Low on boost.", L"Zero boost."}, ChatChannel::Team, OpponentTarget::None},
            {L"Centering!",           {L"Centering!", L"Centering it now!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Take the shot!",       {L"Take the shot!", L"It's yours!", L"Go for it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Reset & rotate.",      {L"Reset and rotate.", L"Full rotation now.", L"Play it safe."}, ChatChannel::Team, OpponentTarget::None},
            {L"Faking.",              {L"Faking.", L"Faking it."}, ChatChannel::Team, OpponentTarget::None},
            {L"Clear ball!",          {L"Clear it!", L"Big clear needed.", L"Boom it!"}, ChatChannel::Team, OpponentTarget::None},
          }
        },
        {
          L"Opponent Intel",
          {
            {L"Scout Carry",          {L"{name} is their highest seed ({rank_full})", L"{name} has {mmr} MMR, shadow them", L"Watch for {name}'s aerials ({rank_short})"}, ChatChannel::Team, OpponentTarget::HighestRanked},
            {L"Scout Weakness",       {L"{name} is {rank_short} ({mmr} MMR), pressure them", L"Look for {name} on defence"}, ChatChannel::Team, OpponentTarget::LowestRanked},
            {L"Opponent 1",           {L"{name} on {platform} is low on boost", L"Tracking {name}"}, ChatChannel::Team, OpponentTarget::Opponent1},
            {L"Bracket Respect",      {L"Well played {name}, tough match!", L"Respect {name} ({rank_short})", L"Gg {name}!"}, ChatChannel::All, OpponentTarget::HighestRanked},
            {L"What a save!",         {L"What a save!", L"Great save!"}, ChatChannel::All, OpponentTarget::None},
            {L"Nice shot!",           {L"Nice shot!", L"Great shot!"}, ChatChannel::All, OpponentTarget::None},
            {L"Next round",           {L"Good luck in the next round!", L"See you in the bracket!"}, ChatChannel::All, OpponentTarget::None},
            {L"Good tournament",      {L"Good game!", L"gg tournament!", L"Gg wp all!"}, ChatChannel::All, OpponentTarget::None},
          }
        }
      }
    },
    // Profile 4: Funny - banter, light roasts, witty dynamic rank templates
    {
      L"Funny",
      {
        {
          L"Banter",
          {
            {L"Rank check",           {L"{name}, you're {rank_short} talking like that?", L"{mmr} MMR and that confident is crazy", L"{name} is {rank_full} btw"}, ChatChannel::All, OpponentTarget::HighestRanked},
            {L"MMR check",            {L"{mmr} MMR in {playlist} is crazy", L"{name} at {mmr} MMR playing like this?", L"Division {division} gameplay right here"}, ChatChannel::All, OpponentTarget::LowestRanked},
            {L"Opponent 1",           {L"{name} forgot to turn on the monitor", L"Nice try {name}!", L"Calculated touch {name}."}, ChatChannel::All, OpponentTarget::Opponent1},
            {L"Calculated",           {L"Calculated.", L"Calculated. Mostly.", L"Totally intentional."}, ChatChannel::All, OpponentTarget::None},
            {L"What a save!",         {L"What a save!", L"Close one!", L"Almost had it!"}, ChatChannel::All, OpponentTarget::None},
            {L"Faking.",              {L"Faking.", L"Great fake.", L"Masterclass fake."}, ChatChannel::All, OpponentTarget::None},
            {L"Closer",               {L"Calculated. Mostly.", L"Totally intentional."}, ChatChannel::All, OpponentTarget::None},
            {L"Nice bump!",           {L"Nice bump!", L"Thanks for the boost!", L"Demo incoming!"}, ChatChannel::All, OpponentTarget::None},
          }
        },
        {
          L"Reactions",
          {
            {L"My bad",               {L"My bad!", L"Sorry!", L"I panicked."}, ChatChannel::All, OpponentTarget::None},
            {L"No problem",           {L"No problem.", L"All according to plan.", L"We take those."}, ChatChannel::All, OpponentTarget::None},
            {L"Need boost",           {L"Need boost!", L"Zero boost and a dream.", L"Boost over ball always."}, ChatChannel::Team, OpponentTarget::None},
            {L"Take the shot",        {L"Take the shot!", L"I believe in you!", L"Send it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Opponent 2",           {L"{name} is carrying you guys", L"{name} needs a chiropractic appointment"}, ChatChannel::All, OpponentTarget::Opponent2},
            {L"Thanks!",              {L"Thanks!", L"Cheers!", L"Appreciate it!"}, ChatChannel::All, OpponentTarget::None},
            {L"One more?",            {L"One more game?", L"Another one?", L"Run it back?"}, ChatChannel::All, OpponentTarget::None},
            {L"Good game!",           {L"Good game!", L"gg!", L"That was something."}, ChatChannel::All, OpponentTarget::None},
          }
        }
      }
    },
    // Profile 5: Team - tactical communication and team-level opponent tracking
    {
      L"Team",
      {
        {
          L"Team Communications",
          {
            {L"I got it!",            {L"I got it!", L"Mine!", L"I'll take it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Defending...",         {L"Defending...", L"Staying back.", L"I'm on defence."}, ChatChannel::Team, OpponentTarget::None},
            {L"Need boost!",          {L"Need boost!", L"Low on boost.", L"Zero boost."}, ChatChannel::Team, OpponentTarget::None},
            {L"Take the shot!",       {L"Take the shot!", L"It's yours!", L"Go for it!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Centering!",           {L"Centering!", L"Centering it now!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Bumping.",             {L"Bumping.", L"Going for demo.", L"Demoing opponent."}, ChatChannel::Team, OpponentTarget::None},
            {L"Rotating back.",       {L"Let's rotate and keep it simple.", L"Rotate and reset."}, ChatChannel::Team, OpponentTarget::None},
            {L"All yours.",           {L"All yours.", L"Go ahead."}, ChatChannel::Team, OpponentTarget::None},
          }
        },
        {
          L"Opponent Intel",
          {
            {L"Watch Carry",          {L"Watch {name}, highest rank ({rank_short} / {mmr} MMR)", L"{name} is {rank_full}", L"{name} is their primary threat"}, ChatChannel::Team, OpponentTarget::HighestRanked},
            {L"Pressure Low",         {L"Pressure {name} ({rank_short})", L"Force {name} to make touches", L"{name} is lowest ({mmr} MMR)"}, ChatChannel::Team, OpponentTarget::LowestRanked},
            {L"Opponent 1 Tracking",  {L"{name} is out of position", L"{name} has no boost"}, ChatChannel::Team, OpponentTarget::Opponent1},
            {L"Opponent 2 Tracking",  {L"{name} is committing", L"Watch {name} behind"}, ChatChannel::Team, OpponentTarget::Opponent2},
            {L"Opponent 3 Tracking",  {L"{name} is last man back", L"{name} in net"}, ChatChannel::Team, OpponentTarget::Opponent3},
            {L"Team Great Pass",      {L"Great pass!", L"Nice touch!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Team Nice Shot",       {L"Nice shot!", L"Great shot!"}, ChatChannel::Team, OpponentTarget::None},
            {L"Team GG",              {L"Good game team!", L"Great teamwork!", L"Well played us!"}, ChatChannel::Team, OpponentTarget::None},
          }
        }
      }
    }
  };

  for (size_t p = 0; p < 6; ++p) {
    Profile profile;
    profile.id = L"stock-" + std::to_wstring(p + 1);
    profile.name = stockProfiles[p].name;
    profile.wheels.reserve(2);
    uint32_t nextId = 1;
    for (size_t w = 0; w < 2; ++w) {
      QuickChatWheel wheel;
      wheel.name = stockProfiles[p].wheels[w].name;
      wheel.slots.reserve(kRadialSectorCount);
      for (size_t s = 0; s < kRadialSectorCount; ++s) {
        const auto& def = stockProfiles[p].wheels[w].slots[s];
        QuickChatSlot slot;
        slot.id = nextId++;
        slot.name = def.name;
        for (const wchar_t* variant : def.variants)
          if (variant) slot.messages.push_back(variant);
        slot.channel = def.channel;
        slot.opponentTarget = def.target;
        wheel.slots.push_back(std::move(slot));
      }
      profile.wheels.push_back(std::move(wheel));
    }
    profile.nextSlotId = nextId;
    c.profiles.push_back(std::move(profile));
  }
  c.activeProfileId = c.profiles.front().id;
  return c;
}
}  // namespace chatter
