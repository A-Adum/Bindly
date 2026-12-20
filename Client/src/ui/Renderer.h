// Chatter - Direct3D 11 + Direct2D presentation surface.
//
// A flip-model DXGI swap chain owned by a D3D11 device, with a Direct2D 1.1 device
// context bound to its back buffer. There is no render loop: Begin()/End() are driven by
// WM_PAINT, which only happens after real input or an explicit invalidation. When the
// window is hidden or minimized nothing is created, drawn or presented.
#pragma once

#include <d2d1_1.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dwrite_3.h>
#include <dxgi1_3.h>
#include <windows.h>

#include <cstdint>
#include <string>

namespace chatter::ui {

// Tiny intrusive COM pointer; avoids pulling in WRL/ATL.
template <typename T>
class ComPtr {
 public:
  ComPtr() = default;
  ComPtr(const ComPtr& o) : p_(o.p_) { if (p_) p_->AddRef(); }
  ComPtr(ComPtr&& o) noexcept : p_(o.p_) { o.p_ = nullptr; }
  ~ComPtr() { reset(); }
  ComPtr& operator=(const ComPtr& o) {
    if (this != &o) { reset(); p_ = o.p_; if (p_) p_->AddRef(); }
    return *this;
  }
  ComPtr& operator=(ComPtr&& o) noexcept {
    if (this != &o) { reset(); p_ = o.p_; o.p_ = nullptr; }
    return *this;
  }
  void reset() { if (p_) { p_->Release(); p_ = nullptr; } }
  T*   get() const { return p_; }
  T*   operator->() const { return p_; }
  T**  put() { reset(); return &p_; }
  void** putVoid() { reset(); return reinterpret_cast<void**>(&p_); }
  explicit operator bool() const { return p_ != nullptr; }
  T* detach() { T* t = p_; p_ = nullptr; return t; }

 private:
  T* p_ = nullptr;
};

class Renderer {
 public:
  ~Renderer();

  bool Initialize(HWND hwnd);
  void Shutdown();
  bool valid() const { return rt_ != nullptr; }

  // Recreates the back-buffer bitmap for the new client size (pixels).
  void Resize(uint32_t pixelWidth, uint32_t pixelHeight);
  void SetDpi(float dpi);

  // False when the surface is unavailable (minimized, device lost and not yet restored).
  bool Begin();
  void End();

  ID2D1RenderTarget*   rt() const { return rt_; }
  ID2D1DeviceContext*  d2dContext() const { return d2dContext_.get(); }
  IDWriteFactory*      dwrite() const { return dwrite_.get(); }

  float       dpi() const { return dpi_; }
  float       scale() const { return dpi_ / 96.0f; }
  HWND hwnd() const { return hwnd_; }
  uint64_t deviceGeneration() const { return deviceGeneration_; }
  D2D1_SIZE_F sizeDip() const;
  const std::wstring& lastError() const { return lastError_; }

 private:
  bool CreateDeviceResources();
  bool CreateSwapChainResources();
  void ReleaseDeviceResources();
  void HandleDeviceLost();

  HWND                         hwnd_ = nullptr;
  ComPtr<ID3D11Device>         d3dDevice_;
  ComPtr<ID3D11DeviceContext>  d3dContext_;
  ComPtr<IDXGISwapChain1>      swapChain_;
  ComPtr<ID2D1Factory1>        d2dFactory_;
  ComPtr<ID2D1Device>          d2dDevice_;
  ComPtr<ID2D1DeviceContext>   d2dContext_;
  ComPtr<ID2D1Bitmap1>         target_;
  ComPtr<IDWriteFactory>       dwrite_;
  ID2D1RenderTarget*           rt_ = nullptr;  // == d2dContext_, not owned
  uint32_t                     pxWidth_ = 0;
  uint32_t                     pxHeight_ = 0;
  float                        dpi_ = 96.0f;
  bool                         inFrame_ = false;
  bool                         deviceLost_ = false;
  uint64_t                     deviceGeneration_ = 0;
  std::wstring                 lastError_;
};

}  // namespace chatter::ui
