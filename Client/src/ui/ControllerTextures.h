#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>

namespace chatter::ui {

// CPU pixels survive target loss and are shared by the editor and live overlay.
struct ControllerTexture {
  std::unique_ptr<uint8_t[]> pixels;  // premultiplied BGRA, top down
  unsigned width = 0, height = 0;
  uint64_t revision = 0;
  bool unreadable = false;
};

// One local file per hardware style, independent of profiles and settings. File I/O
// and WIC run off the UI thread; only Poll publishes a completed change to renderers.
class ControllerTextures {
 public:
  explicit ControllerTextures(std::wstring directory);
  const ControllerTexture& Get(int style) const { return images_[style]; }
  bool busy() const { return worker_.valid(); }
  void Import(int style, std::wstring source);
  void Remove(int style);
  bool Poll(std::wstring& error, std::chrono::milliseconds wait = {});

 private:
  using Images = std::array<ControllerTexture, 2>;
  struct Result {
    Images images;
    int style = -1;  // startup loads both
    std::wstring error;
  };
  std::wstring directory_;
  Images images_;
  std::future<Result> worker_;
};

}  // namespace chatter::ui
