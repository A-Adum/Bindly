#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>

#include "config/ControllerSkin.h"
#include "ui/Renderer.h"

namespace chatter::ui {

// Owned by one ControllerArt::Resources, so brushes live exactly as long as their target.
class ControllerMaterial {
 public:
  bool Draw(ID2D1RenderTarget* rt, ID2D1Geometry* shell, const ControllerColors& palette, float density) {
    const auto material = palette.material;
    if (material == ShellMaterial::Satin) return true;
    const auto index = static_cast<size_t>(material);
    if (index >= reflections_.size()) return false;
    auto& sheen = reflections_[index];
    if (!sheen && !Reflection(rt, material, sheen)) return false;
    if (material == ShellMaterial::Translucent) {
      if (!Glass(rt, density)) return false;
    } else if (material == ShellMaterial::Carbon) {
      // Integrate the weave over a screen pixel. Fade to the average graphite
      // tone before individual bundles become smaller than a pixel.
      const float visibility = std::clamp((density - .32f) / .9f, 0.f, 1.f);
      if (visibility > 0) {
        const unsigned level = density <= 1 ? 0 : density <= 2 ? 1 : density <= 4 ? 2 : density <= 8 ? 3 : 4;
        auto& tile = carbon_[level];
        if (!tile && !Weave(rt, 24u << level, tile)) return false;
        tile->SetOpacity(visibility);
        rt->FillGeometry(shell, tile.get());
      }
    } else if (material == ShellMaterial::Brushed && density > .4f) {
      if (!metal_ && !Brushed(rt, metal_)) return false;
      // One row per output pixel, never enlarged into broad bands. The
      // horizontal variation is deliberately slow, like a polishing pass.
      metal_->SetTransform(D2D1::Matrix3x2F::Scale(1.f, 1.f / density));
      metal_->SetOpacity(std::clamp((density - .4f) / 1.5f, 0.f, 1.f));
      rt->FillGeometry(shell, metal_.get());
    }
    rt->FillGeometry(shell, sheen.get());
    return true;
  }

 private:
  std::array<ComPtr<ID2D1LinearGradientBrush>, static_cast<size_t>(ShellMaterial::Count)> reflections_;
  std::array<ComPtr<ID2D1BitmapBrush>, 5> carbon_;
  ComPtr<ID2D1BitmapBrush> metal_;
  ComPtr<ID2D1SolidColorBrush> ink_;
  ComPtr<ID2D1PathGeometry> tracks_, rails_;

