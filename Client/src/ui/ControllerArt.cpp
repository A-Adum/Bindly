#include "ui/ControllerArt.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <span>
#include <string_view>

#include "ui/ControllerMaterial.h"
#include "ui/ControllerTextures.h"
#include "ui/Motion.h"
#include "ui/Renderer.h"

namespace chatter::ui {
namespace {

struct Placement {
  float x, y, scale;
};

Placement Fit(D2D1_RECT_F bounds) {
  const float w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
  const float s = std::min(w / 460, h / 300);
  return {bounds.left + (w - 460 * s) / 2, bounds.top + (h - 300 * s) / 2, s};
}

// All positions are button centers. A stick's entire socket is clickable even
// while the cap moves. Only the PlayStation layout has a touchpad switch.
enum Label { LT, RT, LB, RB, LS, RS, L2, R2, L1, R1, L3, R3, PS, A, B, X, Y, NoLabel };
constexpr std::wstring_view kLabels[] = {
    L"LT", L"RT", L"LB", L"RB", L"LS", L"RS", L"L2", L"R2", L"L1", L"R1", L"L3", L"R3", L"PS",
    L"A", L"B", L"X", L"Y"};

struct Control {
  uint32_t bit;
  float x, y, w, h, radius;
  Label label = NoLabel;

  D2D1_ROUNDED_RECT Shape(float expand = 0, float drop = 0) const {
    const float u = w / 2 + expand, v = h / 2 + expand;
    return D2D1::RoundedRect({x - u, y + drop - v, x + u, y + drop + v}, radius + expand, radius + expand);
  }

  bool Contains(float px, float py) const {
    const float dx = std::max(0.0f, std::abs(px - x) - (w / 2 - radius));
    const float dy = std::max(0.0f, std::abs(py - y) - (h / 2 - radius));
    return dx * dx + dy * dy <= radius * radius;
  }
};

constexpr auto Layout(int model) {
  const bool ps = IsPlayStation(model), ds4 = model == kDualShock4;
  const float dx = ds4 ? 88.f : ps ? 96.f : 161.f, dy = ds4 ? 116.f : ps ? 124.f : 183.f;
  const float fx = ds4 ? 372.f : ps ? 364.f : 356.f, fy = ds4 ? 116.f : 124.f;
  const float arm = ps ? 23.0f : 21.5f, corner = ps ? 7.5f : 4.0f;
  const float shoulder = ds4 ? 91.f : 105.f;
  const float stick = ds4 ? 155.f : 160.f, stickY = ds4 ? 187.f : 181.f;
  const Control touch{Pad::Touchpad, 230, ds4 ? 95.f : 89.f, ds4 ? 148.f : 134.f, ds4 ? 65.f : 61.f, ds4 ? 7.f : 11.f};
  return std::array{
      Control{Pad::LT, shoulder, 19, 58, 28, 10, ps ? L2 : LT},
      Control{Pad::RT, 460-shoulder, 19, 58, 28, 10, ps ? R2 : RT},
      Control{Pad::LB, shoulder, 49, 82, 24, 10, ps ? L1 : LB},
      Control{Pad::RB, 460-shoulder, 49, 82, 24, 10, ps ? R1 : RB},
      Control{Pad::LeftThumb, ps ? stick : 104.f, ps ? stickY : 124.f, 72, 72, 36, ps ? L3 : LS},
      Control{Pad::RightThumb, ps ? 460-stick : 299.f, ps ? stickY : 183.f, 72, 72, 36, ps ? R3 : RS},
      Control{Pad::DPadUp, dx, dy - arm, 20, 23, corner},
      Control{Pad::DPadDown, dx, dy + arm, 20, 23, corner},
      Control{Pad::DPadLeft, dx - arm, dy, 23, 20, corner},
      Control{Pad::DPadRight, dx + arm, dy, 23, 20, corner},
      Control{Pad::Y, fx, fy-32, 32, 32, 16, ps ? NoLabel : Y},
      Control{Pad::B, fx+32, fy, 32, 32, 16, ps ? NoLabel : B},
      Control{Pad::A, fx, fy+32, 32, 32, 16, ps ? NoLabel : A},
      Control{Pad::X, fx-32, fy, 32, 32, 16, ps ? NoLabel : X},
      ps ? Control{Pad::Back, ds4 ? 135.f : 143.f, 83, 17, 28, 8.5f} : Control{Pad::Back, 192, 125, 27, 27, 13.5f},
      ps ? Control{Pad::Start, ds4 ? 325.f : 317.f, 83, 17, 28, 8.5f} : Control{Pad::Start, 268, 125, 27, 27, 13.5f},
      ps ? Control{Pad::Guide, 230, ds4 ? 181.f : 168.f, 31, 31, 15.5f, PS} : Control{Pad::Guide, 230, 90, 38, 38, 19},
      ds4 ? touch : ps ? Control{Pad::Misc1, 230, 201, 36, 16, 8} : Control{Pad::Misc1, 230, 155, 38, 23, 11.5f},
      touch};
}

std::span<const Control> Buttons(int model) {
  static constexpr auto xbox = Layout(kXbox), dual = Layout(kDualSense), ds4 = Layout(kDualShock4);
  if (model == kDualSense) return dual;
  const auto& controls = model == kDualShock4 ? ds4 : xbox;
  return std::span<const Control>(controls).first(controls.size() - 1);
}

SkinPart ControlPart(uint32_t bit, bool ps) {
  switch (bit) {
    case Pad::A: return SkinPart::FaceA;
    case Pad::B: return SkinPart::FaceB;
    case Pad::X: return SkinPart::FaceX;
    case Pad::Y: return SkinPart::FaceY;
    case Pad::DPadUp: case Pad::DPadDown: case Pad::DPadLeft: case Pad::DPadRight: return SkinPart::DPad;
    case Pad::LeftThumb: return SkinPart::LeftStick;
    case Pad::RightThumb: return SkinPart::RightStick;
    case Pad::LT: return SkinPart::LeftTrigger;
    case Pad::RT: return SkinPart::RightTrigger;
    case Pad::LB: return SkinPart::LeftBumper;
    case Pad::RB: return SkinPart::RightBumper;
    case Pad::Guide: return ps ? SkinPart::Shoulders : SkinPart::Center;
    case Pad::Touchpad: return SkinPart::Center;
    default: return SkinPart::Shoulders;
  }
}

// The symmetric outlines are specified only from the top center to the
// bottom center. Reverse the control points to trace the other half.
bool Path(ID2D1Factory* factory, ComPtr<ID2D1PathGeometry>& path, D2D1_POINT_2F start,
          std::initializer_list<D2D1_BEZIER_SEGMENT> curves, bool symmetric = true) {
  ComPtr<ID2D1GeometrySink> sink;
  if (FAILED(factory->CreatePathGeometry(path.put())) || FAILED(path->Open(sink.put()))) return false;
  sink->BeginFigure(start, D2D1_FIGURE_BEGIN_FILLED);
  sink->AddBeziers(curves.begin(), static_cast<UINT32>(curves.size()));
  if (symmetric) {
    const auto mirror = [start](D2D1_POINT_2F p) { return D2D1::Point2F(2 * start.x - p.x, p.y); };
    for (auto it = curves.end(); it != curves.begin();) {
      --it;
      const auto end = it == curves.begin() ? start : (it - 1)->point3;
      sink->AddBezier({mirror(it->point2), mirror(it->point1), mirror(end)});
    }
  }
  sink->EndFigure(D2D1_FIGURE_END_CLOSED);
  return SUCCEEDED(sink->Close());
}

// The sliver of a shape left uncovered by a vertically shifted copy of itself:
// its upper edge for a positive shift, its lower edge for a negative one.
bool Rim(ID2D1Factory* factory, ID2D1Geometry* shape, float shift, ComPtr<ID2D1PathGeometry>& rim) {
  ComPtr<ID2D1GeometrySink> sink;
  return SUCCEEDED(factory->CreatePathGeometry(rim.put())) && SUCCEEDED(rim->Open(sink.put())) &&
         SUCCEEDED(shape->CombineWithGeometry(shape, D2D1_COMBINE_MODE_EXCLUDE,
                                              D2D1::Matrix3x2F::Translation(0, shift), .025f, sink.get())) &&
         SUCCEEDED(sink->Close());
}

// Controller-space artwork. Each print has a base layer and a highlight. Keep the
// strongest shapes on the handles, clear of the moving caps and face buttons.
struct ShellPrint {
  ShellDesign design = ShellDesign::Clean;
  ComPtr<ID2D1PathGeometry> base, accent;

