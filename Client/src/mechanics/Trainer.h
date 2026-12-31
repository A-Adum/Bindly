// Bindly - Flipkit mechanics trainer: owns the mechanics configuration, mechanics.json and
// the worker thread. Private builds only (BINDLY_FLIPKIT); public builds never compile it.
//
// Threading: everything here is called on the UI thread. The worker reads only the
// immutable snapshot handed to Runtime::Arm(), so editing never races playback; any edit
// disarms first.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "config/Model.h"
#include "mechanics/Mechanics.h"
#include "mechanics/Runtime.h"

namespace chatter::mechanics {

class Trainer {
 public:
  struct Hooks {
    std::function<uint32_t()> padButtons;  // Bindly's active controller, Pad::* mask
    std::function<bool()> busy;            // Bindly is typing a quick chat or showing the wheel
    // Playlist id of the online session the Stats API is streaming (Online Free Play or an
    // online match), or 0 when none is live.
    std::function<int()> liveOnlinePlaylist;
    // True once per RoundStarted of the live online match.
    std::function<bool()> takeKickoff;
  };

  explicit Trainer(Hooks hooks);
  ~Trainer();
  Trainer(const Trainer&) = delete;
  Trainer& operator=(const Trainer&) = delete;

  // Loads mechanics.json, or imports Flipkit.settings found beside Bindly on first run,
  // then starts the worker. Never arms.
  void Start();
  void Shutdown();

  MechanicsConfig& config() { return config_; }
  // Saves the current configuration. Keeps an armed session armed with the new copy.
  void Changed();
  bool Arm(const Settings& bindly, std::wstring* why);
  void Disarm(std::wstring why = L"Playback stopped.");
  void Cancel(std::wstring why = L"Playback stopped.");
  RunInfo Status() const { return runtime_.Status(); }
  bool armed() const { return runtime_.armed(); }
  bool playing() const { return runtime_.playing(); }

  // Replaces the configuration with a Flipkit 0.1 settings file and saves it.
  bool Import(const std::wstring& path, std::vector<std::wstring>* notes, std::wstring* error);
  // One-time message about loading or importing, shown on the Mechanics page.
  const std::wstring& notice() const { return notice_; }
  void ClearNotice() { notice_.clear(); }
  bool saveFault() const { return saveFault_; }

  static std::wstring StoragePath();

 private:
  class WinEnv;
  void Save();

  std::unique_ptr<WinEnv> env_;
  Runtime runtime_;
  std::thread thread_;
  MechanicsConfig config_ = DefaultConfig();
  std::wstring notice_;
  bool saveFault_ = false;
};

}  // namespace chatter::mechanics
