// Chatter - plain configuration data model. No Win32, no logic.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "config/ControllerSkin.h"

namespace chatter {

// Modifier bitmask. Values intentionally match RegisterHotKey's MOD_* flags so the
// hotkey manager can pass them straight through (MOD_ALT 1, MOD_CONTROL 2,
// MOD_SHIFT 4, MOD_WIN 8).
namespace Mod {
enum : uint32_t {
  None = 0,
  Alt = 0x0001,
  Ctrl = 0x0002,
  Shift = 0x0004,
  Win = 0x0008,
};
}

namespace Pad {
enum : uint32_t {
  None = 0,
  DPadUp = 0x0001,
  DPadDown = 0x0002,
  DPadLeft = 0x0004,
  DPadRight = 0x0008,
  Start = 0x0010,       // Menu / Options
  Back = 0x0020,        // View / Share / Select
  LeftThumb = 0x0040,   // LS / L3
  RightThumb = 0x0080,  // RS / R3
  LB = 0x0100,          // Left Bumper / L1
  RB = 0x0200,          // Right Bumper / R1
  LT = 0x0400,          // Left Trigger / L2
  RT = 0x0800,          // Right Trigger / R2
  A = 0x1000,           // A / Cross
  B = 0x2000,           // B / Circle
  X = 0x4000,           // X / Square
  Y = 0x8000,           // Y / Triangle
  Touchpad = 0x010000,  // PS4 / PS5 DualSense Touchpad click
  Guide = 0x020000,     // PS / Xbox / Home button
  Misc1 = 0x040000,     // Mic button / Paddle
};
}  // namespace Pad

// One Windows virtual key per physical button. Persist by button name, not index.
inline constexpr std::array<uint32_t, 19> kMappingButtons{
    Pad::A, Pad::B, Pad::X, Pad::Y, Pad::LB, Pad::RB, Pad::LT, Pad::RT,
    Pad::LeftThumb, Pad::RightThumb, Pad::DPadUp, Pad::DPadDown, Pad::DPadLeft,
    Pad::DPadRight, Pad::Back, Pad::Start, Pad::Guide, Pad::Touchpad, Pad::Misc1};

// What a mapped button does with its key.
enum class MappingMode : uint8_t {
  Hold = 0,    // key is down exactly while the button is held
  Tap = 1,     // every button press sends one key press lasting pressMs
  Toggle = 2,  // one button press holds the key down, the next releases it
  Turbo = 3,   // while held, presses the key for pressMs every intervalMs
};
constexpr int kMappingModeCount = 4;
constexpr int kMinMappingPressMs = 1;
constexpr int kMaxMappingPressMs = 1000;
constexpr int kMaxMappingIntervalMs = 2000;

struct ButtonAction {
  uint8_t     vk = 0;  // 0 = unassigned
  MappingMode mode = MappingMode::Hold;
  uint16_t    pressMs = 10;     // Tap and Turbo
  uint16_t    intervalMs = 50;  // Turbo: start-to-start time, always > pressMs

  bool operator==(const ButtonAction&) const = default;
};
using ButtonMap = std::array<ButtonAction, kMappingButtons.size()>;
// Storage names, indexed by MappingMode.
inline constexpr std::array<const wchar_t*, kMappingModeCount> kMappingModeNames{
    L"hold", L"tap", L"toggle", L"turbo"};
// Keeps durations in range and a Turbo interval strictly longer than its press.
void ClampButtonAction(ButtonAction& action);

enum class InputDevice : uint8_t {
  Keyboard = 0,
  Gamepad = 1,
};

enum class HotkeyKind { Cancel, NextProfile, PrevProfile, RadialMenu };

// Accent palettes. Stored as an int, so existing values keep their slot; new ones append.
enum class AppTheme : int {
  Crimson = 0,
  Violet = 1,
  Emerald = 2,
  Amber = 3,
  Mono = 4,
  Azure = 5,
};
inline constexpr int kAppThemeCount = 6;

struct Hotkey;

struct BindingKey {
  uint64_t value = 0;

  constexpr BindingKey() = default;
  constexpr explicit BindingKey(uint64_t v) : value(v) {}
  constexpr explicit BindingKey(const Hotkey& hk);

