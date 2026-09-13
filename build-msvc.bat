@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
where cl.exe >nul 2>nul && goto :configure
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :noCompiler
set "VSROOT="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT goto :noCompiler
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 goto :failed

:configure
where cmake.exe >nul 2>nul || goto :noCmake
set "GENERATOR=NMake Makefiles"
where ninja.exe >nul 2>nul && set "GENERATOR=Ninja"
cmake -S . -B build\msvc -G "%GENERATOR%" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl %*
if errorlevel 1 goto :failed
cmake --build build\msvc --config Release --parallel
if errorlevel 1 goto :failed
echo Built: %CD%\build\msvc\Chatter.exe
popd
exit /b 0

:noCompiler
echo ERROR: Install Visual Studio or Build Tools with Desktop development with C++, or run from an x64 Native Tools Command Prompt.
goto :failed
:noCmake
echo ERROR: CMake 3.20 or later must be installed and available on PATH.
:failed
popd
exit /b 1
