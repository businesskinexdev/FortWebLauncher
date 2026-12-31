#ifndef AppVersion
  #define AppVersion "1.0.9"
#endif

#define AppName "FortWeb Launcher"
#define AppExeName "FortWebLauncher.exe"
#define AppPublisher "KINEX"
#define AppURL "https://fortwebgame.net/"
#define RepoURL "https://github.com/businesskinexdev/FortWebLauncher"

[Setup]
AppId={{8F6E2B14-5A39-4E9C-9D31-7E4B2F91C6A2}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} v{#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#RepoURL}
AppUpdatesURL={#RepoURL}/releases/latest
DefaultDirName={autopf}\FortWebLauncher
DefaultGroupName={#AppName}
DisableWelcomePage=no
DisableProgramGroupPage=yes
DisableDirPage=auto
; per-user install in %LOCALAPPDATA%\Programs\FortWebLauncher -> no UAC prompt, auto-updater always has write access
PrivilegesRequired=lowest
MinVersion=10.0.17134
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=FortWeb-Setup
Compression=lzma2/max
SolidCompression=yes
CloseApplications=force
RestartApplications=no
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppName}

; Modern dark styling (Inno Setup 6.6+ / 7); falls back to modern on older 6.x
#if VER >= 0x06060000
WizardStyle=modern dark
#else
WizardStyle=modern
#endif
WizardSizePercent=110
WizardImageStretch=yes
WizardKeepAspectRatio=yes
WizardImageBackColor=$1E1E1E
WizardSmallImageBackColor=$1E1E1E

#if FileExists("..\assets\app.ico")
SetupIconFile=..\assets\app.ico
#endif
#if FileExists("wizard-side.bmp")
WizardImageFile=wizard-side.bmp
#endif
#if FileExists("wizard-small.bmp")
WizardSmallImageFile=wizard-small.bmp
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
WelcomeLabel1=Welcome to FortWeb Launcher
WelcomeLabel2=This will install FortWeb Launcher v{#AppVersion} on your PC — a fast desktop launcher and dedicated WebGPU client for fortwebgame.net.%n%nSetup automatically checks for required Windows runtimes (WebView2 & Visual C++ x64) so everything works out of the box.
FinishedHeadingLabel=FortWeb Launcher is ready
FinishedLabel=FortWeb Launcher v{#AppVersion} has been installed. Click Finish to drop in!

[Tasks]
Name: "desktopicon"; Description: "Create a &Desktop shortcut"; GroupDescription: "Shortcuts:"

[Files]
Source: "..\dist\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Comment: "Play FortWeb (Season 1 Fortnite)"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon; Comment: "Play FortWeb (Season 1 Fortnite)"

[Run]
; Interactive install: checked "Launch FortWeb Launcher" checkbox on Finish page
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent
; Silent auto-update: relaunch automatically when invoked by the launcher with /RELAUNCH=1
Filename: "{app}\{#AppExeName}"; Flags: nowait skipifnotsilent; Check: ShouldRelaunchAfterUpdate

[Code]
var
  DownloadPage: TDownloadWizardPage;
  NeedWebView2: Boolean;
  NeedVCRedist: Boolean;

function ShouldRelaunchAfterUpdate: Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

function IsWebView2Installed: Boolean;
var
  Version: String;
begin
  Result := False;
  if RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Version) then
    if (Version <> '') and (Version <> '0.0.0.0') then
      Result := True;
  if not Result then
    if RegQueryStringValue(HKCU, 'Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Version) then
      if (Version <> '') and (Version <> '0.0.0.0') then
        Result := True;
end;

function IsVCRedistX64Installed: Boolean;
var
  Installed, Major, Minor: Cardinal;
begin
  Result := False;
  if RegQueryDWordValue(HKLM, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed) then
  begin
    if Installed = 1 then
    begin
      if RegQueryDWordValue(HKLM, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Major', Major) and
         RegQueryDWordValue(HKLM, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Minor', Minor) then
      begin
        if (Major > 14) or ((Major = 14) and (Minor >= 30)) then
          Result := True;
      end
      else
        Result := True;
    end;
  end;
  if not Result then
  begin
    if RegQueryDWordValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed) then
      if Installed = 1 then
        Result := True;
  end;
end;

procedure InitializeWizard;
begin
  DownloadPage := CreateDownloadPage(
    'Installing Prerequisites',
    'Downloading required Microsoft runtimes so FortWeb runs smoothly...',
    nil);
  DownloadPage.ShowBaseNameInsteadOfUrl := True;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  ErrorMsg: String;
  ResultCode: Integer;
begin
  Result := True;

  if (CurPageID = wpReady) and (not WizardSilent) then
  begin
    NeedWebView2 := not IsWebView2Installed;
    NeedVCRedist := not IsVCRedistX64Installed;

    if NeedWebView2 or NeedVCRedist then
    begin
      DownloadPage.Clear;
      if NeedWebView2 then
        DownloadPage.Add('https://go.microsoft.com/fwlink/p/?LinkId=2124703', 'MicrosoftEdgeWebview2Setup.exe', '');
      if NeedVCRedist then
        DownloadPage.Add('https://aka.ms/vc14/vc_redist.x64.exe', 'vc_redist.x64.exe', '');

      DownloadPage.Show;
      try
        try
          DownloadPage.Download;

          if NeedVCRedist and FileExists(ExpandConstant('{tmp}\vc_redist.x64.exe')) then
          begin
            DownloadPage.SetText('Installing Visual C++ Redistributable (x64)...', 'Accept the Windows prompt if asked.');
            ShellExec('runas', ExpandConstant('{tmp}\vc_redist.x64.exe'), '/install /passive /norestart', '', SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode);
          end;

          if NeedWebView2 and FileExists(ExpandConstant('{tmp}\MicrosoftEdgeWebview2Setup.exe')) then
          begin
            DownloadPage.SetText('Installing Microsoft Edge WebView2 Runtime...', 'This only takes a moment.');
            Exec(ExpandConstant('{tmp}\MicrosoftEdgeWebview2Setup.exe'), '/silent /install', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
          end;

          Result := True;
        except
          if DownloadPage.AbortedByUser then
            Result := False
          else
          begin
            ErrorMsg := 'Could not download a required prerequisite:' + #13#10 + GetExceptionMessage + #13#10#13#10 +
                        'Continue installing FortWeb Launcher anyway? (You can install WebView2 and VC++ Redistributable manually later.)';
            Result := (SuppressibleMsgBox(ErrorMsg, mbConfirmation, MB_YESNO, IDYES) = IDYES);
          end;
        end;
      finally
        DownloadPage.Hide;
      end;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: String;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    DataDir := ExpandConstant('{localappdata}\FortWebLauncher');
    if DirExists(DataDir) then
    begin
      if SuppressibleMsgBox('Remove saved FortWeb settings and cached game files in AppData?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES then
        DelTree(DataDir, True, True, True);
    end;
  end;
end;
