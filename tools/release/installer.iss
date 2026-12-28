; Windows installer of Free Flight Lab (P4-B6). Compiled by tools/release/installer.py, which
; checks the package first and passes the four values below.
#ifndef PackageDir
  #error Compile with scripts/unreal.ps1 installer
#endif

[Setup]
AppId={{7D0C3B5E-9A41-4F0B-9C2E-5B8E1F6A2D74}
AppName=Free Flight Lab
AppVersion={#AppVersion}
AppPublisher=Free Flight Lab
AppPublisherURL=https://github.com/Aiuj/free-flight-lab
VersionInfoVersion={#NumericVersion}
; Per user, without administrator rights: the game writes its settings and flights in its folder.
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\FreeFlightLab
DefaultGroupName=Free Flight Lab
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
SetupIconFile=..\..\unreal\WindSimUE\Build\Windows\Application.ico
UninstallDisplayIcon={app}\WindSimUE.exe
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
LZMANumBlockThreads=8
WizardStyle=modern
OutputDir={#OutputDir}
OutputBaseFilename=FreeFlightLab-{#AppVersion}-win64-setup

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"; InfoBeforeFile: "files\installer\disclaimer-en.txt"
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"; InfoBeforeFile: "files\installer\disclaimer-fr.txt"

[CustomMessages]
en.PlayVR=Free Flight Lab (VR headset)
fr.PlayVR=Free Flight Lab (casque VR)
en.ReadMe=Read me (French)
fr.ReadMe=Lisez-moi
en.Credits=Credits and licences
fr.Credits=Crédits et licences

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; An update must not mount the packs or list the scenarios of the older version.
Type: filesandordirs; Name: "{app}\WindSimUE\Content\Paks"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\scenarios"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\equipment"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\sites"; Check: IsUpdate

[Files]
; Saved holds the settings, traces and feedback of whoever ran the package: never shipped.
Source: "{#PackageDir}\*"; DestDir: "{app}"; Excludes: "\Saved,\Engine\Saved,\WindSimUE\Saved"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\Free Flight Lab"; Filename: "{app}\WindSimUE.exe"
Name: "{group}\{cm:PlayVR}"; Filename: "{app}\WindSimUE.exe"; Parameters: "-vr"
Name: "{group}\{cm:ReadMe}"; Filename: "{app}\LISEZ-MOI.txt"
Name: "{group}\{cm:Credits}"; Filename: "{app}\ATTRIBUTIONS.txt"
Name: "{group}\{cm:UninstallProgram,Free Flight Lab}"; Filename: "{uninstallexe}"
Name: "{userdesktop}\Free Flight Lab"; Filename: "{app}\WindSimUE.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\WindSimUE.exe"; Description: "{cm:LaunchProgram,Free Flight Lab}"; Flags: nowait postinstall skipifsilent

[Code]
function IsUpdate: Boolean;
begin
  { package.json marks a folder that already holds the game. }
  Result := FileExists(ExpandConstant('{app}\package.json'));
end;
