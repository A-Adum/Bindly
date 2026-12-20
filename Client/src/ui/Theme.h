// Chatter - visual design tokens.
//
// Flat charcoal surfaces, hairline dividers, one saturated accent. Hierarchy comes from
// type weight and spacing, not from boxes: settings are rows separated by dividers, and
// a filled surface is reserved for things that are genuinely a separate object (a wheel,
// a popup, a modal). Accent palettes only change the accent family; neutrals are shared.
#pragma once

#include <d2d1.h>
#include <cstdint>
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
inline constexpr float kCaptionHeight = 58.0f;   // header bar: page title + subtitle
inline constexpr float kFooterHeight = 42.0f;    // footer bar: status + master switch
inline constexpr float kSidebarWidth = 200.0f;
inline constexpr float kRadiusCard = 8.0f;
inline constexpr float kRadiusControl = 6.0f;
inline constexpr float kRadiusPill = 999.0f;
inline constexpr float kRowHeight = 44.0f;       // setting row with a description
inline constexpr float kControlHeight = 28.0f;
inline constexpr float kGap = 10.0f;
inline constexpr float kPagePadding = 16.0f;
inline constexpr float kSectionGap = 22.0f;      // space above a section heading

inline const wchar_t* kFontUi = L"Segoe UI Variable Text";
inline const wchar_t* kFontUiFallback = L"Segoe UI";
inline const wchar_t* kFontDisplay = L"Segoe UI Variable Display";
inline const wchar_t* kFontMono = L"Cascadia Mono";
inline const wchar_t* kFontIcon = L"Segoe Fluent Icons";
inline const wchar_t* kFontIconFallback = L"Segoe MDL2 Assets";

struct Palette {
  uint32_t accent, hover, press, fill, text, onAccent;
};

inline Palette PaletteFor(AppTheme t) {
  switch (t) {
    case AppTheme::Violet:  return {0x8B5CF6, 0x9F78FA, 0x7444E6, 0x2C1F4F, 0xB59BFF, 0xFFFFFF};
    case AppTheme::Emerald: return {0x16C784, 0x2EDB98, 0x0FA86E, 0x0F3A2A, 0x4BE3A8, 0x06140E};
    case AppTheme::Amber:   return {0xF59E0B, 0xFBB13C, 0xD98806, 0x45300A, 0xFFC25C, 0x1A1003};
    case AppTheme::Mono:    return {0xE6E7EA, 0xFFFFFF, 0xC9CBD0, 0x34373D, 0xFFFFFF, 0x111316};
    case AppTheme::Azure:   return {0x1E90FF, 0x47A5FF, 0x0F78DD, 0x0E2D4F, 0x6CB8FF, 0xFFFFFF};
    case AppTheme::Crimson:
    default:                return {0xE5192F, 0xF0384B, 0xC51127, 0x4E0C15, 0xFF5A6B, 0xFFFFFF};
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

inline void ApplyTheme(AppTheme t) {
  const Palette p = PaletteFor(t);
  kAccent = Rgb(p.accent);
  kAccentHover = Rgb(p.hover);
  kAccentPress = Rgb(p.press);
  kAccentSoft = Rgb(p.accent, 0.16f);
  kAccentFill = Rgb(p.fill);
  kAccentText = Rgb(p.text);
  kTextOnAccent = Rgb(p.onAccent);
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
inline const wchar_t* kExport = L"\uEDE1";
inline const wchar_t* kDrag = L"\uE76F";
}  // namespace icon

}  // namespace chatter::ui
