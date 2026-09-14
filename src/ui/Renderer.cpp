#include "ui/Renderer.h"

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace chatter::ui {
namespace {
std::wstring Failure(const wchar_t* operation, HRESULT hr) {
  wchar_t code[32]{};
  swprintf_s(code, L" (0x%08X)", static_cast<unsigned>(hr));
  return std::wstring(operation) + code;
}
}

Renderer::~Renderer() { Shutdown(); }

bool Renderer::Initialize(HWND hwnd) {
  Shutdown();
  hwnd_ = hwnd;
  using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
  static auto pGetDpiForWindow = reinterpret_cast<GetDpiForWindowFn>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
  dpi_ = static_cast<float>(pGetDpiForWindow ? pGetDpiForWindow(hwnd) : 96);
  if (dpi_ <= 0) dpi_ = 96;
  RECT client{};
  GetClientRect(hwnd_, &client);
  pxWidth_ = static_cast<uint32_t>(std::max(0L, client.right));
  pxHeight_ = static_cast<uint32_t>(std::max(0L, client.bottom));
  HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.putVoid()));
  if (FAILED(hr)) { lastError_ = Failure(L"DirectWrite initialization failed", hr); return false; }
  // Hidden startup does not allocate a graphics device. The first visible paint does.
  if (!IsWindowVisible(hwnd_) || IsIconic(hwnd_) || !pxWidth_ || !pxHeight_) return true;
  return CreateDeviceResources() && CreateSwapChainResources();
}

void Renderer::Shutdown() {
  ReleaseDeviceResources();
  dwrite_.reset();
  hwnd_ = nullptr;
  pxWidth_ = pxHeight_ = 0;
  deviceLost_ = false;
}

bool Renderer::CreateDeviceResources() {
  UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
  constexpr D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                         D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
  HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
      ARRAYSIZE(levels), D3D11_SDK_VERSION, d3dDevice_.put(), nullptr, d3dContext_.put());
  if (FAILED(hr)) {
    hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels,
        ARRAYSIZE(levels), D3D11_SDK_VERSION, d3dDevice_.put(), nullptr, d3dContext_.put());
  }
  if (FAILED(hr)) { lastError_ = Failure(L"Direct3D initialization failed", hr); return false; }
  D2D1_FACTORY_OPTIONS options{};
  hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                        &options, d2dFactory_.putVoid());
  ComPtr<IDXGIDevice> dxgi;
  if (SUCCEEDED(hr)) hr = d3dDevice_->QueryInterface(__uuidof(IDXGIDevice), dxgi.putVoid());
  if (SUCCEEDED(hr)) hr = d2dFactory_->CreateDevice(dxgi.get(), d2dDevice_.put());
  if (SUCCEEDED(hr)) hr = d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,
                                                        d2dContext_.put());
  if (FAILED(hr)) { lastError_ = Failure(L"Direct2D initialization failed", hr); ReleaseDeviceResources(); return false; }
  d2dContext_->SetDpi(dpi_, dpi_);
  d2dContext_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  ++deviceGeneration_;
  deviceLost_ = false;
  return true;
}

bool Renderer::CreateSwapChainResources() {
  if (!d2dContext_ || !pxWidth_ || !pxHeight_) return false;
  HRESULT hr = S_OK;
  if (!swapChain_) {
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    hr = d3dDevice_->QueryInterface(__uuidof(IDXGIDevice), dxgi.putVoid());
    if (SUCCEEDED(hr)) hr = dxgi->GetAdapter(adapter.put());
    if (SUCCEEDED(hr)) hr = adapter->GetParent(__uuidof(IDXGIFactory2), factory.putVoid());
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = pxWidth_;
    desc.Height = pxHeight_;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    if (SUCCEEDED(hr)) hr = factory->CreateSwapChainForHwnd(d3dDevice_.get(), hwnd_, &desc,
                                                           nullptr, nullptr, swapChain_.put());
    if (SUCCEEDED(hr)) factory->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
  }
  ComPtr<IDXGISurface> surface;
  if (SUCCEEDED(hr)) hr = swapChain_->GetBuffer(0, __uuidof(IDXGISurface), surface.putVoid());
  D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
      D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), dpi_, dpi_);
  if (SUCCEEDED(hr)) hr = d2dContext_->CreateBitmapFromDxgiSurface(surface.get(), &props, target_.put());
  if (FAILED(hr)) { lastError_ = Failure(L"Presentation surface creation failed", hr); ReleaseDeviceResources(); deviceLost_ = true; return false; }
  d2dContext_->SetTarget(target_.get());
  rt_ = d2dContext_.get();
  lastError_.clear();
  return true;
}

