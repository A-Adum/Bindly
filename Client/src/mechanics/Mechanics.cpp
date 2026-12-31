#include "mechanics/Mechanics.h"

#include <algorithm>
#include <bit>
#include <sstream>

#include "core/Json.h"
#include "input/KeyNames.h"

namespace chatter::mechanics {
namespace {

constexpr uint32_t kF1 = 0x70, kF9 = 0x78, kF11 = 0x7A;
constexpr uint32_t kKnownPadButtons = 0x07FFFF;  // Pad::DPadUp .. Pad::Misc1

std::wstring Num(int v) { return std::to_wstring(v); }

Move Factory(const wchar_t* name, const wchar_t* description, const wchar_t* setup, const wchar_t* tip,
             bool mirror, std::vector<Step> steps) {
  Move m;
  m.name = name;
  m.description = description;
  m.setup = setup;
  m.tip = tip;
  m.mirror = mirror;
  m.steps = std::move(steps);
  return m;
}

}  // namespace

const std::vector<Move>& FactoryMoves() {
  // Reference timings from Flipkit 0.1, checked in RocketSim at 120 Hz.
  static const std::vector<Move> moves = {
      Factory(L"Speedflip", L"Launch into a diagonal flip and cancel the pitch.",
              L"Start at rest on flat ground with full boost. Face downfield and release all controls.",
              L"If you drift toward the flip, lengthen Countersteer by 8 ms. Shorten it for drift the other way.",
              true,
              {{L"Build speed", 292, 129}, {L"Countersteer", 108, 137}, {L"Jump", 58, 192},
               {L"Set angle", 25, 145}, {L"Dodge", 25, 209}, {L"Cancel", 609, 146}, {L"Roll out", 200, 144},
               {L"Land", 200, 385}}),
      Factory(L"Wall dash", L"Use a quick pair of jumps to accelerate along the wall.",
              L"Drive level halfway up a side wall. Pick the side with the higher wheels, then release all controls.",
              L"If the car leaves the wall, check the side first. Adjust Jump gap by 8 ms at a time.", true,
              {{L"Line up", 42, 17}, {L"Hop", 16, 81}, {L"Jump gap", 42, 17}, {L"Dash", 33, 81},
               {L"Settle", 167, 1}}),
      Factory(L"Stall", L"Use opposing roll and steering inputs to pause a fall.",
              L"Get airborne with a dodge available. Release all controls, then trigger as you start to fall.",
              L"If the car twists, shorten Oppose to 17 ms and check both directional air roll bindings.", true,
              {{L"Oppose", 25, 88}}),
      Factory(L"Horse dash", L"Rock forward and back through one pair of wavedashes.",
              L"Stop on flat ground. Release all controls before triggering.",
              L"Tune Coast by 8 ms until a rear corner lands first. Then tune Rock back for the return dash.", true,
              {{L"Hop", 17, 64}, {L"Coast", 558, 0}, {L"Tilt", 100, 18}, {L"Pitch up", 158, 2}, {L"Drop", 50, 0},
               {L"Dash forward", 25, 65}, {L"Rock back", 125, 1}, {L"Dash back", 25, 66}, {L"Settle", 250, 256}}),
      Factory(L"Fast aerial", L"Boost through a double jump with a neutral second press.",
              L"Use flat ground and full boost. Aim at the target and release all controls.",
              L"If the car backflips, lengthen Neutral by 8 ms. Shorten Climb for a shallower takeoff.", false,
              {{L"Lift", 200, 194}, {L"Neutral", 25, 128}, {L"Second jump", 33, 192}, {L"Climb", 117, 130},
               {L"Boost out", 167, 128}}),
      Factory(L"Half flip", L"Reverse direction with a cancelled backflip and air roll.",
              L"Start stopped or reversing slowly on flat ground. Release all controls.",
              L"Adjust Backflip by 8 ms if the car misses the turn. Increase Roll over if it lands on its side.", true,
              {{L"Reverse", 150, 2}, {L"Jump", 33, 66}, {L"Jump gap", 34, 2}, {L"Backflip", 283, 66},
               {L"Cancel", 200, 1}, {L"Roll over", 500, 17}, {L"Land", 167, 257}}),
      Factory(L"45\u00b0 flick", L"Turn under a carried ball and flick it with the rear corner.",
              L"Dribble straight at medium speed. Keep the ball just ahead of center, a little toward the turn. "
              L"Release all controls.",
              L"If the ball rolls away, start with it closer to center. Adjust Turn in 8 ms steps to change the angle.",
              true, {{L"Lift", 200, 68}, {L"Turn", 67, 4}, {L"Lean", 91, 32}, {L"Flick", 42, 70}}),
      Factory(L"Speedflip + Zap dash", L"Follow a speedflip with a timed dash on landing.",
              L"Start at rest on flat ground with full boost. Face downfield and release all controls.",
              L"Touchdown is a timer. Shorten it by 8 ms for a high jump or lengthen it for a missed jump. "
              L"Adjust Jump gap for the dash.",
              true,
              {{L"Build speed", 292, 129}, {L"Countersteer", 108, 137}, {L"Jump", 58, 192},
               {L"Set angle", 25, 145}, {L"Dodge", 25, 209}, {L"Cancel", 609, 146}, {L"Roll out", 200, 16},
               {L"Touchdown", 191, 1}, {L"Pop", 17, 65}, {L"Jump gap", 317, 1}, {L"Dash", 25, 65},
               {L"Settle", 200, 257}}),
  };
  return moves;
}

MechanicsConfig DefaultConfig() {
  MechanicsConfig config;
  config.moves = FactoryMoves();
  for (size_t i = 0; i < kFactoryMoves; ++i) config.moves[i].trigger[0] = Hotkey(kF1 + static_cast<uint32_t>(i));
  config.moves[0].trigger[1] = Hotkey(kF9);
  config.moves[1].trigger[1] = Hotkey(kF11);
  return config;
}

std::wstring StepName(size_t index) { return L"Step " + std::to_wstring(index + 1); }

Move CustomMove(size_t index) {
  Move m;
  m.name = L"Custom " + std::to_wstring(index - kFactoryMoves + 1);
  m.description = L"Build a sequence from your game controls.";
  m.setup = L"Pick a step to edit the buttons held together. A blank step is a pause.";
  m.tip = L"Add a short gap between jumps. The right variant swaps steering and directional roll.";
  m.mirror = true;
  m.steps = {{StepName(0), 80, 0}};
  return m;
}

const wchar_t* ActionLabel(int action) {
  static const wchar_t* const labels[kActionCount] = {L"Forward", L"Reverse", L"Steer left",
                                                      L"Steer right", L"Roll left", L"Roll right",
                                                      L"Jump", L"Boost", L"Slide"};
  return action >= 0 && action < kActionCount ? labels[action] : L"";
}

const wchar_t* ActionTitle(int action) {
  static const wchar_t* const titles[kActionCount] = {
      L"Throttle / Pitch down", L"Brake / Pitch up", L"Steer / Yaw left", L"Steer / Yaw right",
      L"Air roll left",         L"Air roll right",   L"Jump",             L"Boost",
      L"Powerslide"};
  return action >= 0 && action < kActionCount ? titles[action] : L"";
}

const wchar_t* ActionToken(int action) {
  static const wchar_t* const tokens[kActionCount] = {L"forward",  L"reverse",   L"steerLeft",
                                                      L"steerRight", L"rollLeft", L"rollRight",
                                                      L"jump",     L"boost",     L"slide"};
  return action >= 0 && action < kActionCount ? tokens[action] : L"";
}

int ActionFromToken(std::wstring_view token) {
  for (int i = 0; i < kActionCount; ++i)
    if (token == ActionToken(i)) return i;
  return -1;
}

int Mirrored(int mask, bool right) {
  if (!right) return mask;
  // Swap steer left/right (bits 2, 3) and roll left/right (bits 4, 5).
  return (mask & ~60) | ((mask & 20) << 1) | ((mask & 40) >> 1);
}

int SequenceMs(const Move& move) {
  int total = 0;
  for (const auto& step : move.steps) total += step.ms;
  return total;
}

bool ValidBindKey(uint32_t vk) {
  return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == 0x01 || vk == 0x02 ||
         (vk >= 0x04 && vk <= 0x06) || vk == 0x20 || (vk >= 0x25 && vk <= 0x28) || (vk >= 0x60 && vk <= 0x69) ||
         vk == 0xA0 || vk == 0xA1 || (vk >= 0xBA && vk <= 0xBF) || (vk >= 0xDB && vk <= 0xDE);
}

bool ValidTriggerKey(uint32_t vk) { return ValidBindKey(vk) || (vk >= kF1 && vk <= kF11); }

bool ValidTrigger(const Hotkey& trigger) {
  if (trigger.isGamepad())
    return std::popcount(trigger.gamepadButtons) == 1 && (trigger.gamepadButtons & ~kKnownPadButtons) == 0;
  return trigger.mods == 0 && ValidTriggerKey(trigger.vk);
}

bool SameTrigger(const Hotkey& a, const Hotkey& b) {
  if (!a.valid() || !b.valid() || a.isGamepad() != b.isGamepad()) return false;
  return a.isGamepad() ? (a.gamepadButtons & b.gamepadButtons) != 0 : a.vk == b.vk;
}

std::wstring TriggerLabel(const Hotkey& trigger, int namingStyle) {
  if (!trigger.valid()) return {};
  return trigger.isGamepad() ? GamepadButtonSingleName(trigger.gamepadButtons, namingStyle)
                             : VkDisplayName(trigger.vk);
}

std::wstring Validate(const MechanicsConfig& c) {
  if (c.moves.size() < kFactoryMoves || c.moves.size() > kMaxMoves) return L"The mechanics list is incomplete.";
  if (c.kickoffMove < 0 || c.kickoffMove >= int(c.moves.size()))
    return L"Pick an existing mechanic for the kickoff bot.";
  for (int i = 0; i < kActionCount; ++i) {
    if (!ValidBindKey(c.binds[i]))
      return std::wstring(ActionTitle(i)) + L" needs a letter, number, arrow, Shift, Space or mouse button.";
    for (int j = 0; j < i; ++j)
      if (c.binds[j] == c.binds[i])
        return std::wstring(ActionTitle(j)) + L" and " + ActionTitle(i) + L" share " + VkDisplayName(c.binds[i]) +
               L".";
  }
  struct Used {
    Hotkey key;
    std::wstring owner;
  };
  std::vector<Used> used;
  for (size_t i = 0; i < c.moves.size(); ++i) {
    const Move& m = c.moves[i];
    if (i < kFactoryMoves && m.steps.size() != FactoryMoves()[i].steps.size())
      return m.name + L" has a different number of steps than the built-in move.";
    if (m.steps.empty() || m.steps.size() > kMaxSteps) return m.name + L" needs 1 to 20 steps.";
    if (!m.mirror && m.trigger[1].valid()) return m.name + L" has no right-side variant.";
    bool held = false;
    for (const auto& step : m.steps) {
      if (step.ms < kMinStepMs || step.ms > kMaxStepMs)
        return m.name + L" has a step outside 10 to 1500 ms.";
      if (step.mask < 0 || step.mask > kAllActions) return m.name + L" has an unknown control.";
      held |= step.mask != 0;
    }
    if (SequenceMs(m) > kMaxSequenceMs) return m.name + L" is longer than 5 seconds.";
    for (int side = 0; side < 2; ++side) {
      const Hotkey& t = m.trigger[side];
      if (!t.valid()) continue;
      const std::wstring owner = m.name + (m.mirror ? (side ? L" right" : L" left") : L"");
      if (!ValidTrigger(t)) return owner + L" has an unsupported trigger.";
      if (!held) return L"Add a held control to " + m.name + L" before setting a trigger.";
      if (!t.isGamepad())
        for (int a = 0; a < kActionCount; ++a)
          if (c.binds[a] == t.vk)
            return VkDisplayName(t.vk) + L" is your " + ActionTitle(a) + L" bind, so it can't trigger " + owner +
                   L".";
      for (const auto& prior : used)
        if (SameTrigger(prior.key, t)) return prior.owner + L" and " + owner + L" use the same trigger.";
      used.push_back({t, owner});
    }
  }
  return {};
}

std::wstring BindlyConflict(const Hotkey& t, const Settings& s) {
  if (!t.valid()) return {};
  const auto key = [&](const Hotkey& h) {
    return !t.isGamepad() && h.valid() && !h.isGamepad() && h.vk == t.vk && h.mods == 0;
  };
  // Only a Bindly shortcut that fires on this button alone collides. Pressing the trigger
  // can't complete a chord that merely contains it.
  const auto pad = [&](const Hotkey& h) {
    return t.isGamepad() && h.isGamepad() && h.gamepadButtons == t.gamepadButtons;
  };
  if (key(s.allChatKey) || key(s.teamChatKey) || key(s.partyChatKey))
    return L"It opens a chat channel in Rocket League.";
  if (s.enableRadialMenu && (key(s.radialHotkey) || pad(s.radialHotkey))) return L"It opens your quick chat wheel.";
  if (key(s.cancelHotkey) || pad(s.cancelHotkey)) return L"It's Bindly's emergency cancel.";
  if (key(s.nextProfileHotkey) || pad(s.nextProfileHotkey) || key(s.prevProfileHotkey) ||
      pad(s.prevProfileHotkey))
    return L"Bindly uses it to switch profiles.";
  if (key(s.autoQueueKey)) return L"It's Rocket League's requeue key.";
  if (t.isGamepad() && s.mappingsEnabled)
    for (size_t i = 0; i < kMappingButtons.size(); ++i)
      if (s.buttonMap[i].vk && (kMappingButtons[i] & t.gamepadButtons))
        return L"Controller \u2192 Buttons already turns it into a key press.";
  return {};
}

std::wstring BindlyConflicts(const MechanicsConfig& config, const Settings& settings) {
  for (const auto& m : config.moves)
    for (int side = 0; side < 2; ++side)
      if (auto why = BindlyConflict(m.trigger[side], settings); !why.empty())
        return TriggerLabel(m.trigger[side], settings.controllerNamingStyle) + L" can't trigger " + m.name + L". " +
               why;
  return {};
}

std::vector<InputStep> BuildSequence(const MechanicsConfig& config, size_t move, bool right) {
  std::vector<InputStep> out;
  for (const auto& step : config.moves.at(move).steps) {
    const int mask = Mirrored(step.mask, right);
    InputStep input{step.ms, {}};
    for (int a = 0; a < kActionCount; ++a)
      if (mask & (1 << a)) input.keys.push_back(static_cast<int>(config.binds[a]));
    out.push_back(std::move(input));
  }
  return out;
}

// ---------------------------------------------------------------- storage --

std::string SaveJson(const MechanicsConfig& config) {
  json::Value root = json::Value::Object();
  root.set(L"version", json::Value(1));
  json::Value binds = json::Value::Object();
  for (int a = 0; a < kActionCount; ++a) binds.set(ActionToken(a), json::Value(VkStorageName(config.binds[a])));
  root.set(L"binds", std::move(binds));
  json::Value moves = json::Value::Array();
  for (const auto& m : config.moves) {
    json::Value move = json::Value::Object();
    json::Value triggers = json::Value::Array();
    for (const auto& t : m.trigger) triggers.push(json::Value(HotkeyStorage(t)));
    move.set(L"triggers", std::move(triggers));
    json::Value steps = json::Value::Array();
    for (const auto& s : m.steps) {
      json::Value step = json::Value::Object();
      step.set(L"ms", json::Value(s.ms));
      json::Value hold = json::Value::Array();
      for (int a = 0; a < kActionCount; ++a)
        if (s.mask & (1 << a)) hold.push(json::Value(ActionToken(a)));
      step.set(L"hold", std::move(hold));
      steps.push(std::move(step));
    }
    move.set(L"steps", std::move(steps));
    moves.push(std::move(move));
  }
  root.set(L"moves", std::move(moves));
  root.set(L"kickoffBot", json::Value(config.kickoffBot));
  root.set(L"kickoffMove", json::Value(config.kickoffMove));
  root.set(L"kickoffRight", json::Value(config.kickoffRight));
  return json::serialize(root);
}

bool LoadJson(std::string_view utf8, MechanicsConfig& out, std::wstring* error) {
  auto fail = [&](std::wstring why) {
    if (error) *error = std::move(why);
    return false;
  };
  std::wstring parseError;
  const json::Value root = json::parse(utf8, &parseError);
  if (!root.isObject()) return fail(L"mechanics.json is not valid JSON. " + parseError);
  if (root[L"version"].asInt() != 1) return fail(L"mechanics.json has an unsupported version.");
  MechanicsConfig c;
  const json::Value& binds = root[L"binds"];
  for (int a = 0; a < kActionCount; ++a) {
    c.binds[a] = VkFromStorageName(binds[ActionToken(a)].asString());
    if (!c.binds[a]) return fail(std::wstring(L"mechanics.json is missing the ") + ActionTitle(a) + L" bind.");
  }
  c.kickoffBot = root[L"kickoffBot"].asBool(false);
  c.kickoffMove = root[L"kickoffMove"].asInt(0);
  c.kickoffRight = root[L"kickoffRight"].asBool(false);
  const json::Value& moves = root[L"moves"];
  if (!moves.isArray() || moves.size() < kFactoryMoves || moves.size() > kMaxMoves)
    return fail(L"mechanics.json has an unexpected number of mechanics.");
  for (size_t i = 0; i < moves.size(); ++i) {
    Move m = i < kFactoryMoves ? FactoryMoves()[i] : CustomMove(i);
    const json::Value& entry = moves[i];
    const json::Value& triggers = entry[L"triggers"];
    for (size_t side = 0; side < 2; ++side) {
      const std::wstring text = triggers[side].asString();
      m.trigger[side] = text.empty() ? Hotkey{} : HotkeyFromStorage(text);
      if (!text.empty() && !m.trigger[side].valid()) return fail(m.name + L" has an unreadable trigger.");
    }
    const json::Value& steps = entry[L"steps"];
    if (!steps.isArray() || steps.size() == 0 || steps.size() > kMaxSteps ||
        (i < kFactoryMoves && steps.size() != m.steps.size()))
      return fail(m.name + L" has an unexpected number of steps.");
    m.steps.resize(steps.size());
    for (size_t j = 0; j < steps.size(); ++j) {
      Step& step = m.steps[j];
      if (i >= kFactoryMoves) step.name = StepName(j);
      if (!steps[j][L"ms"].isNumber()) return fail(m.name + L" has a step without a duration.");
      step.ms = steps[j][L"ms"].asInt();
      step.mask = 0;
      for (const auto& token : steps[j][L"hold"].items()) {
        const int a = ActionFromToken(token.asString());
        if (a < 0) return fail(m.name + L" holds an unknown control.");
        step.mask |= 1 << a;
      }
    }
    c.moves.push_back(std::move(m));
  }
  if (c.kickoffMove >= 0 && c.kickoffMove < int(c.moves.size()) && !c.moves[c.kickoffMove].mirror)
    c.kickoffRight = false;
  if (auto why = Validate(c); !why.empty()) return fail(L"mechanics.json was not loaded. " + why);
  out = std::move(c);
  return true;
}

// ------------------------------------------------------------- Flipkit 0.1 --

namespace {
constexpr int kFlipkitPad = 256;

// Flipkit read controllers 0-3 through XInput and 4-19 as Windows joysticks. Its file
// stores a button index relative to that device.
uint32_t FlipkitPadButton(int device, int index) {
  static constexpr uint32_t xinput[16] = {Pad::A,        Pad::B,          Pad::X,        Pad::Y,
                                          Pad::LB,       Pad::RB,         Pad::Back,     Pad::Start,
                                          Pad::LeftThumb, Pad::RightThumb, Pad::DPadUp,   Pad::DPadDown,
                                          Pad::DPadLeft, Pad::DPadRight,  Pad::LT,       Pad::RT};
  // The fixed DirectInput order of Sony pads, which is the joystick Flipkit named.
  static constexpr uint32_t sony[15] = {Pad::X,     Pad::A,         Pad::B,     Pad::Y,         Pad::LB,
                                        Pad::RB,    Pad::LT,        Pad::RT,    Pad::Back,      Pad::Start,
                                        Pad::LeftThumb, Pad::RightThumb, Pad::Guide, Pad::Touchpad, Pad::Misc1};
  static constexpr uint32_t hat[4] = {Pad::DPadUp, Pad::DPadDown, Pad::DPadLeft, Pad::DPadRight};
  if (device < 4) return index >= 0 && index < 16 ? xinput[index] : 0;
  if (index >= 0 && index < 15) return sony[index];
  if (index >= 32 && index < 36) return hat[index - 32];
  return 0;
}
}  // namespace

bool ImportFlipkit(std::string_view bytes, MechanicsConfig& out, std::vector<std::wstring>* notes,
                   std::wstring* error) {
  auto fail = [&](std::wstring why) {
    if (error) *error = std::move(why);
    return false;
  };
  if (bytes.size() > 16384) return fail(L"That file is too large to be Flipkit settings.");
  std::istringstream in{std::string(bytes)};
  std::string version;
  int device = 0, count = 0;
  if (!(in >> version >> device >> count) || version != "Flipkit1" || device < 0 || device >= 20 ||
      count < int(kFactoryMoves) || count > int(kMaxMoves))
    return fail(L"That file isn't a Flipkit 0.1 settings file.");
  MechanicsConfig c;
  for (auto& vk : c.binds) {
    int k = 0;
    if (!(in >> k) || k <= 0 || k > 255) return fail(L"The game binds in that file are damaged.");
    vk = static_cast<uint32_t>(k);
  }
  std::vector<std::wstring> changed;
  for (int i = 0; i < count; ++i) {
    Move m = i < int(kFactoryMoves) ? FactoryMoves()[i] : CustomMove(i);
    int hot[2] = {}, steps = 0;
    if (!(in >> hot[0] >> hot[1] >> steps) || steps < 1 || steps > int(kMaxSteps) ||
        (i < int(kFactoryMoves) && steps != int(m.steps.size())))
      return fail(m.name + L" in that file is damaged.");
    m.steps.resize(steps);
    for (int j = 0; j < steps; ++j) {
      if (i >= int(kFactoryMoves)) m.steps[j].name = StepName(j);
      if (!(in >> m.steps[j].ms >> m.steps[j].mask)) return fail(m.name + L" in that file is damaged.");
    }
    for (int side = 0; side < 2; ++side) {
      const int k = hot[side];
      if (!k) continue;
      if (k < kFlipkitPad) {
        m.trigger[side] = Hotkey(static_cast<uint32_t>(k));
        continue;
      }
      const uint32_t button = FlipkitPadButton(device, k - kFlipkitPad);
      if (button)
        m.trigger[side] = Hotkey(InputDevice::Gamepad, 0, 0, button);
      else
        changed.push_back(L"Cleared controller button " + Num(k - kFlipkitPad + 1) + L" on " + m.name +
                          L": Bindly has no matching button.");
    }
    c.moves.push_back(std::move(m));
  }
  if (!(in >> std::ws).eof()) return fail(L"That file has extra data after the last mechanic.");
  if (auto why = Validate(c); !why.empty()) return fail(L"Flipkit settings weren't imported. " + why);
  bool pads = false;
  for (const auto& m : c.moves)
    for (const auto& t : m.trigger) pads |= t.isGamepad();
  if (pads) changed.push_back(L"Controller triggers now listen to Bindly's active controller.");
  if (notes) *notes = std::move(changed);
  out = std::move(c);
  return true;
}

}  // namespace chatter::mechanics
