#pragma once

#include <array>
#include <iterator>
#include <cstdint>
#include <string>

namespace chatter {

// Values are stored in backups. Append new designs before Count.
enum class ShellDesign { Clean, Racing, Pulse, Bolt, Circuit, Hex, Topo, Camo, Nova, Ghost, Tide, Alpine, Kintsugi, Count };
enum class ShellMaterial { Satin, Brushed, Carbon, Translucent, Count };
inline constexpr int kControllerModelCount = 3;
inline constexpr int kMaxControllerScale = 600;
inline constexpr const wchar_t* kControllerNames[] = {L"Xbox Series", L"PS5 DualSense", L"PS4 DualShock 4"};
inline constexpr int kXbox = 0, kDualSense = 1, kDualShock4 = 2;
constexpr bool IsPlayStation(int model) { return model == kDualSense || model == kDualShock4; }

// Animated on top of any preset, custom palette or imported image. Append before Count.
enum class SkinEffect { None, Rainbow, Breathe, Sweep, Aurora, Sparkle, Embers, Ripple, Echo, Count };
inline constexpr double kSkinEffectRates[] = {0.5, 1.0, 2.0};  // slow, normal, fast

enum class SkinPart {
  Shell, Fade, Trim, Buttons, Sticks, Shoulders, Center, Lights, Live, Selected,
  FaceA, FaceB, FaceX, FaceY, DPad, LeftStick, RightStick, LeftGrip, RightGrip,
  LeftRing, RightRing, LeftBumper, RightBumper, LeftTrigger, RightTrigger, Count
};

inline constexpr uint32_t kInheritColor = 0x1000000;
inline constexpr size_t kFirstDetail = static_cast<size_t>(SkinPart::FaceA);
inline constexpr size_t kDetailCount = static_cast<size_t>(SkinPart::Count) - kFirstDetail;
constexpr bool IsDetail(SkinPart part) { return static_cast<size_t>(part) >= kFirstDetail; }

struct ControllerColors {
  uint32_t shell, fade, trim, buttons, sticks, shoulders, center, lights, live, selected;
  bool classicIcons;
  ShellDesign design = ShellDesign::Clean;
  ShellMaterial material = ShellMaterial::Satin;
  std::array<uint32_t, kDetailCount> details = [] {
    std::array<uint32_t, kDetailCount> values{};
    values.fill(kInheritColor);
    return values;
  }();

  static constexpr uint32_t ControllerColors::* fields[] = {
        &ControllerColors::shell, &ControllerColors::fade, &ControllerColors::trim,
        &ControllerColors::buttons, &ControllerColors::sticks, &ControllerColors::shoulders,
        &ControllerColors::center, &ControllerColors::lights, &ControllerColors::live, &ControllerColors::selected};
  static_assert(std::size(fields) == kFirstDetail);
  constexpr uint32_t& Field(SkinPart part) {
    const size_t i = static_cast<size_t>(part);
    return i < kFirstDetail ? this->*fields[i] : details[i - kFirstDetail];
  }

