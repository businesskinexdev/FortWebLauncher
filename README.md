# FortWeb Launcher

A desktop launcher for [FortWeb](https://fortwebgame.net/) (Season 1 Fortnite) on Windows.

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

## What it is

The launcher is written in C++ with Direct2D so it opens fast instead of waiting on a browser. Hitting Launch opens `fortwebgame.net` in its own WebView2 window with WebGPU on, unlocked FPS, and its own local cache so the game files stay on disk instead of re-downloading every time.

Once you log in, it pulls your combined Solo, Duo, and Squad stats into the main screen. You can also swap regions between Europe and North America, adjust looping launcher music (fades out when you launch or alt-tab), and try experimental in-game translations across 10 languages. When a new release goes up on GitHub, a red `!` pops up on the download icon at the top so you can read what changed and update without coming back here.

## Install

Download [FortWeb-Setup.exe](https://github.com/businesskinexdev/FortWebLauncher/releases/latest/download/FortWeb-Setup.exe) and run it. Windows SmartScreen will probably flag it since the exe isn't signed. Click "More info", then "Run anyway".

Setup installs to `%LOCALAPPDATA%\Programs\FortWebLauncher` and makes a Start Menu shortcut (plus a Desktop one if you check the box). Uninstall it from Windows Settings like any other app.

## Requirements

64-bit Windows 10 (1803 or newer) or Windows 11, and a GPU that supports DX11 / WebGPU.

Setup checks for the [Microsoft Edge WebView2 Runtime](https://go.microsoft.com/fwlink/p/?LinkId=2124703) and the [Visual C++ x64 Redistributable](https://aka.ms/vc14/vc_redist.x64.exe) and installs them if they're missing. If your firewall blocks the download or you're offline, grab both from those links manually. On Windows N editions, you'll also need the Media Feature Pack from Windows Optional Features if launcher music doesn't play.

## Controls and fixes

Hit `F11` or `Alt+Enter` inside the game window for borderless fullscreen, and `Alt+F4` to close it cleanly so your graphics settings and cache finish writing to disk. Log into your FortWeb account once in-game to sync your career stats. Settings live under the gear icon in the top right, and updates live under the download icon next to it.

If the game window won't open, install the WebView2 Runtime linked above and restart the launcher. If Windows throws a missing `VCRUNTIME140.dll` or `MSVCP140.dll` error, install the VC++ x64 Redistributable.

FortWeb Launcher is a fan project and isn't affiliated with Epic Games.
