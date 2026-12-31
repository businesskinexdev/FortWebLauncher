@echo off
setlocal
pushd "%~dp0"

set "NO_PAUSE=0"
if /I "%~1"=="--no-pause" set "NO_PAUSE=1"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo Visual Studio not found. Install Desktop development with C++.
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set "VS_DIR=%%i"
)

if "%VS_DIR%"=="" (
    echo MSVC C++ build tools not found.
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

call "%VS_DIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul

cmake -S . -B build -A x64
if errorlevel 1 (
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

cmake --build build --config Release --target pack_assets
if errorlevel 1 (
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

cmake --build build --config Release --target FortWebLauncher
if errorlevel 1 (
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

if not exist dist mkdir dist
copy /Y build\Release\FortWebLauncher.exe dist\FortWebLauncher.exe
if errorlevel 1 (
    echo Close FortWebLauncher.exe first - dist\FortWebLauncher.exe is locked.
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

echo.
echo Done. Output: dist\FortWebLauncher.exe
if "%NO_PAUSE%"=="0" pause
exit /b 0