  static void Pattern(ID2D1GeometrySink* sink, ShellDesign design, bool highlight) {
    if (design == ShellDesign::Circuit) sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    for (int side = 0; side < 2; ++side) {
      auto at = [side](float x, float y) { return D2D1::Point2F(side ? 460 - x : x, y); };
      auto polygon = [&](std::initializer_list<D2D1_POINT_2F> points) {
        sink->BeginFigure(*points.begin(), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLines(points.begin() + 1, static_cast<UINT32>(points.size() - 1));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
      };
      switch (design) {
        case ShellDesign::Racing: {
          const float offset = highlight ? 29 : 0, width = highlight ? 5 : 22;
          const float x = 196 - offset;
          polygon({at(x, 40), at(x-width, 40), at(x-150-width, 300), at(x-150, 300)});
          break;
        }
        case ShellDesign::Bolt: {
          const float x = highlight ? 0 : 6;
          polygon({at(142+x, 133), at(81+x, 200), at(105+x, 194), at(24+x, 286),
                   at(61+x, 222), at(39+x, 227)});
          polygon({at(41+x, 151), at(82+x, 62), at(109+x, 45), at(66+x, 108),
                   at(79+x, 104)});
          break;
        }
        case ShellDesign::Circuit: {
          // Chamfered traces with round solder pads, drawn as filled paths.
          for (int i = 0; i < 4; ++i) {
            const float x = 29 + 14.0f*i, y = 194 + 10.0f*i, end = 265 - 9.0f*i;
            const float bend = 42 - 6.0f*i, tip = 108 + 6.0f*i;
            const float w = highlight ? 1.6f : 3.6f;
            polygon({at(x-w, end), at(x-w, y-w/2), at(x+bend-w/2, y-bend-w),
                     at(tip, y-bend-w), at(tip, y-bend+w), at(x+bend+w/2, y-bend+w),
                     at(x+w, y+w/2), at(x+w, end)});
            const float r = highlight ? 5 : 7;
            sink->BeginFigure(at(x-r, end), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddBezier({at(x-r, end-1.33f*r), at(x+r, end-1.33f*r), at(x+r, end)});
            sink->AddBezier({at(x+r, end+1.33f*r), at(x-r, end+1.33f*r), at(x-r, end)});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
          }
          break;
        }
        case ShellDesign::Hex: {
          for (int row = 0; row < 11; ++row) {
            for (int col = 0; col < 5; ++col) {
              if (highlight && (row * 3 + col * 2 + side) % 7 != 0) continue;
              const float x = 14 + col * 27.7f + (row % 2) * 13.85f, y = 58 + row * 24.0f;
              auto cell = [&](float r) {
                const float d = r * 0.866f;
                polygon({at(x,y-r), at(x+d,y-r/2), at(x+d,y+r/2),
                         at(x,y+r), at(x-d,y+r/2), at(x-d,y-r/2)});
              };
              cell(15.7f);
              if (!highlight) cell(13.5f);  // Alternate fill leaves the center open.
            }
          }
          break;
        }
        case ShellDesign::Topo: {
          for (int i = -2; i < 12; ++i) {
            if ((i % 4 == 0) != highlight) continue;
            const float x = 13.0f*i, w = highlight ? 4.2f : 2;
            sink->BeginFigure(at(x-56, 302), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddBezier({at(x-60, 231), at(x+39, 265), at(x+18, 177)});
            sink->AddBezier({at(x-4, 87), at(x+112, 144), at(x+84, 34)});
            sink->AddLine(at(x+84+w, 34));
            sink->AddBezier({at(x+112+w, 144), at(x-4+w, 87), at(x+18+w, 177)});
            sink->AddBezier({at(x+39+w, 265), at(x-60+w, 231), at(x-56+w, 302)});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
          }
          break;
        }
        case ShellDesign::Camo: {
          // Staggered digital camo patches; coalesce adjacent pixels into strips.
          constexpr const char* rows[] = {"001112220010", "110012001111", "120000011222", "222011110020",
                                          "010011222200", "011100022001", "002211000111", "102222110000"};
          for (int row = 0; row < 19; ++row) {
            const char* cells = rows[(row + side * 3) % std::size(rows)];
            const float y = 48 + row * 13.0f;
            const float shift = ((row / 8 + side) % 2) * 26.0f;
            for (int start = 0, end; start < 12; start = end) {
              end = start + 1;
              while (end < 12 && cells[end] == cells[start]) ++end;
              if (cells[start] != (highlight ? '2' : '1')) continue;
              const float x = start * 13 - shift, right = end * 13 - shift;
              polygon({at(x,y), at(right,y), at(right,y+13), at(x,y+13)});
            }
          }
          break;
        }
        case ShellDesign::Tide: {
          // Each crest rolls into a hook, with smaller breakers below it.
          const float offset = side ? 14.f : 0.f;
          if (!highlight) {
            sink->BeginFigure(at(-4,305), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(at(-4,186));
            sink->AddBezier({at(40,196),at(37,137+offset),at(92,149+offset)});
            sink->AddBezier({at(109,153+offset),at(116,169+offset),at(106,181+offset)});
            sink->AddBezier({at(99,160+offset),at(73,175+offset),at(84,198+offset)});
            sink->AddBezier({at(99,227),at(134,208),at(179,241)});
            sink->AddLine(at(170,305));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
          } else {
            sink->BeginFigure(at(2,193), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddBezier({at(47,198),at(35,140+offset),at(91,147+offset)});
            sink->AddBezier({at(108,149+offset),at(119,166+offset),at(105,183+offset)});
            sink->AddBezier({at(110,164+offset),at(96,171+offset),at(93,163+offset)});
            sink->AddLine(at(86,171+offset));
            sink->AddLine(at(83,161+offset));
            sink->AddBezier({at(52,164+offset),at(43,218),at(2,193)});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            for (int i = 0; i < 4; ++i) {
              const float y = 215 + i * 16.f;
              sink->BeginFigure(at(1,y), D2D1_FIGURE_BEGIN_FILLED);
              sink->AddBezier({at(34,y+18),at(54,y-27),at(74,y-13)});
              sink->AddBezier({at(48,y-19),at(40,y+27),at(1,y)});
              sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            }
          }
          break;
        }
        case ShellDesign::Alpine: {
          const float h = side ? 169.f : 152.f;
          if (!highlight) {
            polygon({at(0,227),at(38,h+29),at(50,h+41),at(77,h),at(113,215),at(141,199),
                     at(163,244),at(163,304),at(0,304)});
          } else {
            polygon({at(52,h+38),at(77,h),at(101,h+42),at(78,h+21),at(80,h+31),at(71,h+24)});
            polygon({at(20,h+53),at(38,h+29),at(54,h+49),at(38,h+39)});
            for (int i = 0; i < 5; ++i) {
              const float x = 18 + 16.f*i, y = 221 + (i % 3) * 10.f - i*2;
              polygon({at(x,y),at(x+5,y+12),at(x+2,y+11),at(x+8,y+19),at(x+1,y+17),
                       at(x+1,y+22),at(x-1,y+22),at(x-1,y+17),at(x-8,y+19),at(x-2,y+11),at(x-5,y+12)});
            }
          }
          break;
        }
        case ShellDesign::Kintsugi: {
          // Vary both the branch points and the width of each gold vein.
          const float dx = side ? 16.f : -3.f;
          auto vein = [&](std::initializer_list<D2D1_POINT_2F> line) {
            const float w = highlight ? 1.3f : 3.f;
            const auto* p = line.begin();
            sink->BeginFigure(at(p->x-w,p->y),D2D1_FIGURE_BEGIN_FILLED);
            for (++p; p != line.end(); ++p) sink->AddLine(at(p->x-w,p->y+.4f));
            while (p != line.begin()) { --p; sink->AddLine(at(p->x+w,p->y-.6f)); }
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
          };
          vein({{142,46},{138,77},{124+dx,109},{133,124},{98,164},{65+dx,171},{54,204},
                {63+dx,227},{39,246},{43,264},{25+dx,298}});
          vein({{54,204},{32,199},{24,178},{7,168}});
          vein({{63+dx,227},{87,231},{134,205},{140,190}});
          vein({{133,124},{168,128},{184+dx,111},{195,72},{228,49}});
          break;
        }
        case ShellDesign::Nova: {
          constexpr D2D1_POINT_2F stars[] = {{39,235},{80,194},{63,152},{121,73},{64,258},
              {29,205},{88,231},{109,173},{52,183},{146,94},{92,65},{25,251},{45,137},{155,65}};
          for (size_t i = 0; i < std::size(stars); ++i) {
            if ((i < 4) != highlight) continue;
            const float x = stars[i].x, y = stars[i].y + (side && i % 2 ? 8 : 0);
            const float r = highlight ? (i == 0 ? 21.0f : 14.0f) : (i % 2 ? 7.0f : 4.0f);
            const float d = r * 0.22f;
            polygon({at(x,y-r), at(x+d,y-d), at(x+r*.8f,y), at(x+d,y+d),
                     at(x,y+r), at(x-d,y+d), at(x-r*.8f,y), at(x-d,y-d)});
          }
          break;
        }
        default: break;
      }
    }
  }

  bool Prepare(ID2D1PathGeometry* shell, ShellDesign next) {
    if (next == design || next == ShellDesign::Clean || next == ShellDesign::Pulse ||
        next == ShellDesign::Ghost) return true;
    ComPtr<ID2D1Factory> factory;
    shell->GetFactory(factory.put());
    // Intersect once when switching prints, not on each analog input or tint change.
    for (bool highlight : {false, true}) {
      auto& clipped = highlight ? accent : base;
      ComPtr<ID2D1PathGeometry> ink;
      ComPtr<ID2D1GeometrySink> sink;
      if (FAILED(factory->CreatePathGeometry(ink.put())) || FAILED(ink->Open(sink.put()))) return false;
      Pattern(sink.get(), next, highlight);
      if (FAILED(sink->Close()) || FAILED(factory->CreatePathGeometry(clipped.put())) ||
          FAILED(clipped->Open(sink.put())) ||
          FAILED(shell->CombineWithGeometry(ink.get(), D2D1_COMBINE_MODE_INTERSECT, nullptr, .025f, sink.get())) ||
          FAILED(sink->Close())) return false;
    }
    design = next;
    return true;
  }
};

enum Finish { Shell, Trim, Key, Shoulder, CenterKey, Rubber, Dish, Selected, Live, DetailBase,
              FinishCount = DetailBase + kDetailCount };
struct Tones {
  uint32_t top, middle, bottom;
  bool operator==(const Tones&) const = default;
};

uint32_t Mix(uint32_t a, uint32_t b, int percent) {
  uint32_t result = 0;
  for (int shift : {0, 8, 16}) {
    const auto x = (a >> shift) & 255, y = (b >> shift) & 255;
    result |= ((x * (100 - percent) + y * percent + 50) / 100) << shift;
  }
  return result;
}

bool Light(uint32_t rgb) {
  return (rgb >> 16) * 299 + ((rgb >> 8) & 255) * 587 + (rgb & 255) * 114 >= 145000;
}

uint32_t Contrast(uint32_t rgb) { return Light(rgb) ? 0x101523 : 0xF8FAFF; }

Tones Bevel(uint32_t color) {
  return {Mix(color, 0xFFFFFF, 16), color, Mix(color, 0x030710, 28)};
}

constexpr uint32_t kHover = 0x51BAFF;
constexpr float kThickness = 4;  // visible lower side of the shell
constexpr float kKeyHeight = 3, kKeyTravel = 2;
constexpr uint32_t kDpad = Pad::DPadLeft | Pad::DPadUp | Pad::DPadRight | Pad::DPadDown;
constexpr uint32_t kFace = Pad::A | Pad::B | Pad::X | Pad::Y;

constexpr double kRippleSeconds = 0.8;

// 0..1 position in a cycle of `period` seconds. Reduced as a double: uptimes are long.
float Phase(double seconds, double period, double offset = 0) {
  const double cycles = seconds / period + offset;
  return static_cast<float>(cycles - std::floor(cycles));
}

// Repeatable 0..1 noise, so particles need no stored state.
float Noise(uint32_t a, uint32_t b) {
  uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu;
  h = (h ^ h >> 15) * 0x2C1B3C6Du;
  h = (h ^ h >> 12) * 0x297A2D39u;
  return static_cast<float>((h ^ h >> 15) >> 8) / 16777216.0f;
}

struct State {
  bool selected, held, hovered;
  Finish Surface(Finish idle) const { return selected ? Selected : held ? Live : idle; }
};

}  // namespace

struct ControllerArt::Resources {
  ComPtr<ID2D1RenderTarget> rt;
  ComPtr<ID2D1SolidColorBrush> solid;
  ComPtr<ID2D1LinearGradientBrush> shades[FinishCount];
  ComPtr<ID2D1LinearGradientBrush> gloss, shadow;  // fade from white or black to clear
  ComPtr<ID2D1LinearGradientBrush> rainbow, band;
  ComPtr<ID2D1RadialGradientBrush> clouds[3], ring;
  ComPtr<ID2D1PathGeometry> star, knurl, gripTexture, touchTexture;
  SkinMotion motion;
  std::array<double, std::tuple_size_v<decltype(Layout(kDualSense))>> pressedAt;
  uint32_t held = 0;
  int model = -1;
  float pixelsPerUnit = 1;
  ComPtr<IDWriteTextLayout> labels[NoLabel];
  ComPtr<ID2D1PathGeometry> guide, inset, bridge;
  struct Housing {
    ComPtr<ID2D1PathGeometry> shell, grip, top, bottom, ridge, dimples;
    ShellPrint print;
    ComPtr<ID2D1BitmapBrush> image;
    uint64_t revision = 0;
  };
  std::array<Housing, kControllerModelCount> housings;
  ControllerMaterial material;
  ControllerColors palette{};
  Tones tones[FinishCount]{};

  bool ApplyTexture(Housing& housing, const ControllerTexture& texture) {
    auto& image = housing.image;
    if (texture.revision == housing.revision && bool(image) == bool(texture.pixels)) return true;
    image.reset();
    housing.revision = texture.revision;
    if (!texture.pixels) return true;

    // Bitmap brushes are target-bound. Upload once, then let the same shell
    // geometry that paints the factory finish clip a centered cover crop.
    const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    ComPtr<ID2D1Bitmap> bitmap;
    if (FAILED(rt->CreateBitmap({texture.width, texture.height}, texture.pixels.get(), 4 * texture.width,
                                D2D1::BitmapProperties(format, 96, 96), bitmap.put())) ||
        FAILED(rt->CreateBitmapBrush(bitmap.get(), image.put()))) return false;
    const float scale = std::max(444.0f / texture.width, 240.0f / texture.height);
    image->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
        D2D1::Matrix3x2F::Translation(230 - texture.width * scale / 2, 173 - texture.height * scale / 2));
    return true;
  }

  bool Gradient(std::initializer_list<D2D1_GRADIENT_STOP> stops, ComPtr<ID2D1GradientStopCollection>& out,
                D2D1_EXTEND_MODE extend = D2D1_EXTEND_MODE_CLAMP) {
    return SUCCEEDED(rt->CreateGradientStopCollection(stops.begin(), static_cast<UINT32>(stops.size()),
                                                      D2D1_GAMMA_2_2, extend, out.put()));
  }

  // Tinted light for the effects that move over the shell.
  bool TintEffects(const ControllerColors& next) {
    ComPtr<ID2D1GradientStopCollection> stops;
    const uint32_t beam = Mix(next.lights, 0xFFFFFF, 40);
    if (!Gradient({{0, D2D1::ColorF(beam, 0)}, {0.5f, D2D1::ColorF(beam, 0.75f)}, {1, D2D1::ColorF(beam, 0)}}, stops) ||
        FAILED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0,0}, {1,0}), stops.get(),
                                             band.put()))) return false;
    const auto radial = D2D1::RadialGradientBrushProperties({0,0}, {0,0}, 1, 1);
    const uint32_t tints[] = {next.live, next.selected, next.lights};
    for (int i = 0; i < 3; ++i) {
      if (!Gradient({{0, D2D1::ColorF(tints[i], 0.62f)}, {1, D2D1::ColorF(tints[i], 0)}}, stops) ||
          FAILED(rt->CreateRadialGradientBrush(radial, stops.get(), clouds[i].put()))) return false;
    }
    return Gradient({{0.55f, D2D1::ColorF(next.live, 0)}, {0.85f, D2D1::ColorF(next.live, 0.9f)},
                     {1, D2D1::ColorF(next.live, 0)}}, stops) &&
           SUCCEEDED(rt->CreateRadialGradientBrush(radial, stops.get(), ring.put()));
  }

