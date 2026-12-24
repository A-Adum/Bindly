#pragma once

#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace chatter {

enum class ChatChannel : int;
// Completed means input dispatch finished, not that the game received the chat.
enum class DispatchResult { Completed, Prepare, Open, Type, Enter };

class UsageAnalytics {
 public:
  static UsageAnalytics& Get();

  bool Enabled() const;
  // dayFile holds the UTC date of the last report counted for this install. The first
  // call that enables reporting fixes it for the process; without it, none are claimed.
  void SetEnabled(bool enabled, std::wstring dayFile = {});
  void Open();
  void Switch();
  void RecordDispatch(DispatchResult result, ChatChannel channel, unsigned retries,
                      unsigned recovered, std::uint64_t elapsedMs);
  void Blocked();
  void Simulated();
  // First observation makes the session reportable. Flags are sticky; sizes are current.
  void Observe(bool controller, bool overlay, bool mappings, bool stats,
               unsigned profiles, unsigned wheels, unsigned slots);
  void Shutdown();

 private:
  UsageAnalytics() = default;
  ~UsageAnalytics();
  using Clock = std::chrono::steady_clock;
  struct Session {
    char id[33]{};
    Clock::time_point start{};
    unsigned seq = 0, opens = 0, switches = 0;
    unsigned team = 0, all = 0, party = 0;
    unsigned blocked = 0, simulated = 0;
    unsigned failedPrepare = 0, failedOpen = 0, failedType = 0, failedEnter = 0;
    unsigned retries = 0, recovered = 0;
    std::uint64_t dispatchMs = 0;
    bool controller = false, overlay = false, mappings = false, stats = false;
    unsigned profiles = 0, wheels = 0, slots = 0;
    bool newDay = false, newWeek = false, newMonth = false;
    bool ready = false;

    std::string Encode(Clock::time_point now) const;
  };
  void Count(unsigned Session::*field);
  void Worker(std::wstring dayFile);

  mutable std::mutex mutex_;
  std::condition_variable wake_;
  Session session_;
  bool enabled_ = false;
  bool stopping_ = false;
  HANDLE cancel_ = nullptr;
  std::thread worker_;
  std::once_flag shutdown_;
};

}  // namespace chatter
