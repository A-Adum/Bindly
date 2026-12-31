@echo off
setlocal EnableExtensions EnableDelayedExpansion
pushd "%~dp0" || exit /b 1

set "CXX="
if defined MINGW if exist "%MINGW%\bin\g++.exe" set "CXX=%MINGW%\bin\g++.exe"
if not defined CXX if defined MINGW if exist "%MINGW%\g++.exe" set "CXX=%MINGW%\g++.exe"
if not defined CXX for /f "delims=" %%I in ('where g++.exe 2^>nul') do if not defined CXX set "CXX=%%I"
if not defined CXX for /d %%I in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*") do if exist "%%~I\mingw64\bin\g++.exe" set "CXX=%%~I\mingw64\bin\g++.exe"

if not defined CXX (
  echo [Chatter] ERROR: MinGW g++.exe not found. Set MINGW or add g++.exe to PATH.
  popd
  exit /b 1
)

for %%I in ("%CXX%") do set "TOOLBIN=%%~dpI"
set "WINDRES=%TOOLBIN%windres.exe"
if not exist "%WINDRES%" for /f "delims=" %%I in ('where windres.exe 2^>nul') do set "WINDRES=%%I"

if not exist "%WINDRES%" (
  echo [Chatter] ERROR: windres.exe not found alongside g++.
  popd
  exit /b 1
)

echo [Chatter] Using compiler: %CXX%
rem "build-mingw.bat flipkit" adds the private Flipkit mechanics trainer. Never publish that build.
set "OBJDIR=build\mingw"
set "EXE=build\Bindly.exe"
set "FLAGS="
if /i "%~1"=="flipkit" (
  set "OBJDIR=build\mingw-flipkit"
  set "EXE=build\Bindly-Flipkit.exe"
  set "FLAGS=-DBINDLY_FLIPKIT"
)
if not exist "%OBJDIR%" mkdir "%OBJDIR%"

set "SRCS=src\main.cpp src\app\App.cpp src\core\StringUtil.cpp src\core\PathUtil.cpp src\core\Json.cpp src\core\Logger.cpp src\core\CrashHandler.cpp src\core\CredentialStore.cpp src\config\Model.cpp src\config\Serialize.cpp src\config\ConfigManager.cpp src\config\ProfileManager.cpp src\input\KeyNames.cpp src\input\GamepadMatcher.cpp src\input\GamepadState.cpp src\input\RadialSelection.cpp src\input\RadialControls.cpp src\input\ControllerCalibration.cpp src\input\InputSender.cpp src\input\GamepadManager.cpp src\input\HotkeyManager.cpp src\game\RocketLeagueWindow.cpp src\game\OpponentContext.cpp src\chat\QuickChatManager.cpp src\chat\OpponentTemplate.cpp src\chat\SmartChatRules.cpp src\chat\VariantSelector.cpp src\net\AuthManager.cpp src\net\UpdateChecker.cpp src\ui\RadialWindow.cpp src\ui\RadialPresentation.cpp src\ui\WheelEditor.cpp src\ui\Renderer.cpp src\ui\Ui.cpp src\ui\MainWindow.cpp src\ui\Tray.cpp src\ui\DashboardPage.cpp src\ui\QuickChatsPage.cpp src\ui\ProfilesPage.cpp src\ui\AccountPage.cpp src\ui\SettingsPage.cpp src\ui\TestPage.cpp src\ui\CalibrationPage.cpp src\ui\MappingPage.cpp src\ui\AboutPage.cpp"
set "SRCS=%SRCS% src\ui\ControllerArt.cpp src\ui\ControllerTextures.cpp src\ui\ControllerOverlay.cpp src\net\UsageAnalytics.cpp"
set "SRCS=%SRCS% src\net\Community.cpp src\ui\CommunityPage.cpp src\ui\CommunityPreview.cpp"
if defined FLAGS set "SRCS=%SRCS% src\mechanics\Mechanics.cpp src\mechanics\Playback.cpp src\mechanics\FreePlayGuard.cpp src\mechanics\Runtime.cpp src\mechanics\Trainer.cpp src\ui\MechanicsPage.cpp"
set "SRCS=%SRCS% src\chat\DirectChat.cpp src\chat\DirectInstall.cpp"

rem The instant chat patcher is a Rust program carried inside Bindly.exe.
where cargo.exe >nul 2>nul || (
  echo [Chatter] ERROR: cargo.exe not found. Install Rust from https://rustup.rs.
  goto :failed
)
set "CARGO_TARGET_DIR=%CD%\build\direct-chat"
pushd tools\direct-chat
cargo build --release --locked
if errorlevel 1 (
  popd
  goto :failed
)
popd
"%WINDRES%" -i res\Chatter.rc -I res -I src -I build\direct-chat\release -o "%OBJDIR%\Chatter.res.o"
if errorlevel 1 goto :failed


set "OBJECTS=%OBJDIR%\Chatter.res.o"
for %%F in (%SRCS%) do (
  echo [Chatter] Compiling %%F...
  "%CXX%" -std=c++20 -O2 -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_WIN32_WINNT=0x0A00 %FLAGS% -I src -I res -I third_party\sdl2\include -c "%%F" -o "%OBJDIR%\%%~nF.o"
  if errorlevel 1 goto :failed
  set "OBJECTS=!OBJECTS! %OBJDIR%\%%~nF.o"
)

echo [Chatter] Linking %EXE%...
"%CXX%" %OBJECTS% third_party\sdl2\lib\libSDL2.a -o %EXE% -municode -mwindows -static -static-libgcc -static-libstdc++ -s -ld2d1 -ldwrite -lwindowscodecs -ld3d11 -ldxgi -ldwmapi -lshcore -lole32 -lshell32 -lshlwapi -luser32 -lgdi32 -lcomctl32 -ladvapi32 -luxtheme -luuid -lwinmm -limm32 -loleaut32 -lversion -lsetupapi -ldinput8 -lwininet -lwinhttp -lbcrypt -lcrypt32 -ldbghelp -lws2_32
if errorlevel 1 goto :failed

echo [Chatter] Build successful: %CD%\%EXE%
popd
exit /b 0

:failed
echo [Chatter] Build failed.
popd
exit /b 1
