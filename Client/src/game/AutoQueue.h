// Chatter - opt-in auto-queue after a matchmade match.
//
// The one game-event action in Bindly, and it never types chat. When the Stats API reports
// MatchEnded it presses the player's Post Match Requeue key (Rocket League default: Tab) once.
// Pressing that key a second time cancels the search, so every condition that keeps Bindly
// from pressing over the player lives here, pure and testable. App only feeds it.
#pragma once

#include <cstdint>

#include "game/Playlists.h"

namespace chatter::game {

// Once the delay has passed, keep waiting this long for focus and quiet input, then give up.
inline constexpr uint64_t kAutoQueueGiveUpMs = 20000;
// Keyboard and mouse must be idle this long, so a player typing in chat is never interrupted.
inline constexpr uint64_t kAutoQueueQuietMs = 400;

enum class AutoQueueReason {
  None,          // press now
  Disabled,      // turned off in Settings
  Practice,      // Practice keeps every key inside Bindly
  NotOnline,     // offline match: Rocket League has nothing to requeue
  NotPlaying,    // spectating, or the local player was never identified
  Playlist,      // private match, tournament or another mode you don't search for
  MatchLeft,     // the match was left or replaced before the press
  PlayerQueued,  // the player pressed the requeue key or controller button themselves
  Waiting,       // the delay after the match has not passed yet
  NotFocused,    // Rocket League is not the active window
  Busy,          // a quick chat is typing or the wheel is open
  PlayerActive,  // keyboard or mouse in use, or a modifier/the requeue key is held
};

struct AutoQueueMatch {
  bool enabled = false;
  bool practice = false;
  bool ended = false;    // the live match is still the one that ended
  bool online = false;   // Rocket League reported a match id
  bool playing = false;  // the local player's team is known
  int  playlistId = 0;
};

// Why a finished match must not be requeued, or None to arm.
inline AutoQueueReason AutoQueueArmReason(const AutoQueueMatch& m) {
  if (!m.enabled) return AutoQueueReason::Disabled;
  if (m.practice) return AutoQueueReason::Practice;
  if (!m.ended) return AutoQueueReason::MatchLeft;
  if (!m.online) return AutoQueueReason::NotOnline;
  if (!m.playing) return AutoQueueReason::NotPlaying;
  if (!PlaylistIsMatchmade(m.playlistId)) return AutoQueueReason::Playlist;
  return AutoQueueReason::None;
}

enum class AutoQueueAction { Wait, Press, Cancel };

struct AutoQueueTick {
  uint64_t elapsedMs = 0;     // since the match ended
  uint64_t delayMs = 0;
  bool enabled = true;
  bool practice = false;
  bool sameMatch = true;      // still the ended match: not left, destroyed or replaced
  bool playerQueued = false;  // a fresh press of the requeue key or controller button
  bool gameForeground = false;
  bool busy = false;
  bool playerActive = false;
};

struct AutoQueueStep {
  AutoQueueAction action = AutoQueueAction::Wait;
  AutoQueueReason reason = AutoQueueReason::Waiting;
};

inline AutoQueueStep NextAutoQueueStep(const AutoQueueTick& t) {
  using A = AutoQueueAction;
  using R = AutoQueueReason;
  if (!t.enabled) return {A::Cancel, R::Disabled};
  if (t.practice) return {A::Cancel, R::Practice};
  if (!t.sameMatch) return {A::Cancel, R::MatchLeft};
  // Checked before the delay: the player's own press already started a search.
  if (t.playerQueued) return {A::Cancel, R::PlayerQueued};
  if (t.elapsedMs < t.delayMs) return {A::Wait, R::Waiting};
  const R blocked = !t.gameForeground ? R::NotFocused : t.busy ? R::Busy :
                    t.playerActive ? R::PlayerActive : R::None;
  if (blocked == R::None) return {A::Press, R::None};
  return {t.elapsedMs >= t.delayMs + kAutoQueueGiveUpMs ? A::Cancel : A::Wait, blocked};
}

inline const wchar_t* AutoQueueReasonText(AutoQueueReason reason) {
  switch (reason) {
    case AutoQueueReason::None: return L"ready";
    case AutoQueueReason::Disabled: return L"turned off";
    case AutoQueueReason::Practice: return L"Practice is on";
    case AutoQueueReason::NotOnline: return L"offline match";
    case AutoQueueReason::NotPlaying: return L"not playing in this match";
    case AutoQueueReason::Playlist: return L"playlist isn't matchmade";
    case AutoQueueReason::MatchLeft: return L"match left";
    case AutoQueueReason::PlayerQueued: return L"you queued yourself";
    case AutoQueueReason::Waiting: return L"waiting for the delay";
    case AutoQueueReason::NotFocused: return L"Rocket League not in front";
    case AutoQueueReason::Busy: return L"quick chat in use";
    case AutoQueueReason::PlayerActive: return L"you were using the keyboard or mouse";
  }
  return L"unknown";
}

}  // namespace chatter::game
