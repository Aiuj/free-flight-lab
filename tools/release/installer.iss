; Windows installer of Free Flight Lab (P4-B6). Compiled by tools/release/installer.py, which
; checks the package first and passes the four values below and the images of the Link card.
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
UninstallDisplayIcon={app}\FreeFlightLab.exe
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
en.PlayScreen=Free Flight Lab (screen)
fr.PlayScreen=Free Flight Lab (écran)
en.ModeTitle=How do you want to play?
fr.ModeTitle=Comment voulez-vous jouer ?
en.ModeText=The game is the same. This choice sets what its shortcuts start.
fr.ModeText=Le jeu est le même. Ce choix règle ce que lancent ses raccourcis.
en.ModeHelp=Run this installer again to change.
fr.ModeHelp=Relancez cet installateur pour changer.
en.ModeScreen=On the PC screen, with a keyboard or a gamepad
fr.ModeScreen=Sur l'écran du PC, au clavier ou à la manette
en.ModeVR=In a VR headset (SteamVR or Meta Quest), and add the game to the VR library
fr.ModeVR=En casque VR (SteamVR ou Meta Quest), et ajouter le jeu à la bibliothèque VR
en.LinkDone=Free Flight Lab was added to the Meta Horizon Link library. Quit Meta Horizon Link and open it again to see it.
fr.LinkDone=Free Flight Lab a été ajouté à la bibliothèque Meta Horizon Link. Quittez Meta Horizon Link puis rouvrez-le pour l'y voir.
en.SteamDone=Free Flight Lab was added to Steam. Quit Steam (menu Steam > Exit) and open it again to see it in your library.
fr.SteamDone=Free Flight Lab a été ajouté à Steam. Quittez Steam (menu Steam > Quitter) puis rouvrez-le pour le voir dans votre bibliothèque.
en.SteamReady=Free Flight Lab was added to Steam. It is in your library when Steam opens.
fr.SteamReady=Free Flight Lab a été ajouté à Steam. Il est dans votre bibliothèque à l'ouverture de Steam.
en.SteamFailed=Free Flight Lab could not be added to the Steam library. Open Steam, sign in, quit it, then run this installer again.
fr.SteamFailed=Free Flight Lab n'a pas pu être ajouté à la bibliothèque Steam. Ouvrez Steam, connectez-vous, quittez-le, puis relancez cet installateur.
en.SteamRestart=Steam is open. It shows Free Flight Lab only after it has been closed and opened again.%n%nClose Steam and open it again now?
fr.SteamRestart=Steam est ouvert. Il n'affichera Free Flight Lab qu'après avoir été fermé puis rouvert.%n%nFermer et rouvrir Steam maintenant ?
en.LinkFailed=Neither SteamVR nor Meta Horizon Link was found. Install your VR runtime, then run this installer again. The VR shortcut works without it for any OpenXR headset.
fr.LinkFailed=Ni SteamVR ni Meta Horizon Link n'ont été trouvés. Installez votre environnement VR, puis relancez cet installateur. Le raccourci VR fonctionne sans cela pour tout casque OpenXR.
en.SitesRemoved=These sites were made for an older version of the game and were removed. The game downloads them again when you choose them:
fr.SitesRemoved=Ces sites venaient d'une version plus ancienne du jeu et ont été retirés. Le jeu les téléchargera à nouveau quand vous les choisirez :
en.ReadMe=Read me (French)
fr.ReadMe=Lisez-moi
en.Credits=Credits and licences
fr.Credits=Crédits et licences

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; An update must not mount the packs or list the scenarios of the older version.
; The site packs, in Paks\sites, are kept when the new game can open them (site_packs.iss).
Type: files; Name: "{app}\WindSimUE\Content\Paks\*"; Check: IsUpdate
; Name of the program until 2026-12-29 (ADR-0035).
Type: files; Name: "{app}\WindSimUE.exe"
Type: files; Name: "{app}\WindSimUE\Binaries\Win64\WindSimUE.exe"
Type: files; Name: "{app}\scenarios\romaniere-*.json"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\equipment"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\sites\romaniere-barres-rouges"; Check: IsUpdate
; The other mode may have left its shortcut.
Type: files; Name: "{group}\{cm:PlayVR}.lnk"
Type: files; Name: "{group}\{cm:PlayScreen}.lnk"