  constexpr bool operator==(const BindingKey& other) const = default;
  constexpr auto operator<=>(const BindingKey& other) const = default;
  constexpr explicit operator uint64_t() const { return value; }
  constexpr bool empty() const { return value == 0; }
  constexpr bool valid() const { return value != 0; }
};

struct Hotkey {
  InputDevice device = InputDevice::Keyboard;
  uint32_t    vk = 0;              // For Keyboard/Mouse: virtual-key code.
  uint32_t    mods = 0;            // For Keyboard/Mouse: Mod::* bitmask.
  uint32_t    gamepadButtons = 0;  // For Gamepad: Pad::* bitmask (supports chords).

  constexpr Hotkey() = default;
  constexpr Hotkey(uint32_t v, uint32_t m = Mod::None)
      : device(InputDevice::Keyboard), vk(v), mods(m), gamepadButtons(0) {}
  constexpr Hotkey(InputDevice dev, uint32_t v, uint32_t m, uint32_t pad)
      : device(dev), vk(v), mods(m), gamepadButtons(pad) {}

  constexpr bool isGamepad() const { return device == InputDevice::Gamepad; }
  constexpr bool valid() const {
    return isGamepad() ? (gamepadButtons != 0) : (vk != 0);
  }

  constexpr BindingKey bindingKey() const { return BindingKey(*this); }
  constexpr uint64_t   hash() const { return BindingKey(*this).value; }

  friend constexpr bool operator==(const Hotkey& a, const Hotkey& b) {
    if (a.device != b.device) return false;
    if (a.isGamepad()) return a.gamepadButtons == b.gamepadButtons;
    return a.vk == b.vk && a.mods == b.mods;
  }
  friend constexpr bool operator!=(const Hotkey& a, const Hotkey& b) { return !(a == b); }
};

constexpr BindingKey::BindingKey(const Hotkey& hk) {
  if (!hk.valid()) {
    value = 0;
  } else if (hk.device == InputDevice::Gamepad) {
    // Tag bit 56 set to distinguish gamepad chords from keyboard/mouse bindings.
    value = (uint64_t{1} << 56) | static_cast<uint64_t>(hk.gamepadButtons);
  } else {
    value = (static_cast<uint64_t>(hk.mods) << 16) | static_cast<uint64_t>(hk.vk);
  }
}

enum class ChatChannel : int { All = 0, Team = 1, Party = 2 };

// Optional live opponent used to resolve dynamic quick-chat placeholders. Opponent 1..3
// follow the live Rocket League roster order. Rank-based targets stay unavailable until
// the optional rank provider has returned an MMR for the current playlist.
enum class OpponentTarget : int {
  None = 0,
  Opponent1 = 1,
  Opponent2 = 2,
  Opponent3 = 3,
  LowestRanked = 4,
  HighestRanked = 5,
  Random = 6,  // a random opponent per activation; the preview and the send agree
  LowestScore = 7,
  HighestScore = 8,
  MostShotsNoGoals = 9,
  FewestTouches = 10,
  MostDemos = 11,
  LastScorer = 12,
  LastCrossbar = 13,
  BiggestRankGap = 14,
  WorstAccuracy = 15,
  Count,
};

inline constexpr int kBalancedChatOpenMs = 150;

enum class TimingPreset : int {
  Fast = 0,
  Balanced = 1,
  Compatibility = 2,
  Custom = 3,
};

// How a character is converted into synthetic keyboard input.
enum class TypingMode : int {
  Auto = 0,        // layout-aware virtual key + scancode, Unicode fallback (best for games)
  Unicode = 1,     // always KEYEVENTF_UNICODE
  VirtualKey = 2,  // always layout-mapped virtual keys, unmappable characters are skipped
};

// How a slot picks among its interchangeable message variants.
enum class VariantMode : int {
  Random = 0,        // uniform pick that never repeats the previous line
  ShuffleBag = 1,    // every variant used once per bag, reshuffled when exhausted
  OrderedCycle = 2,  // strict round-robin in authored order
};

// Which analog stick drives radial selection.
enum class RadialStick : int { Right = 0, Left = 1 };

// A slot may pin its own mode; kInheritVariantMode defers to the profile, then the global
// setting. Stored as int so "inherit" is representable without an optional in the JSON.
constexpr int kInheritVariantMode = -1;

// Radial selection tuning. Deadzones are raw SDL axis magnitudes (0..32767) so a legacy
// `radialDeadzone` keeps its exact meaning after migration.
//
// Sector selection is *not* a bare angle division: `hysteresisDeg` is the extra angle the
// stick must travel past a boundary before the highlight leaves the current sector, which
// is what stops a resting thumb from flickering between two sectors. `snapDeg` is the
// assist region around a sector's centre line that overrides hysteresis, so a deliberate
// flick into another sector is still instant.
struct RadialTuning {
  int         enterDeadzone = 8000;  // magnitude that arms a selection
  int         exitDeadzone = 5200;   // magnitude below which the selection releases
  int         hysteresisDeg = 7;     // 0 = raw angle mapping
  int         snapDeg = 12;          // 0 = no assist
  RadialStick stick = RadialStick::Left;

