// Bindly desktop surfaces and accent colors.
#pragma once

#include <d2d1.h>
#include <cstdint>
#include <cmath>
#include "ui/Motion.h"
#include "config/Model.h"

namespace chatter::ui {

inline D2D1_COLOR_F Rgb(uint32_t hex, float alpha = 1.0f) {
  return D2D1::ColorF(static_cast<float>((hex >> 16) & 0xFF) / 255.0f,
                      static_cast<float>((hex >> 8) & 0xFF) / 255.0f,
                      static_cast<float>(hex & 0xFF) / 255.0f, alpha);
}
inline D2D1_COLOR_F WithAlpha(D2D1_COLOR_F c, float alpha) { c.a = alpha; return c; }

namespace theme {

// ---- neutrals (shared by every palette) ----
inline D2D1_COLOR_F kBackground = Rgb(0x15171B);    // window canvas and content pane
inline D2D1_COLOR_F kSidebar = Rgb(0x15171B);       // nav column; separated by a divider only
inline D2D1_COLOR_F kCaption = Rgb(0x15171B);       // header and footer bars
inline D2D1_COLOR_F kSurface = Rgb(0x1C1F24);       // a distinct object: panel, wheel, popup
inline D2D1_COLOR_F kSurfaceRaised = Rgb(0x22252B); // popups and modals above the page
inline D2D1_COLOR_F kCard = Rgb(0x1C1F24);
inline D2D1_COLOR_F kCardHover = Rgb(0x23262C);
inline D2D1_COLOR_F kCardActive = Rgb(0x2A2E35);
inline D2D1_COLOR_F kInput = Rgb(0x111316);
inline D2D1_COLOR_F kInputHover = Rgb(0x14161A);
inline D2D1_COLOR_F kHover = Rgb(0xFFFFFF, 0.045f); // row/ghost hover wash
inline D2D1_COLOR_F kDivider = Rgb(0x2A2D33);       // hairlines between rows and bars
inline D2D1_COLOR_F kBorder = Rgb(0x2E3238);        // panel outlines
inline D2D1_COLOR_F kBorderStrong = Rgb(0x41454D);  // control outlines
inline D2D1_COLOR_F kScrim = Rgb(0x07080A, 0.62f);

// ---- text ----
inline D2D1_COLOR_F kText = Rgb(0xF2F3F5);
inline D2D1_COLOR_F kTextDim = Rgb(0xA2A6AE);
inline D2D1_COLOR_F kTextMuted = Rgb(0x6C717A);
inline D2D1_COLOR_F kTextOnAccent = Rgb(0xFFFFFF);

// ---- accent (palette dependent, see ApplyTheme) ----
inline D2D1_COLOR_F kAccent = Rgb(0xE5192F);
inline D2D1_COLOR_F kAccentHover = Rgb(0xF0384B);
inline D2D1_COLOR_F kAccentPress = Rgb(0xC51127);
inline D2D1_COLOR_F kAccentSoft = Rgb(0xE5192F, 0.16f);   // tinted wash for selections
inline D2D1_COLOR_F kAccentFill = Rgb(0x4E0C15);          // selected nav item fill
inline D2D1_COLOR_F kAccentText = Rgb(0xFF5A6B);          // accent used as text on dark

// ---- semantic ----
inline D2D1_COLOR_F kTeam = Rgb(0x4FA8FF);
inline D2D1_COLOR_F kAll = Rgb(0xFF9F43);
inline D2D1_COLOR_F kParty = Rgb(0xB48CFF);
inline D2D1_COLOR_F kSuccess = Rgb(0x2FD17C);
inline D2D1_COLOR_F kSuccessSoft = Rgb(0x2FD17C, 0.14f);
inline D2D1_COLOR_F kWarning = Rgb(0xF5B23D);
inline D2D1_COLOR_F kWarningSoft = Rgb(0xF5B23D, 0.14f);
inline D2D1_COLOR_F kDanger = Rgb(0xF0464F);
inline D2D1_COLOR_F kDangerSoft = Rgb(0xF0464F, 0.14f);
inline D2D1_COLOR_F kToggleOff = Rgb(0x3A3D43);
inline D2D1_COLOR_F kKnobOff = Rgb(0x8E929A);

inline D2D1_COLOR_F ChannelColor(ChatChannel channel) {
  return channel == ChatChannel::Team ? kTeam : channel == ChatChannel::Party ? kParty : kAll;
}

// ---- metrics (DIPs) ----
inline constexpr float kCaptionHeight = 64.0f;
inline constexpr float kFooterHeight = 48.0f;
inline constexpr float kRadiusCard = 8.0f;
inline constexpr float kRadiusControl = 6.0f;
inline constexpr float kRadiusPill = 999.0f;
inline constexpr float kRowHeight = 44.0f;       // setting row with a description
inline constexpr float kControlHeight = 32.0f;
inline constexpr float kGap = 10.0f;
inline constexpr float kPagePadding = 16.0f;
inline constexpr float kSectionGap = 22.0f;      // space above a section heading

inline const wchar_t* kFontUi = L"Segoe UI Variable Text";
inline const wchar_t* kFontUiFallback = L"Segoe UI";
inline const wchar_t* kFontDisplay = L"Segoe UI Variable Display";
inline const wchar_t* kFontMono = L"Cascadia Mono";
inline const wchar_t* kFontIcon = L"Segoe Fluent Icons";
inline const wchar_t* kFontIconFallback = L"Segoe MDL2 Assets";

inline uint32_t AccentColor(AppTheme t) {
  switch (t) {
    case AppTheme::Violet:  return 0x8B5CF6;
    case AppTheme::Emerald: return 0x16C784;
    case AppTheme::Amber:   return 0xF59E0B;
    case AppTheme::Mono:    return 0xE6E7EA;
    case AppTheme::Azure:   return 0x1E90FF;
    default:                return 0xE5192F;
  }
}

inline const wchar_t* PaletteName(AppTheme t) {
  switch (t) {
    case AppTheme::Violet: return L"Violet";
    case AppTheme::Emerald: return L"Emerald";
    case AppTheme::Amber: return L"Amber";
    case AppTheme::Mono: return L"Mono";
    case AppTheme::Azure: return L"Azure";
    case AppTheme::Crimson:
    default: return L"Crimson";
  }
}

inline float Luminance(D2D1_COLOR_F color) {
  const auto linear = [](float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); };
  return .2126f * linear(color.r) + .7152f * linear(color.g) + .0722f * linear(color.b);
}

inline void ApplyTheme(const Settings& settings) {
  reduceMotion = settings.reduceMotion;
  const int surface = settings.surfaceTheme;
  const int accent = settings.customAccent >= 0 ? settings.customAccent : static_cast<int>(AccentColor(settings.appTheme));
  static int previousSurface = -1, previousAccent = -1;
  if (previousSurface == surface && previousAccent == accent) return;
  previousSurface = surface;
  previousAccent = accent;
  struct Surface {
    uint32_t canvas, rail, panel, raised, input, divider, border, strong;
  };
  static constexpr Surface surfaces[] = {
    {0x16181D,0x111317,0x1E2128,0x262A33,0x101216,0x2E323B,0x353B46,0x505765},
    {0x0D1320,0x090E19,0x151F31,0x1E2B41,0x0A101C,0x253248,0x31415A,0x465C79},
    {0x242529,0x1B1C20,0x2C2E33,0x36393E,0x1C1D20,0x3D4046,0x45494F,0x62676F},
    {0xF6F7FA,0xECEEF3,0xFFFFFF,0xFFFFFF,0xFFFFFF,0xD9DEE7,0xCED4DF,0xA6AFBD},
  };
  const auto& c = surfaces[surface];
  const bool light = surface == 3;
  kBackground = Rgb(c.canvas);
  kSidebar = Rgb(c.rail);
  kCaption = kBackground;
  kCard = kSurface = Rgb(c.panel);
  kSurfaceRaised = Rgb(c.raised);
  kInput = Rgb(c.input);
  kDivider = Rgb(c.divider);
  kBorder = Rgb(c.border);
  kBorderStrong = Rgb(c.strong);
  kText = Rgb(light ? 0x191D28 : 0xF4F5F8);
  kTextDim = Rgb(light ? 0x474F60 : 0xBEC4CF);
  kTextMuted = Rgb(light ? 0x5A6373 : 0xA3ACBA);
  kHover = WithAlpha(kText, .065f);
  kInputHover = Mix(kInput,kText,.035f);
  kCardHover = Mix(kCard,kText,.05f);
  kCardActive = Mix(kCard,kText,.09f);
  kToggleOff = Rgb(light ? 0xADB7C7 : 0x505560);
  kKnobOff = Rgb(light ? 0xFFFFFF : 0xD5DAE1);
  kTeam = Rgb(light ? 0x095BA9 : 0x6BB6FF);
  kAll = Rgb(light ? 0x944600 : 0xFFAE65);
  kParty = Rgb(light ? 0x7030B3 : 0xC2A2FF);
  kSuccess = Rgb(light ? 0x006236 : 0x5DE7A1);
  kWarning = Rgb(light ? 0x794600 : 0xFFCB72);
  kDanger = Rgb(light ? 0xAD122E : 0xFF8591);
  kSuccessSoft = WithAlpha(kSuccess,.12f);
  kWarningSoft = WithAlpha(kWarning,.12f);
  kDangerSoft = WithAlpha(kDanger,.12f);
  kAccent = Rgb(accent);
  const bool darkInk = Luminance(kAccent) > .179f;
  kTextOnAccent = Rgb(darkInk ? 0 : 0xFFFFFF);
  const auto away = Rgb(darkInk ? 0xFFFFFF : 0);
  kAccentHover = Mix(kAccent,away,.09f);
  kAccentPress = Mix(kAccent,away,.16f);
  kAccentSoft = WithAlpha(kAccent,.15f);
  kAccentFill = Mix(kSidebar,kAccent,light ? .13f : .21f);
  // Keep the selected hue on the swatch, even when a custom color would
  // disappear against the page. Adjust only its text and focus treatment.
  kAccentText = kAccent;
  const float base = Luminance(light ? kSidebar : kSurfaceRaised) + .05f;
  for (int i = 1; i <= 20; ++i) {
    const float ink = Luminance(kAccentText) + .05f;
    if ((light ? base / ink : ink / base) >= 4.5f) break;
    kAccentText = Mix(kAccent,kText,i * .05f);
  }
}

}  // namespace theme

