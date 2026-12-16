#ifndef MyAppVersion
  #define MyAppVersion "dev"
#endif

#define MyAppName "EZIRL"
#define MyAppPublisher "EZIRL"
#define MyAppURL "https://github.com/blushell/EZIRL"

[Setup]
AppId={{B5E8A3D1-C7F2-4A96-9E5D-1F3B8A6C0D4E}
AppName={#MyAppName} (OBS Plugin)
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
; OBS 33+ loads third-party plugins from ProgramData; obs-plugins\64bit is legacy
; and stops loading in OBS 34. Don't reuse the old Program Files dir on upgrade.
DefaultDirName={commonappdata}\obs-studio\plugins\ezirl
UsePreviousAppDir=no
DisableDirPage=yes
DirExistsWarning=no
DisableProgramGroupPage=yes
OutputDir=release
OutputBaseFilename=ezirl-{#MyAppVersion}-windows-installer
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
PrivilegesRequired=admin
UninstallDisplayName={#MyAppName} (OBS Plugin)
SourceDir=..

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"

[Files]
Source: "build\ezirl.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\data\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; Remove copies left by pre-OBS-33 versions of this installer so only the
; ProgramData copy remains
Type: files; Name: "{code:GetOBSDir}\obs-plugins\64bit\ezirl.dll"
Type: filesandordirs; Name: "{code:GetOBSDir}\data\obs-plugins\ezirl"

[UninstallDelete]
Type: filesandordirs; Name: "{app}"

[Messages]
english.WelcomeLabel2=This will install the {#MyAppName} plugin for OBS Studio.%n%nPlease close OBS Studio before continuing.
german.WelcomeLabel2=Dies installiert das {#MyAppName} Plugin f%C3%BCr OBS Studio.%n%nBitte schlie%C3%9Fe OBS Studio vor der Installation.

[Code]
function GetOBSDir(Param: String): String;
var
  Path: String;
begin
  if RegQueryStringValue(HKLM, 'SOFTWARE\OBS Studio', '', Path) then
    Result := Path
  else
    Result := ExpandConstant('{autopf}\obs-studio');
end;

function IsOBSRunning(): Boolean;
var
  ResultCode: Integer;
begin
  Exec('tasklist', '/FI "IMAGENAME eq obs64.exe" /NH', '', SW_HIDE,
       ewWaitUntilTerminated, ResultCode);
  Result := (ResultCode = 0);
end;

function InitializeSetup(): Boolean;
begin
  Result := True;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    if FindWindowByClassName('OBSMainWindow') <> 0 then
    begin
      MsgBox('OBS Studio is currently running. Please close it before continuing.', mbError, MB_OK);
      Abort;
    end;
  end;
end;