  bool operator==(const RadialTuning&) const = default;
};

// The in-game overlay has its own RGB colors, independent of the app theme.
struct RadialAppearance {
  uint32_t highlight = 0xFF6479;
  uint32_t slices = 0x24282F;
  uint32_t center = 0x14171C;
  uint32_t text = 0xF5F6FA;
  int opacityPercent = 98;
  int textPercent = 100;

  bool operator==(const RadialAppearance&) const = default;
};
inline constexpr int kMinRadialOpacity = 30;
inline constexpr int kMinRadialText = 85;
inline constexpr int kMaxRadialText = 125;
inline constexpr int kMaxRadialOffset = 2000;

// Per-profile radial overrides. Deliberately narrow: only behaviour that genuinely varies
// between play styles is here, and every field is inherited unless its flag is set, so an
// existing profile with no overrides behaves exactly as before.
struct ProfileRadialOverrides {
  bool         overrideTuning = false;
  RadialTuning tuning{};
  bool         overrideScale = false;
  int          scalePercent = 100;
  bool         overridePosition = false;
  int          positionMode = 0;
  int          offsetX = 0;
  int          offsetY = 0;
  bool         overrideStartWheel = false;
  int          startWheel = 0;
  bool         overrideNav = false;
  uint32_t     nextWheelButtons = 0;
  uint32_t     prevWheelButtons = 0;
  bool         overrideVariantMode = false;
  VariantMode  variantMode = VariantMode::ShuffleBag;
};
// Ordered, user-authored rules select a message pool based on the optional live
// opponent and playlist. Every message still requires an explicit radial activation.
// First matching rule wins; the slot's ordinary messages are the fallback.
enum class SmartRuleCondition : int {
  Always = 0, Playlist = 1, RankAvailable = 2, RankUnavailable = 3,
  MmrAtLeast = 4, MmrAtMost = 5, TierAtLeast = 6, TierAtMost = 7,
  ScoreAtMost = 8, ShotsAtLeast = 9, SavesAtMost = 10, TouchesAtMost = 11,
  MoreDemosThanGoals = 12, AccuracyAtMost = 13, CrossbarHitsAtLeast = 14,
  GoalsAtLeast = 15, Count,
};
constexpr int SmartRuleValueMax(SmartRuleCondition condition) {
  switch (condition) {
    case SmartRuleCondition::TierAtLeast:
    case SmartRuleCondition::TierAtMost: return 22;
    case SmartRuleCondition::AccuracyAtMost: return 100;
    default: return 5000;
  }
}
constexpr size_t kMaxSmartChatRules = 8;
constexpr size_t kMaxSmartRuleVariants = 8;
struct SmartChatRule {
  SmartRuleCondition condition = SmartRuleCondition::Always;
  int value = 0;       // Playlist ID, MMR, rank tier or live stat threshold.
  int playlistId = 0;  // Optional additional filter (0 = any known/unknown playlist).
  std::vector<std::wstring> messages;
};

// A quick chat occupies one sector of one radial wheel. Quick chats are intentionally NOT
// individually bindable; the radial menu is the only way to send them, so a profile can
// hold far more messages than a keyboard could ever bind.
//
// A slot carries several interchangeable messages. One is picked per send so repeated use
// does not emit a byte-identical line every time.
struct QuickChatSlot {
  uint32_t                  id = 0;   // stable id, unique inside its profile
  std::wstring              name;
  std::vector<std::wstring> messages;
  ChatChannel               channel = ChatChannel::All;
  bool                      enabled = true;
  // VariantMode, or kInheritVariantMode to follow the profile / global setting.
  int                       variantMode = kInheritVariantMode;
  // When set, placeholders such as {name}, {rank} and {mmr} are resolved from the
  // current opponent roster at preview time. Sending remains entirely user-triggered.
  OpponentTarget            opponentTarget = OpponentTarget::None;
  std::vector<SmartChatRule> smartRules;  // evaluated in order; messages above are fallback

