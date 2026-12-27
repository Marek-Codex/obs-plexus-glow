#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif
#ifndef StageRoot
  #define StageRoot "..\dist\stage"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

#define AppName "OBS Plexus Glow"
#define AppPublisher "Plexus Forge"
#define AppURL "https://github.com/Marek-Codex/obs-plexus-glow"
#define AppId "{7E4B91C2-5A83-4D6E-9B14-3F8C2A7D6019}"

[Setup]
AppId={{7E4B91C2-5A83-4D6E-9B14-3F8C2A7D6019}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
LicenseFile=..\LICENSE
DefaultDirName={autopf}\OBS Plexus Glow
UsePreviousAppDir=no
DisableDirPage=yes
DisableProgramGroupPage=yes
UninstallFilesDir={autopf}\OBS Plexus Glow
UninstallDisplayName={#AppName} {#AppVersion}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename=obs-plexus-glow-{#AppVersion}-windows-x64-installer

[Files]
Source: "{#StageRoot}\obs-plexus-glow\obs-plexus-glow.dll"; DestDir: "{commonappdata}\obs-studio\plugins\obs-plexus-glow"; Flags: ignoreversion
Source: "{#StageRoot}\obs-plexus-glow\data\locale\en-US.ini"; DestDir: "{commonappdata}\obs-studio\plugins\obs-plexus-glow\data\locale"; Flags: ignoreversion
Source: "{#StageRoot}\obs-plexus-glow\data\shaders\*.effect"; DestDir: "{commonappdata}\obs-studio\plugins\obs-plexus-glow\data\shaders"; Flags: ignoreversion
Source: "{#StageRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{commonappdata}\obs-studio\plugins\obs-plexus-glow"
Type: filesandordirs; Name: "{app}"

[Code]
function IsObsRunning(): Boolean;
var
  ResultCode: Integer;
begin
  Result := Exec(
    ExpandConstant('{cmd}'),
    '/C tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul',
    '',
    SW_HIDE,
    ewWaitUntilTerminated,
    ResultCode
  ) and (ResultCode = 0);
end;

function WaitForObsClosed(ActionText: String; IsSilent: Boolean): Boolean;
begin
  while IsObsRunning() do
  begin
    if IsSilent then
    begin
      Result := False;
      Exit;
    end;
    if MsgBox(
      'OBS Studio is currently running.' + #13#10 + #13#10 +
      'Please close OBS Studio and click Retry to continue ' + ActionText + ', or Cancel to exit.',
      mbError,
      MB_RETRYCANCEL
    ) = IDCANCEL then
    begin
      Result := False;
      Exit;
    end;
  end;
  Result := True;
end;

procedure CleanupLegacyPlugin(PluginDir, DllName: String);
var
  LegacyBin: String;
  BinDir: String;
begin
  if not FileExists(PluginDir + '\' + DllName) then
    Exit;
  LegacyBin := PluginDir + '\bin\64bit';
  if FileExists(LegacyBin + '\' + DllName) then
    DeleteFile(LegacyBin + '\' + DllName);
  if DirExists(LegacyBin) then
    RemoveDir(LegacyBin);
  BinDir := PluginDir + '\bin';
  if DirExists(BinDir) then
    RemoveDir(BinDir);
end;

function InitializeSetup(): Boolean;
begin
  Result := WaitForObsClosed('installing', WizardSilent());
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    CleanupLegacyPlugin(ExpandConstant('{commonappdata}\obs-studio\plugins\obs-plexus-glow'), 'obs-plexus-glow.dll');
end;

function InitializeUninstall(): Boolean;
begin
  Result := WaitForObsClosed('uninstalling', UninstallSilent());
end;
