# FortWeb Launcher

A desktop launcher for [FortWeb](https://fortwebgame.net/) (Season 1 Fortnite) on Windows, macOS, and Linux.

<p align="center">
  <a href="https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-Setup.exe">
    <img src="https://img.shields.io/badge/Windows-FortWeb--Setup.exe-8CC280?style=for-the-badge&logo=windows&logoColor=white" alt="Windows FortWeb-Setup.exe">
  </a>
  <a href="https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-macOS-arm64.dmg">
    <img src="https://img.shields.io/badge/macOS%20ARM64-FortWeb--macOS--arm64.dmg-8CC280?style=for-the-badge&logo=apple&logoColor=white" alt="macOS Apple Silicon DMG">
  </a>
  <a href="https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-macOS-x64.dmg">
    <img src="https://img.shields.io/badge/macOS%20Intel-FortWeb--macOS--x64.dmg-8CC280?style=for-the-badge&logo=apple&logoColor=white" alt="macOS Intel DMG">
  </a>
  <a href="https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-Linux.AppImage">
    <img src="https://img.shields.io/badge/Linux-FortWeb--Linux.AppImage-8CC280?style=for-the-badge&logo=linux&logoColor=white" alt="Linux AppImage">
  </a>
  <a href="https://github.com/businesskinexdev/FortWebLauncher/releases/latest">
    <img src="https://img.shields.io/github/v/release/businesskinexdev/FortWebLauncher?style=for-the-badge&label=Latest%20Version&color=4FA3F7" alt="Latest Release">
  </a>
  <a href="https://discord.gg/7QQGQ27RwZ">
    <img src="https://img.shields.io/badge/Discord-Join%20Server-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Discord">
  </a>
</p>

[All Releases](https://github.com/businesskinexdev/FortWebLauncher/releases/latest) | [Discord](https://discord.gg/7QQGQ27RwZ)

## What it is

On Windows, the launcher is written in C++ with Direct2D so it opens almost instantly, then runs `fortwebgame.net` in a dedicated WebView2 window. On macOS and Linux, it runs the same launcher UI and game client with Chromium's WebGPU engine bundled in so the game actually runs properly across every OS.

Hitting Launch opens the game with WebGPU enabled, unlocked FPS, and its own local cache so game assets stay on disk instead of re-downloading every time. Once you log in, it pulls your combined Solo, Duo, and Squad stats into the main screen. You can also switch matchmaking regions between Europe and North America, control looping launcher music (fades out when you launch or alt-tab), and try experimental in-game translations across 10 languages. When a new release goes up, a red `!` shows up on the download icon in the top bar so you can read what changed and grab the update directly from the launcher.

## Install

**Windows:** Download [FortWeb-Setup.exe](https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-Setup.exe) and run it. Windows SmartScreen will probably flag it since the exe isn't signed — click "More info", then "Run anyway". Setup installs per-user into `%LOCALAPPDATA%\Programs\FortWebLauncher` with Start Menu and optional Desktop shortcuts, and automatically checks for the [Microsoft Edge WebView2 Runtime](https://go.microsoft.com/fwlink/p/?LinkId=2124703) and [Visual C++ x64 Redistributable](https://aka.ms/vc14/vc_redist.x64.exe). On Windows N editions, install the Media Feature Pack from Windows Optional Features if launcher music doesn't play.

**macOS:** Download the `.dmg` for your Mac (Apple Silicon `arm64` for M1/M2/M3/M4, or `x64` for older Intel Macs), open it, and drag **FortWeb Launcher** into Applications. Since the app isn't signed with a paid Apple developer cert, macOS will say it's damaged or from an unidentified developer on first open. Run this once in Terminal to allow it:

```bash
xattr -cr "/Applications/FortWeb Launcher.app"
```

**Linux:** Download `FortWeb-Linux.AppImage`, make it executable (`chmod +x FortWeb-Linux.AppImage`), and run it. Make sure your Vulkan GPU drivers are installed so WebGPU works cleanly. When an update comes out, the AppImage updates itself in place automatically.

## Controls and fixes

Hit `F11` or `Alt+Enter` inside the game window for fullscreen, and `Alt+F4` (or `Cmd+Q` on Mac) to close it cleanly so your graphics settings and cache finish saving. Log into your FortWeb account once in-game to sync your career stats. Settings live under the gear icon in the top right, friends under the middle icon, and updates under the download icon.

If the Windows game window won't open, install the WebView2 Runtime linked above and restart. If Windows complains about a missing `VCRUNTIME140.dll` or `MSVCP140.dll`, install the VC++ x64 Redistributable.

FortWeb Launcher is a fan project and isn't affiliated with Epic Games.
