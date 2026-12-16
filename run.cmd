@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
setlocal
cd /d "%~dp0" || exit /b 1
set "PATH=%ProgramFiles%\CMake\bin;%LOCALAPPDATA%\Microsoft\WinGet\Links;%PATH%"
for /d %%N in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\Ninja-build.Ninja*") do set "PATH=%%~fN;%PATH%"
if defined VSCMD_VER goto build
set "wherevs=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%wherevs%" goto novs
for /f "usebackq tokens=*" %%D in (`"%wherevs%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vsdir=%%D"
if not defined vsdir goto novs
call "%vsdir%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
:build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build --parallel 4 || exit /b 1
if /i "%~1"=="--build-only" exit /b 0
start "" "%CD%\build\ConsoleLab.exe"
exit /b 0
:novs
echo Install Visual Studio C++ Build Tools with x64 support, or use a developer command prompt.
exit /b 1