// Segoe Fluent Icons / MDL2 code points used by the UI.
namespace icon {
inline const wchar_t* kHome = L"\uE80F";
inline const wchar_t* kChat = L"\uE8BD";
inline const wchar_t* kPeople = L"\uE716";
inline const wchar_t* kPerson = L"\uE77B";
inline const wchar_t* kSettings = L"\uE713";
inline const wchar_t* kBeaker = L"\uE9F5";
inline const wchar_t* kInfo = L"\uE946";
inline const wchar_t* kAdd = L"\uE710";
inline const wchar_t* kEdit = L"\uE70F";
inline const wchar_t* kDelete = L"\uE74D";
inline const wchar_t* kCopy = L"\uE8C8";
inline const wchar_t* kSave = L"\uE74E";
inline const wchar_t* kOpen = L"\uE8E5";
inline const wchar_t* kPlay = L"\uE768";
inline const wchar_t* kStop = L"\uE71A";
inline const wchar_t* kWarning = L"\uE7BA";
inline const wchar_t* kError = L"\uEA39";
inline const wchar_t* kCheck = L"\uE73E";
inline const wchar_t* kCheckCircle = L"\uE930";
inline const wchar_t* kClose = L"\uE711";
inline const wchar_t* kMinimize = L"\uE921";
inline const wchar_t* kMaximize = L"\uE922";
inline const wchar_t* kRestore = L"\uE923";
inline const wchar_t* kKeyboard = L"\uE765";
inline const wchar_t* kUp = L"\uE70E";
inline const wchar_t* kDown = L"\uE70D";
inline const wchar_t* kLeft = L"\uE76B";
inline const wchar_t* kRight = L"\uE76C";
inline const wchar_t* kSearch = L"\uE721";
inline const wchar_t* kRefresh = L"\uE72C";
inline const wchar_t* kGame = L"\uE7FC";
inline const wchar_t* kClock = L"\uE823";
inline const wchar_t* kShield = L"\uEA18";
inline const wchar_t* kPalette = L"\uE790";
inline const wchar_t* kList = L"\uEA37";
inline const wchar_t* kGrid = L"\uF0E2";
inline const wchar_t* kMore = L"\uE712";
inline const wchar_t* kImport = L"\uE8B5";
inline const wchar_t* kBolt = L"\uE945";
inline const wchar_t* kExport = L"\uEDE1";
inline const wchar_t* kDrag = L"\uE76F";
}  // namespace icon

}  // namespace chatter::ui
