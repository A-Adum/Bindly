// Chatter - system tray icon.
#pragma once

#include <windows.h>

#include <string>

namespace chatter::ui {

class TrayIcon {
 public:
  ~TrayIcon();

  bool Create(HWND owner, HICON icon, UINT callbackMessage, const std::wstring& tooltip);
  void Destroy();
  bool created() const { return created_; }

  void SetTooltip(const std::wstring& tooltip);
  void SetIcon(HICON icon);
  void ShowBalloon(const std::wstring& title, const std::wstring& text, bool warning = false);
  // Re-adds the icon after an Explorer restart (TaskbarCreated broadcast).
  void Restore();

 private:
  HWND         owner_ = nullptr;
  HICON        icon_ = nullptr;
  UINT         callbackMessage_ = 0;
  std::wstring tooltip_;
  bool         created_ = false;
};

}  // namespace chatter::ui
