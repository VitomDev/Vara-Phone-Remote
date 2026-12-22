; Vara Phone Remote installer (Inno Setup 6).
;
; Per-user install without administrator rights. "Start with Windows" is on
; after a fresh install, so the phone can connect whenever the PC is on;
; upgrades keep whatever the user chose. A silent upgrade starts Vara again,
; in the background, only if it was running before. Uninstalling removes the
; startup entry, the settings and Vara's certificate and key.
;
; Built by build.ps1, which passes /DBuildDir=<folder with Vara.exe>.

#define AppVersion "0.2.0"
#define AppName "Vara Phone Remote"
#define RunKey "Software\Microsoft\Windows\CurrentVersion\Run"
#define StartupApprovedKey "Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run"

#ifndef BuildDir
  #define BuildDir "..\build\app"
#endif

[Setup]
AppId={{590F3185-C793-4823-9022-23703B2C5139}
AppName={#AppName}
AppVerName={#AppName} {#AppVersion}
AppVersion={#AppVersion}
AppPublisher=VitomDev
AppPublisherURL=https://github.com/VitomDev/Vara-Phone-Remote
AppSupportURL=https://github.com/VitomDev/Vara-Phone-Remote/issues
AppCopyright=Copyright (c) 2026 VitomDev
VersionInfoVersion={#AppVersion}
VersionInfoCompany=VitomDev
VersionInfoDescription={#AppName} - your phone as a remote for your PC Setup
DefaultDirName={localappdata}\Programs\{#AppName}
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputBaseFilename=VaraSetup
SetupIconFile=..\assets\vara.ico
UninstallDisplayIcon={app}\Vara.exe
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
LicenseFile=..\LICENSE
; Vara is closed by the code below, through its own window.
CloseApplications=no

[Messages]
; Shown above the license on the wizard's license page.
LicenseLabel3=Vara is free and open source. If you paid for it, you were scammed: the official download is only at github.com/VitomDev. Please read the license below and accept it to continue.

[Files]
Source: "{#BuildDir}\Vara.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD-PARTY-NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\Vara.exe"

[Run]
; The usual "Launch" checkbox on the last page, checked by default.
Filename: "{app}\Vara.exe"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent
; Silent upgrades (Vitool Box) bring back a Vara that was running, quietly.
Filename: "{app}\Vara.exe"; Parameters: "--background"; Flags: nowait; Check: WizardSilent and WasRunning

[UninstallRun]
; The certificate's key lives in the user's key store, not in a folder.
Filename: "{app}\Vara.exe"; Parameters: "--remove-certificate"; Flags: runhidden waituntilterminated; RunOnceId: "RemoveCertificate"

[UninstallDelete]
Type: filesandordirs; Name: "{localappdata}\{#AppName}"

[Code]
var
  IsUpgrade: Boolean;
  VaraWasRunning: Boolean;

// Vara lets go of any held keys, removes the laser and exits when its tray
// window gets WM_CLOSE.
procedure CloseRunningVara;
var
  Window: HWND;
  Attempts: Integer;
begin
  Window := FindWindowByClassName('VaraPhoneRemoteTray');
  if Window = 0 then Exit;
  VaraWasRunning := True;
  PostMessage(Window, 16 { WM_CLOSE }, 0, 0);
  Attempts := 0;
  while (FindWindowByClassName('VaraPhoneRemoteTray') <> 0) and (Attempts < 50) do
  begin
    Sleep(100);
    Attempts := Attempts + 1;
  end;
  // Give the process a moment to exit after its window is gone.
  Sleep(300);
end;

function WasRunning: Boolean;
begin
  Result := VaraWasRunning;
end;

function InitializeSetup: Boolean;
begin
  // SetupSetting gives the AppId as written above, with its doubled brace;
  // ExpandConstant turns it into the real one.
  IsUpgrade := RegKeyExists(HKCU, ExpandConstant('Software\Microsoft\Windows\CurrentVersion\Uninstall\{#SetupSetting("AppId")}_is1'));
  Result := True;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CloseRunningVara;
  Result := '';
end;

function AutostartCommand: String;
begin
  Result := '"' + ExpandConstant('{app}\Vara.exe') + '" --background';
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    if not IsUpgrade then
      // Fresh install: Start with Windows is on by default.
      RegWriteStringValue(HKCU, '{#RunKey}', '{#AppName}', AutostartCommand)
    else if RegValueExists(HKCU, '{#RunKey}', '{#AppName}') then
      // Upgrade: keep the user's choice, only refresh the path.
      RegWriteStringValue(HKCU, '{#RunKey}', '{#AppName}', AutostartCommand);
  end;
end;

function InitializeUninstall: Boolean;
begin
  CloseRunningVara;
  Result := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    RegDeleteValue(HKCU, '{#RunKey}', '{#AppName}');
    RegDeleteValue(HKCU, '{#StartupApprovedKey}', '{#AppName}');
    RegDeleteKeyIncludingSubkeys(HKCU, 'Software\{#AppName}');
  end;
end;
