@echo off
setlocal
pushd "%~dp0"

if not exist "src\version.h" (
    echo Could not find src\version.h. Run this inside the FortWebLauncher root folder.
    pause
    exit /b 1
)

set "CUR_VER=1.0.9"
set "RAW_REPO="
for /f "usebackq tokens=1,2,3" %%A in ("src\version.h") do (
    if "%%A"=="#define" (
        if "%%B"=="APP_VERSION" set "CUR_VER=%%~C"
        if "%%B"=="UPDATE_GITHUB_REPO" set "RAW_REPO=%%C"
    )
)

set "GH_REPO="
if not defined RAW_REPO goto :repo_done
set "GH_REPO=%RAW_REPO:~1%"
set "GH_REPO=%GH_REPO:"=%"
set "GH_REPO=%GH_REPO:https://github.com/=%"
set "GH_REPO=%GH_REPO:http://github.com/=%"
if "%GH_REPO:~-1%"=="/" set "GH_REPO=%GH_REPO:~0,-1%"
:repo_done

echo ========================================================
echo   FortWeb Launcher - Publish Win / macOS / Linux Update
echo ========================================================
echo Current version: %CUR_VER%
echo GitHub repo:     %GH_REPO%
echo.

where git >nul 2>nul
if errorlevel 1 (
    echo Git is not installed.
    echo Install it in PowerShell with: winget install Git.Git
    pause
    exit /b 1
)

if not exist ".git" (
    echo This folder is not a Git repository yet.
    echo Run these once in this folder:
    echo   git init -b main
    echo   git remote add origin https://github.com/%GH_REPO%.git
    echo   git pull origin main --allow-unrelated-histories
    echo Then run publish_update.bat again.
    pause
    exit /b 1
)

set "NEW_VER="
set /p "NEW_VER=New version (Enter to keep %CUR_VER%): "
if not defined NEW_VER set "NEW_VER=%CUR_VER%"

set "NOTES="
set /p "NOTES=Release notes (short summary): "
if not defined NOTES set "NOTES=Update v%NEW_VER%"

echo.
echo [1/3] Updating version to %NEW_VER% in src\version.h and desktop\package.json...
powershell -NoProfile -Command "$q=[char]34; $p='src\version.h'; $c=Get-Content $p -Raw; $c=[regex]::Replace($c,'#define APP_VERSION '+$q+'.+?'+$q,'#define APP_VERSION '+$q+$env:NEW_VER+$q); $c=[regex]::Replace($c,'#define APP_VERSION_WIDE L'+$q+'.+?'+$q,'#define APP_VERSION_WIDE L'+$q+$env:NEW_VER+$q); [IO.File]::WriteAllText((Resolve-Path $p),$c,[Text.UTF8Encoding]::new($false))"
if errorlevel 1 (
    echo Failed to update src\version.h.
    pause
    exit /b 1
)

if exist "desktop\package.json" (
    powershell -NoProfile -Command "$p=Resolve-Path 'desktop\package.json'; $j=Get-Content $p -Raw | ConvertFrom-Json; $j.version=$env:NEW_VER; [IO.File]::WriteAllText($p,($j | ConvertTo-Json -Depth 10),[Text.UTF8Encoding]::new($false))"
)

powershell -NoProfile -Command "[IO.File]::WriteAllText((Join-Path (Resolve-Path '.') 'RELEASE_NOTES.txt'), $env:NOTES, [Text.UTF8Encoding]::new($false))"

echo [2/3] Committing changes and tagging v%NEW_VER%...
git add -A
git commit -m "Release v%NEW_VER%: %NOTES%"
git tag -f "v%NEW_VER%" -m "%NOTES%"

echo [3/3] Pushing main and tag v%NEW_VER% to GitHub...
git push origin HEAD:main
if errorlevel 1 (
    echo Push failed. Run "git pull --rebase origin main" once if remote has newer commits.
    pause
    exit /b 1
)

git push -f origin "refs/tags/v%NEW_VER%"
if errorlevel 1 (
    echo Tag push failed.
    pause
    exit /b 1
)

echo.
echo Triggered GitHub Actions cloud builds for Windows, macOS, and Linux!
echo Watch progress: https://github.com/%GH_REPO%/actions
echo Release page:   https://github.com/%GH_REPO%/releases/tag/v%NEW_VER%
echo.
pause
