#pragma once

#include <array>
#include <cmath>
#include "ui/Motion.h"
#include "ui/Renderer.h"
#include "ui/Theme.h"

namespace chatter::ui {

// Editors follow the app theme. The game overlay supplies its own colors.
struct WheelPaint {
  D2D1_COLOR_F rim = theme::kInput;
  D2D1_COLOR_F rimEdge = theme::kBorderStrong;
  D2D1_COLOR_F center = theme::kBackground;
  D2D1_COLOR_F border = theme::kBorder;
  D2D1_COLOR_F slice = theme::kCardHover;
  D2D1_COLOR_F disabled = theme::kSurface;
  D2D1_COLOR_F selected = theme::kAccentFill;
  D2D1_COLOR_F highlight = theme::kAccent;
  D2D1_COLOR_F warning = theme::kWarning;
};

// The editor and the overlay use different D2D devices. Each keeps one sector path,
// rotated around the origin, and one brush for the lifetime of its render target.
class WheelArt {
 public:
  struct Sector {
    bool occupied = false;
    bool available = false;
    bool selected = false;
    bool cooling = false;
    float glow = 0.0f;   // 0..1 highlight strength; callers ease it toward `selected`
    float flash = 0.0f;  // 0..1 confirmation pulse
  };
  using Sectors = std::array<Sector, kRadialSectorCount>;

  bool Draw(ID2D1RenderTarget* rt, float cx, float cy, float radius, const Sectors& sectors,
            const WheelPaint& paint = {}) {
    if (!brush_ && FAILED(rt->CreateSolidColorBrush(paint.center, brush_.put()))) return false;
    if (!path_ && !BuildPath(rt)) return false;
    D2D1_MATRIX_3X2_F saved;
    rt->GetTransform(&saved);
    const auto placement = D2D1::Matrix3x2F::Scale(radius / 240, radius / 240) *
                           D2D1::Matrix3x2F::Translation(cx, cy) * saved;
    rt->SetTransform(placement);
    auto disc = D2D1::Ellipse(D2D1::Point2F(), 240, 240);
    rt->FillEllipse(disc, Brush(paint.rim));
    rt->DrawEllipse(disc, Brush(paint.rimEdge));
    disc.radiusX = disc.radiusY = 100;
    rt->FillEllipse(disc, Brush(paint.center));
    rt->DrawEllipse(disc, Brush(paint.border));
    // Lit sectors go last so their heavier outline and pulse sit above the neighbours.
    for (size_t n = 0; n < 2 * sectors.size(); ++n) {
      const size_t i = n % sectors.size();
      const Sector& sector = sectors[i];
      if ((sector.glow > 0) != (n >= sectors.size())) continue;
      const float grow = 1.0f + 0.035f * sector.flash;
      rt->SetTransform(D2D1::Matrix3x2F::Scale(grow, grow) *
                       D2D1::Matrix3x2F::Rotation(45.0f * i) * placement);
      const auto base = sector.available ? paint.slice : sector.occupied ? paint.disabled : paint.center;
      const auto fill = Mix(Mix(base, paint.selected, sector.glow), paint.highlight, 0.75f * sector.flash);
      const auto edge = sector.cooling ? paint.warning : Mix(paint.border, paint.highlight, sector.glow);
      rt->FillGeometry(path_.get(), Brush(fill));
      rt->DrawGeometry(path_.get(), Brush(edge), 1.0f + 1.5f * sector.glow);
      if (sector.glow > 0) {
        const float half = 16 * sector.glow;
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(-half,-229,half,-225), 2, 2), Brush(edge));
      }
    }
    rt->SetTransform(saved);
    return true;
  }

  ID2D1SolidColorBrush* Brush(D2D1_COLOR_F color) {
    brush_->SetColor(color);
    return brush_.get();
  }

 private:
  bool BuildPath(ID2D1RenderTarget* rt) {
    ComPtr<ID2D1Factory> factory;
    rt->GetFactory(factory.put());
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(path.put())) || FAILED(path->Open(sink.put()))) return false;
    // Parallel gaps between neighbours, not pie slices that taper to a point.
    auto corner = [](float r, float side) {
      const float a = 3.14159265f / 8 - 2.5f / r;
      return D2D1::Point2F(side * r * std::sin(a), -r * std::cos(a));
    };
    constexpr float outer = 235, inner = 106;
    sink->BeginFigure(corner(outer, -1), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddArc(D2D1::ArcSegment(corner(outer, 1), D2D1::SizeF(outer, outer), 0,
                                  D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(corner(inner, 1));
    sink->AddArc(D2D1::ArcSegment(corner(inner, -1), D2D1::SizeF(inner, inner), 0,
                                  D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return false;
    path_ = std::move(path);
    return true;
  }

  ComPtr<ID2D1SolidColorBrush> brush_;
  ComPtr<ID2D1PathGeometry> path_;
};

}  // namespace chatter::ui