  bool ApplyColors(const ControllerColors& next) {
    if (shades[Shell] && palette == next) return true;
    if ((!band || palette.lights != next.lights || palette.live != next.live || palette.selected != next.selected) &&
        !TintEffects(next)) return false;
    Tones materials[FinishCount] = {
        {next.shell, Mix(next.shell, next.fade, Light(next.shell) ? 30 : 50), next.fade},
        Bevel(next.trim), Bevel(next.buttons), Bevel(next.shoulders), Bevel(next.center),
        Bevel(Mix(next.sticks, 0xCED9ED, 16)),
        {Mix(next.sticks, 0, 36), next.sticks, Mix(next.sticks, 0xFFFFFF, 10)},
        Bevel(next.selected), Bevel(next.live)};
    for (size_t i = 0; i < kDetailCount; ++i) {
      if (next.details[i] != kInheritColor) materials[DetailBase+i] = Bevel(next.details[i]);
    }
    for (int i = 0; i < FinishCount; ++i) {
      if (i >= DetailBase && next.details[i-DetailBase] == kInheritColor) continue;
      const auto& t = materials[i];
      if (shades[i] && tones[i] == t) continue;
      const D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(t.top)}, {0.5f, D2D1::ColorF(t.middle)},
                                          {1, D2D1::ColorF(t.bottom)}};
      ComPtr<ID2D1GradientStopCollection> colors;
      if (FAILED(rt->CreateGradientStopCollection(stops, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, colors.put())) ||
          FAILED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0,0}, {0,1}),
                                               colors.get(), shades[i].put()))) return false;
      tones[i] = t;
    }
    palette = next;
    return true;
  }

  Finish Detail(SkinPart part, Finish base) const {
    if (!IsDetail(part)) return base;
    const size_t i = static_cast<size_t>(part) - kFirstDetail;
    return palette.details[i] == kInheritColor ? base : static_cast<Finish>(DetailBase + i);
  }

  // Precompute fine engraving as a single path rather than issuing one
  // draw call per groove or stipple on every frame of the live overlay.
  bool Engraving(ID2D1Factory* factory) {
    auto build = [&](ComPtr<ID2D1PathGeometry>& path, auto describe) {
      ComPtr<ID2D1GeometrySink> sink;
      if (FAILED(factory->CreatePathGeometry(path.put())) || FAILED(path->Open(sink.put()))) return false;
      describe(sink.get());
      return SUCCEEDED(sink->Close());
    };
    if (!build(knurl, [](ID2D1GeometrySink* pen) {
      for (int i = 0; i < 56; ++i) {
        const float angle = 6.2831853f * i / 56;
        const float x = std::cos(angle), y = std::sin(angle);
        pen->BeginFigure({21.3f*x,21.3f*y}, D2D1_FIGURE_BEGIN_HOLLOW);
        pen->AddLine({24.f*x,24.f*y});
        pen->EndFigure(D2D1_FIGURE_END_OPEN);
      }
    })) return false;
    auto dots = [&](auto& path, int cols, int rows, float step, float size) {
      return build(path,[&](ID2D1GeometrySink* pen) {
        for (int j = 0; j < rows; ++j) {
          for (int i = 0; i < cols; ++i) {
            const float x = (i + .5f*(j%2)) * step, y = j * step * .87f;
            pen->BeginFigure({x-size,y}, D2D1_FIGURE_BEGIN_FILLED);
            const D2D1_POINT_2F p[] = {{x,y-size},{x+size,y},{x,y+size}};
            pen->AddLines(p,3);
            pen->EndFigure(D2D1_FIGURE_END_CLOSED);
          }
        }
      });
    };
    return dots(gripTexture, 24, 42, 5.f, 1.05f) && dots(touchTexture, 30, 12, 3.8f, .62f);
  }

  bool PrepareHousing(int style) {
    auto& h = housings[style];
    if (h.shell && (h.dimples || pixelsPerUnit < .9f)) return true;
    ComPtr<ID2D1Factory> factory;
    rt->GetFactory(factory.put());
    auto* f = factory.get();
    if (h.shell) return GripDots(h, f);
    if (style == kXbox) {
      if (!Path(f, h.shell, {230,66}, {
          {{178,66},{148,53},{103,56}}, {{65,58},{48,82},{34,122}},
          {{17,173},{4,219},{10,256}}, {{14,278},{26,290},{45,290}},
          {{78,290},{98,247},{129,231}}, {{149,221},{191,222},{230,222}}}) ||
          !Path(f,h.grip,{39,122},{
          {{24,169},{10,222},{15,254}}, {{18,275},{30,285},{45,285}},
          {{54,285},{60,281},{69,274}}, {{55,242},{97,192},{66,168}},
          {{49,155},{43,144},{39,122}}},false)) return false;
    } else if (style == kDualSense) {
      if (!Path(f,h.shell,{230,55},{
          {{178,55},{133,50},{97,54}}, {{59,58},{45,82},{30,136}},
          {{16,188},{5,234},{14,268}}, {{18,283},{26,292},{40,292}},
          {{65,292},{90,242},{114,222}}, {{127,211},{133,225},{160,225}},
          {{189,225},{195,221},{230,221}}}) ||
          !Path(f,h.grip,{31,149},{
          {{21,192},{10,238},{18,267}}, {{22,282},{30,289},{40,288}},
          {{60,283},{78,247},{84,219}}, {{60,243},{36,203},{31,149}}},false) ||
          !Path(f,inset,{230,56},{
          {{209,56},{173,54},{153,54}}, {{155,84},{164,110},{149,122}},
          {{122,144},{110,137},{97,172}}, {{88,198},{86,245},{46,290}},
          {{69,282},{95,235},{114,220}}, {{128,207},{139,223},{160,223}},
          {{188,223},{196,219},{230,219}}})) return false;
    } else {
      // DualShock 4 has round end pods, a narrow waist and two exposed
      // stick housings. Its handles end farther out than the DualSense's.
      if (!Path(f,h.shell,{230,57},{
          {{192,57},{138,59},{97,55}}, {{59,51},{34,75},{26,119}},
          {{19,165},{5,215},{11,255}}, {{14,276},{27,285},{45,285}},
          {{74,286},{84,233},{107,202}}, {{119,189},{119,228},{155,228}},
          {{183,228},{188,209},{203,209}}, {{212,209},{221,209},{230,209}}}) ||
          !Path(f,h.grip,{28,133},{
          {{21,176},{9,223},{15,253}}, {{18,273},{30,281},{45,281}},
          {{69,281},{82,229},{106,193}}, {{80,197},{45,176},{28,133}}},false) ||
          !Path(f,bridge,{230,204},{
          {{207,204},{194,207},{183,218}}, {{160,240},{116,224},{114,190}},
          {{115,153},{136,144},{158,146}}, {{186,147},{194,169},{202,183}},
          {{211,197},{220,193},{230,193}}})) return false;
    }
    if (!Rim(f,h.shell.get(),2.3f,h.top) || !Rim(f,h.shell.get(),-5.f,h.bottom) ||
        !Rim(f,h.shell.get(),9.f,h.ridge)) return false;
    return pixelsPerUnit < .9f || GripDots(h, f);
  }

  bool GripDots(Housing& h, ID2D1Factory* f) {
    if (!gripTexture && !Engraving(f)) return false;
    ComPtr<ID2D1GeometrySink> sink;
    return SUCCEEDED(f->CreatePathGeometry(h.dimples.put())) && SUCCEEDED(h.dimples->Open(sink.put())) &&
        SUCCEEDED(h.grip->CombineWithGeometry(gripTexture.get(),D2D1_COMBINE_MODE_INTERSECT,
                  D2D1::Matrix3x2F::Translation(0,111),.045f,sink.get())) && SUCCEEDED(sink->Close());
  }

  bool Create(ID2D1RenderTarget* target, IDWriteFactory* dw) {
    // Hold the target identity so a replacement cannot reuse its address.
    target->AddRef();
    *rt.put() = target;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0u), solid.put()))) return false;
    for (bool white : {false, true}) {
      const uint32_t rgb = white ? 0xFFFFFF : 0;
      const D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(rgb)}, {1, D2D1::ColorF(rgb, 0)}};
      ComPtr<ID2D1GradientStopCollection> fade;
      if (FAILED(rt->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, fade.put())) ||
          FAILED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0,0}, {0,1}), fade.get(),
                                               (white ? gloss : shadow).put()))) return false;
    }
    pressedAt.fill(-kRippleSeconds * 10);
    ComPtr<ID2D1GradientStopCollection> spectrum;
    if (!Gradient({{0, D2D1::ColorF(0xFF2D55)}, {0.15f, D2D1::ColorF(0xFF9500)}, {0.3f, D2D1::ColorF(0xFFE600)},
                   {0.45f, D2D1::ColorF(0x2DFF6A)}, {0.6f, D2D1::ColorF(0x19D3FF)}, {0.75f, D2D1::ColorF(0x5B5BFF)},
                   {0.88f, D2D1::ColorF(0xE540FF)}, {1, D2D1::ColorF(0xFF2D55)}}, spectrum, D2D1_EXTEND_MODE_WRAP) ||
        FAILED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0,0}, {460,120}), spectrum.get(),
                                             rainbow.put()))) return false;
    ComPtr<IDWriteTextFormat> font;
    if (FAILED(dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                    DWRITE_FONT_STRETCH_NORMAL, 13, L"en-us", font.put())) ||
        FAILED(font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER)) ||
        FAILED(font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER))) return false;
    for (int i = 0; i < NoLabel; ++i) {
      const auto text = kLabels[i];
      const auto n = static_cast<UINT32>(text.size());
      if (FAILED(dw->CreateTextLayout(text.data(), n, font.get(), 48, 32, labels[i].put()))) return false;
      if (i >= A && FAILED(labels[i]->SetFontSize(20, {0, n}))) return false;
    }

    ComPtr<ID2D1Factory> factory;
    rt->GetFactory(factory.put());
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(star.put())) || FAILED(star->Open(sink.put()))) return false;
    constexpr D2D1_POINT_2F points[] = {{.16f,-.16f}, {1,0}, {.16f,.16f}, {0,1}, {-.16f,.16f}, {-1,0}, {-.16f,-.16f}};
    sink->BeginFigure({0,-1}, D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLines(points, static_cast<UINT32>(std::size(points)));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return false;
    return Path(factory.get(), guide, {230,82}, {
        {{226,80}, {222,79}, {219,80}}, {{222,81}, {225,84}, {227,86}},
        {{222,92}, {218,98}, {219,101}}, {{221,97}, {226,93}, {230,90}}});
  }

  ID2D1Brush* Ink(uint32_t rgb, float alpha = 1) {
    solid->SetColor(D2D1::ColorF(rgb, alpha));
    return solid.get();
  }

  bool Lit() const { return motion.effect == SkinEffect::Rainbow || motion.effect == SkinEffect::Breathe; }

  // The Lights color, or whatever the current effect turns it into.
  ID2D1Brush* Glow(float alpha = 1) {
    if (motion.effect == SkinEffect::Rainbow) {
      rainbow->SetOpacity(alpha);
      return rainbow.get();
    }
    // Starts at full brightness, which is also the still frame.
    if (motion.effect == SkinEffect::Breathe)
      alpha *= 0.56f + 0.44f * std::cos(6.2832f * Phase(motion.seconds, 4));
    return Ink(palette.lights, alpha);
  }

  ID2D1Brush* Shade(Finish finish, float top, float bottom) {
    auto* brush = shades[finish].get();
    brush->SetStartPoint({0, top});
    brush->SetEndPoint({0, bottom});
    return brush;
  }

  // Strongest at `from`, clear at `to`.
  static ID2D1Brush* Fade(ID2D1LinearGradientBrush* brush, float from, float to, float opacity) {
    brush->SetStartPoint({0, from});
    brush->SetEndPoint({0, to});
    brush->SetOpacity(opacity);
    return brush;
  }

  void Text(Label label, float x, float y, uint32_t rgb) {
    rt->DrawTextLayout({x - 24, y - 16.5f}, labels[label].get(), Ink(rgb), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
  }

  void DrawPrint(const ShellPrint& print) {
    if (palette.design != print.design || !print.base) return;
    const auto design = palette.design;
    const bool shadow = design == ShellDesign::Bolt || design == ShellDesign::Camo || design == ShellDesign::Circuit ||
        design == ShellDesign::Kintsugi || design == ShellDesign::Alpine || design == ShellDesign::Tide;
    const float opacity = design == ShellDesign::Racing ? 0.72f : design == ShellDesign::Nova ? 0.8f : 0.44f;
    rt->FillGeometry(print.base.get(), shadow ? Ink(0x040714, opacity) : Glow(opacity));
    rt->FillGeometry(print.accent.get(), Glow(design == ShellDesign::Camo ? 0.52f : 0.94f));
  }

  // Everything lands on the shell, below the controls. Filling the shell with a moving
  // brush clips the light to it without a layer. Ghost has no surface, so trace its outline.
  void Effects(ID2D1Geometry* shell, bool ghost, const D2D1_MATRIX_3X2_F& placement) {
    const double t = motion.seconds;
    const auto cast = [&](ID2D1Brush* brush) {
      if (ghost) rt->DrawGeometry(shell, brush, 6);
      else rt->FillGeometry(shell, brush);
    };
    switch (motion.effect) {
      case SkinEffect::Rainbow:
      case SkinEffect::Breathe:
        rt->DrawGeometry(shell, Glow(0.35f), 7);
        rt->DrawGeometry(shell, Glow(), 2.4f);
        break;
      case SkinEffect::Sweep: {
        const float x = -190 + 840 * Phase(t, 3.4);
        band->SetStartPoint({x, 0});
        band->SetEndPoint({x + 150, 55});
        cast(band.get());
        break;
      }
      case SkinEffect::Aurora:
        for (int i = 0; i < 3; ++i) {
          const float across = 6.2832f * Phase(t, 11 + 3 * i, i / 3.0), down = 6.2832f * Phase(t, 8 + 2 * i, i / 4.0);
          clouds[i]->SetCenter({230 + 175 * std::sin(across), 165 + 65 * std::cos(down)});
          clouds[i]->SetRadiusX(190);
          clouds[i]->SetRadiusY(125);
          cast(clouds[i].get());
        }
        break;
      case SkinEffect::Sparkle: {
        // Spots on the left half that the controls leave clear, mirrored at random.
        constexpr D2D1_POINT_2F spots[] = {{39,235}, {80,200}, {63,165}, {60,258}, {33,205}, {84,228}, {54,186},
            {46,150}, {60,100}, {150,66}, {40,265}, {70,245}, {185,212}, {205,72}};
        const uint32_t sparkle = Light(palette.shell) ? palette.lights : Mix(palette.lights, 0xFFFFFF, 45);
        for (uint32_t i = 0; i < 16; ++i) {
          const double period = 1.7 + 1.5 * Noise(i, 1), offset = Noise(i, 2);
          const auto cycle = static_cast<uint32_t>(static_cast<int64_t>(std::floor(t / period + offset)));
          const float wave = std::sin(3.1416f * Phase(t, period, offset)), bright = wave * wave;
          auto spot = spots[static_cast<size_t>(Noise(i, cycle + 7) * std::size(spots))];
          if (Noise(cycle, i + 31) < 0.5f) spot.x = 460 - spot.x;
          const float size = (7 + 8 * Noise(cycle, i + 97)) * bright;
          rt->SetTransform(D2D1::Matrix3x2F::Scale(size, size) *
                           D2D1::Matrix3x2F::Translation(spot.x, spot.y) * placement);
          rt->FillGeometry(star.get(), Ink(sparkle, bright));
        }
        rt->SetTransform(placement);
        break;
      }
      case SkinEffect::Embers:
        for (uint32_t i = 0; i < 34; ++i) {
          const double life = 2.2 + 2.2 * Noise(i, 3);
          const float age = Phase(t, life, Noise(i, 4));
          const float y = 276 - (120 + 60 * Noise(i, 5)) * age;
          float x = 32 + 44 * Noise(i, 6) + 14 * age + 4 * std::sin(9 * age + 6.2832f * Noise(i, 7));
          if (i % 2) x = 460 - x;
          const float bright = std::sin(3.1416f * age), r = 2.8f - 1.7f * age;
          const uint32_t color = Mix(0xFFD25A, 0xFF4319, static_cast<int>(100 * age));
          rt->FillEllipse({{x, y}, 2.6f * r, 2.6f * r}, Ink(color, 0.26f * bright));
          rt->FillEllipse({{x, y}, r, r}, Ink(color, bright));
        }
        break;
      case SkinEffect::Echo:
      case SkinEffect::Ripple: {
        const auto controls = Buttons(model);
        for (size_t i = 0; i < controls.size(); ++i) {
          const auto age = static_cast<float>((t - pressedAt[i]) / kRippleSeconds);
          if (age < 0 || age >= 1) continue;
          if (motion.effect == SkinEffect::Echo) {
            const auto& c = controls[i];
            auto* aura = clouds[0].get();
            aura->SetCenter({c.x,c.y});
            aura->SetRadiusX(c.w + 32 * EaseOut(age));
            aura->SetRadiusY(c.h + 32 * EaseOut(age));
            aura->SetOpacity(1 - Smooth(age));
            cast(aura);
            aura->SetOpacity(1);
            continue;
          }
          const float radius = 24 + 150 * EaseOut(age);
          ring->SetCenter({controls[i].x, controls[i].y});
          ring->SetRadiusX(radius);
          ring->SetRadiusY(radius);
          ring->SetOpacity(1 - age);
          cast(ring.get());
        }
        break;
      }
      default: break;
    }
  }

  void FacePanel(bool png) {
    const bool ds4 = model == kDualShock4;
    const auto trim = Shade(Trim, 55, 247);
    trim->SetOpacity(png ? .61f : 1.f);
    if (ds4) {
      // Two molded circular end pods distinguish the older controller.
      for (float x : {88.f,372.f}) {
        const D2D1_ELLIPSE panel{{x,116},55,55};
        rt->FillEllipse(panel, Fade(shadow.get(),68,178,.16f));
        rt->DrawEllipse(panel, Ink(0x060812,.35f), 1.2f);
        rt->DrawEllipse({{x,117},55,55}, Ink(0xFFFFFF,.16f), .8f);
      }
      rt->FillGeometry(bridge.get(), trim);
      rt->DrawGeometry(bridge.get(), Ink(0x080911,.52f),1.3f);
      const auto bar = D2D1::RoundedRect({175,57.5f,285,61.5f},2,2);
      rt->DrawRoundedRectangle(bar,Glow(.24f),6);
      rt->FillRoundedRectangle(bar,Glow());
    } else {
      rt->DrawGeometry(inset.get(),Ink(0x060811,.6f),3.5f);
      rt->FillGeometry(inset.get(),trim);
      rt->DrawGeometry(inset.get(),Glow(.65f),1.4f);
      for (float x : {160.f,300.f}) {
        const auto bar = D2D1::RoundedRect({x-1.5f,65,x+1.5f,111},1.5f,1.5f);
        rt->DrawRoundedRectangle(bar, Glow(.18f), 8);
        rt->DrawRoundedRectangle(bar, Glow(.4f), 3);
        rt->FillRoundedRectangle(bar, Glow());
      }
      for (int i = -2; i <= 2; ++i)
        rt->FillEllipse({{230+6.f*i,125},1.6f,1.6f},i == 0 ? Glow() : Ink(palette.lights,.35f));
    }
    trim->SetOpacity(1);
    for (int row = 0; row < (ds4 ? 4 : 3); ++row) {
      const int count = 9-row;
      for (int i = 0; i < count; ++i) {
        const float x = 230+4.75f*(i-.5f*(count-1)), y = (ds4 ? 137.f : 133.f)+4.2f*row;
        rt->FillEllipse({{x,y+.65f},1.48f,1.48f},Ink(0xFFFFFF,.22f));
        rt->FillEllipse({{x,y},1.38f,1.38f},Ink(0x040712,.9f));
      }
    }
  }

  void XboxPad() {
    const Finish finish = Detail(SkinPart::DPad, Key);
    const D2D1_ELLIPSE dish{{161,183},37,37};
    rt->DrawEllipse(dish, Ink(0x080A12,.65f),5);
    rt->FillEllipse(dish, Shade(finish,220,146));
    rt->DrawEllipse(dish, Ink(0xFFFFFF,.27f),1.2f);
    rt->DrawEllipse({{161,183},34.5f,34.5f},Ink(0x060810,.55f),2);
    rt->FillRectangle({149,171,173,195}, Ink(palette.Color(SkinPart::DPad)));
    for (const float dx : {-1.f,1.f}) {
      for (const float dy : {-1.f,1.f}) {
        rt->DrawLine({161+dx*10,183+dy*10},{161+dx*24,183+dy*24},Ink(0xFFFFFF,.21f),1.5f);
      }
    }
  }

  bool Body(const D2D1_MATRIX_3X2_F& placement) {
    auto& h = housings[model];
    auto* shell = h.shell.get();
    const auto design = h.image ? ShellDesign::Clean : palette.design;
    const bool ghost = design == ShellDesign::Ghost;
    if (!ghost) {
      const float x0 = model == kDualShock4 ? 91.f : 105.f;
      for (float x : {x0, 460-x0}) {
        rt->FillRoundedRectangle(D2D1::RoundedRect({x-32, 17, x+32, 87}, 17, 17), Ink(0x080B12));
      }
    }
    rt->DrawGeometry(shell, Ink(0x03050A, 0.85f), 5);
    if (ghost) {
      rt->DrawGeometry(shell, Glow(0.22f), 9);
      rt->DrawGeometry(shell, Glow(), 3);
      Effects(shell, true, placement);
      return true;
    }
    const bool clear = palette.material == ShellMaterial::Translucent;
    rt->SetTransform(D2D1::Matrix3x2F::Translation(0, kThickness) * placement);
    rt->DrawGeometry(shell, Ink(0x03050A, clear ? .32f : .85f), 5);
    // Only the bottom lip should be opaque through a translucent shell.
    rt->FillGeometry(clear ? h.bottom.get() : shell, Ink(Mix(palette.fade, 0x030710, 55)));
    rt->SetTransform(placement);
    auto* paint = Shade(Shell, 53, 292);
    paint->SetOpacity(clear ? .78f : 1.f);
    rt->FillGeometry(shell, paint);
    if (h.image) rt->FillGeometry(shell, h.image.get());
    if (!material.Draw(rt.get(), shell, palette, pixelsPerUnit)) return false;
    rt->FillGeometry(shell, Fade(gloss.get(), 52, 142, clear ? .13f : .19f));
    rt->FillGeometry(shell, Fade(shadow.get(), 292, 182, clear ? .13f : .28f));
    rt->FillGeometry(h.ridge.get(), Ink(0xFFFFFF, clear ? .17f : .072f));
    rt->DrawGeometry(shell, Ink(Mix(palette.shell, 0xFFFFFF, 28)), 1.15f);

    for (int side = 0; side < 2; ++side) {
      if (side) rt->SetTransform(D2D1::Matrix3x2F::Scale(-1,1,{230,0}) * placement);
      const auto finish = Detail(side ? SkinPart::RightGrip : SkinPart::LeftGrip, Trim);
      auto* rubber = Shade(finish,124,289);
      rubber->SetOpacity(h.image ? .58f : clear ? .36f : .94f);
      rt->FillGeometry(h.grip.get(),rubber);
      rubber->SetOpacity(1);
      rt->DrawGeometry(h.grip.get(),Ink(0x060911,.55f),1.8f);
      rt->DrawGeometry(h.grip.get(),Lit() ? Glow(.95f) : Ink(0xFFFFFF,.23f),.8f);
      if (pixelsPerUnit >= .9f)
        rt->FillGeometry(h.dimples.get(),Ink(0x050813,clear ? .095f : .24f));
    }
    rt->SetTransform(placement);
    if (!h.image) DrawPrint(h.print);
    if (IsPlayStation(model)) FacePanel(!!h.image);
    else XboxPad();
    rt->FillGeometry(h.top.get(), Ink(0xFFFFFF, .38f));
    rt->FillGeometry(h.bottom.get(), Ink(0x000000, .32f));
    if (design == ShellDesign::Pulse) {
      for (float side : {-1.0f, 1.0f}) {
        for (int i = 0; i < 3; ++i) {
          const float x = 230 + side * (166 + 6 * i), y = 199 + 18.0f * i;
          auto* brush = Glow(0.94f - 0.22f * i);
          rt->DrawLine({x - side * 22, y + 7}, {x, y}, brush, 5);
          rt->DrawLine({x - side, y}, {x + side * 15, y + 16}, brush, 5);
        }
      }
    }
    Effects(shell, false, placement);
    return true;
  }

  void Stick(const Control& c, State state, float ax, float ay) {
    const float length2 = ax*ax + ay*ay;
    const float travel = length2 > 1 ? 10 / std::sqrt(length2) : 10;
    const float x = c.x + travel*ax, y = c.y + travel*ay;
    const D2D1_ELLIPSE well{{c.x,c.y}, 36, 36}, cap{{x,y}, 25, 25}, dish{{x,y}, 19, 19};
    const bool left = c.bit == Pad::LeftThumb;
    const auto rim = palette.Color(left ? SkinPart::LeftRing : SkinPart::RightRing);
    const auto part = left ? SkinPart::LeftStick : SkinPart::RightStick;
    const auto finish = Detail(part, Rubber);
    const auto center = state.Surface(Detail(part, Dish));
    rt->DrawEllipse(well, Ink(0x050813,.72f), 5);
    rt->FillEllipse(well, Ink(0x33394A));
    rt->FillEllipse(well, Fade(shadow.get(), c.y-33, c.y+36, .97f));
    rt->DrawEllipse({{c.x,c.y},32.5f,32.5f}, Ink(0x030610,.84f),2.5f);
    rt->DrawEllipse({{c.x,c.y},31,31}, Ink(0xFFFFFF,.13f),.9f);
    rt->DrawEllipse(well, state.held ? Ink(palette.live) : state.selected ? Ink(palette.selected) :
                    Lit() ? Glow() : Ink(rim), state.held ? 3 : Lit() ? 2.6f : 1.9f);
    const float height = state.held ? 2.f : 5.f;
    rt->FillEllipse({{x,y+height+1}, 27, 26}, Ink(0x000000,.48f));
    rt->FillEllipse({{x,y+height/2}, 25, 25}, Ink(Mix(tones[finish].bottom, 0, 45)));
    rt->FillEllipse(cap, Shade(finish, y-25, y+25));
    rt->FillEllipse(cap, Fade(gloss.get(), y-25, y, .26f));
    rt->DrawEllipse(cap, Ink(0xC4CFDF, .64f),.95f);
    if (pixelsPerUnit >= .9f) {
      D2D1_MATRIX_3X2_F saved;
      rt->GetTransform(&saved);
      rt->SetTransform(D2D1::Matrix3x2F::Translation(x,y)*saved);
      rt->DrawGeometry(knurl.get(),Ink(0x020613,.6f),1.1f);
      rt->SetTransform(saved);
    }
    rt->FillEllipse(dish, Shade(center, y-19, y+19));
    rt->DrawEllipse(dish, Ink(0x090B11,.85f), 1.35f);
    rt->DrawEllipse({{x,y+.5f},17,17},Ink(0xFFFFFF,.12f),.8f);
    Text(c.label, x, y, Contrast(tones[center].middle));
  }

  void Symbol(const Control& c, bool ps, uint32_t color) {
    const float x = c.x, y = c.y;
    const auto line = [&](float x1, float y1, float x2, float y2, float width = 1.7f) {
      rt->DrawLine({x+x1,y+y1}, {x+x2,y+y2}, Ink(color), width);
    };
    if (c.bit & kDpad) {
      const float u = c.bit == Pad::DPadLeft ? -1.0f : c.bit == Pad::DPadRight ? 1.0f : 0;
      const float v = c.bit == Pad::DPadUp ? -1.0f : c.bit == Pad::DPadDown ? 1.0f : 0;
      line(-2*u + 4*v, -2*v - 4*u, 2.5f*u, 2.5f*v, 2);
      line(-2*u - 4*v, -2*v + 4*u, 2.5f*u, 2.5f*v, 2);
      rt->FillEllipse({{x+2.5f*u,y+2.5f*v},1,1},Ink(color));
    } else if (c.bit & kFace) {
      switch (c.bit) {
        case Pad::A: line(-5,-5,5,5,2.5f); line(-5,5,5,-5,2.5f); break;
        case Pad::B: rt->DrawEllipse({{x,y}, 6.5f, 6.5f}, Ink(color), 2.3f); break;
        case Pad::X: rt->DrawRectangle({x-5.5f,y-5.5f,x+5.5f,y+5.5f}, Ink(color), 2.2f); break;
        case Pad::Y: line(-7,5,7,5,2); line(-6.3f,5,0,-6.5f,2); line(6.3f,5,0,-6.5f,2); break;
      }
    } else if (c.bit == Pad::Guide) {
      rt->FillGeometry(guide.get(), Ink(color));
    } else if (c.bit == Pad::Start) {
      const float w = ps ? 4.5f : 6;
      for (float t : {-4.0f, 0.0f, 4.0f}) line(-w,t,w,t);
    } else if (c.bit == Pad::Back) {
      if (ps) {
        line(-5,-3,-3,3); line(0,-5,0,2); line(5,-3,3,3);
      } else {
        rt->DrawRectangle({x-6,y-5,x+2,y+2}, Ink(color), 1.5f);
        rt->DrawRectangle({x-2,y-2,x+6,y+5}, Ink(color), 1.5f);
      }
    } else if (c.bit == Pad::Misc1) {
      if (ps) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect({x-2,y-5,x+2,y+1}, 2, 2), Ink(color), 1.25f);
        line(-4,0,-2,3,1.25f); line(-2,3,2,3,1.25f); line(2,3,4,0,1.25f);
        line(0,3,0,5,1.25f); line(-5,-5,5,5,1.6f);
      } else {
        line(-6,0,-6,5); line(-6,5,6,5); line(6,5,6,0);
        line(0,2,0,-6); line(-4,-2,0,-6); line(0,-6,4,-2);
      }
    } else if (c.bit == Pad::Touchpad) {
      // A restrained tactile index along the lower edge of the pad.
      for (int i = -4; i <= 4; ++i) {
        rt->FillEllipse({{x+i*4.0f,y+20}, 0.9f, 0.9f}, Ink(color, 0.65f));
      }
    }
  }

  void Button(Control c, bool ps, State state, const ControllerDiagnostics& input) {
    if (state.hovered) rt->DrawRoundedRectangle(c.Shape(3), Ink(kHover), 2.5f);
    if (c.bit == Pad::LeftThumb || c.bit == Pad::RightThumb) {
      const bool left = c.bit == Pad::LeftThumb;
      Stick(c, state, left ? input.leftX : input.rightX, left ? input.leftY : input.rightY);
      return;
    }
    const bool trigger = c.bit == Pad::LT || c.bit == Pad::RT;
    const bool center = c.bit == (ps ? Pad::Touchpad : Pad::Guide);
    const Finish idle = center ? CenterKey : (c.bit & (kDpad | kFace)) ? Key : Shoulder;
    const Finish finish = state.Surface(Detail(ControlPart(c.bit,ps), idle));
    const uint32_t surface = tones[finish].middle;
    const bool light = Light(surface);
    // The base stays put while the cap sinks into it.
    if (c.bit & kFace) {
      rt->DrawEllipse({{c.x,c.y+1},18.5f,18.5f},Ink(0xFFFFFF,.22f),1.4f);
      rt->FillEllipse({{c.x,c.y+1},18.3f,18.3f},Ink(0x060A13,.78f));
    }
    if ((c.bit & kDpad) && ps) {
      rt->DrawRoundedRectangle(c.Shape(1.3f),Ink(0x050914,.7f),1.6f);
      rt->DrawRoundedRectangle(c.Shape(2.6f),Ink(0xFFFFFF,.16f),.9f);
    }
    rt->FillRoundedRectangle(c.Shape(1.6f, kKeyHeight), Ink(0x070911, 0.92f));
    rt->FillRoundedRectangle(c.Shape(0, kKeyHeight), Ink(Mix(surface, 0x030710, 58)));
    if (state.held) c.y += kKeyTravel;
    const auto key = c.Shape();
    rt->FillRoundedRectangle(key, Shade(finish, key.rect.top, key.rect.bottom));
    rt->FillRoundedRectangle(key, Fade(gloss.get(), key.rect.top, c.y, state.held ? 0.12f : 0.26f));
    const bool glowing = Lit() && !state.held && !state.selected;
    rt->DrawRoundedRectangle(key, glowing ? Glow(0.9f) : Ink(state.held ? palette.live : Mix(surface, 0xFFFFFF, 32)),
                             state.held ? 2.5f : glowing ? 1.5f : 1);
    if (state.hovered) rt->FillRoundedRectangle(key, Ink(kHover, 0.13f));
    if (c.bit & kFace) {
      rt->DrawEllipse({{c.x,c.y},14,14},Ink(0x060817,.22f),.9f);
      rt->FillEllipse({{c.x,c.y-10},8.6f,2.4f},Ink(0xFFFFFF,state.held ? .07f : .16f));
    }
    if (c.bit == Pad::LB || c.bit == Pad::RB) {
      // Fine ribs pick out the ends of each rocker at broadcast sizes.
      for (float dir : {-1.f,1.f}) {
        for (int i = 0; i < 3; ++i) {
          const float x = c.x + dir * (26 + 3*i);
          rt->DrawLine({x,c.y-4},{x-dir*2,c.y+4},Ink(0x080B16,.36f),1.15f);
          rt->DrawLine({x+.8f,c.y-4},{x+.8f-dir*2,c.y+4},Ink(0xFFFFFF,.18f),.62f);
        }
      }
    }
    if (c.bit == Pad::Touchpad && pixelsPerUnit >= .9f) {
      D2D1_MATRIX_3X2_F saved;
      rt->GetTransform(&saved);
      rt->SetTransform(D2D1::Matrix3x2F::Translation(c.x-56,c.y-21)*saved);
      rt->FillGeometry(touchTexture.get(),Ink(Contrast(surface),.18f));
      rt->SetTransform(saved);
    }

    uint32_t color = Contrast(surface);
    if (idle == Key && !state.held && !state.selected && palette.classicIcons) {
      switch (c.bit) {
        case Pad::A: color = light ? (ps ? 0x245FB9 : 0x16752D) : (ps ? 0x63AAFF : 0x79ED61); break;
        case Pad::B: color = light ? 0xB72039 : 0xFF6672; break;
        case Pad::X: color = light ? (ps ? 0x953B96 : 0x245FB9) : (ps ? 0xED92FF : 0x52B0FF); break;
        case Pad::Y: color = light ? (ps ? 0x007565 : 0x905600) : (ps ? 0x52E9C0 : 0xFFCF42); break;
      }
    }
    if (c.label != NoLabel) Text(c.label, c.x, c.y - (trigger ? 2 : 0), color);
    else Symbol(c, ps, color);
    if (trigger) {
      const int raw = c.bit == Pad::LT ? input.rawLt : input.rawRt;
      const float width = 38 * std::max(raw, 0) / 32767.0f;
      const float x = c.x-19, y = c.y+8;
      rt->FillRoundedRectangle(D2D1::RoundedRect({x,y-1.5f,x+38,y+1.5f}, 1.5f, 1.5f), Ink(0x090E18, 0.75f));
      if (width > 0) rt->FillRectangle({x,y-1.5f,x+width,y+1.5f}, Ink(palette.live));
    }
  }
};

