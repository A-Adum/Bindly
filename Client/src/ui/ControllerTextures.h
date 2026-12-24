#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>

#include "config/ControllerSkin.h"

namespace chatter::ui {

// CPU pixels survive target loss and are shared by the editor and live overlay.
struct ControllerTexture {
  std::unique_ptr<uint8_t[]> pixels;  // premultiplied BGRA, top down
  unsigned width = 0, height = 0;
  uint64_t revision = 0;
  bool unreadable = false;
  int64_t marketId = 0;
  std::array<uint8_t, 32> marketDigest{};
};

// One local file per hardware style, independent of profiles and settings. File I/O
// and WIC run off the UI thread; only Poll publishes a completed change to renderers.
class ControllerTextures {
 public:
  explicit ControllerTextures(std::wstring directory);
  const ControllerTexture& Get(int style) const { return images_[style]; }
  bool busy() const { return worker_.valid(); }
  void Import(int style, std::wstring source);
  // Run on a worker. On success png contains only the static image data.
  // Community previews and installs compare the same sanitized image, excluding IEND.
  static bool Preview(std::string& png, ControllerTexture& image, bool marketDigest = false);
  void ImportBytes(int style, std::string png, int64_t marketId);
  void Remove(int style);
  bool Poll(std::wstring& error, std::chrono::milliseconds wait = {});

 private:
  using Images = std::array<ControllerTexture, kControllerModelCount>;
  struct Result {
    Images images;
    int style = -1;  // startup loads every model
    bool reloaded = false;
    std::wstring error;
  };
  void StartImport(int style, std::wstring source, std::string png, int64_t marketId);
  std::wstring directory_;
  Images images_;
  std::future<Result> worker_;
};

}  // namespace chatter::ui