  // First non-empty variant, or an empty string. Used for previews and list rows.
  const std::wstring& primaryMessage() const;
  bool hasMessage() const {
    if (!primaryMessage().empty()) return true;
    for (const auto& rule : smartRules)
      for (const auto& message : rule.messages)
        if (!message.empty()) return true;
    return false;
  }
  size_t              variantCount() const { return messages.size(); }
};

// A radial page. Its index is the page order; a slot's index inside it is its sector.
struct QuickChatWheel {
  std::wstring               name;   // user facing, e.g. "Callouts"
  std::vector<QuickChatSlot> slots;  // at most kRadialSectorCount
};

struct Profile {
  std::wstring                id;    // stable, generated once
  std::wstring                name;
  std::vector<QuickChatWheel> wheels;
  uint32_t                    nextSlotId = 1;
  ProfileRadialOverrides      radial{};
};

struct Settings {
  // --- Rocket League chat keys (never assumed; user editable) ---
  Hotkey allChatKey{0x54 /*T*/, Mod::None};
  Hotkey teamChatKey{0x59 /*Y*/, Mod::None};
  Hotkey partyChatKey{0x55 /*U*/, Mod::None};

  // --- Timing (milliseconds) & Presets ---
  TimingPreset timingPreset = TimingPreset::Balanced;
  int  charDelayMs = 22;          // per character
  int  charJitterPercent = 35;    // +/- variation applied when randomizeTyping
  bool randomizeTyping = true;
  int  chatOpenDelayMs = kBalancedChatOpenMs;
  int  sendDelayMs = 60;          // after the last character, before Enter
  bool adaptiveTyping = true;     // small extra spacing for punctuation / Unicode
  int  focusStabilityMs = 45;     // foreground must remain stable before open/send
  bool retryFailedKeystroke = true; // one guarded retry for a rejected character
  // --- Safety / anti-spam ---
  Hotkey cancelHotkey{0x58 /*X*/, Mod::Ctrl | Mod::Shift};
  Hotkey nextProfileHotkey{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::RB};
  Hotkey prevProfileHotkey{InputDevice::Gamepad, 0, 0, Pad::Back | Pad::LB};
  Hotkey radialHotkey{InputDevice::Gamepad, 0, 0, Pad::LeftThumb};
  bool   enableRadialMenu = true;
  RadialTuning radial{};           // selection tuning (deadzones, hysteresis, stick)
  // Wheel navigation is a *set* of buttons, not a chord: any listed button acts. 0
  // disables that direction. Defaults reproduce the previously hardcoded RB/RT and
  // LB/LT behaviour.
  uint32_t radialNextWheelButtons = Pad::RB | Pad::RT;
  uint32_t radialPrevWheelButtons = Pad::LB | Pad::LT;
  // Optional press-to-send. 0 keeps release-to-send as the only confirmation.
  uint32_t radialConfirmButtons = 0;
  bool     radialShowCooldowns = true;
  bool     favoritesWheel = true;  // adds a page with the most-sent lines after the last wheel
  VariantMode variantMode = VariantMode::ShuffleBag;
  // Subtle haptics, off by default: rumble must never be a prerequisite for input.
  bool     rumbleEnabled = false;
  int      rumbleStrengthPercent = 45;
  int    radialScalePercent = 100; // 60% to 200% (default 100)
  int    radialPositionMode = 0;   // 0 = Center, 1 = Top-Center, 2 = Bottom-Center, 3 = Left, 4 = Right, 5 = Custom
  int    radialOffsetX = 0;        // pixels from the selected anchor
  int    radialOffsetY = 0;
  RadialAppearance radialAppearance{};
  std::array<std::optional<RadialAppearance>, 3> radialPresets{};
  int    globalCooldownMs = 600;
  int    perMessageCooldownMs = 1500;
  bool   queueMessages = false;   // disabled by default, on purpose
  int    maxQueueLength = 3;
  int    maxMessageLength = 180;
  bool   requireForeground = true;

