#include "mechanics/Runtime.h"

#include <bit>

#include "input/KeyNames.h"

namespace chatter::mechanics {
namespace {
constexpr int kStopKey = 0x7B;  // F12
}

bool Runtime::Arm(const MechanicsConfig& config) {
  if (!Validate(config).empty()) return false;
  {
    std::lock_guard<std::mutex> g(lock_);
    profile_ = std::make_shared<const MechanicsConfig>(config);
    info_ = {L"Waiting for Rocket League", L"Focus the game in Free Play or an online match.", false, true};
    env_.Note(L"ARMED");
  }
  wake_.notify_all();
  return true;
}

void Runtime::Stop(std::wstring why) {
  {
    std::lock_guard<std::mutex> g(lock_);
    if (profile_) env_.Note(L"DISARMED | " + why);
    profile_.reset();
    info_ = {L"Playback off", std::move(why), false, false};
  }
  wake_.notify_all();
}

void Runtime::Cancel(std::wstring why) {
  cancel_.store(true);
  {
    std::lock_guard<std::mutex> g(lock_);
    if (profile_) info_.last = std::move(why);
  }
  wake_.notify_all();
}

void Runtime::Shutdown() {
  quit_ = true;
  Stop(L"Bindly closed.");
}

RunInfo Runtime::Status() const {
  std::lock_guard<std::mutex> g(lock_);
  return info_;
}

bool Runtime::armed() const {
  std::lock_guard<std::mutex> g(lock_);
  return profile_ != nullptr;
}

void Runtime::Report(std::wstring state, bool ready, std::wstring last) {
  std::lock_guard<std::mutex> g(lock_);
  if (!profile_) return;
  const bool changed = info_.state != state || info_.ready != ready || (!last.empty() && info_.last != last);
  info_.state = std::move(state);
  info_.ready = ready;
  if (!last.empty()) info_.last = std::move(last);
  if (changed) env_.Note(info_.state + L" | " + info_.last);
}

void Runtime::Run() {
  using Window = RuntimeEnv::Window;
  std::shared_ptr<const MechanicsConfig> current;
  Edge edge;
  unsigned long session = 0;
  Window window = nullptr;
  uint64_t poll = 0;
  bool ok = false, wantsPad = false;
  while (!quit_) {
    std::shared_ptr<const MechanicsConfig> next;
    {
      std::lock_guard<std::mutex> g(lock_);
      next = profile_;
    }
    if (!next) {
      current.reset();
      if (env_.BlockWhileIdle()) {
        std::unique_lock<std::mutex> g(lock_);
        wake_.wait(g, [&] { return quit_.load() || profile_ != nullptr; });
      } else {
        env_.SleepMs(40);
      }
      continue;
    }
    if (next != current) {
      current = next;
      session = 0;
      window = nullptr;
      ok = false;
      edge = {};
      poll = 0;
      wantsPad = false;
      for (const auto& m : current->moves)
        for (const auto& t : m.trigger) wantsPad |= t.isGamepad();
    }
    const Window active = env_.Foreground();
    if (!active || window != active) {
      edge = {};
      ok = false;
      window = active;
      poll = 0;
    }
    const uint64_t now = env_.NowMs();
    if (now >= poll) {
      const unsigned long pid = env_.GameProcess(active);
      poll = now + 150;
      if (!pid) {
        ok = false;
        edge = {};
        Report(L"Focus Rocket League to resume");
      } else {
        if (session != pid) {
          // A restarted game is adopted without disarming.
          session = pid;
          edge = {};
          ok = false;
        }
        const bool wasOk = ok;
        // Outside an allowed session the session stays armed but locked, and unlocks by
        // itself once the guard passes again. Only the player can disarm.
        ok = env_.GuardCheck(pid);
        if (!ok)
          Report(L"Locked until Free Play or online match", false, env_.GuardStatus());
        else
          Report(env_.GuardStatus(), true, wasOk ? std::wstring() : L"Last check passed. Tap a trigger in Free Play or a match.");
      }
    }
    if (!ok || !session || !active) {
      edge = {};
      env_.SleepMs(12);
      continue;
    }
    if (env_.Blocked()) {
      edge = {};
      env_.SleepMs(6);
      continue;
    }
    int id = -1;
    bool kickoff = false;
    if (env_.TakeKickoff() && current->kickoffBot) {
      const size_t index = current->kickoffMove >= 0 && current->kickoffMove < int(current->moves.size())
                               ? static_cast<size_t>(current->kickoffMove)
                               : 0;
      const Move& target = current->moves[index];
      id = static_cast<int>(index * 2 + ((target.mirror && current->kickoffRight) ? 1 : 0));
      kickoff = true;
    }
    const auto triggerBits = [&] {
      const uint32_t buttons = wantsPad ? env_.PadButtons() : 0;
      uint64_t bits = 0;
      for (size_t j = 0; j < current->moves.size(); ++j)
        for (int side = 0; side < 2; ++side) {
          const Hotkey& t = current->moves[j].trigger[side];
          if (!t.valid()) continue;
          if (t.isGamepad() ? (buttons & t.gamepadButtons) != 0 : env_.KeyDown(static_cast<int>(t.vk)))
            bits |= 1ull << (2 * j + side);
        }
      return bits;
    };
    if (id < 0) {
      const uint64_t bits = triggerBits();
      // Exactly one trigger, newly pressed, and nothing else held.
      const uint64_t rises = edge.Read(bits, true);
      if (!rises || rises != bits || (rises & (rises - 1))) {
        env_.SleepMs(3);
        continue;
      }
      id = std::countr_zero(rises);
    }
    if (env_.Foreground() != active || env_.GameProcess(active) != session || !env_.GuardCheck(session)) {
      // Start over with a full check, which decides whether to disarm.
      ok = false;
      edge = {};
      poll = 0;
      continue;
    }
    const Move& move = current->moves[id / 2];
    const auto steps = BuildSequence(*current, static_cast<size_t>(id / 2), id % 2 != 0);
    std::wstring title = kickoff ? L"Kickoff \u2014 " : L"";
    title += move.name + (move.mirror ? (id % 2 ? L" R" : L" L") : L"");
    Report(env_.GuardStatus(), true, title);
    enum class Halt { None, StopKey, Cancel, MenuKey, Focus, Mode };
    cancel_.store(false);
    // Tap plays one sequence; holding the trigger repeats it until released or interrupted.
    for (;;) {
      uint64_t checkAt = env_.NowMs() + 80;
      Halt halt = Halt::None;
      const auto interrupted = [&] {
        if (cancel_.exchange(false))
          halt = Halt::Cancel;
        else if (env_.KeyDown(kStopKey))
          halt = Halt::StopKey;
        else if (env_.Blocked())
          halt = Halt::MenuKey;
        else if (env_.Foreground() != active)
          halt = Halt::Focus;
        return quit_ || halt != Halt::None;
      };
      const auto superseded = [&] {
        std::lock_guard<std::mutex> g(lock_);
        return current != profile_;
      };
      playing_ = true;
      const PlaybackResult result = env_.Play(steps, [&] {
        if (interrupted() || superseded()) return false;
        if (env_.WindowProcess(active) != session) {
          halt = Halt::Focus;
          return false;
        }
        const uint64_t t = env_.NowMs();
        if (t >= checkAt) {
          checkAt = t + 80;
          if (!env_.GuardCheck(session)) {
            halt = Halt::Mode;
            return false;
          }
          if (interrupted() || superseded()) return false;
        }
        return true;
      });
      playing_ = false;
      if (superseded()) break;
      if (halt == Halt::StopKey) {
        Report(env_.GuardStatus(), true, title + L" stopped. F12 pressed.");
        break;
      }
      if (halt == Halt::Cancel) {
        Report(env_.GuardStatus(), true, title + L" stopped. Emergency cancel.");
        break;
      }
      if (halt == Halt::Mode) {
        Report(L"Locked until Free Play or online match", false, title + L" cancelled. " + env_.GuardStatus());
        break;
      }
      if (result.fatal) {
        // A failed send is reported, but the armed session stays on so the player can retry.
        Report(env_.GuardStatus(), true, title + L" cancelled. " + result.message);
        break;
      }
      if (!result.ok) {
        // Only this move is cancelled. The next trigger is checked again.
        std::wstring why = halt == Halt::MenuKey ? L"Ctrl, Alt, Windows, Esc or a quick chat interrupted it."
                           : halt == Halt::Focus ? L"The game lost focus."
                                                 : std::wstring(result.message);
        if (result.key) why += L" Held: " + VkDisplayName(static_cast<uint32_t>(result.key));
        if (result.lateMs) why += L" Late by " + std::to_wstring(result.lateMs) + L" ms";
        Report(env_.GuardStatus(), true, title + L" cancelled. " + why);
        break;
      }
      Report(env_.GuardStatus(), true, title + L"   /   " + std::to_wstring(SequenceMs(move)) + L" ms sent");
      if (cancel_.exchange(false)) {
        Report(env_.GuardStatus(), true, title + L" stopped. Emergency cancel.");
        break;
      }
      if (kickoff) break;  // An automatic kickoff plays once, not until a button is released.
      // Continue only while this trigger alone is still held and the session is still valid.
      if (env_.Blocked() || env_.KeyDown(kStopKey)) break;
      if (env_.Foreground() != active || env_.GameProcess(active) != session || !env_.GuardCheck(session)) {
        ok = false;
        break;
      }
      if (triggerBits() != (1ull << id)) break;
    }
    edge = {};
    poll = 0;
  }
}

}  // namespace chatter::mechanics