SkinMotion SkinMotion::Now(SkinEffect effect, int speed) {
  if (effect == SkinEffect::None || !MotionEnabled()) return {effect};
  return {effect, NowMs() / 1000 * kSkinEffectRates[speed], true};
}

ControllerArt::ControllerArt() = default;
ControllerArt::~ControllerArt() = default;
ControllerArt::ControllerArt(ControllerArt&&) noexcept = default;
ControllerArt& ControllerArt::operator=(ControllerArt&&) noexcept = default;

uint32_t ControllerArt::HitTest(D2D1_RECT_F bounds, int style, float x, float y) {
  const auto fit = Fit(bounds);
  if (fit.scale <= 0) return Pad::None;
  const float px = (x-fit.x) / fit.scale, py = (y-fit.y) / fit.scale;
  for (const auto& c : Buttons(style)) if (c.Contains(px, py)) return c.bit;
  return Pad::None;
}

SkinPart ControllerArt::HighlightPart(D2D1_RECT_F bounds, int style, float x, float y, D2D1_COLOR_F accent) {
  const auto fit = Fit(bounds);
  if (!resources_ || resources_->model != style || fit.scale <= 0) return SkinPart::Count;
  const bool ps = IsPlayStation(style);
  const float px = (x - fit.x) / fit.scale, py = (y - fit.y) / fit.scale;
  auto& art = *resources_;
  auto* rt = art.rt.get();
  D2D1_MATRIX_3X2_F saved;
  rt->GetTransform(&saved);
  const auto placement = D2D1::Matrix3x2F::Scale(fit.scale, fit.scale) *
                         D2D1::Matrix3x2F::Translation(fit.x, fit.y) * saved;
  const float width = 2.0f / fit.scale;
  auto* ink = art.solid.get();
  const auto outline = [&](auto draw) {
    ink->SetColor(D2D1::ColorF(0u, 0.85f));
    draw(width * 2);
    ink->SetColor(accent);
    draw(width);
  };
  for (const auto& c : Buttons(style)) {
    if (!c.Contains(px, py)) continue;
    rt->SetTransform(placement);
    outline([&](float w) { rt->DrawRoundedRectangle(c.Shape(3), ink, w); });
    rt->SetTransform(saved);
    if (c.bit == Pad::LeftThumb || c.bit == Pad::RightThumb) {
      const float dx = px - c.x, dy = py - c.y;
      if (dx * dx + dy * dy > 30 * 30)
        return c.bit == Pad::LeftThumb ? SkinPart::LeftRing : SkinPart::RightRing;
    }
    return ControlPart(c.bit, ps);
  }

  auto& housing = art.housings[style];
  auto* shell = housing.shell.get();
  const bool mirror = px > 230;
  const D2D1_POINT_2F p{mirror ? 460 - px : px, py};
  auto contains = [&](ID2D1Geometry* shape) {
    BOOL inside = FALSE;
    return SUCCEEDED(shape->FillContainsPoint(p,nullptr,&inside)) && inside;
  };
  if (!contains(shell)) return SkinPart::Count;
  const bool ghost = !housing.image && art.palette.design == ShellDesign::Ghost;
  auto* panel = style == kDualSense ? art.inset.get() : art.bridge.get();
  const bool lights = style == kDualSense ? (std::abs(p.x-160) < 4 && py >= 62 && py <= 115) :
                      style == kDualShock4 && p.x >= 175 && py <= 63;
  const bool dpad = !ps && !ghost && (px - 161) * (px - 161) + (py - 183) * (py - 183) <= 37 * 37;
  rt->SetTransform(placement);
  SkinPart part;
  if (lights) {
    outline([&](float w) {
      if (style == kDualShock4) rt->DrawLine({175,59},{285,59},ink,w);
      else for (float u : {160.f, 300.f}) rt->DrawLine({u, 65}, {u, 111}, ink, w);
    });
    part = SkinPart::Lights;
  } else if (dpad) {
    outline([&](float w) { rt->DrawEllipse({{161, 183}, 39, 39}, ink, w); });
    part = SkinPart::DPad;
  } else if (!ghost && ps && contains(panel)) {
    outline([&](float w) { rt->DrawGeometry(panel, ink, w); });
    part = SkinPart::Trim;
  } else if (!ghost && contains(housing.grip.get())) {
    if (mirror) rt->SetTransform(D2D1::Matrix3x2F::Scale(-1, 1, {230, 0}) * placement);
    outline([&](float w) { rt->DrawGeometry(housing.grip.get(), ink, w); });
    part = mirror ? SkinPart::RightGrip : SkinPart::LeftGrip;
  } else {
    outline([&](float w) { rt->DrawGeometry(shell, ink, w); });
    part = ghost ? SkinPart::Lights : py > 185 ? SkinPart::Fade : SkinPart::Shell;
  }
  rt->SetTransform(saved);
  return part;
}