void Renderer::ReleaseDeviceResources() {
  if (inFrame_ && d2dContext_) d2dContext_->EndDraw();
  inFrame_ = false;
  rt_ = nullptr;
  if (d2dContext_) d2dContext_->SetTarget(nullptr);
  target_.reset();
  d2dContext_.reset();
  d2dDevice_.reset();
  d2dFactory_.reset();
  swapChain_.reset();
  if (d3dContext_) { d3dContext_->ClearState(); d3dContext_->Flush(); }
  d3dContext_.reset();
  d3dDevice_.reset();
}

void Renderer::HandleDeviceLost() {
  ReleaseDeviceResources();
  deviceLost_ = true;
  // One invalidation, never a continuous rendering/recovery loop.
  if (hwnd_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Renderer::Resize(uint32_t width, uint32_t height) {
  if (width == pxWidth_ && height == pxHeight_) return;
  pxWidth_ = width;
  pxHeight_ = height;
  if (!swapChain_ || !width || !height || !IsWindowVisible(hwnd_) || IsIconic(hwnd_)) return;
  if (inFrame_) { d2dContext_->EndDraw(); inFrame_ = false; }
  rt_ = nullptr;
  d2dContext_->SetTarget(nullptr);
  target_.reset();
  HRESULT hr = swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
  if (FAILED(hr)) { lastError_ = Failure(L"Surface resize failed", hr); HandleDeviceLost(); return; }
  CreateSwapChainResources();
}

void Renderer::SetDpi(float dpi) {
  if (!std::isfinite(dpi) || dpi <= 0) return;
  dpi_ = dpi;
  if (d2dContext_) d2dContext_->SetDpi(dpi, dpi);
}

D2D1_SIZE_F Renderer::sizeDip() const {
  return D2D1::SizeF(static_cast<float>(pxWidth_) / scale(), static_cast<float>(pxHeight_) / scale());
}

bool Renderer::Begin() {
  if (inFrame_ || !hwnd_ || !IsWindowVisible(hwnd_) || IsIconic(hwnd_)) return false;
  RECT client{};
  GetClientRect(hwnd_, &client);
  uint32_t width = static_cast<uint32_t>(std::max(0L, client.right));
  uint32_t height = static_cast<uint32_t>(std::max(0L, client.bottom));
  if (!width || !height) return false;
  // Compare the real buffer too: WM_SIZE may have arrived while hidden.
  DXGI_SWAP_CHAIN_DESC1 desc{};
  if (swapChain_ && SUCCEEDED(swapChain_->GetDesc1(&desc)) &&
      (desc.Width != width || desc.Height != height)) {
    pxWidth_ = pxHeight_ = 0;
    Resize(width, height);
  } else { pxWidth_ = width; pxHeight_ = height; }
  if (!d2dContext_ && !CreateDeviceResources()) return false;
  if (!target_ && !CreateSwapChainResources()) return false;
  d2dContext_->SetTransform(D2D1::Matrix3x2F::Identity());
  d2dContext_->BeginDraw();
  inFrame_ = true;
  return true;
}

void Renderer::End() {
  if (!inFrame_) return;
  inFrame_ = false;
  HRESULT hr = d2dContext_->EndDraw();
  if (SUCCEEDED(hr)) hr = swapChain_->Present(1, 0);
  if (FAILED(hr)) { lastError_ = Failure(L"Frame presentation failed", hr); HandleDeviceLost(); }
}

}  // namespace chatter::ui
