#pragma once

#include <array>
#include <cmath>
#include "ui/Renderer.h"
#include "ui/Theme.h"

namespace chatter::ui {

// The editor and the overlay use different D2D devices. Each keeps one sector path,
// rotated around the origin, and one brush for the lifetime of its render target.
class WheelArt {
 public:
  struct Sector {
    bool occupied = false;
    bool available = false;
    bool selected = false;
    bool cooling = false;
  };
  using Sectors = std::array<Sector, kRadialSectorCount>;

  bool Draw(ID2D1RenderTarget* rt, float cx, float cy, float radius, const Sectors& sectors) {
    if (!brush_ && FAILED(rt->CreateSolidColorBrush(theme::kBackground, brush_.put()))) return false;
    if (!path_ && !BuildPath(rt)) return false;
    D2D1_MATRIX_3X2_F saved;
    rt->GetTransform(&saved);
    const auto placement = D2D1::Matrix3x2F::Scale(radius / 240, radius / 240) *
                           D2D1::Matrix3x2F::Translation(cx, cy) * saved;
    rt->SetTransform(placement);
    auto disc = D2D1::Ellipse(D2D1::Point2F(), 240, 240);
    rt->FillEllipse(disc, Brush(theme::kInput));
    rt->DrawEllipse(disc, Brush(theme::kBorderStrong));
    disc.radiusX = disc.radiusY = 100;
    rt->FillEllipse(disc, Brush(theme::kBackground));
    rt->DrawEllipse(disc, Brush(theme::kBorder));
    for (size_t i = 0; i < sectors.size(); ++i) {
      const Sector& sector = sectors[i];
      rt->SetTransform(D2D1::Matrix3x2F::Rotation(45.0f * i) * placement);
      const auto fill = sector.selected ? theme::kAccentFill : sector.available ? theme::kCardHover :
                        sector.occupied ? theme::kSurface : theme::kBackground;
      const auto edge = sector.cooling ? theme::kWarning : sector.selected ? theme::kAccent : theme::kBorder;
      rt->FillGeometry(path_.get(), Brush(fill));
      rt->DrawGeometry(path_.get(), Brush(edge), sector.selected ? 2.5f : 1.0f);
      if (sector.selected) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(-16,-229,16,-225), 2, 2), Brush(edge));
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