  constexpr uint32_t Color(SkinPart part) const {
    const size_t i = static_cast<size_t>(part);
    if (i < kFirstDetail) return this->*fields[i];
    const uint32_t value = details[i-kFirstDetail];
    if (value != kInheritColor) return value;
    if (part <= SkinPart::DPad) return buttons;
    if (part <= SkinPart::RightStick) return sticks;
    if (part <= SkinPart::RightGrip) return trim;
    if (part <= SkinPart::RightRing) return lights;
    return shoulders;
  }
  bool operator==(const ControllerColors&) const = default;
};

inline constexpr ControllerColors kXboxColors{
    0x505660, 0x181B22, 0x1E222A, 0x252A34, 0x242933, 0x252A34, 0xEBF0FA, 0x929DB2, 0x42EBC3, 0xED2444, true};
inline constexpr ControllerColors kPlayStationColors{
    0xFFFFFF, 0x939EB4, 0x101421, 0xEBF0FA, 0x242933, 0x252A34, 0xEBF0FA, 0x46B9FF, 0x42EBC3, 0xED2444, true};

inline constexpr ControllerColors kDualShock4Colors{
    0x434852, 0x171B25, 0x242936, 0x191D27, 0x20232A, 0x1B1F27, 0x252935, 0x5198FF, 0x47E8CC, 0xFF5573, true};
constexpr const ControllerColors& FactoryColors(int model) {
  return model == kDualShock4 ? kDualShock4Colors : model == kDualSense ? kPlayStationColors : kXboxColors;
}

struct ControllerFinish {
  const wchar_t* name;
  ControllerColors colors;
};

// Stored preset IDs are one-based. Zero is the hardware finish; -1 recalls the user's palette.
inline constexpr ControllerFinish kControllerFinishes[] = {
    {L"Ember",   {0xFC493D, 0x540B27, 0x280E19, 0x311523, 0x290F17, 0x47121F, 0x1F101B, 0xFF9A46, 0xFFCF57, 0xFC4D75, false, ShellDesign::Racing}},
    {L"Lagoon",  {0x44ECD4, 0x075199, 0x052E47, 0xE1FFFE, 0x0D354C, 0x113959, 0x0C446A, 0x9EFFF3, 0xFFB947, 0xEF3C71, true}},
    {L"Nebula",  {0xAF74FF, 0x311F77, 0x22133D, 0x392555, 0x291B49, 0x3A2164, 0x5C2FA3, 0xFC8CFF, 0x57FAEF, 0xFF5CAB, false, ShellDesign::Pulse}},
    {L"Sakura",  {0xFFF2F1, 0xFF8CA9, 0x8B415D, 0xFFF2F8, 0x622E49, 0xAE5279, 0xFFBCD6, 0xF95D95, 0x86FDE8, 0xCA1B63, true}},
    {L"Carbon",  {0x34383A, 0x080A10, 0x12161B, 0x171B1E, 0x161C1C, 0x222829, 0xB6F63D, 0xC0FF46, 0xB6FF31, 0xFF743C, false, ShellDesign::Racing}},
    {L"Forged",  {0x424A59, 0x101725, 0x12151D, 0x252C3B, 0x1A202A, 0x171F2B, 0x282F39, 0x49DBFF, 0x01F5CF, 0xFF9955, false, ShellDesign::Clean, ShellMaterial::Carbon}},
    {L"Titanium",{0xCCD4DA, 0x59667A, 0x262E3F, 0x242A37, 0x1D222D, 0x303744, 0x47566A, 0xFF8746, 0xFFAD56, 0xFF5F49, false, ShellDesign::Clean, ShellMaterial::Brushed}},
    {L"Glacier", {0x6BE6EB, 0x28599C, 0x2A5891, 0xE6FCFE, 0x153052, 0x17345E, 0x246B9C, 0x92FFFF, 0xFFAF57, 0xFD648D, false, ShellDesign::Clean, ShellMaterial::Translucent}},
    {L"High tide",{0x2567A6, 0x101D4A, 0x153673, 0x141F42, 0x142345, 0x162B57, 0xE7F4F4, 0xA8F8F5, 0xFF995A, 0xF35B84, false, ShellDesign::Tide}},
    {L"Summit", {0xFFB683, 0x9D4162, 0x3D254A, 0x482847, 0x2E1F3E, 0x412845, 0xFFE5C6, 0xFFEFC2, 0x5FD5DA, 0xFF8668, false, ShellDesign::Alpine}},
    {L"Kintsugi",{0x2E3545, 0x0B101B, 0x161826, 0x181D28, 0x1B1C25, 0x191D26, 0x27283A, 0xFFD06B, 0x6BCAC7, 0xFF7F51, false, ShellDesign::Kintsugi}},
    {L"Porcelain",{0xFAF9F4, 0xDCDFDF, 0x303441, 0x292D39, 0x222531, 0x303441, 0x303441, 0xADB6C7, 0x5CD3CD, 0xF84466, false}},
    {L"Matcha", {0xDEECD4, 0xB5CEAB, 0x275448, 0x275448, 0x244B44, 0x275448, 0x275448, 0xB9ECBE, 0xFFBD66, 0xF0766B, false}},
};

struct ControllerSkin {
  int preset = 0;
  ControllerColors custom = kXboxColors;
  SkinEffect effect = SkinEffect::None;
  int effectSpeed = 1;  // index into kSkinEffectRates
  bool operator==(const ControllerSkin&) const = default;

  const ControllerColors& Colors(int style) const {
    if (preset == -1) return custom;
    if (preset > 0 && preset <= static_cast<int>(std::size(kControllerFinishes)))
      return kControllerFinishes[preset - 1].colors;
    return FactoryColors(style);
  }
};

// Named copies are independent of the working palette and the style's local PNG.
inline constexpr size_t kMaxControllerSkins = 32;
inline constexpr size_t kMaxSkinName = 40;
inline constexpr size_t kSkinSwatchCount = 6;
struct SavedControllerSkin {
  std::wstring name;
  ControllerSkin skin;
};

}  // namespace chatter