bool ControllerArt::Rippling(double seconds) const {
  // The margin allows one more frame, which clears the last faint ring.
  return resources_ && std::ranges::any_of(resources_->pressedAt, [seconds](double at) {
    return seconds >= at && seconds - at < kRippleSeconds + 0.2;
  });
}

bool ControllerArt::Draw(ID2D1RenderTarget* rt, IDWriteFactory* dw, D2D1_RECT_F bounds, int style,
                         const ControllerColors& colors, const ControllerTexture& texture,
                         const ControllerDiagnostics& input,
                         uint32_t selected, uint32_t hovered, const SkinMotion& motion) {
  const auto fit = Fit(bounds);
  if (!rt || !dw || fit.scale <= 0 || style < 0 || style >= kControllerModelCount) return false;
  if (!resources_ || resources_->rt.get() != rt) {
    auto resources = std::make_unique<Resources>();
    if (!resources->Create(rt, dw)) return false;
    resources_ = std::move(resources);
  }
  float dpiX, dpiY;
  rt->GetDpi(&dpiX,&dpiY);
  resources_->pixelsPerUnit = fit.scale * dpiX / 96.f;
  auto& h = resources_->housings[style];
  if (!resources_->PrepareHousing(style) || !resources_->ApplyTexture(h, texture) ||
      !resources_->ApplyColors(colors) || (!h.image && !h.print.Prepare(h.shell.get(), colors.design))) {
    resources_.reset();
    return false;
  }
  if (resources_->model != style || resources_->motion.effect != motion.effect ||
      resources_->motion.moving != motion.moving || resources_->motion.seconds > motion.seconds) {
    resources_->pressedAt.fill(-kRippleSeconds * 10);
    resources_->held = 0;
  }
  resources_->model = style;
  resources_->motion = motion;
  resources_->rainbow->SetTransform(D2D1::Matrix3x2F::Translation(460 * Phase(motion.seconds, 5), 0));
  const auto controls = Buttons(style);
  if (motion.moving && (motion.effect == SkinEffect::Ripple || motion.effect == SkinEffect::Echo)) {
    const auto triggered = motion.effect == SkinEffect::Echo ? (input.buttons | resources_->held)
                                                            : (input.buttons & ~resources_->held);
    for (size_t i = 0; i < controls.size(); ++i)
      if (triggered & controls[i].bit) resources_->pressedAt[i] = motion.seconds;
  }
  resources_->held = input.buttons;
  D2D1_MATRIX_3X2_F saved;
  rt->GetTransform(&saved);
  const auto placement = D2D1::Matrix3x2F::Scale(fit.scale, fit.scale) *
                         D2D1::Matrix3x2F::Translation(fit.x, fit.y) * saved;
  rt->SetTransform(placement);
  if (!resources_->Body(placement)) {
    rt->SetTransform(saved);
    resources_.reset();
    return false;
  }
  for (size_t i = 0; i < controls.size(); ++i) {
    const auto& c = controls[i];
    const State state{(selected & c.bit) != 0, (input.buttons & c.bit) != 0, (hovered & c.bit) != 0};
    resources_->Button(c, IsPlayStation(style), state, input);
    if (motion.effect == SkinEffect::Echo && motion.moving) {
      const float age = static_cast<float>((motion.seconds - resources_->pressedAt[i]) / kRippleSeconds);
      if (age >= 0 && age < 1) {
        const float distance = 1.5f + 4.f*EaseOut(age);
        rt->DrawRoundedRectangle(c.Shape(distance),resources_->Ink(colors.live,1-Smooth(age)),2.25f);
      }
    }
  }
  rt->SetTransform(saved);
  return true;
}

}  // namespace chatter::ui
