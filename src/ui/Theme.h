// Chatter - visual design tokens. Modern, luxurious, high-contrast dark aesthetic.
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

namespace theme {

// Surfaces (Default: Electric Cyan / Azure)
inline D2D1_COLOR_F kBackground = Rgb(0x0A0D14);
inline D2D1_COLOR_F kSidebar = Rgb(0x0E121B);
inline D2D1_COLOR_F kCaption = Rgb(0x0E121B);
inline D2D1_COLOR_F kSurface = Rgb(0x131926);
inline D2D1_COLOR_F kCard = Rgb(0x182030);
inline D2D1_COLOR_F kCardHover = Rgb(0x202B40);
inline D2D1_COLOR_F kCardActive = Rgb(0x27354E);
inline D2D1_COLOR_F kInput = Rgb(0x0C1017);
inline D2D1_COLOR_F kInputHover = Rgb(0x121722);
inline D2D1_COLOR_F kBorder = Rgb(0x222E44);
inline D2D1_COLOR_F kBorderStrong = Rgb(0x324363);
inline D2D1_COLOR_F kScrim = Rgb(0x04060A, 0.72f);

// Text
inline D2D1_COLOR_F kText = Rgb(0xF8FAFC);
inline D2D1_COLOR_F kTextDim = Rgb(0x94A3B8);
inline D2D1_COLOR_F kTextMuted = Rgb(0x64748B);
inline D2D1_COLOR_F kTextOnAccent = Rgb(0xFFFFFF);

// Accents
inline D2D1_COLOR_F kAccent = Rgb(0x00A3FF);
inline D2D1_COLOR_F kAccentHover = Rgb(0x38BDF8);
inline D2D1_COLOR_F kAccentPress = Rgb(0x0080DB);
inline D2D1_COLOR_F kAccentSoft = Rgb(0x00A3FF, 0.16f);
inline D2D1_COLOR_F kTeam = Rgb(0x38BDF8);
inline D2D1_COLOR_F kAll = Rgb(0xFB923C);
inline D2D1_COLOR_F kParty = Rgb(0xC084FC);
inline D2D1_COLOR_F kSuccess = Rgb(0x10B981);
inline D2D1_COLOR_F kSuccessSoft = Rgb(0x10B981, 0.16f);
inline D2D1_COLOR_F kWarning = Rgb(0xF59E0B);
inline D2D1_COLOR_F kWarningSoft = Rgb(0xF59E0B, 0.16f);
inline D2D1_COLOR_F kDanger = Rgb(0xF43F5E);
inline D2D1_COLOR_F kDangerSoft = Rgb(0xF43F5E, 0.16f);

// Metrics (DIPs)
inline constexpr float kCaptionHeight = 44.0f;
inline constexpr float kSidebarWidth = 220.0f;
inline constexpr float kRadiusCard = 10.0f;
inline constexpr float kRadiusControl = 8.0f;
inline constexpr float kRadiusPill = 999.0f;
inline constexpr float kRowHeight = 34.0f;
inline constexpr float kControlHeight = 32.0f;
inline constexpr float kGap = 12.0f;
inline constexpr float kPagePadding = 22.0f;

inline const wchar_t* kFontUi = L"Segoe UI Variable Display";
inline const wchar_t* kFontUiFallback = L"Segoe UI";
inline const wchar_t* kFontMono = L"Cascadia Mono";
inline const wchar_t* kFontIcon = L"Segoe Fluent Icons";
inline const wchar_t* kFontIconFallback = L"Segoe MDL2 Assets";

inline void ApplyTheme(AppTheme t) {
  switch (t) {
    case AppTheme::MidnightNebula:
      kBackground = Rgb(0x0C0A14);
      kSidebar = Rgb(0x100E1B);
      kCaption = Rgb(0x100E1B);
      kSurface = Rgb(0x161324);
      kCard = Rgb(0x1D1930);
      kCardHover = Rgb(0x272240);
      kCardActive = Rgb(0x312B50);
      kInput = Rgb(0x0E0B17);
      kInputHover = Rgb(0x161324);
      kBorder = Rgb(0x2D2548);
      kBorderStrong = Rgb(0x42376A);
      kAccent = Rgb(0x8B5CF6);
      kAccentHover = Rgb(0xA78BFA);
      kAccentPress = Rgb(0x7C3AED);
      kAccentSoft = Rgb(0x8B5CF6, 0.18f);
      break;

    case AppTheme::EmeraldMint:
      kBackground = Rgb(0x090D0B);
      kSidebar = Rgb(0x0D1310);
      kCaption = Rgb(0x0D1310);
      kSurface = Rgb(0x121A16);
      kCard = Rgb(0x17221C);
      kCardHover = Rgb(0x1E2D25);
      kCardActive = Rgb(0x26382F);
      kInput = Rgb(0x0A0F0C);
      kInputHover = Rgb(0x121A16);
      kBorder = Rgb(0x23332A);
      kBorderStrong = Rgb(0x344D3F);
      kAccent = Rgb(0x10B981);
      kAccentHover = Rgb(0x34D399);
      kAccentPress = Rgb(0x059669);
      kAccentSoft = Rgb(0x10B981, 0.18f);
      break;

    case AppTheme::SunsetEmber:
      kBackground = Rgb(0x0F0C0A);
      kSidebar = Rgb(0x140F0D);
      kCaption = Rgb(0x140F0D);
      kSurface = Rgb(0x1B1512);
      kCard = Rgb(0x241C18);
      kCardHover = Rgb(0x2E241F);
      kCardActive = Rgb(0x3A2D27);
      kInput = Rgb(0x120D0B);
      kInputHover = Rgb(0x1B1512);
      kBorder = Rgb(0x362923);
      kBorderStrong = Rgb(0x4F3C33);
      kAccent = Rgb(0xF97316);
      kAccentHover = Rgb(0xFB923C);
      kAccentPress = Rgb(0xEA580C);
      kAccentSoft = Rgb(0xF97316, 0.18f);
      break;

    case AppTheme::StealthOnyx:
      kBackground = Rgb(0x070709);
      kSidebar = Rgb(0x0B0B0E);
      kCaption = Rgb(0x0B0B0E);
      kSurface = Rgb(0x111116);
      kCard = Rgb(0x17171E);
      kCardHover = Rgb(0x1F1F28);
      kCardActive = Rgb(0x272733);
      kInput = Rgb(0x09090C);
      kInputHover = Rgb(0x111116);
      kBorder = Rgb(0x24242F);
      kBorderStrong = Rgb(0x363646);
      kAccent = Rgb(0xF1F5F9);
      kAccentHover = Rgb(0xFFFFFF);
      kAccentPress = Rgb(0xCBD5E1);
      kAccentSoft = Rgb(0xF1F5F9, 0.16f);
      break;

    case AppTheme::ElectricBlue:
    default:
      kBackground = Rgb(0x0A0D14);
      kSidebar = Rgb(0x0E121B);
      kCaption = Rgb(0x0E121B);
      kSurface = Rgb(0x131926);
      kCard = Rgb(0x182030);
      kCardHover = Rgb(0x202B40);
      kCardActive = Rgb(0x27354E);
      kInput = Rgb(0x0C1017);
      kInputHover = Rgb(0x121722);
      kBorder = Rgb(0x222E44);
      kBorderStrong = Rgb(0x324363);
      kAccent = Rgb(0x00A3FF);
      kAccentHover = Rgb(0x38BDF8);
      kAccentPress = Rgb(0x0080DB);
      kAccentSoft = Rgb(0x00A3FF, 0.16f);
      break;
  }
}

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
inline const wchar_t* kPalette = L"\uE790";
}  // namespace icon

}  // namespace chatter::ui
