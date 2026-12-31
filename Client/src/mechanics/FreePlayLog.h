// Bindly - Flipkit mechanics trainer: Launch.log mode check. Private builds only (BINDLY_FLIPKIT).
//
// Passive and best effort. The game's log is delayed and can change format, so the parser
// fails closed unless the last map the current game session opened is local Free Play.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace chatter::mechanics::freeplay {
using View = std::string_view;
using Seconds = std::uint64_t;
// The game flushes its log in 4 KB blocks. Minutes can pass between writes.
constexpr Seconds kMaxQuietSeconds = 1800;
inline bool Starts(View s, View prefix) { return s.substr(0, prefix.size()) == prefix; }
inline bool Digit(char ch) { return ch >= '0' && ch <= '9'; }

// Local time from the "Log file open" header. All zero until it is parsed.
struct Stamp {
  unsigned day = 0, month = 0, year = 0, hour = 0, minute = 0, second = 0;
};
inline Stamp ParseStamp(View s) {  // dd/mm/yyyy hh:mm:ss
  constexpr View shape = "00/00/0000 00:00:00";
  if (s.size() != shape.size()) return {};
  for (std::size_t i = 0; i < s.size(); ++i)
    if (shape[i] == '0' ? !Digit(s[i]) : s[i] != shape[i]) return {};
  auto number = [&](std::size_t at, std::size_t count) {
    unsigned v = 0;
    while (count--) v = v * 10 + unsigned(s[at++] - '0');
    return v;
  };
  return {number(0, 2), number(3, 2), number(6, 4), number(11, 2), number(14, 2), number(17, 2)};
}

// FILETIME units (100 ns). Never accept a log that predates the current RocketLeague.exe,
// even if it is the latest log in a redirected Documents. The header time has whole
// seconds: the game renames the old log at startup, and Windows then gives the new file
// the old file's creation time.
inline bool CurrentSession(std::uint64_t start, std::uint64_t opened, std::uint64_t written, std::uint64_t now) {
  constexpr std::uint64_t second = 10000000;
  return start && opened && start < opened + second && opened <= start + 120 * second && opened <= written &&
         written <= now;
}

class Parser {
 public:
  void Append(View chunk) {
    if (!decoded_) {
      while (prefix_.size() < 4 && !chunk.empty()) {
        prefix_.push_back(chunk.front());
        chunk.remove_prefix(1);
      }
      if (prefix_.size() < 4) return;
      decoded_ = true;
      wide_ = Starts(prefix_, "\xff\xfe") || (prefix_[1] == 0 && prefix_[3] == 0);
      const unsigned skip = Starts(prefix_, "\xff\xfe") ? 2 : Starts(prefix_, "\xef\xbb\xbf") ? 3 : 0;
      for (unsigned i = skip; i < 4; ++i) Byte(static_cast<unsigned char>(prefix_[i]));
      prefix_.clear();
    }
    for (unsigned char ch : chunk) {
      if (bad_) break;
      Byte(ch);
    }
  }
  bool invalid() const { return bad_; }
  const Stamp& opened() const { return stamp_; }
  bool FreePlay() const { return header_ && !bad_ && !half_ && phase_ != Phase::Locked && !TailDeparts(); }
  bool Fresh(Seconds processAge) const {
    return last_ <= processAge + 3 && processAge <= last_ + kMaxQuietSeconds;
  }
  bool Ready(Seconds processAge) const { return FreePlay() && Fresh(processAge); }

 private:
  // The map URL alone identifies local Free Play, so every phase after Locked allows
  // playback. The later records can sit in the game's write buffer for minutes. They
  // still lock playback if they contradict the URL.
  enum class Phase { Locked, Load, GameClass, World, Offline, Ready };

  void RecognizeMap(View url) {
    phase_ = Phase::Locked;
    const auto split = url.find('?');
    if (split == View::npos || split <= 2 || split > 96) return;
    const View arena = url.substr(0, split);
    // Stock arena package names only. Forbid IPs, hosts, paths and menus.
    if (arena.substr(split - 2) != "_p" || Starts(arena, "menu_")) return;
    for (char c : arena)
      if (!Digit(c) && !(c >= 'a' && c <= 'z') && c != '_') return;
    View cls, tags;
    bool offline = false, hasSlots = false;
    url.remove_prefix(split + 1);
    while (!url.empty()) {
      const auto end = url.find('?');
      const View item = url.substr(0, end);
      if (Starts(item, "game=tagame.") && cls.empty() && item.size() > 12)
        cls = item.substr(12);
      else if (Starts(item, "gametags=") && tags.empty() && item.size() > 9)
        tags = item.substr(9);
      else if (item == "freeplay" && tags.empty())
        tags = "freeplay";
      else if (item == "offline")
        offline = true;
      else if (Starts(item, "numpublicconnections=") || Starts(item, "numopenpublicconnections=")) {
        const auto slots = item.substr(item.find('=') + 1);
        if (slots.empty() || slots.size() > 2) return;
        for (char c : slots)
          if (!Digit(c)) return;
        hasSlots = true;
      } else if (Starts(item, "name=")) {
        if (end != View::npos) return;  // The player name is always last.
      } else if (item != "playtest" && item != "easy") {
        return;
      }
      if (end == View::npos) break;
      url.remove_prefix(end + 1);
    }
    if (hasSlots && !offline) return;
    const bool tutorial = cls == "gameinfo_tutorial_ta";
    if (!tutorial && cls != "gameinfo_soccar_ta" && cls != "gameinfo_freeplay_ta") return;
    if (tags != "freeplay" && !(tutorial && tags == "training")) return;
    map_.assign(arena);
    gameClass_.assign(cls);
    phase_ = Phase::Load;
  }

