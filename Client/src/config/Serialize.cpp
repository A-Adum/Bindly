#include "config/Serialize.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>
#include "core/StringUtil.h"
#include "input/KeyNames.h"

namespace chatter {
namespace {
using json::Value;
void Read(const Value& v, const wchar_t* key, bool& out) { if (v[key].isBool()) out = v[key].asBool(); }
void Read(const Value& v, const wchar_t* key, int& out) {
  if (!v[key].isNumber()) return;
  const double n = v[key].asDouble();
  if (std::isfinite(n)) out = static_cast<int>(std::clamp(n, static_cast<double>(INT32_MIN), static_cast<double>(INT32_MAX)));
}
void Read(const Value& v, const wchar_t* key, std::wstring& out) { if (v[key].isString()) out = v[key].asString(); }
void Read(const Value& v, const wchar_t* key, Hotkey& out) { if (v.has(key)) FromJson(v[key], out); }

template <typename Enum>
Enum ReadEnum(const Value& value, Enum fallback) {
  if (!value.isNumber()) return fallback;
  const double n = value.asDouble();
  if (n >= 0 && n < static_cast<int>(Enum::Count) && std::floor(n) == n)
    return static_cast<Enum>(static_cast<int>(n));
  return fallback;
}

void ClampRuleValues(SmartChatRule& rule) {
  rule.value = std::clamp(rule.value, 0, SmartRuleValueMax(rule.condition));
  rule.playlistId = std::clamp(rule.playlistId, 0, 1024);
}

struct SkinField {
  const wchar_t* key;
  uint32_t ControllerColors::* member;
};
constexpr SkinField kSkinFields[] = {
    {L"shell", &ControllerColors::shell}, {L"fade", &ControllerColors::fade},
    {L"trim", &ControllerColors::trim}, {L"buttons", &ControllerColors::buttons},
    {L"sticks", &ControllerColors::sticks}, {L"shoulders", &ControllerColors::shoulders},
    {L"center", &ControllerColors::center}, {L"lights", &ControllerColors::lights},
    {L"live", &ControllerColors::live}, {L"selected", &ControllerColors::selected}};

bool ReadRgb(const Value& value, uint32_t& color) {
  if (!value.isNumber()) return false;
  const double rgb = value.asDouble();
  if (!(rgb >= 0 && rgb <= 0xFFFFFF && std::floor(rgb) == rgb)) return false;
  color = static_cast<uint32_t>(rgb);
  return true;
}

Value SkinToJson(const ControllerSkin& skin) {
  auto v = Value::Object();
  v.set(L"preset", Value(skin.preset));
  for (const auto& field : kSkinFields)
    v.set(field.key, Value(static_cast<int>(skin.custom.*field.member)));
  v.set(L"classicIcons", Value(skin.custom.classicIcons));
  v.set(L"design", Value(static_cast<int>(skin.custom.design)));
  v.set(L"effect", Value(static_cast<int>(skin.effect)));
  v.set(L"effectSpeed", Value(skin.effectSpeed));
  return v;
}

void SkinFromJson(const Value& v, ControllerSkin& skin) {
  if (!v.isObject()) return;
  Read(v, L"preset", skin.preset);
  if (skin.preset < -1 || skin.preset > static_cast<int>(std::size(kControllerFinishes))) skin.preset = 0;
  for (const auto& field : kSkinFields) ReadRgb(v[field.key], skin.custom.*field.member);
  Read(v, L"classicIcons", skin.custom.classicIcons);
  int design = 0;
  Read(v, L"design", design);
  skin.custom.design = design >= 0 && design < static_cast<int>(ShellDesign::Count)
      ? static_cast<ShellDesign>(design) : ShellDesign::Clean;
  int effect = 0;
  Read(v, L"effect", effect);
  skin.effect = effect >= 0 && effect < static_cast<int>(SkinEffect::Count)
      ? static_cast<SkinEffect>(effect) : SkinEffect::None;
  Read(v, L"effectSpeed", skin.effectSpeed);
  if (skin.effectSpeed < 0 || skin.effectSpeed >= static_cast<int>(std::size(kSkinEffectRates))) skin.effectSpeed = 1;
}

uint32_t ReadId(const Value& v, uint32_t fallback) {
  if (!v.isNumber()) return fallback;
  const double n = v.asDouble();
  return std::isfinite(n) && n >= 1 && n <= UINT32_MAX && std::floor(n) == n ? static_cast<uint32_t>(n) : fallback;
}
void BoundText(std::wstring& text, size_t length) {
  if (text.size() > length) {
    size_t end = length;
    if (end && IsHighSurrogate(text[end - 1])) --end;
    text.resize(end);
  }
}

constexpr struct {
  const wchar_t* key;
  uint32_t RadialAppearance::* value;
} kWheelColors[] = {
    {L"highlight", &RadialAppearance::highlight}, {L"slices", &RadialAppearance::slices},
    {L"center", &RadialAppearance::center}, {L"text", &RadialAppearance::text}};

Value AppearanceToJson(const RadialAppearance& style) {
  auto v = Value::Object();
  for (const auto& field : kWheelColors)
    v.set(field.key, Value(static_cast<int>(style.*field.value)));
  v.set(L"opacityPercent", Value(style.opacityPercent));
  v.set(L"textPercent", Value(style.textPercent));
  return v;
}

void AppearanceFromJson(const Value& v, RadialAppearance& style) {
  if (!v.isObject()) return;
  for (const auto& field : kWheelColors) {
    const double rgb = v[field.key].asDouble(-1);
    if (rgb >= 0 && rgb <= 0xFFFFFF && std::floor(rgb) == rgb)
      style.*field.value = static_cast<uint32_t>(rgb);
  }
  Read(v, L"opacityPercent", style.opacityPercent);
  Read(v, L"textPercent", style.textPercent);
}

void ClampAppearance(RadialAppearance& style) {
  for (const auto& field : kWheelColors)
    if (style.*field.value > 0xFFFFFF) style.*field.value = RadialAppearance{}.*field.value;
  style.opacityPercent = std::clamp(style.opacityPercent, kMinRadialOpacity, 100);
  style.textPercent = std::clamp(style.textPercent, kMinRadialText, kMaxRadialText);
}

Value SavedSkinsToJson(const std::vector<SavedControllerSkin>& saved) {
  auto list = Value::Array();
  for (const auto& entry : saved) {
    auto v = SkinToJson(entry.skin);
    v.set(L"name", Value(entry.name));
    list.push(std::move(v));
  }
  return list;
}

void SavedSkinsFromJson(const Value& v, std::vector<SavedControllerSkin>& saved, const ControllerColors& factory) {
  if (!v.isArray()) return;
  saved.clear();
  for (const auto& entry : v.items()) {
    if (saved.size() == kMaxControllerSkins) break;
    if (!entry.isObject() || !entry[L"name"].isString()) continue;
    auto name = Trim(SanitizeMessage(entry[L"name"].asString()));
    BoundText(name, kMaxSkinName);
    if (name.empty() || std::any_of(saved.begin(), saved.end(),
        [&](const auto& item) { return IEquals(item.name, name); })) continue;
    ControllerSkin skin{-1, factory};
    SkinFromJson(entry, skin);
    skin.preset = -1;
    saved.push_back({std::move(name), skin});
  }
}

Value SwatchesToJson(const std::vector<uint32_t>& colors) {
  auto list = Value::Array();
  for (const auto color : colors) list.push(Value(static_cast<int>(color)));
  return list;
}

void SwatchesFromJson(const Value& v, std::vector<uint32_t>& colors) {
  if (!v.isArray()) return;
  colors.clear();
  for (const auto& entry : v.items()) {
    if (colors.size() == kSkinSwatchCount) break;
    uint32_t color;
    if (ReadRgb(entry, color) && std::find(colors.begin(), colors.end(), color) == colors.end())
      colors.push_back(color);
  }
}

// Radial tuning is shared by the global settings block and by per-profile overrides, so
// it round-trips through one pair of helpers rather than two copies of the field list.
Value TuningToJson(const RadialTuning& t) {
  auto v = Value::Object();
  v.set(L"enterDeadzone", Value(t.enterDeadzone));
  v.set(L"exitDeadzone", Value(t.exitDeadzone));
  v.set(L"hysteresisDeg", Value(t.hysteresisDeg));
  v.set(L"snapDeg", Value(t.snapDeg));
  v.set(L"stick", Value(static_cast<int>(t.stick)));
  return v;
}
void TuningFromJson(const Value& v, RadialTuning& t) {
  if (!v.isObject()) return;
  Read(v, L"enterDeadzone", t.enterDeadzone);
  Read(v, L"exitDeadzone", t.exitDeadzone);
  Read(v, L"hysteresisDeg", t.hysteresisDeg);
  Read(v, L"snapDeg", t.snapDeg);
  int stick = static_cast<int>(t.stick);
  Read(v, L"stick", stick);
  t.stick = stick == 1 ? RadialStick::Left : RadialStick::Right;
  ClampRadialTuning(t);
}
// Button *sets* (wheel navigation, confirm) reuse the gamepad chord storage format, so a
// config file stays human-readable and the existing KeyNames parser is the only parser.
Value ButtonSetToJson(uint32_t buttons) {
  return Value(GamepadButtonStorage(buttons));
}
void ButtonSetFromJson(const Value& v, uint32_t& out) {
  if (!v.isString()) return;
  out = GamepadButtonsFromStorage(v.asString());
}
}
Value ToJson(const Hotkey& hk) { return Value(HotkeyStorage(hk)); }
Value ToJson(const QuickChatSlot& slot) {
  auto v = Value::Object();
  v.set(L"id", Value(static_cast<double>(slot.id)));
  v.set(L"name", Value(slot.name));
  auto messages = Value::Array();
  for (const auto& message : slot.messages) messages.push(Value(message));
  v.set(L"messages", std::move(messages));
  v.set(L"channel", Value(static_cast<int>(slot.channel)));
  v.set(L"enabled", Value(slot.enabled));
  // kInheritVariantMode is the common case; omitting it keeps configs small and makes a
  // per-slot override visible when reading the file.
  if (slot.variantMode >= 0) v.set(L"variantMode", Value(slot.variantMode));
  if (slot.opponentTarget != OpponentTarget::None)
    v.set(L"opponentTarget", Value(static_cast<int>(slot.opponentTarget)));
  if (!slot.smartRules.empty()) {
    auto rules = Value::Array();
    for (const auto& rule : slot.smartRules) {
      auto r = Value::Object();
      r.set(L"condition", Value(static_cast<int>(rule.condition)));
      r.set(L"value", Value(rule.value));
      if (rule.playlistId) r.set(L"playlistId", Value(rule.playlistId));
      auto variants = Value::Array();
      for (const auto& message : rule.messages) variants.push(Value(message));
      r.set(L"messages", std::move(variants));
      rules.push(std::move(r));
    }
    v.set(L"smartRules", std::move(rules));
  }
  return v;
}
Value ToJson(const QuickChatWheel& wheel) {
  auto v = Value::Object();
  v.set(L"name", Value(wheel.name));
  auto slots = Value::Array();
  for (const auto& slot : wheel.slots) slots.push(ToJson(slot));
  v.set(L"slots", std::move(slots));
  return v;
}
Value ToJsonStandalone(const QuickChatWheel& wheel) {
  auto v = Value::Object();
  v.set(L"kind", Value(L"chatter.wheel")); v.set(L"version", Value(1));
  v.set(L"name", Value(wheel.name));
  auto slots = Value::Array();
  for (const auto& slot : wheel.slots) slots.push(ToJson(slot));
  v.set(L"slots", std::move(slots));
  return v;
}
Value ToJson(const Profile& profile) {
  auto v = Value::Object();
  v.set(L"kind", Value(L"chatter.profile")); v.set(L"version", Value(2));
  v.set(L"id", Value(profile.id)); v.set(L"name", Value(profile.name));
  v.set(L"nextSlotId", Value(static_cast<double>(profile.nextSlotId)));
  auto wheels = Value::Array();
  for (const auto& wheel : profile.wheels) wheels.push(ToJson(wheel));
  v.set(L"wheels", std::move(wheels));
  const auto& r = profile.radial;
  auto radial = Value::Object();
  radial.set(L"overrideTuning", Value(r.overrideTuning));
  radial.set(L"tuning", TuningToJson(r.tuning));
  radial.set(L"overrideScale", Value(r.overrideScale));
  radial.set(L"scalePercent", Value(r.scalePercent));
  radial.set(L"overridePosition", Value(r.overridePosition));
  radial.set(L"positionMode", Value(r.positionMode));
  radial.set(L"offsetX", Value(r.offsetX));
  radial.set(L"offsetY", Value(r.offsetY));
  radial.set(L"overrideStartWheel", Value(r.overrideStartWheel));
  radial.set(L"startWheel", Value(r.startWheel));
  radial.set(L"overrideNav", Value(r.overrideNav));
  radial.set(L"nextWheelButtons", ButtonSetToJson(r.nextWheelButtons));
  radial.set(L"prevWheelButtons", ButtonSetToJson(r.prevWheelButtons));
  radial.set(L"overrideVariantMode", Value(r.overrideVariantMode));
  radial.set(L"variantMode", Value(static_cast<int>(r.variantMode)));
  v.set(L"radial", std::move(radial));
  return v;
}
Value ToJson(const Settings& settings) {
  Settings s = settings;
  ClampSettings(s);
  auto v = Value::Object();
  v.set(L"allChatKey", ToJson(s.allChatKey)); v.set(L"teamChatKey", ToJson(s.teamChatKey));
  v.set(L"partyChatKey", ToJson(s.partyChatKey)); v.set(L"cancelHotkey", ToJson(s.cancelHotkey));
  v.set(L"nextProfileHotkey", ToJson(s.nextProfileHotkey));
  v.set(L"prevProfileHotkey", ToJson(s.prevProfileHotkey));
  v.set(L"radialHotkey", ToJson(s.radialHotkey));
  v.set(L"enableRadialMenu", Value(s.enableRadialMenu));
  v.set(L"radial", TuningToJson(s.radial));
  v.set(L"radialNextWheelButtons", ButtonSetToJson(s.radialNextWheelButtons));
  v.set(L"radialPrevWheelButtons", ButtonSetToJson(s.radialPrevWheelButtons));
  v.set(L"radialConfirmButtons", ButtonSetToJson(s.radialConfirmButtons));
  v.set(L"radialShowCooldowns", Value(s.radialShowCooldowns));
  v.set(L"favoritesWheel", Value(s.favoritesWheel));
  v.set(L"variantMode", Value(static_cast<int>(s.variantMode)));
  v.set(L"rumbleEnabled", Value(s.rumbleEnabled));
  v.set(L"rumbleStrengthPercent", Value(s.rumbleStrengthPercent));
  v.set(L"radialScalePercent", Value(s.radialScalePercent));
  v.set(L"radialPositionMode", Value(s.radialPositionMode));
  v.set(L"radialOffsetX", Value(s.radialOffsetX));
  v.set(L"radialOffsetY", Value(s.radialOffsetY));
  v.set(L"radialAppearance", AppearanceToJson(s.radialAppearance));
  auto presets = Value::Array();
  for (const auto& preset : s.radialPresets)
    presets.push(preset ? AppearanceToJson(*preset) : Value{});
  v.set(L"radialPresets", std::move(presets));
  v.set(L"timingPreset", Value(static_cast<int>(s.timingPreset)));
  v.set(L"charDelayMs", Value(s.charDelayMs)); v.set(L"charJitterPercent", Value(s.charJitterPercent));
  v.set(L"randomizeTyping", Value(s.randomizeTyping)); v.set(L"chatOpenDelayMs", Value(s.chatOpenDelayMs));
  v.set(L"sendDelayMs", Value(s.sendDelayMs));
  v.set(L"adaptiveTyping", Value(s.adaptiveTyping));
  v.set(L"focusStabilityMs", Value(s.focusStabilityMs));
  v.set(L"retryFailedKeystroke", Value(s.retryFailedKeystroke));
  v.set(L"globalCooldownMs", Value(s.globalCooldownMs));
  v.set(L"perMessageCooldownMs", Value(s.perMessageCooldownMs)); v.set(L"queueMessages", Value(s.queueMessages));
  v.set(L"maxQueueLength", Value(s.maxQueueLength)); v.set(L"maxMessageLength", Value(s.maxMessageLength));
  v.set(L"requireForeground", Value(true)); v.set(L"quickChatEnabled", Value(s.quickChatEnabled));
  v.set(L"compareOwnMmr", Value(s.compareOwnMmr));
  v.set(L"autoQueue", Value(s.autoQueue)); v.set(L"autoQueueKey", ToJson(s.autoQueueKey));
  v.set(L"autoQueueDelayMs", Value(s.autoQueueDelayMs));
  v.set(L"startWithWindows", Value(s.startWithWindows)); v.set(L"startMinimized", Value(s.startMinimized));
  v.set(L"minimizeToTray", Value(s.minimizeToTray)); v.set(L"notifyOnSend", Value(s.notifyOnSend));
  v.set(L"typingMode", Value(static_cast<int>(s.typingMode))); v.set(L"processName", Value(L"RocketLeague.exe"));
  v.set(L"detectIntervalMs", Value(s.detectIntervalMs)); v.set(L"logToFile", Value(s.logToFile));
  v.set(L"logLevel", Value(s.logLevel));
  v.set(L"closeToTray", Value(s.closeToTray));
  v.set(L"controllerNamingStyle", Value(s.controllerNamingStyle));
  v.set(L"xboxSkin", SkinToJson(s.controllerSkins[0]));
  v.set(L"playStationSkin", SkinToJson(s.controllerSkins[1]));
  v.set(L"savedXboxSkins", SavedSkinsToJson(s.savedControllerSkins[0]));
  v.set(L"savedPlayStationSkins", SavedSkinsToJson(s.savedControllerSkins[1]));
  v.set(L"favoriteSkinColors", SwatchesToJson(s.favoriteSkinColors));
  v.set(L"recentSkinColors", SwatchesToJson(s.recentSkinColors));
  v.set(L"controllerOverlayEnabled", Value(s.controllerOverlayEnabled));
  v.set(L"controllerOverlayScale", Value(s.controllerOverlayScale));
  v.set(L"controllerOverlayX", Value(s.controllerOverlayX));
  v.set(L"controllerOverlayY", Value(s.controllerOverlayY));
  v.set(L"preferredController", Value(s.preferredController));
  v.set(L"mappingsEnabled", Value(s.mappingsEnabled));
  auto mappings = Value::Object();
  for (size_t i = 0; i < s.buttonMap.size(); ++i) {
    const auto& action = s.buttonMap[i];
    if (!action.vk) continue;
    // A plain hold keeps the compact "BUTTON": "KEY" form older configs use.
    if (action.mode == MappingMode::Hold) {
      mappings.set(GamepadButtonStorage(kMappingButtons[i]), Value(VkStorageName(action.vk)));
      continue;
    }
    auto entry = Value::Object();
    entry.set(L"key", Value(VkStorageName(action.vk)));
    entry.set(L"mode", Value(kMappingModeNames[static_cast<size_t>(action.mode)]));
    entry.set(L"pressMs", Value(static_cast<int>(action.pressMs)));
    if (action.mode == MappingMode::Turbo) entry.set(L"intervalMs", Value(static_cast<int>(action.intervalMs)));
    mappings.set(GamepadButtonStorage(kMappingButtons[i]), std::move(entry));
  }
  v.set(L"buttonMap", std::move(mappings));
  v.set(L"appTheme", Value(static_cast<int>(s.appTheme)));
  v.set(L"surfaceTheme", Value(s.surfaceTheme));
  v.set(L"customAccent", Value(s.customAccent));
  v.set(L"reduceMotion", Value(s.reduceMotion));
  v.set(L"windowX", Value(s.windowX)); v.set(L"windowY", Value(s.windowY));
  v.set(L"windowWidth", Value(s.windowWidth)); v.set(L"windowHeight", Value(s.windowHeight));
  v.set(L"windowMaximized", Value(s.windowMaximized));
  v.set(L"firstRun", Value(s.firstRun));
  v.set(L"autoCheckUpdates", Value(s.autoCheckUpdates));
  return v;
}
Value ToJson(const Config& config) {
  auto v = Value::Object();
  v.set(L"kind", Value(L"chatter.config")); v.set(L"version", Value(config.version));
  v.set(L"settings", ToJson(config.settings)); v.set(L"activeProfileId", Value(config.activeProfileId));
  auto favoriteProfiles = Value::Array();
  for (const auto& id : config.favoriteProfileIds) favoriteProfiles.push(Value(id));
  v.set(L"favoriteProfileIds", std::move(favoriteProfiles));
  auto profiles = Value::Array();
  for (const auto& profile : config.profiles) profiles.push(ToJson(profile));
  v.set(L"profiles", std::move(profiles));
  auto favorites = Value::Array();
  for (auto id : config.communityFavorites) favorites.push(Value(static_cast<double>(id)));
  v.set(L"communityFavorites", std::move(favorites));
  auto installs = Value::Array();
  for (const auto& [id, profile] : config.communityProfiles) {
    auto item = Value::Object();
    item.set(L"id", Value(static_cast<double>(id)));
    item.set(L"profile", Value(profile));
    if (const auto it = config.communityPackDigests.find(id); it != config.communityPackDigests.end())
      item.set(L"sha256", Value(it->second));
    installs.push(std::move(item));
  }
  v.set(L"communityProfiles", std::move(installs));
  auto recent = Value::Array();
  for (auto id : config.communityRecent) recent.push(Value(static_cast<double>(id)));
  v.set(L"communityRecent", std::move(recent));
  auto sends = Value::Array();
  for (const auto& [profile, favorite] : config.favoriteSends) {
    auto item = Value::Object();
    item.set(L"profile", Value(profile));
    auto slots = Value::Array();
    for (const auto& [id, count] : favorite.counts) {
      auto slot = Value::Object();
      slot.set(L"id", Value(static_cast<double>(id)));
      slot.set(L"count", Value(static_cast<double>(count)));
      const auto sector = std::find(favorite.sectors.begin(), favorite.sectors.end(), id);
      if (sector != favorite.sectors.end())
        slot.set(L"sector", Value(static_cast<int>(sector - favorite.sectors.begin())));
      slots.push(std::move(slot));
    }
    item.set(L"slots", std::move(slots));
    sends.push(std::move(item));
  }
  v.set(L"favoriteSends", std::move(sends));
  return v;
}
void FromJson(const Value& v, Hotkey& out) {
  if (!v.isString()) return;
  out = HotkeyFromStorage(v.asString());
  if (!ValidateHotkey(out).empty()) out = {};
}
bool FromJson(const Value& v, QuickChatSlot& out) {
  if (!v.isObject()) return false;
  out.id = ReadId(v[L"id"], out.id);
  Read(v,L"name",out.name);
  Read(v,L"enabled",out.enabled);
  // Slots used to hold a single "message" string; they now hold interchangeable variants.
  // Legacy configs also carry a per-slot "bind", which is radial-only now and ignored.
  if (v.has(L"messages") && v[L"messages"].isArray()) {
    out.messages.clear();
    for (const auto& item : v[L"messages"].items())
      if (item.isString()) out.messages.push_back(item.asString());
  } else if (v.has(L"message")) {
    std::wstring single;
    Read(v,L"message",single);
    out.messages.assign(1, single);
  }
  // Absent means "inherit"; any out-of-range stored value degrades to inherit rather
  // than to an arbitrary mode.
  int slotVariant = out.variantMode;
  Read(v,L"variantMode",slotVariant);
  out.variantMode = (slotVariant >= 0 && slotVariant <= 2) ? slotVariant : kInheritVariantMode;
  out.opponentTarget = ReadEnum(v[L"opponentTarget"], OpponentTarget::None);
  out.smartRules.clear();
  if (v[L"smartRules"].isArray()) {
    for (const auto& entry : v[L"smartRules"].items()) {
      if (!entry.isObject() || out.smartRules.size() >= kMaxSmartChatRules) continue;
      SmartChatRule rule;
      rule.condition = ReadEnum(entry[L"condition"], SmartRuleCondition::Count);
      if (rule.condition == SmartRuleCondition::Count) continue;
      Read(entry, L"value", rule.value);
      Read(entry, L"playlistId", rule.playlistId);
      ClampRuleValues(rule);
      if (entry[L"messages"].isArray()) {
        for (const auto& text : entry[L"messages"].items()) {
          if (text.isString() && rule.messages.size() < kMaxSmartRuleVariants)
            rule.messages.push_back(text.asString());
        }
      }
      out.smartRules.push_back(std::move(rule));
    }
  }
  int channel = static_cast<int>(out.channel); Read(v,L"channel",channel);
  out.channel = channel >= 0 && channel <= 2 ? static_cast<ChatChannel>(channel) : ChatChannel::All;
  return true;
}
bool FromJson(const Value& v, QuickChatWheel& out) {
  if (!v.isObject() || (v.has(L"slots") && !v[L"slots"].isArray())) return false;
  Read(v,L"name",out.name);
  if (v.has(L"slots")) {
    out.slots.clear();
    out.slots.reserve(v[L"slots"].size());
    for (const auto& value : v[L"slots"].items()) {
      QuickChatSlot slot;
      if (!FromJson(value,slot)) return false;
      out.slots.push_back(std::move(slot));
    }
  }
  return true;
}
bool FromJsonStandalone(const Value& v, QuickChatWheel& out) {
  // A wheel written by ToJsonStandalone, or a bare {"name":...,"slots":[...]} object a
  // user hand-wrote. Anything that declares itself as another kind of document is not a
  // wheel and must not be read as an empty one.
  if (!v.isObject() || (v.has(L"kind") && v[L"kind"].asString() != L"chatter.wheel")) return false;
  return FromJson(v, out);
}
bool FromJson(const Value& v, Profile& out) {
  if (!v.isObject() || (v.has(L"kind") && v[L"kind"].asString() != L"chatter.profile")) return false;
  if (v.has(L"wheels") && !v[L"wheels"].isArray()) return false;
  if (v.has(L"slots") && !v[L"slots"].isArray()) return false;
  Profile parsed = out;
  Read(v,L"id",parsed.id); Read(v,L"name",parsed.name);
  parsed.nextSlotId = ReadId(v[L"nextSlotId"], parsed.nextSlotId);
  if (v.has(L"radial") && v[L"radial"].isObject()) {
    const auto& r = v[L"radial"];
    auto& target = parsed.radial;
    Read(r,L"overrideTuning",target.overrideTuning);
    TuningFromJson(r[L"tuning"],target.tuning);
    Read(r,L"overrideScale",target.overrideScale);
    Read(r,L"scalePercent",target.scalePercent);
    Read(r,L"overridePosition",target.overridePosition);
    Read(r,L"positionMode",target.positionMode);
    Read(r,L"offsetX",target.offsetX);
    Read(r,L"offsetY",target.offsetY);
    Read(r,L"overrideStartWheel",target.overrideStartWheel);
    Read(r,L"startWheel",target.startWheel);
    Read(r,L"overrideNav",target.overrideNav);
    ButtonSetFromJson(r[L"nextWheelButtons"],target.nextWheelButtons);
    ButtonSetFromJson(r[L"prevWheelButtons"],target.prevWheelButtons);
    Read(r,L"overrideVariantMode",target.overrideVariantMode);
    int profileVariant = static_cast<int>(target.variantMode);
    Read(r,L"variantMode",profileVariant);
    target.variantMode = (profileVariant >= 0 && profileVariant <= 2)
                             ? static_cast<VariantMode>(profileVariant)
                             : VariantMode::ShuffleBag;
  }
  if (v.has(L"wheels")) {
    parsed.wheels.clear();
    parsed.wheels.reserve(v[L"wheels"].size());
    for (const auto& value : v[L"wheels"].items()) {
      QuickChatWheel wheel;
      if (!FromJson(value,wheel)) return false;
      parsed.wheels.push_back(std::move(wheel));
    }
  } else if (v.has(L"slots")) {
    // Migration: wheels used to be implicit (wheel = index / 8). Chunk the flat slot list
    // into pages of kRadialSectorCount, preserving order so every slot keeps its sector.
    parsed.wheels.clear();
    for (const auto& value : v[L"slots"].items()) {
      QuickChatSlot slot;
      if (!FromJson(value,slot)) return false;
      if (parsed.wheels.empty() || parsed.wheels.back().slots.size() >= kRadialSectorCount)
        parsed.wheels.push_back({DefaultWheelName(parsed.wheels.size()), {}});
      parsed.wheels.back().slots.push_back(std::move(slot));
    }
  }
  SanitizeProfile(parsed);
  out = std::move(parsed);
  return true;
}
void FromJson(const Value& v, Settings& out) {
  if (v.isObject()) {
    Read(v,L"allChatKey",out.allChatKey); Read(v,L"teamChatKey",out.teamChatKey); Read(v,L"partyChatKey",out.partyChatKey);
    Read(v,L"cancelHotkey",out.cancelHotkey);
    Read(v,L"nextProfileHotkey",out.nextProfileHotkey);
    Read(v,L"prevProfileHotkey",out.prevProfileHotkey);
    Read(v,L"radialHotkey",out.radialHotkey);
    Read(v,L"favoritesWheel",out.favoritesWheel);
    Read(v,L"enableRadialMenu",out.enableRadialMenu);
    // Legacy configs carry a single flat "radialDeadzone"; it becomes the arming
    // threshold and the release threshold is derived from it, which reproduces the old
    // single-threshold feel while gaining hysteresis.
    int legacyDeadzone = 0;
    Read(v,L"radialDeadzone",legacyDeadzone);
    if (legacyDeadzone > 0) {
      out.radial.enterDeadzone = legacyDeadzone;
      out.radial.exitDeadzone = static_cast<int>(legacyDeadzone * 0.65f);
    }
    TuningFromJson(v[L"radial"],out.radial);
    ButtonSetFromJson(v[L"radialNextWheelButtons"],out.radialNextWheelButtons);
    ButtonSetFromJson(v[L"radialPrevWheelButtons"],out.radialPrevWheelButtons);
    ButtonSetFromJson(v[L"radialConfirmButtons"],out.radialConfirmButtons);
    Read(v,L"radialShowCooldowns",out.radialShowCooldowns);
    int variant = static_cast<int>(out.variantMode);
    Read(v,L"variantMode",variant);
    out.variantMode = (variant >= 0 && variant <= 2) ? static_cast<VariantMode>(variant)
                                                     : VariantMode::ShuffleBag;
    Read(v,L"rumbleEnabled",out.rumbleEnabled);
    Read(v,L"rumbleStrengthPercent",out.rumbleStrengthPercent);
    Read(v,L"radialScalePercent",out.radialScalePercent);
    Read(v,L"radialPositionMode",out.radialPositionMode);
    Read(v,L"radialOffsetX",out.radialOffsetX);
    Read(v,L"radialOffsetY",out.radialOffsetY);
    AppearanceFromJson(v[L"radialAppearance"], out.radialAppearance);
    const auto& presets = v[L"radialPresets"];
    if (presets.isArray()) {
      out.radialPresets = {};
      for (size_t i = 0; i < out.radialPresets.size(); ++i) {
        if (presets[i].isObject())
          AppearanceFromJson(presets[i], out.radialPresets[i].emplace());
      }
    }
    int preset = static_cast<int>(out.timingPreset); Read(v,L"timingPreset",preset);
    out.timingPreset = (preset >= 0 && preset <= 3) ? static_cast<TimingPreset>(preset) : TimingPreset::Balanced;
    Read(v,L"charDelayMs",out.charDelayMs);
    Read(v,L"charJitterPercent",out.charJitterPercent); Read(v,L"randomizeTyping",out.randomizeTyping);
    Read(v,L"chatOpenDelayMs",out.chatOpenDelayMs); Read(v,L"sendDelayMs",out.sendDelayMs);
    // Advanced timing edits select Custom. Upgrade only the old Balanced preset.
    if (v[L"timingPreset"].asInt(-1) == static_cast<int>(TimingPreset::Balanced) &&
        v[L"chatOpenDelayMs"].asInt(-1) == 90 && out.charDelayMs == 22 &&
        out.sendDelayMs == 60 && out.charJitterPercent == 35)
      out.chatOpenDelayMs = kBalancedChatOpenMs;
    Read(v,L"adaptiveTyping",out.adaptiveTyping); Read(v,L"focusStabilityMs",out.focusStabilityMs);
    Read(v,L"retryFailedKeystroke",out.retryFailedKeystroke);
    Read(v,L"globalCooldownMs",out.globalCooldownMs); Read(v,L"perMessageCooldownMs",out.perMessageCooldownMs);
    Read(v,L"queueMessages",out.queueMessages); Read(v,L"maxQueueLength",out.maxQueueLength);
    Read(v,L"maxMessageLength",out.maxMessageLength); Read(v,L"quickChatEnabled",out.quickChatEnabled);
    Read(v,L"compareOwnMmr",out.compareOwnMmr);
    Read(v,L"autoQueue",out.autoQueue); Read(v,L"autoQueueKey",out.autoQueueKey);
    Read(v,L"autoQueueDelayMs",out.autoQueueDelayMs);
    Read(v,L"startWithWindows",out.startWithWindows); Read(v,L"startMinimized",out.startMinimized);
    Read(v,L"minimizeToTray",out.minimizeToTray); Read(v,L"notifyOnSend",out.notifyOnSend);
    Read(v,L"detectIntervalMs",out.detectIntervalMs); Read(v,L"logToFile",out.logToFile); Read(v,L"logLevel",out.logLevel);
    Read(v,L"closeToTray",out.closeToTray); Read(v,L"controllerNamingStyle",out.controllerNamingStyle);
    SkinFromJson(v[L"xboxSkin"], out.controllerSkins[0]);
    SkinFromJson(v[L"playStationSkin"], out.controllerSkins[1]);
    SavedSkinsFromJson(v[L"savedXboxSkins"], out.savedControllerSkins[0], kXboxColors);
    SavedSkinsFromJson(v[L"savedPlayStationSkins"], out.savedControllerSkins[1], kPlayStationColors);
    SwatchesFromJson(v[L"favoriteSkinColors"], out.favoriteSkinColors);
    SwatchesFromJson(v[L"recentSkinColors"], out.recentSkinColors);
    Read(v,L"controllerOverlayEnabled",out.controllerOverlayEnabled);
    Read(v,L"controllerOverlayScale",out.controllerOverlayScale);
    Read(v,L"controllerOverlayX",out.controllerOverlayX);
    Read(v,L"controllerOverlayY",out.controllerOverlayY);
    Read(v,L"preferredController",out.preferredController);
    if (out.preferredController.empty()) out.preferredController = L"auto";
    const auto& mappings = v[L"buttonMap"];
    Read(v,L"mappingsEnabled",out.mappingsEnabled);
    if (mappings.isObject()) {
      for (size_t i = 0; i < out.buttonMap.size(); ++i) {
        const auto& entry = mappings[GamepadButtonStorage(kMappingButtons[i])];
        ButtonAction action;
        const auto& key = entry.isObject() ? entry[L"key"] : entry;
        action.vk = key.isString() ? static_cast<uint8_t>(VkFromStorageName(key.asString())) : 0;
        if (entry.isObject()) {
          const auto mode = entry[L"mode"].asString();
          for (size_t m = 0; m < kMappingModeNames.size(); ++m)
            if (mode == kMappingModeNames[m]) action.mode = static_cast<MappingMode>(m);
          int pressMs = action.pressMs, intervalMs = action.intervalMs;
          Read(entry, L"pressMs", pressMs);
          Read(entry, L"intervalMs", intervalMs);
          action.pressMs = static_cast<uint16_t>(std::clamp(pressMs, kMinMappingPressMs, kMaxMappingPressMs));
          action.intervalMs = static_cast<uint16_t>(std::clamp(intervalMs, 0, kMaxMappingIntervalMs));
        }
        out.buttonMap[i] = action.vk ? action : ButtonAction{};
      }
    }
    int themeVal = static_cast<int>(out.appTheme); Read(v,L"appTheme",themeVal);
    out.appTheme = (themeVal >= 0 && themeVal < kAppThemeCount) ? static_cast<AppTheme>(themeVal) : AppTheme::Crimson;
    Read(v, L"surfaceTheme", out.surfaceTheme);
    Read(v, L"customAccent", out.customAccent);
    Read(v, L"reduceMotion", out.reduceMotion);
    Read(v,L"windowX",out.windowX); Read(v,L"windowY",out.windowY);
    Read(v,L"windowWidth",out.windowWidth); Read(v,L"windowHeight",out.windowHeight);
    Read(v,L"windowMaximized",out.windowMaximized);
    Read(v,L"firstRun",out.firstRun); Read(v,L"autoCheckUpdates",out.autoCheckUpdates);
    int mode = static_cast<int>(out.typingMode); Read(v,L"typingMode",mode); out.typingMode = static_cast<TypingMode>(mode);
  }
  ClampSettings(out);
}
bool FromJson(const Value& v, Config& out) {
  if (!v.isObject() || (v.has(L"kind") && v[L"kind"].asString() != L"chatter.config") ||
      (v.has(L"version") && (!v[L"version"].isNumber() || (v[L"version"].asDouble() != 1 && v[L"version"].asDouble() != 2))) ||
      (v.has(L"settings") && !v[L"settings"].isObject()) || (v.has(L"profiles") && !v[L"profiles"].isArray())) return false;
  Config parsed = out;
  parsed.version = 2;
  FromJson(v[L"settings"],parsed.settings);
  Read(v,L"activeProfileId",parsed.activeProfileId);
  if (v.has(L"profiles")) {
    parsed.profiles.clear();
    parsed.profiles.reserve(v[L"profiles"].size());
    for (const auto& value : v[L"profiles"].items()) {
      Profile profile;
      if (!FromJson(value,profile)) return false;
      parsed.profiles.push_back(std::move(profile));
    }
  }
  if (parsed.profiles.empty()) parsed.profiles = MakeDefaultConfig().profiles;
  std::unordered_set<std::wstring> reserved, seen;
  for (const auto& p : parsed.profiles) if (!p.id.empty()) reserved.insert(p.id);
  uint64_t idCounter = 1;
  for (auto& p : parsed.profiles) {
    if (p.id.empty() || !seen.insert(p.id).second) {
      do { p.id = L"repaired-" + std::to_wstring(idCounter++); } while (reserved.count(p.id));
      reserved.insert(p.id); seen.insert(p.id);
    }
  }
  parsed.favoriteProfileIds.clear();
  for (const auto& value : v[L"favoriteProfileIds"].items()) {
    auto id = value.asString();
    if (seen.contains(id)) parsed.favoriteProfileIds.insert(std::move(id));
  }
  // Positive IDs come from the marketplace. Official packs use stable negative IDs.
  auto marketId = [](const Value& value) -> int64_t {
    const double n = value.asDouble();
    return std::abs(n) <= 999999999999999.0 && std::trunc(n) == n ? static_cast<int64_t>(n) : 0;
  };
  parsed.communityFavorites.clear();
  for (const auto& value : v[L"communityFavorites"].items())
    if (const auto id = marketId(value)) parsed.communityFavorites.insert(id);
  parsed.communityProfiles.clear();
  parsed.communityPackDigests.clear();
  for (const auto& item : v[L"communityProfiles"].items()) {
    const auto id = marketId(item[L"id"]);
    auto profile = item[L"profile"].asString();
    if (!id || !seen.contains(profile) || !parsed.communityProfiles.emplace(id, std::move(profile)).second) continue;
    auto digest = item[L"sha256"].asString();
    if (digest.size() == 64 && digest.find_first_not_of(L"0123456789abcdef") == std::wstring::npos)
      parsed.communityPackDigests.emplace(id, std::move(digest));
  }
  parsed.communityRecent.clear();
  for (const auto& value : v[L"communityRecent"].items()) {
    const auto id = marketId(value);
    auto& recent = parsed.communityRecent;
    if (id && std::find(recent.begin(), recent.end(), id) == recent.end()) recent.push_back(id);
    if (recent.size() == kCommunityRecentLimit) break;
  }
  parsed.favoriteSends.clear();
  for (const auto& item : v[L"favoriteSends"].items()) {
    const auto profile = item[L"profile"].asString();
    if (!seen.contains(profile)) continue;
    auto& favorite = parsed.favoriteSends[profile];
    for (const auto& slot : item[L"slots"].items()) {
      const uint32_t id = ReadId(slot[L"id"], 0), count = ReadId(slot[L"count"], 0);
      if (!id || !count || !favorite.counts.emplace(id, count).second) continue;
      int sector = -1;
      Read(slot, L"sector", sector);
      if (sector >= 0 && sector < static_cast<int>(kRadialSectorCount) && !favorite.sectors[sector])
        favorite.sectors[sector] = id;
    }
  }
  if (std::none_of(parsed.profiles.begin(), parsed.profiles.end(), [&](const Profile& p) { return p.id == parsed.activeProfileId; }))
    parsed.activeProfileId = parsed.profiles.front().id;
  out = std::move(parsed);
  return true;
}
void ClampRadialTuning(RadialTuning& t) {
  t.enterDeadzone = std::clamp(t.enterDeadzone, 1000, 30000);
  // Release must sit strictly below arming, or the selection either never arms or never
  // lets go. A hand-edited config is the usual source of an inverted pair.
  t.exitDeadzone = std::clamp(t.exitDeadzone, 500, t.enterDeadzone - 250);
  t.hysteresisDeg = std::clamp(t.hysteresisDeg, 0, 20);
  t.snapDeg = std::clamp(t.snapDeg, 0, 22);
  if (t.stick != RadialStick::Left && t.stick != RadialStick::Right) t.stick = RadialTuning{}.stick;
}
void ClampSettings(Settings& s) {
  for (auto& action : s.buttonMap) ClampButtonAction(action);
  s.charDelayMs = std::clamp(s.charDelayMs, 0, 1000);
  s.charJitterPercent = std::clamp(s.charJitterPercent, 0, 100);
  s.chatOpenDelayMs = std::clamp(s.chatOpenDelayMs, 0, 5000);
  s.sendDelayMs = std::clamp(s.sendDelayMs, 0, 5000);
  s.focusStabilityMs = std::clamp(s.focusStabilityMs, 0, 500);
  s.globalCooldownMs = std::clamp(s.globalCooldownMs, 250, 60000);
  s.perMessageCooldownMs = std::clamp(s.perMessageCooldownMs, 500, 300000);
  s.maxQueueLength = std::clamp(s.maxQueueLength, 1, 20);
  s.maxMessageLength = std::clamp(s.maxMessageLength, 1, 500);
  s.detectIntervalMs = std::clamp(s.detectIntervalMs, 100, 10000);
  s.autoQueueDelayMs = std::clamp(s.autoQueueDelayMs, 500, 10000);
  ClampRadialTuning(s.radial);
  s.rumbleStrengthPercent = std::clamp(s.rumbleStrengthPercent, 5, 100);
  if (static_cast<int>(s.variantMode) < 0 || static_cast<int>(s.variantMode) > 2)
    s.variantMode = VariantMode::ShuffleBag;
  s.radialScalePercent = std::clamp(s.radialScalePercent, 60, 200);
  s.radialPositionMode = std::clamp(s.radialPositionMode, 0, 5);
  s.radialOffsetX = std::clamp(s.radialOffsetX, -kMaxRadialOffset, kMaxRadialOffset);
  s.radialOffsetY = std::clamp(s.radialOffsetY, -kMaxRadialOffset, kMaxRadialOffset);
  ClampAppearance(s.radialAppearance);
  for (auto& preset : s.radialPresets)
    if (preset) ClampAppearance(*preset);
  s.windowWidth = std::clamp(s.windowWidth, 800, 4000);
  s.windowHeight = std::clamp(s.windowHeight, 600, 3000);
  s.controllerNamingStyle = std::clamp(s.controllerNamingStyle, 0, 1);
  s.controllerOverlayScale = std::clamp(s.controllerOverlayScale, 50, 200);
  s.controllerOverlayX = std::clamp(s.controllerOverlayX, 0, 10000);
  s.controllerOverlayY = std::clamp(s.controllerOverlayY, 0, 10000);
  if (static_cast<int>(s.appTheme) < 0 || static_cast<int>(s.appTheme) >= kAppThemeCount) s.appTheme = AppTheme::Crimson;
  if (s.surfaceTheme < 0 || s.surfaceTheme > 3) s.surfaceTheme = 0;
  if (s.customAccent < -1 || s.customAccent > 0xFFFFFF) s.customAccent = -1;
  s.logLevel = std::clamp(s.logLevel, 0, 4);
  if (static_cast<int>(s.timingPreset) < 0 || static_cast<int>(s.timingPreset) > 3) s.timingPreset = TimingPreset::Balanced;
  if (s.typingMode != TypingMode::Auto && s.typingMode != TypingMode::Unicode) s.typingMode = TypingMode::Auto;
  s.requireForeground = true;
  s.processName = L"RocketLeague.exe";
  const Settings defaults;
  auto repair = [](Hotkey& key, const Hotkey& fallback, bool keyboardOnly) {
    if (!key.valid() || !ValidateHotkey(key).empty() || (keyboardOnly && IsMouseVk(key.vk))) key = fallback;
  };
  repair(s.partyChatKey, defaults.partyChatKey, true); repair(s.cancelHotkey, defaults.cancelHotkey, false);
  repair(s.nextProfileHotkey, defaults.nextProfileHotkey, false);
  repair(s.prevProfileHotkey, defaults.prevProfileHotkey, false);
  repair(s.radialHotkey, defaults.radialHotkey, false);
  // Bindly sends this key, so it must be a keyboard key.
  if (s.autoQueueKey.isGamepad()) s.autoQueueKey = defaults.autoQueueKey;
  repair(s.autoQueueKey, defaults.autoQueueKey, true);
}
void SanitizeProfile(Profile& p) {
  p.name = Trim(SanitizeMessage(p.name));
  BoundText(p.name,80);
  if (p.name.empty()) p.name = L"Profile";
  p.id = Trim(SanitizeMessage(p.id)); BoundText(p.id,128);

  // Overrides go through exactly the same repair as their global counterparts, so a
  // corrupt profile block cannot produce a radial the user cannot steer.
  auto& r = p.radial;
  ClampRadialTuning(r.tuning);
  r.scalePercent = std::clamp(r.scalePercent, 60, 200);
  r.positionMode = std::clamp(r.positionMode, 0, 5);
  r.offsetX = std::clamp(r.offsetX, -kMaxRadialOffset, kMaxRadialOffset);
  r.offsetY = std::clamp(r.offsetY, -kMaxRadialOffset, kMaxRadialOffset);
  r.startWheel = std::clamp(r.startWheel, 0, 63);
  if (static_cast<int>(r.variantMode) < 0 || static_cast<int>(r.variantMode) > 2)
    r.variantMode = VariantMode::ShuffleBag;

  // A wheel holds at most kRadialSectorCount slots: anything beyond the eighth sector is
  // unreachable in the overlay, so overflow spills into a following page instead.
  std::vector<QuickChatWheel> repaired;
  for (auto& wheel : p.wheels) {
    wheel.name = Trim(SanitizeMessage(wheel.name)); BoundText(wheel.name,40);
    // Appending a preset must not drop existing empty pages and shift its new index.
    if (wheel.slots.empty()) {
      repaired.push_back(std::move(wheel));
      continue;
    }
    for (size_t i = 0; i < wheel.slots.size(); i += kRadialSectorCount) {
      QuickChatWheel page;
      page.name = i == 0 ? wheel.name : std::wstring{};
      const size_t end = std::min(i + kRadialSectorCount, wheel.slots.size());
      page.slots.assign(std::make_move_iterator(wheel.slots.begin() + i),
                        std::make_move_iterator(wheel.slots.begin() + end));
      repaired.push_back(std::move(page));
    }
  }
  p.wheels = std::move(repaired);
  for (size_t w = 0; w < p.wheels.size(); ++w)
    if (p.wheels[w].name.empty()) p.wheels[w].name = DefaultWheelName(w);

  std::unordered_set<uint32_t> reserved, seen;
  uint32_t highest = 0;
  for (const auto& wheel : p.wheels)
    for (const auto& slot : wheel.slots)
      if (slot.id) { reserved.insert(slot.id); highest = std::max(highest,slot.id); }
  uint32_t next = p.nextSlotId ? p.nextSlotId : 1;
  if (highest != UINT32_MAX) next = std::max(next,highest + 1);
  auto unused = [&]() {
    const uint32_t start = next;
    while (reserved.count(next)) {
      next = next == UINT32_MAX ? 1 : next + 1;
      if (next == start) return uint32_t{0};
    }
    return next;
  };
  for (auto& wheel : p.wheels) {
    for (auto& slot : wheel.slots) {
      if (!slot.id || !seen.insert(slot.id).second) {
        slot.id = unused(); reserved.insert(slot.id); seen.insert(slot.id);
      }
      slot.name = Trim(SanitizeMessage(slot.name)); BoundText(slot.name,80);
      if (slot.name.empty()) slot.name = L"Message " + std::to_wstring(slot.id);
      for (auto& message : slot.messages) { message = SanitizeMessage(message); BoundText(message,500); }
      // Blank variants would make the random pick silently do nothing.
      std::erase_if(slot.messages, [](const std::wstring& m) { return m.empty(); });
      if (slot.messages.size() > kMaxMessageVariants) slot.messages.resize(kMaxMessageVariants);
      if (static_cast<int>(slot.channel) < 0 || static_cast<int>(slot.channel) > 2) slot.channel = ChatChannel::All;
      if (slot.variantMode < kInheritVariantMode || slot.variantMode > 2)
        slot.variantMode = kInheritVariantMode;
      if (slot.opponentTarget < OpponentTarget::None || slot.opponentTarget >= OpponentTarget::Count)
        slot.opponentTarget = OpponentTarget::None;
      if (slot.smartRules.size() > kMaxSmartChatRules) slot.smartRules.resize(kMaxSmartChatRules);
      std::erase_if(slot.smartRules, [](const SmartChatRule& rule) {
        return rule.condition < SmartRuleCondition::Always || rule.condition >= SmartRuleCondition::Count;
      });
      for (auto& rule : slot.smartRules) {
        ClampRuleValues(rule);
        for (auto& message : rule.messages) { message = SanitizeMessage(message); BoundText(message,500); }
        std::erase_if(rule.messages, [](const std::wstring& m) { return m.empty(); });
        if (rule.messages.size() > kMaxSmartRuleVariants) rule.messages.resize(kMaxSmartRuleVariants);
      }
    }
  }
  p.nextSlotId = unused();
}
}  // namespace chatter