  // --- Behaviour ---
  bool       mappingsEnabled = false;
  ButtonMap  buttonMap{};
  bool       quickChatEnabled = true;   // master switch
  bool       compareOwnMmr = false;     // opt in to looking up our own MMR for comparisons
  // Opt-in: after a matchmade match ends, press Rocket League's Post Match Requeue key once.
  bool       autoQueue = false;
  Hotkey     autoQueueKey{0x09 /*Tab*/, Mod::None};  // keyboard only; Rocket League's default
  int        autoQueueDelayMs = 2000;
  bool       startWithWindows = false;
  bool       startMinimized = false;
  bool       minimizeToTray = true;
  bool       notifyOnSend = false;
  TypingMode typingMode = TypingMode::Auto;
  bool       closeToTray = false;
  int          controllerNamingStyle = 0; // 0 = Auto/Xbox, 1 = PlayStation
  std::array<ControllerSkin, 2> controllerSkins{{{0, kXboxColors}, {0, kPlayStationColors}}};
  std::array<std::vector<SavedControllerSkin>, 2> savedControllerSkins;
  std::vector<uint32_t> favoriteSkinColors;
  std::vector<uint32_t> recentSkinColors;
  bool         controllerOverlayEnabled = false;
  int          controllerOverlayScale = 100;
  // Position in ten-thousandths of the available travel, independent of game resolution.
  int          controllerOverlayX = 300;
  int          controllerOverlayY = 9500;
  std::wstring preferredController = L"auto"; // "auto" or specific device name
  AppTheme     appTheme = AppTheme::Crimson;
  int          surfaceTheme = 0;  // Bindly dark, Midnight, Graphite, Light
  int          customAccent = -1; // -1 keeps the selected preset
  bool         reduceMotion = false;

  // --- Window & session state ---
  int  windowX = -1;
  int  windowY = -1;
  int  windowWidth = 1040;
  int  windowHeight = 700;
  bool windowMaximized = false;
  bool firstRun = false;
  bool autoCheckUpdates = true;
  // --- Game detection ---
  std::wstring processName = L"RocketLeague.exe";
  int          detectIntervalMs = 1000;   // window rescan throttle, also UI status refresh

