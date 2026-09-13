#include "ui/Tray.h"

#include <shellapi.h>

#include <algorithm>
#include <cwchar>

namespace chatter::ui {
namespace {

constexpr UINT kTrayIconId = 1;

template <size_t N>
void CopyText(wchar_t (&destination)[N], const std::wstring& source) {
  const size_t count = (std::min)(source.size(), N - 1);
  std::wmemcpy(destination, source.data(), count);
  destination[count] = L'\0';
}

NOTIFYICONDATAW IconData(HWND owner) {
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = owner;
  data.uID = kTrayIconId;
  return data;
}

bool AddIcon(HWND owner, HICON icon, UINT callbackMessage, const std::wstring& tooltip) {
  if (!owner || !icon || !callbackMessage) return false;
  auto data = IconData(owner);
  data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
  data.uCallbackMessage = callbackMessage;
  data.hIcon = icon;
  CopyText(data.szTip, tooltip);
  if (!Shell_NotifyIconW(NIM_ADD, &data)) return false;

  // Version 4 reports the event in LOWORD(lParam), the icon ID in HIWORD(lParam),
  // and the signed screen coordinates in wParam. Never silently use v0 callbacks.
  data.uVersion = NOTIFYICON_VERSION_4;
  if (!Shell_NotifyIconW(NIM_SETVERSION, &data)) {
    Shell_NotifyIconW(NIM_DELETE, &data);
    return false;
  }
  return true;
}

}  // namespace

TrayIcon::~TrayIcon() { Destroy(); }

bool TrayIcon::Create(HWND owner, HICON icon, UINT callbackMessage,
                      const std::wstring& tooltip) {
  Destroy();
  owner_ = owner;
  icon_ = icon;
  callbackMessage_ = callbackMessage;
  tooltip_ = tooltip;
  created_ = AddIcon(owner_, icon_, callbackMessage_, tooltip_);
  return created_;
}

void TrayIcon::Destroy() {
  if (created_) {
    auto data = IconData(owner_);
    Shell_NotifyIconW(NIM_DELETE, &data);
  }
  created_ = false;
  owner_ = nullptr;
  icon_ = nullptr;  // HICON is borrowed from the application, not owned here.
  callbackMessage_ = 0;
  tooltip_.clear();
}

void TrayIcon::SetTooltip(const std::wstring& tooltip) {
  tooltip_ = tooltip;
  if (!created_) return;
  auto data = IconData(owner_);
  data.uFlags = NIF_TIP | NIF_SHOWTIP;
  CopyText(data.szTip, tooltip_);
  Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::SetIcon(HICON icon) {
  icon_ = icon;
  if (!created_) return;
  auto data = IconData(owner_);
  data.uFlags = NIF_ICON;
  data.hIcon = icon_;
  Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::ShowBalloon(const std::wstring& title, const std::wstring& text,
                           bool warning) {
  if (!created_) return;
  auto data = IconData(owner_);
  data.uFlags = NIF_INFO;
  data.dwInfoFlags = (warning ? NIIF_WARNING : NIIF_INFO) | NIIF_RESPECT_QUIET_TIME;
  CopyText(data.szInfoTitle, title);
  CopyText(data.szInfo, text);
  Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::Restore() {
  // Explorer discards icon registrations on restart, including the version.
  // Delete first also makes Restore safe if the caller retries without a restart.
  if (created_) {
    auto data = IconData(owner_);
    Shell_NotifyIconW(NIM_DELETE, &data);
  }
  created_ = AddIcon(owner_, icon_, callbackMessage_, tooltip_);
}

}  // namespace chatter::ui
