// Chatter - the application shell: borderless dark window, navigation, tray, timers.
//
// Painting is strictly event driven. WM_PAINT is the only place a frame is produced, and
// WM_PAINT produces frames only on demand. Only a pending save or enabled usage
// reporting needs a timer while hidden.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "ui/CommunityPage.h"
#include "ui/ControllerOverlay.h"
#include "ui/ControllerTextures.h"
#include "ui/Host.h"
#include "ui/Pages.h"
#include "ui/Renderer.h"
#include "ui/Tray.h"
#include "ui/Ui.h"
#include "ui/WheelPractice.h"

namespace chatter {
class App;
}

namespace chatter::ui {

class MainWindow : public IAppHost {
 public:
  explicit MainWindow(App& app);
  ~MainWindow() override;

  bool Create(HINSTANCE instance, bool startMinimized);
  void Destroy();
  HWND hwnd() const { return hwnd_; }

  void ShowAndFocus();
  void HideToTray();
  void ToggleVisible();
  bool visible() const;
  bool bindingsSuspended() const;
  bool onboardingOpen() const { return onboardingOpen_; }
  // Setup is waiting for a real chat, so the wheel has to work while it is open.
  bool checkingSend() const { return onboardingOpen_ && onboarding_.step == kSendCheckStep; }

  // Called by App when a background thread posted WM_CHATTER_EVENT.
  void OnBackgroundEvent(WPARAM tag, LPARAM slotId);
  void RefreshTrayTooltip();
  void RestoreUsageConsent();
  void ObserveUsage();

  // ---- IAppHost ----
  void   NavigateTo(PageId page) override;
  void OpenController(ControllerTab tab) override {
    if (tab == ControllerTab::Buttons) return NavigateTo(PageId::Mapping);
    calibration_.OpenTab(tab);
    NavigateTo(PageId::Calibration);
  }
  void OpenControls() override {
    NavigateTo(PageId::Settings);
    settings_.OpenControls(ui_);
  }
  PageId currentPage() const override { return page_; }
  void   EditSlot(uint32_t slotId) override;
  void   Toast(std::wstring text, ToastKind kind = ToastKind::Info) override;
  void   RequestRepaint() override;
  void   ConfigChanged(bool rebindHotkeys) override;
  void   AppearanceChanged() override;
  void   BeginBindCapture(std::function<void(bool, Hotkey)> done) override;
  bool   capturingBind() const override { return capturing_; }
  void   BeginControllerEditor(std::function<void(bool, Hotkey)> done, Hotkey initial = {}) override;
  bool   controllerEditorOpen() const override { return controllerEditorOpen_; }
  void   ShowOnboarding(bool sendCheck) override;
  void   CopyToClipboard(const std::wstring& text) override;
  void   PreviewRadialMenu() override;
  bool   placingControllerOverlay() const override { return overlay_.placing(); }
  void   ToggleControllerPlacement() override;
  bool   PickFile(bool save, const wchar_t* title, const std::wstring& suggestedName,
                  std::wstring* out, FileKind kind) override;
  ControllerTextures& controllerTextures() override { return textures_; }
  void   BrowseCommunity(bool skins) override;
  void   SetUsageConsent(bool enabled) override;
  void   ApplyStartWithWindows(bool enabled) override;
  bool   startWithWindowsActive() const override;
  // Repoints "Start with Windows" after the program file was renamed or moved.
  void   MoveStartupEntry();


 private:
  static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
  LRESULT WndProc(HWND, UINT, WPARAM, LPARAM);

  void Paint();
  void DrawFrame(Context& ui);
  void DrawHeader(Context& ui, const Rect& r);
  void DrawSidebar(Context& ui, const Rect& r);
  void DrawFooter(Context& ui, const Rect& r);
  void DrawToast(Context& ui, const Rect& body);
  void DrawControllerEditorModal(Context& ui, const Rect& bounds);
  void DrawOnboardingModal(Context& ui, const Rect& bounds);
  void DrawSendCheck(Context& ui, const Rect& bounds);
  void StartSendCheck();
  void SaveWindowPosition();
  void UpdateCanvasDpi();
  bool PageModalOpen() const;
  void ScheduleSave();
  void UpdateTimers();
  void StartUsageReporting();
  void ShowTrayMenu();
  void ApplyDarkFrame();
  LRESULT HitTestFrame(POINT screenPt);
  void OnMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam);
  void OnKeyDown(WPARAM vk);
  void OnChar(wchar_t ch);

  App&        app_;
  HWND        hwnd_ = nullptr;
  HINSTANCE   instance_ = nullptr;
  Renderer    renderer_;
  ComPtr<ID2D1DeviceContext5> logoContext_;
  ComPtr<ID2D1SvgDocument>    logo_;
  uint64_t                    logoGeneration_ = 0;
  Context     ui_;
  InputState  input_;
  TrayIcon    tray_;
  ControllerTextures textures_;
  ControllerOverlay overlay_;
  HICON       iconLarge_ = nullptr;
  HICON       iconSmall_ = nullptr;

  PageId         page_ = PageId::Dashboard;
  DashboardPage  dashboard_;
  QuickChatsPage quickChats_;
  ProfilesPage   profiles_;
  CommunityPage  community_;
  AccountPage    account_;
  SettingsPage   settings_;
  CalibrationPage calibration_;
  MappingPage     mapping_;
  TestPage       test_;
  AboutPage      about_;
#ifdef BINDLY_FLIPKIT
  MechanicsPage  mechanics_;
#endif

  bool         capturing_ = false;
  std::wstring toastText_;
  ToastKind    toastKind_ = ToastKind::Info;
  uint64_t     toastUntilMs_ = 0;
  bool         caretTimerOn_ = false;
  bool         animTimerOn_ = false;
  bool         trackingMouse_ = false;
  bool         statusTimerOn_ = false;
  std::wstring observedProfileId_;
  bool         modalDialog_ = false;
  bool         controllerEditorOpen_ = false;
  std::function<void(bool, Hotkey)> controllerEditorDone_;
  uint32_t     controllerEditorChord_ = 0;
  uint32_t     originalChord_ = 0;
  int          controllerEditorStyle_ = 0;
  bool         onboardingOpen_ = false;
  SetupDraft   onboarding_;
  GamepadDeviceId onboardingDevice_ = kNoDevice;
  bool         onboardingChatKeys_ = false;
  std::wstring onboardingIssue_;
  WheelPractice onboardingPractice_;
  uint32_t     onboardingFallback_ = 0;  // wheel button picked because the pad lacks the usual one
  // Comes after the draft is saved, so setup never resumes here.
  static constexpr int kSendCheckStep = 5;
  enum class SendCheck { Waiting, Fixing, Passed };
  SendCheck    sendCheck_ = SendCheck::Waiting;
  bool         sendCheckOnly_ = false;  // opened from Settings, without the steps before it
  uint64_t     sendCheckFrom_ = 0;      // attempts up to this id belong to an earlier check
  bool         paintedTestMode_ = false;
  bool         painting_ = false;
  UINT         taskbarCreatedMessage_ = 0;
  uint64_t     lastLogRevision_ = 0;
  GameStatus   lastGameStatus_;
  uint32_t     dpi_ = 96;
  bool         rememberPosition_ = false;
  uint64_t     profileRevision_ = 0;
  std::vector<std::wstring> profileNames_;
  std::vector<size_t> profileOrder_;
  bool         closing_ = false;
};

}  // namespace chatter::ui
