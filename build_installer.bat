@echo off
setlocal
pushd "%~dp0"

set "NO_PAUSE=0"
if /I "%~1"=="--no-pause" set "NO_PAUSE=1"

if not exist "dist\FortWebLauncher.exe" (
    echo dist\FortWebLauncher.exe missing. Building launcher first...
    call build.bat --no-pause
    if errorlevel 1 (
        if "%NO_PAUSE%"=="0" pause
        exit /b 1
    )
)

call :to_bmp "installer\wizard-side"
call :to_bmp "installer\wizard-small"

set "ISCC="
for %%P in (
    "%ProgramFiles%\Inno Setup 7\ISCC.exe"
    "%ProgramFiles(x86)%\Inno Setup 7\ISCC.exe"
    "%LOCALAPPDATA%\Programs\Inno Setup 7\ISCC.exe"
    "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"
    "%ProgramFiles%\Inno Setup 6\ISCC.exe"
    "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
) do (
    if exist %%~P set "ISCC=%%~P"
)

if "%ISCC%"=="" (
    for /f "delims=" %%I in ('where ISCC.exe 2^>nul') do set "ISCC=%%I"
)

if "%ISCC%"=="" (
    echo Inno Setup not found.
    echo Install it with: winget install --id JRSoftware.InnoSetup -e -s winget -i
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

set "APP_VER=1.0.9"
for /f "usebackq tokens=1,2,3" %%A in ("src\version.h") do (
    if "%%A"=="#define" if "%%B"=="APP_VERSION" set "APP_VER=%%~C"
)

echo Building FortWeb-Setup.exe (v%APP_VER%)...
"%ISCC%" "/DAppVersion=%APP_VER%" "installer\setup.iss"
if errorlevel 1 (
    if "%NO_PAUSE%"=="0" pause
    exit /b 1
)

echo.
echo Done. Installer output: dist\FortWeb-Setup.exe
if "%NO_PAUSE%"=="0" pause
exit /b 0

:to_bmp
set "BASE=%~1"
set "SRC="
if exist "%BASE%.png" set "SRC=%BASE%.png"
if not defined SRC if exist "%BASE%.jpg" set "SRC=%BASE%.jpg"
if not defined SRC if exist "%BASE%.jpeg" set "SRC=%BASE%.jpeg"
if not defined SRC exit /b 0
set "DST=%BASE%.bmp"
powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $s=[Drawing.Image]::FromFile((Resolve-Path $env:SRC)); $b=New-Object Drawing.Bitmap($s.Width,$s.Height,[Drawing.Imaging.PixelFormat]::Format24bppRgb); $g=[Drawing.Graphics]::FromImage($b); $g.Clear([Drawing.Color]::FromArgb(30,30,30)); $g.DrawImage($s,0,0,$s.Width,$s.Height); $g.Dispose(); $s.Dispose(); $b.Save((Join-Path (Split-Path (Resolve-Path $env:SRC)) (Split-Path $env:DST -Leaf)),[Drawing.Imaging.ImageFormat]::Bmp); $b.Dispose()"
exit /b 0