  // --- Diagnostics ---
  bool logToFile = true;
  int  logLevel = 2;  // LogLevel::Info
};

inline constexpr size_t kCommunityRecentLimit = 24;

// 8 sectors per radial wheel page.
constexpr size_t kRadialSectorCount = 8;

// How often each slot of one profile was sent, and which slots fill the Favorites wheel.
// A slot keeps its sector until a more-used one replaces it, so aiming stays muscle memory.
struct FavoriteSends {
  std::map<uint32_t, uint32_t> counts;                 // slot id -> live sends
  std::array<uint32_t, kRadialSectorCount> sectors{};  // slot ids, 0 = empty
};
// The wheel stays hidden until it has enough on it to be worth a page.
constexpr size_t kMinFavorites = 3;

struct Config {
  int                  version = 1;
  Settings             settings;
  std::vector<Profile> profiles;
  std::wstring         activeProfileId;
  // Library metadata belongs to this configuration, never to an exported pack.
  std::set<std::wstring> favoriteProfileIds;
  std::set<int64_t> communityFavorites;
  std::map<int64_t, std::wstring> communityProfiles;
  std::map<int64_t, std::wstring> communityPackDigests;  // Original downloads, not edited profiles.
  std::vector<int64_t> communityRecent;  // Most recent install first.
  std::map<std::wstring, FavoriteSends> favoriteSends;  // by profile id
};

const wchar_t* ChannelShortName(ChatChannel c);   // "All" / "Team" / "Party"
const wchar_t* ChannelDisplayName(ChatChannel c); // "All Chat" / "Team Chat" / "Party Chat"
const wchar_t* TypingModeName(TypingMode m);
const wchar_t* VariantModeName(VariantMode m);
const wchar_t* OpponentTargetName(OpponentTarget target);
const wchar_t* RadialStickName(RadialStick s);

// --- radial setting resolution -------------------------------------------------------
// A profile overrides only what it opted into; everything else falls through to the
// global settings. Centralised so no consumer re-implements the precedence.
RadialTuning ResolveRadialTuning(const Settings& s, const Profile* profile);
int          ResolveRadialScalePercent(const Settings& s, const Profile* profile);
int          ResolveRadialPositionMode(const Settings& s, const Profile* profile);
int          ResolveRadialOffsetX(const Settings& s, const Profile* profile);
int          ResolveRadialOffsetY(const Settings& s, const Profile* profile);
int          ResolveRadialStartWheel(const Settings& s, const Profile* profile);
uint32_t     ResolveRadialNextButtons(const Settings& s, const Profile* profile);
uint32_t     ResolveRadialPrevButtons(const Settings& s, const Profile* profile);
// Slot override, then profile override, then the global default.
VariantMode  ResolveVariantMode(const Settings& s, const Profile* profile,
                                const QuickChatSlot* slot);

// Upper bound on interchangeable messages per slot. Generous, but bounded so a corrupt
// config cannot allocate without limit.
constexpr size_t kMaxMessageVariants = 12;

// Selection policy for message variants, kept pure so it is testable without sending.
// `candidates` are indices into a slot's message list and must be non-empty. `roll` is an
// externally supplied random number; `previous` is the last index this slot sent, or
// kNoPreviousVariant. Returns a candidate, avoiding `previous` whenever an alternative
// exists: repeating a line verbatim is what makes an external chat tool obvious.
constexpr size_t kNoPreviousVariant = static_cast<size_t>(-1);
size_t PickMessageVariant(const std::vector<size_t>& candidates, size_t previous, size_t roll);

// "Up", "Up-Right", ... for a sector index. Empty for out-of-range input.
std::wstring RadialSectorName(size_t sector);
// "Callouts · Up" — where a slot sits, using the wheel's own name.
std::wstring RadialPositionLabel(const QuickChatWheel& wheel, size_t sector);
// Default page name for a newly created or migrated wheel ("Wheel 3").
std::wstring DefaultWheelName(size_t wheelIndex);

// Total slots across every wheel.
size_t ProfileSlotCount(const Profile& profile);
QuickChatSlot*       FindProfileSlot(Profile& profile, uint32_t slotId);
const QuickChatSlot* FindProfileSlot(const Profile& profile, uint32_t slotId);

// Where a slot lives. `found` is false when the id is unknown.
struct SlotLocation {
  bool   found = false;
  size_t wheel = 0;
  size_t sector = 0;
};
SlotLocation LocateProfileSlot(const Profile& profile, uint32_t slotId);

void RecordFavorite(FavoriteSends& favorites, const Profile& profile, uint32_t slotId);
// Slot ids by sector for the Favorites wheel, or all zero while there is nothing to show.
std::array<uint32_t, kRadialSectorCount> FavoriteSectors(const Config& config, const Profile& profile);

// Builds the stock configuration: six profiles (Default, Ranked, Casual, Tournament,
// Funny, Team), the first one populated with two ready-to-edit radial wheels.
Config MakeDefaultConfig();

// 16 stock slots across two wheels, but nothing in the code assumes it: wheels and slots
// are dynamic vectors and the UI grows with them.
constexpr int kDefaultSlotCount = 16;
}  // namespace chatter

template <>
struct std::hash<chatter::BindingKey> {
  size_t operator()(const chatter::BindingKey& k) const noexcept {
    return std::hash<uint64_t>{}(k.value);
  }
};