[Files]
; Saved holds the settings, traces and feedback of whoever ran the package: never shipped.
Source: "{#PackageDir}\*"; DestDir: "{app}"; Excludes: "\Saved,\Engine\Saved,\WindSimUE\Saved"; Flags: recursesubdirs createallsubdirs ignoreversion
; Sites that the game can download, with their address and digest (ADR-0036).
Source: "{#SitesCatalog}"; DestDir: "{app}\sites"; DestName: "catalog.json"; Flags: ignoreversion
Source: "{#CardDir}\*"; DestDir: "{app}\meta-link"; Flags: ignoreversion
Source: "{#SteamGridDir}\*"; DestDir: "{app}\steam-grid"; Flags: ignoreversion

[Icons]
Name: "{group}\Free Flight Lab"; Filename: "{app}\FreeFlightLab.exe"; Parameters: "{code:GameParameters}"
Name: "{group}\{cm:PlayVR}"; Filename: "{app}\FreeFlightLab.exe"; Parameters: "-vr"; Check: not IsVR
Name: "{group}\{cm:PlayScreen}"; Filename: "{app}\FreeFlightLab.exe"; Check: IsVR
Name: "{group}\{cm:ReadMe}"; Filename: "{app}\LISEZ-MOI.txt"
Name: "{group}\{cm:Credits}"; Filename: "{app}\ATTRIBUTIONS.txt"
Name: "{group}\{cm:UninstallProgram,Free Flight Lab}"; Filename: "{uninstallexe}"
Name: "{userdesktop}\Free Flight Lab"; Filename: "{app}\FreeFlightLab.exe"; Parameters: "{code:GameParameters}"; Tasks: desktopicon

[Run]
Filename: "{app}\FreeFlightLab.exe"; Parameters: "{code:GameParameters}"; Description: "{cm:LaunchProgram,Free Flight Lab}"; Flags: nowait postinstall skipifsilent

#include "meta_link.iss"
#include "steam_vr.iss"
#include "site_packs.iss"

[Code]
var
  ModePage: TInputOptionWizardPage;

function IsVR: Boolean;
begin
  Result := ModePage.SelectedValueIndex = 1;
end;

function GameParameters(Param: String): String;
begin
  if IsVR then
    Result := '-vr'
  else
    Result := '';
end;

procedure InitializeWizard;
var
  Mode: String;
begin
  ModePage := CreateInputOptionPage(wpSelectDir, CustomMessage('ModeTitle'),
    CustomMessage('ModeText'), CustomMessage('ModeHelp'), True, False);
  ModePage.Add(CustomMessage('ModeScreen'));
  ModePage.Add(CustomMessage('ModeVR'));
  { /MODE=vr or /MODE=screen for a silent install, else the choice of the last install. }
  Mode := ExpandConstant('{param:MODE|}');
  if Mode = '' then
    Mode := GetPreviousData('Mode', 'screen');
  if CompareText(Mode, 'vr') = 0 then
    ModePage.SelectedValueIndex := 1
  else
    ModePage.SelectedValueIndex := 0;
end;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  if IsVR then
    SetPreviousData(PreviousDataKey, 'Mode', 'vr')
  else
    SetPreviousData(PreviousDataKey, 'Mode', 'screen');
end;

{ The program that Link watches is the game itself, not the small launcher above it. }
function GameProgram: String;
begin
  Result := ExpandConstant('{app}\WindSimUE\Binaries\Win64\FreeFlightLab.exe');
end;

{ Its name until 2026-12-29 (ADR-0035). Link names an entry after the program, so the old one would stay. }
function OldGameProgram: String;
begin
  Result := ExpandConstant('{app}\WindSimUE\Binaries\Win64\WindSimUE.exe');