  static bool Departs(View s) {
    // Opening the play menu pings the regions. Searching has its own records.
    if (Starts(s, "matchmaking: all regions pinged:") || Starts(s, "matchmaking: failed to ping ")) return false;
    return Starts(s, "devnet:") || Starts(s, "joingame:") || Starts(s, "matchmaking:") ||
           Starts(s, "party: handleserverreserved") || Starts(s, "log: log file closed") || Starts(s, "exit:") ||
           Starts(s, "critical:") || Starts(s, "log: === critical error") || s.find("loadmap:") != View::npos ||
           s.find("browse:") != View::npos || s.find("nm_client") != View::npos ||
           s.find("nm_listenserver") != View::npos || s.find("pendingnetgame") != View::npos ||
           s.find("onlinegamejoingame_") != View::npos || s.find("clienttravel") != View::npos ||
           s.find("servertravel") != View::npos;
  }

  void Record(View s) {
    if (s.empty()) return;
    if (Starts(s, "log: log file open,")) {
      if (header_) bad_ = true;
      header_ = true;
      if (s.size() > 20) stamp_ = ParseStamp(s.substr(20));
      phase_ = Phase::Locked;
      return;
    }
    if (!header_ || s.front() != '[') {
      if (s.find("loadmap:") != View::npos || s.find("browse:") != View::npos ||
          Starts(s, "log: log file closed") || Starts(s, "exit:"))
        phase_ = Phase::Locked;
      return;
    }
    // Only engine-prefixed records may grant access. A player name or message containing
    // the word "Freeplay" cannot enable playback.
    std::size_t n = 1;
    Seconds elapsed = 0;
    while (n < s.size() && Digit(s[n]) && n <= 9) {
      elapsed = elapsed * 10 + Seconds(s[n] - '0');
      ++n;
    }
    if (n < 2 || n >= s.size() || s[n++] != '.') {
      phase_ = Phase::Locked;
      return;
    }
    const auto dot = n;
    while (n < s.size() && Digit(s[n])) ++n;
    if (n == dot || !Starts(s.substr(n), "] ")) {
      phase_ = Phase::Locked;
      return;
    }
    s.remove_prefix(n + 2);
    if (elapsed + 2 < last_) {
      bad_ = true;
      return;
    }
    if (elapsed > last_) last_ = elapsed;
    // Loading Free Play after an online match closes the old connection.
    if (phase_ == Phase::Load && Starts(s, "exit: tcpnetdriver_") && s.find(" shut down") != View::npos) return;
    if (Starts(s, "log: loadmap: ")) {
      RecognizeMap(s.substr(14));
    } else if (Starts(s, "log: game class is ")) {
      phase_ = phase_ == Phase::Load && s == "log: game class is '" + gameClass_ + "'" ? Phase::GameClass
                                                                                         : Phase::Locked;
    } else if (Starts(s, "log: bringing world ")) {
      phase_ = phase_ == Phase::GameClass && Starts(s, "log: bringing world " + map_ + ".theworld up for play (0) ")
                   ? Phase::World
                   : Phase::Locked;
    } else if (Starts(s, "scriptlog: matchtypeclass=")) {
      const bool local = s == "scriptlog: matchtypeclass=(matchtype_offline_ta)" ||
                         s == "scriptlog: matchtypeclass=(matchtype_tutorial_ta)" ||
                         s == "scriptlog: matchtypeclass=(matchtype_freeplay_ta)";
      phase_ = phase_ == Phase::World && local ? Phase::Offline : Phase::Locked;
    } else if (Starts(s, "log: #") && s.find("finished loading level:") != View::npos) {
      phase_ = phase_ == Phase::Offline ? Phase::Ready : Phase::Locked;
    } else if (Departs(s)) {
      phase_ = Phase::Locked;
    }
  }

  void Byte(unsigned char ch) {
    if (wide_) {
      if (!half_) {
        low_ = ch;
        half_ = true;
        return;
      }
      ch = ch ? 0xFF : low_;  // Mode markers contain ASCII only.
      half_ = false;
    }
    if (!ch || line_.size() > 65536) {
      bad_ = true;
      return;
    }
    if (ch == '\n') {
      if (!line_.empty() && line_.back() == '\r') line_.pop_back();
      Record(line_);
      line_.clear();
    } else {
      if (ch >= 'A' && ch <= 'Z') ch = static_cast<unsigned char>(ch + ('a' - 'A'));
      line_.push_back(static_cast<char>(ch));
    }
  }

  // A block flush usually cuts the last line short. Lock if the visible part already marks
  // a departure. A cut timestamp says nothing yet.
  bool TailDeparts() const {
    View s = line_;
    if (Starts(s, "[")) {
      const auto end = s.find("] ");
      if (end == View::npos) return false;
      s.remove_prefix(end + 2);
    }
    return Departs(s) && !(phase_ == Phase::Load && Starts(s, "exit:"));
  }

  Phase phase_ = Phase::Locked;
  std::string map_, gameClass_;
  bool header_ = false, bad_ = false;
  Stamp stamp_;
  Seconds last_ = 0;
  std::string prefix_, line_;
  bool decoded_ = false, wide_ = false, half_ = false;
  unsigned char low_ = 0;
};

}  // namespace chatter::mechanics::freeplay
