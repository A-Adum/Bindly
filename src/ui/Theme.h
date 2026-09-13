// Chatter - visual design tokens. Dark, muted, utility-grade (Discord / Steam flavoured),
// deliberately not an RGB esports look.
#pragma once

#include <d2d1.h>

#include <cstdint>

namespace chatter::ui {

inline D2D1_COLOR_F Rgb(uint32_t hex, float alpha = 1.0f) {
  return D2D1::ColorF(static_cast<float>((hex >> 16) & 0xFF) / 255.0f,
                      static_cast<float>((hex >> 8) & 0xFF) / 255.0f,
                      static_cast<float>(hex & 0xFF) / 255.0f, alpha);
}

namespace theme {

// Surfaces
inline const D2D1_COLOR_F kBackground = Rgb(0x0E1014);
inline const D2D1_COLOR_F kSidebar = Rgb(0x121519);
inline const D2D1_COLOR_F kCaption = Rgb(0x121519);
inline const D2D1_COLOR_F kSurface = Rgb(0x171A20);
inline const D2D1_COLOR_F kCard = Rgb(0x1A1E25);
inline const D2D1_COLOR_F kCardHover = Rgb(0x212631);
inline const D2D1_COLOR_F kCardActive = Rgb(0x252B37);
inline const D2D1_COLOR_F kInput = Rgb(0x0B0D11);
inline const D2D1_COLOR_F kInputHover = Rgb(0x101318);
inline const D2D1_COLOR_F kBorder = Rgb(0x242933);
inline const D2D1_COLOR_F kBorderStrong = Rgb(0x323947);
inline const D2D1_COLOR_F kScrim = Rgb(0x05070A, 0.66f);

// Text
inline const D2D1_COLOR_F kText = Rgb(0xE7EAF0);
inline const D2D1_COLOR_F kTextDim = Rgb(0x9AA3B2);
inline const D2D1_COLOR_F kTextMuted = Rgb(0x6C7585);
inline const D2D1_COLOR_F kTextOnAccent = Rgb(0xFFFFFF);

// Accents
inline const D2D1_COLOR_F kAccent = Rgb(0x4C8DFF);
inline const D2D1_COLOR_F kAccentHover = Rgb(0x639BFF);
inline const D2D1_COLOR_F kAccentPress = Rgb(0x3B7AE6);
inline const D2D1_COLOR_F kAccentSoft = Rgb(0x4C8DFF, 0.16f);
inline const D2D1_COLOR_F kTeam = Rgb(0x3FA7F5);
inline const D2D1_COLOR_F kAll = Rgb(0xF2994A);
inline const D2D1_COLOR_F kParty = Rgb(0xA974F5);
inline const D2D1_COLOR_F kSuccess = Rgb(0x3BA55D);
inline const D2D1_COLOR_F kSuccessSoft = Rgb(0x3BA55D, 0.16f);
inline const D2D1_COLOR_F kWarning = Rgb(0xE3A008);
inline const D2D1_COLOR_F kWarningSoft = Rgb(0xE3A008, 0.16f);
inline const D2D1_COLOR_F kDanger = Rgb(0xED4245);
inline const D2D1_COLOR_F kDangerSoft = Rgb(0xED4245, 0.16f);

// Metrics (DIPs)
inline constexpr float kCaptionHeight = 42.0f;
inline constexpr float kSidebarWidth = 212.0f;
inline constexpr float kRadiusCard = 10.0f;
inline constexpr float kRadiusControl = 7.0f;
inline constexpr float kRadiusPill = 999.0f;
inline constexpr float kRowHeight = 34.0f;
inline constexpr float kControlHeight = 32.0f;
inline constexpr float kGap = 12.0f;
inline constexpr float kPagePadding = 22.0f;

// Font stack. Segoe UI Variable exists on Win11, Segoe UI everywhere else; DirectWrite
// falls back automatically when the first family is missing.
inline const wchar_t* kFontUi = L"Segoe UI Variable Display";
inline const wchar_t* kFontUiFallback = L"Segoe UI";
inline const wchar_t* kFontMono = L"Cascadia Mono";
inline const wchar_t* kFontIcon = L"Segoe Fluent Icons";
inline const wchar_t* kFontIconFallback = L"Segoe MDL2 Assets";

}  // namespace theme

// Segoe Fluent Icons / MDL2 code points used by the UI.
namespace icon {
inline const wchar_t* kHome = L"\uE80F";
inline const wchar_t* kChat = L"\uE8BD";
inline const wchar_t* kPeople = L"\uE716";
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
inline const wchar_t* kCheck = L"\uE73E";
inline const wchar_t* kClose = L"\uE711";
inline const wchar_t* kMinimize = L"\uE921";
inline const wchar_t* kMaximize = L"\uE922";
inline const wchar_t* kRestore = L"\uE923";
inline const wchar_t* kKeyboard = L"\uE765";
inline const wchar_t* kUp = L"\uE70E";
inline const wchar_t* kDown = L"\uE70D";
inline const wchar_t* kSearch = L"\uE721";
inline const wchar_t* kRefresh = L"\uE72C";
inline const wchar_t* kGame = L"\uE7FC";
inline const wchar_t* kClock = L"\uE823";
inline const wchar_t* kShield = L"\uEA18";
}  // namespace icon

}  // namespace chatter::ui
