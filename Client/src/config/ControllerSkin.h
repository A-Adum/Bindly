#pragma once

#include <iterator>
#include <cstdint>
#include <string>

namespace chatter {

// Values are stored in backups. Append new designs before Count.
enum class ShellDesign { Clean, Racing, Pulse, Bolt, Circuit, Hex, Topo, Camo, Nova, Ghost, Count };

// Animated on top of any preset, custom palette or imported image. Append before Count.
enum class SkinEffect { None, Rainbow, Breathe, Sweep, Aurora, Sparkle, Embers, Ripple, Count };
inline constexpr double kSkinEffectRates[] = {0.5, 1.0, 2.0};  // slow, normal, fast

struct ControllerColors {
  uint32_t shell, fade, trim, buttons, sticks, shoulders, center, lights, live, selected;
  bool classicIcons;
  ShellDesign design = ShellDesign::Clean;
  bool operator==(const ControllerColors&) const = default;
};

inline constexpr ControllerColors kXboxColors{
    0x505660, 0x181B22, 0x1E222A, 0x252A34, 0x242933, 0x252A34, 0xEBF0FA, 0x929DB2, 0x42EBC3, 0xED2444, true};
inline constexpr ControllerColors kPlayStationColors{
    0xFFFFFF, 0x939EB4, 0x101421, 0xEBF0FA, 0x242933, 0x252A34, 0xEBF0FA, 0x46B9FF, 0x42EBC3, 0xED2444, true};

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
    return style == 1 ? kPlayStationColors : kXboxColors;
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
