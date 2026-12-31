# FortWeb Launcher

Fast native Windows desktop launcher and dedicated WebGPU client for **[FortWeb](https://fortwebgame.net/)** — fan-made Season 1 Fortnite.

<p align="center">
  <a href="https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-Setup.exe">
    <img src="https://img.shields.io/badge/Download-FortWeb--Setup.exe-8CC280?style=for-the-badge&logo=windows&logoColor=white" alt="Download FortWeb-Setup.exe">
  </a>
  <a href="https://github.com/businesskinexdev/FortWebLauncher/releases/latest">
    <img src="https://img.shields.io/github/v/release/businesskinexdev/FortWebLauncher?style=for-the-badge&label=Latest%20Version&color=4FA3F7" alt="Latest Release">
  </a>
  <a href="https://discord.gg/7QQGQ27RwZ">
    <img src="https://img.shields.io/badge/Discord-Join%20Server-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Discord">
  </a>
</p>

---

## Features

- **Instant Native Launcher:** Built in C++ and Direct2D — no Electron bloat, opens straight into the classic launcher UI.
- **Dedicated Game Window:** Launches `fortwebgame.net` in a separate high-priority WebGPU process with unlocked frame rate, no browser tabs/extensions, and persistent local asset caching so game files don't re-download every session.
- **Auto-Updater:** Checks GitHub Releases automatically and shows a red `!` badge on the top-bar download icon with release notes and one-click updates.
- **Career Stats & Region Sync:** Displays combined Solo + Duo + Squad wins, kills, matches, XP, and playtime, and lets you switch Matchmaking Region (`Europe` / `North America`) from Settings.
- **In-Game Languages (Experimental):** Live UI translation across 10 languages (English, Español, Português, Français, Deutsch, Polski, Русский, العربية, 日本語, 한국어).
- **Launcher Music:** Subtle looping lobby music with a volume slider in Settings that automatically fades out when launching the game or alt-tabbing.

---

## How to Install

1. **[Click here to download the latest `FortWeb-Setup.exe`](https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-Setup.exe)** (or open the [Releases page](https://github.com/businesskinexdev/FortWebLauncher/releases/latest)).
2. Double-click **`FortWeb-Setup.exe`**.
   - If Windows SmartScreen says *"Windows protected your PC"*, click **More info** → **Run anyway** (the installer is an unsigned indie build).
3. Follow the installer prompts. Setup automatically checks for required Windows runtimes and installs any missing ones for you.
4. Click **Finish** to launch **FortWeb Launcher**, then hit **Launch**.

> Installs per-user into `%LOCALAPPDATA%\Programs\FortWebLauncher` with Start Menu and optional Desktop shortcuts. Uninstall anytime from Windows **Installed Apps**.

---

## Prerequisites

The installer checks and installs the required Microsoft runtimes automatically during setup, so you normally don't need to grab anything separately. If a download is blocked by a firewall or offline setup, install these manually:

| Requirement | Details | Manual Download |
|---|---|---|
| **Operating System** | Windows 10 (version 1803+) or Windows 11, **64-bit (x64)** | — |
| **Microsoft Edge WebView2 Runtime** | Required to run the dedicated FortWeb game window (already included on most Windows 10/11 PCs) | [Evergreen Bootstrapper](https://go.microsoft.com/fwlink/p/?LinkId=2124703) |
| **Visual C++ Redistributable (x64)** | Required C++ v14 runtime DLLs | [vc_redist.x64.exe](https://aka.ms/vc14/vc_redist.x64.exe) |
| **Graphics** | DirectX 11 / WebGPU-capable GPU with up-to-date drivers | — |

*Note for Windows 10/11 **N** editions:* Install the free **Media Feature Pack** from *Windows Settings → System → Optional features* if launcher music doesn't play.

---

## Controls & Tips

- **`F11`** or **`Alt + Enter`** — Toggle borderless fullscreen inside the game window.
- **`Alt + F4`** — Close the game window cleanly (flushes your saved graphics settings and cached game assets).
- **Top-bar Download Icon** — Check for launcher updates and read release notes.
- **Top-bar Gear Icon** — Change language, matchmaking region, launcher music volume, or open AppData/install folders.
- **Career Stats:** Log into your FortWeb account once inside the game window to sync your wins, kills, matches, and XP to the launcher.

---

## Troubleshooting

- **Game window won't open or shows an error about WebView2:** Install the [Microsoft Edge WebView2 Runtime](https://go.microsoft.com/fwlink/p/?LinkId=2124703) and restart the launcher.
- **Missing `VCRUNTIME140.dll` or `MSVCP140.dll`:** Install [Visual C++ Redistributable (x64)](https://aka.ms/vc14/vc_redist.x64.exe).
- **Updating to a new version:** Click the top-bar download icon whenever the red **`!`** badge appears and click **Download Update** — the launcher updates itself automatically without needing to revisit GitHub.

---

*FortWeb Launcher is a fan-made project and is not made by, affiliated with, or approved by Epic Games.*