end;

{ Manifest path for SteamVR registration. }
function SteamVrManifestPath: String;
begin
  Result := ExpandConstant('{app}\free-flight-lab.vrmanifest');
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  LinkOk, SteamVrOk, SteamShortcutOk, SteamOpen, SteamClosed: Boolean;
  VrConfigDir, SteamDir, Removed, Done: String;
begin
  if CurStep = ssInstall then begin
    Removed := RemoveOldSites(ExpandConstant('{app}'), '{#Compat}');
    if Removed <> '' then
      SuppressibleMsgBox(CustomMessage('SitesRemoved') + #13#10 + Removed, mbInformation, MB_OK, IDOK);
  end;
  if CurStep <> ssPostInstall then
    exit;
  UnregisterMetaLink(MetaCoreData, OldGameProgram);
  VrConfigDir := FindSteamVrConfigDir(DefaultOpenVrPathsFile, True);
  SteamDir := FindSteamInstallDir;
  if not IsVR then begin
    UnregisterMetaLink(MetaCoreData, GameProgram);
    UnregisterSteamVr(SteamVrManifestPath, VrConfigDir);
    UpdateSteamLibraryShortcuts(SteamDir, ExpandConstant('{app}\FreeFlightLab.exe'),
      ExpandConstant('{app}'), ExpandConstant('{app}\steam-grid'), False);
  end else begin
    { Steam must be closed before its files are written: it reads them only when it starts. }
    SteamOpen := IsSteamRunning(SteamDir, SteamProcessId);
    SteamClosed := False;
    if SteamOpen and not IsSteamPlaying then
      if SuppressibleMsgBox(CustomMessage('SteamRestart'), mbConfirmation, MB_YESNO, IDNO) = IDYES then
        SteamClosed := CloseSteam(SteamDir, SteamProcessId, 30000);
    LinkOk := RegisterMetaLink(MetaCoreData, GameProgram, ExpandConstant('{app}\meta-link'));
    SteamVrOk := RegisterSteamVr(SteamVrManifestPath, ExpandConstant('{app}\FreeFlightLab.exe'),
      ExpandConstant('{app}'), ExpandConstant('{app}\meta-link\cover_landscape_image_large.png'),
      VrConfigDir);
    SteamShortcutOk := UpdateSteamLibraryShortcuts(SteamDir, ExpandConstant('{app}\FreeFlightLab.exe'),
      ExpandConstant('{app}'), ExpandConstant('{app}\steam-grid'), True);
    if SteamClosed then
      StartSteam(SteamDir);
    Done := '';
    if SteamShortcutOk and SteamOpen and not SteamClosed then
      Done := CustomMessage('SteamDone')
    else if SteamShortcutOk then
      Done := CustomMessage('SteamReady')
    else if (SteamDir <> '') and DirExists(SteamDir) then
      Done := CustomMessage('SteamFailed');
    if LinkOk then begin
      if Done <> '' then
        Done := Done + #13#10#13#10;
      Done := Done + CustomMessage('LinkDone');
    end;
    if (Done = '') and not SteamVrOk then
      Done := CustomMessage('LinkFailed');
    if Done <> '' then
      SuppressibleMsgBox(Done, mbInformation, MB_OK, IDOK);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then begin
    RemoveSitePacks(ExpandConstant('{app}'));
    UnregisterMetaLink(MetaCoreData, GameProgram);
    UnregisterSteamVr(SteamVrManifestPath, FindSteamVrConfigDir(DefaultOpenVrPathsFile, True));
    UpdateSteamLibraryShortcuts(FindSteamInstallDir, ExpandConstant('{app}\FreeFlightLab.exe'),
      ExpandConstant('{app}'), ExpandConstant('{app}\steam-grid'), False);
  end;
end;

function IsUpdate: Boolean;
begin
  { package.json marks a folder that already holds the game. }
  Result := FileExists(ExpandConstant('{app}\package.json'));
end;
