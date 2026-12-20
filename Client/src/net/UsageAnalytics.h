#pragma once

#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace chatter {

enum class ChatChannel : int;

class UsageAnalytics {
 public:
  static UsageAnalytics& Get();

  bool Enabled() const;
  void SetEnabled(bool enabled);
  void Open();
  void Switch();
  void Sent(ChatChannel channel);
  void Blocked();
  void Aborted();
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
    unsigned blocked = 0, aborted = 0, simulated = 0;
    bool controller = false, overlay = false, mappings = false, stats = false;
    unsigned profiles = 0, wheels = 0, slots = 0;
    bool ready = false;

    std::string Encode(Clock::time_point now) const;
  };
  void Count(unsigned Session::*field);
  void Worker();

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
