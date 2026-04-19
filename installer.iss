; -- Twitch Transcode Checker Installer --
#define AppName "Twitch Transcode Checker"
#define AppVersion "2.0"
#define AppPublisher "EmptyProfile"
#define AppURL "https://www.twitch.tv/emptyprofile"
#define AppDllName "obs-transcode-checker.dll"

[Setup]
AppId={{C6E2A3D1-7B8C-4F9D-A2E3-B4C5D6E7F8A9}
AppName={#AppName}
AppVersion={#AppVersion}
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
ArchitecturesInstallIn64BitMode=x64
DisableDirPage=no
DirExistsWarning=no
DisableProgramGroupPage=yes

[Messages]
english.SelectDirLabel3=Please specify your OBS Studio installation folder:
english.SelectDirBrowseLabel=To continue, click Next. If you would like to select a different folder (e.g. for a portable install), click Browse.
french.SelectDirLabel3=Veuillez indiquer votre dossier d'installation OBS Studio :
french.SelectDirBrowseLabel=Pour continuer, cliquez sur Suivant. Si vous souhaitez choisir un dossier différent (ex: installation portable), cliquez sur Parcourir.

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

[Files]
Source: "build\Release\obs-transcode-checker.dll"; DestDir: "{app}\obs-plugins\64bit"; Flags: ignoreversion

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
