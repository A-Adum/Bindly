// Bindly - Flipkit mechanics trainer: sequence model, validation and storage.
// Private builds only (BINDLY_FLIPKIT). Plain data and pure functions; no Win32 calls.
//
// A move is a list of steps. Each step holds a set of the nine game actions for a fixed
// time. Playback translates actions into the player's own keyboard and mouse binds, and
// the right-hand variant of a mirrored move swaps steering and directional air roll.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "config/Model.h"
#include "mechanics/Playback.h"

namespace chatter::mechanics {

inline constexpr size_t kFactoryMoves = 8;
inline constexpr size_t kMaxMoves = 12;  // four custom sequences
inline constexpr int kActionCount = 9;
inline constexpr size_t kMaxSteps = 20;
inline constexpr int kMinStepMs = 10;
inline constexpr int kMaxStepMs = 1500;
inline constexpr int kMaxSequenceMs = 5000;
inline constexpr int kAllActions = (1 << kActionCount) - 1;

enum Action : int { Forward, Reverse, SteerLeft, SteerRight, RollLeft, RollRight, Jump, Boost, Slide };

struct Step {
  std::wstring name;
  int ms = 80;
  int mask = 0;  // bit per Action
};

struct Move {
  std::wstring name, description, setup, tip;
  bool mirror = true;
  std::vector<Step> steps;
  std::array<Hotkey, 2> trigger{};  // left, right. A move without a mirror uses only [0].
};

using GameBinds = std::array<uint32_t, kActionCount>;
// The game's default keyboard preset: Space jumps, left Shift boosts, right mouse slides.
inline constexpr GameBinds kDefaultBinds{'W', 'S', 'A', 'D', 'Q', 'E', 0x20, 0xA0, 0x02};

struct MechanicsConfig {
  GameBinds binds = kDefaultBinds;
  std::vector<Move> moves;
  bool kickoffBot = false;   // play kickoffMove automatically on every RoundStarted
  int kickoffMove = 0;       // index into moves
  bool kickoffRight = false; // right-hand variant when the move is mirrored
};

const std::vector<Move>& FactoryMoves();
// Factory moves with the function row as starting triggers. F10 is the game's stat graph
// and F12 stops playback, so neither is assigned.
MechanicsConfig DefaultConfig();
Move CustomMove(size_t index);  // "Custom 1" for index kFactoryMoves
std::wstring StepName(size_t index);

const wchar_t* ActionLabel(int action);  // "Steer left"
const wchar_t* ActionTitle(int action);  // "Steer / Yaw left"
const wchar_t* ActionToken(int action);  // "steerLeft"
int ActionFromToken(std::wstring_view token);  // -1 when unknown

int Mirrored(int mask, bool right);
int SequenceMs(const Move& move);
bool ValidBindKey(uint32_t vk);
bool ValidTriggerKey(uint32_t vk);
// Keyboard: one supported key without modifiers. Controller: exactly one button.
bool ValidTrigger(const Hotkey& trigger);
bool SameTrigger(const Hotkey& a, const Hotkey& b);
std::wstring TriggerLabel(const Hotkey& trigger, int namingStyle);

// Empty when the configuration can be armed and saved, otherwise why not.
std::wstring Validate(const MechanicsConfig& config);
// Empty when Bindly itself does not use the trigger, otherwise what uses it.
std::wstring BindlyConflict(const Hotkey& trigger, const Settings& settings);
// First trigger in the configuration that collides with Bindly, or empty.
std::wstring BindlyConflicts(const MechanicsConfig& config, const Settings& settings);

std::vector<InputStep> BuildSequence(const MechanicsConfig& config, size_t move, bool right);

// mechanics.json. Labels and advice always come from the app; only numbers, binds and
// triggers are stored.
std::string SaveJson(const MechanicsConfig& config);
bool LoadJson(std::string_view utf8, MechanicsConfig& out, std::wstring* error);

// Flipkit 0.1 "Flipkit.settings". Controller triggers are translated from Flipkit's
// per-device button numbers to Bindly buttons; `notes` lists anything that changed.
bool ImportFlipkit(std::string_view bytes, MechanicsConfig& out, std::vector<std::wstring>* notes,
                   std::wstring* error);

}  // namespace chatter::mechanics
