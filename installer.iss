; -- Twitch Transcode Checker Installer --
#define AppName "Twitch Transcode Checker"
#define AppVersion "2.0.0"
#define AppPublisher "EmptyProfile"
#define AppURL "https://github.com/Mouchoir/Twitch-Transcode-Checker"
#define AppDllName "obs-transcode-checker.dll"
#define PluginId "obs-transcode-checker"

; The CMake preset builds into build_x64/, a plain `cmake -B build` into build/.
; Accept either so the installer never depends on one particular invocation.
#ifndef BuildDir
  #if FileExists(AddBackslash(SourcePath) + "build_x64\Release\" + AppDllName)
    #define BuildDir "build_x64"
  #else
    #define BuildDir "build"
  #endif
#endif

[Setup]
AppId={{C6E2A3D1-7B8C-4F9D-A2E3-B4C5D6E7F8A9}
AppName={#AppName}
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
AppUpdatesURL={#AppURL}
DefaultDirName={code:GetOBSPath}
DefaultGroupName={#AppName}
AllowNoIcons=yes
OutputDir=installer_output
OutputBaseFilename=TwitchTranscodeChecker_Setup
Compression=lzma
SolidCompression=yes
WizardStyle=modern
ArchitecturesInstallIn64BitMode=x64compatible
DisableDirPage=no
DirExistsWarning=no
DisableProgramGroupPage=yes
UninstallDisplayName={#AppName}
; Never let Setup close OBS by itself: that would cut a live stream. If the DLL
; is in use the install fails instead, and the user closes OBS when ready.
CloseApplications=no
; A portable OBS in a user-writable folder needs no admin rights: /CURRENTUSER.
PrivilegesRequiredOverridesAllowed=commandline

[Messages]
english.SelectDirLabel3=Please specify your OBS Studio installation folder:
english.SelectDirBrowseLabel=To continue, click Next. If you would like to select a different folder (e.g. for a portable install), click Browse.
french.SelectDirLabel3=Veuillez indiquer votre dossier d'installation OBS Studio :
french.SelectDirBrowseLabel=Pour continuer, cliquez sur Suivant. Si vous souhaitez choisir un dossier different (ex: installation portable), cliquez sur Parcourir.

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

; Wipe whatever an older version left behind before copying the new files, so a
; renamed or dropped file never lingers next to the new plugin.
[InstallDelete]
Type: files; Name: "{app}\obs-plugins\64bit\{#PluginId}.dll"
Type: files; Name: "{app}\obs-plugins\64bit\{#PluginId}.pdb"
Type: filesandordirs; Name: "{app}\data\obs-plugins\{#PluginId}"

[Files]
Source: "{#BuildDir}\Release\{#AppDllName}"; DestDir: "{app}\obs-plugins\64bit"; Flags: ignoreversion
; The locale directory must ship too, otherwise every label in the settings
; dialog falls back to its raw lookup key.
Source: "data\locale\*"; DestDir: "{app}\data\obs-plugins\{#PluginId}\locale"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{app}\data\obs-plugins\{#PluginId}"

[Code]
function GetOBSPath(Param: String): String;
var
  OBSPath: String;
begin
  // Try 64-bit registry
  if RegQueryStringValue(HKEY_LOCAL_MACHINE, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\OBS Studio', 'InstallLocation', OBSPath) then
  begin
    Result := OBSPath;
  end
  else if RegQueryStringValue(HKEY_LOCAL_MACHINE, 'SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\OBS Studio', 'InstallLocation', OBSPath) then
  begin
    Result := OBSPath;
  end
  else
  begin
    // Fallback to standard installation folder
    if DirExists(ExpandConstant('{commonpf64}\obs-studio')) then
      Result := ExpandConstant('{commonpf64}\obs-studio')
    else
      Result := ExpandConstant('{commonpf}\obs-studio');
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  // A silent install has nobody to answer a confirmation prompt: asking would
  // hang an unattended or scripted deployment, so trust the given directory.
  if WizardSilent then
    Exit;
  if CurPageID = wpSelectDir then
  begin
    if not FileExists(ExpandConstant('{app}\bin\64bit\obs64.exe')) then
    begin
      if MsgBox('The folder you selected does not seem to contain OBS Studio (bin/64bit/obs64.exe not found).' #13#10 #13#10 'Are you sure you want to install the plugin here?', mbConfirmation, MB_YESNO) = IDNO then
      begin
        Result := False;
      end;
    end;
  end;
end;