  static bool Reflection(ID2D1RenderTarget* rt, ShellMaterial material, ComPtr<ID2D1LinearGradientBrush>& out) {
    const auto make = [&](D2D1_POINT_2F start, D2D1_POINT_2F end, std::initializer_list<D2D1_GRADIENT_STOP> stops) {
      ComPtr<ID2D1GradientStopCollection> colors;
      return SUCCEEDED(rt->CreateGradientStopCollection(stops.begin(), static_cast<UINT32>(stops.size()),
                                                       D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, colors.put())) &&
             SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(start, end),
                                                    colors.get(), out.put()));
    };
    const auto light = [](float a) { return D2D1::ColorF(0xEDF7FF, a); };
    const auto shade = [](float a) { return D2D1::ColorF(0x05132A, a); };
    if (material == ShellMaterial::Carbon) {
      return make({32, 62}, {392, 255}, {{0, shade(.22f)}, {.16f, shade(.08f)}, {.31f, light(.068f)},
                   {.53f, shade(.09f)}, {.68f, shade(.24f)}, {.89f, light(.045f)}, {1, shade(.12f)}});
    }
    if (material == ShellMaterial::Brushed) {
      return make({5, 110}, {433, 206}, {{0, shade(.18f)}, {.09f, shade(.04f)}, {.20f, light(.19f)},
                   {.25f, light(.29f)}, {.33f, light(.09f)}, {.46f, shade(.10f)}, {.54f, shade(.17f)},
                   {.63f, shade(.03f)}, {.78f, light(.19f)}, {.88f, light(.04f)}, {1, shade(.16f)}});
    }
    return make({32, 75}, {400, 272}, {{0, light(.10f)}, {.16f, light(.025f)}, {.28f, light(.20f)},
                 {.294f, light(.065f)}, {.32f, light(.035f)}, {.33f, light(.10f)}, {.342f, light(.02f)},
                 {.52f, shade(.06f)}, {.73f, light(.03f)}, {.82f, light(.14f)}, {.846f, light(.045f)}, {1, shade(.06f)}});
  }

  template<typename Sample>
  static bool Tile(ID2D1RenderTarget* rt, unsigned size, Sample sample, ComPtr<ID2D1BitmapBrush>& out) {
    auto pixels = std::make_unique_for_overwrite<uint32_t[]>(size * size);
    for (unsigned y = 0; y < size; ++y) {
      for (unsigned x = 0; x < size; ++x) {
        const float value = sample(x,y);
        const auto a = static_cast<uint32_t>(std::abs(value) * 255 + .5f);
        pixels[y * size + x] = value > 0 ? a * 0x01010101u : a << 24;
      }
    }
    const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    const auto props = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP);
    ComPtr<ID2D1Bitmap> bitmap;
    return SUCCEEDED(rt->CreateBitmap({size,size}, pixels.get(), size * 4, D2D1::BitmapProperties(format), bitmap.put())) &&
           SUCCEEDED(rt->CreateBitmapBrush(bitmap.get(), &props, nullptr, out.put()));
  }

  static bool Weave(ID2D1RenderTarget* rt, unsigned size, ComPtr<ID2D1BitmapBrush>& out) {
    // Four bundles make one seamless 2/2 twill repeat. Each tow spans two
    // crossings, with a rounded crest and a soft shadow where it passes under.
    const auto twill = [](float x, float y) {
      const int col = static_cast<int>(x), row = static_cast<int>(y);
      const int phase = (row - col + 4) % 4;
      const bool warp = phase < 2;
      const float u = warp ? x-col : y-row;
      const float v = .5f * (warp ? phase + y-row : 3-phase + x-col);
      const float crown = 4*u*(1-u) * 4*v*(1-v);
      const float fiber = .92f + .08f * std::cos(31.4159265f * u);
      return (warp ? .184f : .096f) * crown * fiber - .128f;
    };
    const float step = 4.f / size;
    if (!Tile(rt, size, [&](unsigned x, unsigned y) {
      float sum = 0;
      for (float dy : {.125f,.375f,.625f,.875f})
        for (float dx : {.125f,.375f,.625f,.875f}) sum += twill((x+dx)*step,(y+dy)*step);
      return sum / 16;
    },out)) return false;
    const float scale = 10.f / size;
    out->SetTransform(D2D1::Matrix3x2F::Scale(scale,scale) * D2D1::Matrix3x2F::Rotation(17));
    return true;
  }

  static bool Brushed(ID2D1RenderTarget* rt, ComPtr<ID2D1BitmapBrush>& out) {
    // Low-contrast, horizontally continuous hairlines. Interpolate across the
    // wrap point as well so there are no seams through the middle of a shell.
    return Tile(rt, 256, [](unsigned x, unsigned y) {
      const auto noise = [y](unsigned i) {
        uint32_t n = y * 0x9E3779B9u + (i % 4) * 0x85EBCA6Bu;
        n = (n ^ (n >> 16)) * 0x7FEB352Du;
        n = (n ^ (n >> 15)) * 0x846CA68Bu;
        return static_cast<float>(n >> 16) / 32768 - 1;
      };
      const float t = ((x % 64) + .5f) / 64;
      return .046f * std::lerp(noise(x/64), noise(x/64+1), t*t*(3-2*t));
    },out);
  }

  bool PrepareGlass(ID2D1RenderTarget* rt) {
    ComPtr<ID2D1Factory> factory;
    rt->GetFactory(factory.put());
    ComPtr<ID2D1GeometrySink> pen;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0u),ink_.put())) ||
        FAILED(factory->CreatePathGeometry(rails_.put())) || FAILED(rails_->Open(pen.put()))) return false;
    // Curved inner molding. These paths stay within all three silhouettes.
    pen->BeginFigure({56,110},D2D1_FIGURE_BEGIN_HOLLOW);
    pen->AddBezier({{42,155},{17,239},{37,257}});
    pen->AddBezier({{57,275},{72,230},{99,193}});
    pen->EndFigure(D2D1_FIGURE_END_OPEN);
    pen->BeginFigure({47,151},D2D1_FIGURE_BEGIN_HOLLOW);
    pen->AddBezier({{57,104},{67,68},{112,70}});
    pen->AddBezier({{149,71},{184,80},{230,80}});
    pen->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(pen->Close()) || FAILED(factory->CreatePathGeometry(tracks_.put())) ||
        FAILED(tracks_->Open(pen.put()))) return false;
    for (int i = 0; i < 4; ++i) {
      const float x = 88.f+i*5, y = 179.f-i*3;
      pen->BeginFigure({x,y},D2D1_FIGURE_BEGIN_HOLLOW);
      pen->AddLine({x+24,y-24});
      pen->AddLine({155.f+i*4,y-24});
      pen->AddLine({175.f+i*4,y-44});
      pen->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    return SUCCEEDED(pen->Close());
  }

  bool Glass(ID2D1RenderTarget* rt, float density) {
    if (!tracks_ && !PrepareGlass(rt)) return false;
    const auto ink = [&](float opacity) {
      ink_->SetColor(opacity < 0 ? D2D1::ColorF(0x061E39,-opacity) : D2D1::ColorF(0xDDFBFF,opacity));
      return ink_.get();
    };
    // Draw directly at the destination DPI. Even the small fasteners keep
    // their curved edges when the editor is expanded on a high-DPI monitor.
    D2D1_MATRIX_3X2_F saved;
    rt->GetTransform(&saved);
    rt->FillRoundedRectangle(D2D1::RoundedRect({115,94,345,169},18,18),ink(-.085f));
    rt->DrawRoundedRectangle(D2D1::RoundedRect({115,94,345,169},18,18),ink(.16f),.8f);
    for (int side = 0; side < 2; ++side) {
      const auto local = D2D1::Matrix3x2F::Scale(side ? -1.f : 1.f,1,{230,0}) * saved;
      rt->SetTransform(D2D1::Matrix3x2F::Translation(0,1.6f)*local);
      rt->DrawGeometry(rails_.get(),ink(-.24f),3.2f);
      rt->SetTransform(local);
      rt->DrawGeometry(rails_.get(),ink(.23f),1.4f);
      if (density > .55f) rt->DrawGeometry(tracks_.get(),ink(.23f),.85f);
      for (D2D1_POINT_2F p : {D2D1_POINT_2F{67,87}, {155,78}, {48,258}}) {
        rt->FillEllipse({p,6.2f,6.2f},ink(-.26f));
        rt->DrawEllipse({p,6.2f,6.2f},ink(.36f),.85f);
        rt->DrawEllipse({p,3.8f,3.8f},ink(.31f),1.3f);
        if (density > .75f) rt->DrawLine({p.x-1.8f,p.y+1.1f},{p.x+1.8f,p.y-1.1f},ink(-.66f),1.1f);
      }
      rt->SetTransform(D2D1::Matrix3x2F::Rotation(24,{64,215})*local);
      rt->FillRoundedRectangle(D2D1::RoundedRect({45,193,83,237},6,6),ink(-.24f));
      rt->DrawRoundedRectangle(D2D1::RoundedRect({45,193,83,237},6,6),ink(.22f),1);
      rt->FillRoundedRectangle(D2D1::RoundedRect({49,195,54,235},2,2),ink(.17f));
      if (density > .55f) {
        for (int i = 0; i < 7; ++i) {
          const float y = 202.f + i*4;
          rt->DrawLine({58,y},{78,y},ink(.17f),1.1f);
        }
      }
    }
    rt->SetTransform(saved);
    return true;
  }
};

}  // namespace chatter::ui
