[Code]
// Entry of the game in the SteamVR application library (P4-B15). Included by installer.iss and by
// the harness of tests/test_release_steam_vr.py.
//
// SteamVR lists standalone VR applications from .vrmanifest files registered through its own
// `vrpathreg.exe addmanifest` utility (located via `%LOCALAPPDATA%\openvr\openvrpaths.vrpath` or
// the Steam registry keys). That lets any OpenXR / SteamVR headset launch the simulator with -vr.

function SteamVrJsonText(Value: String): String;
begin
  StringChangeEx(Value, '\', '\\', True);
  StringChangeEx(Value, '"', '\"', True);
  Result := '"' + Value + '"';
end;

function SteamVrSaveJson(Path, Text: String): Boolean;
var
  Lines: TArrayOfString;
begin
  SetArrayLength(Lines, 1);
  Lines[0] := Text;
  Result := SaveStringsToUTF8FileWithoutBOM(Path, Lines, False);
end;

function DefaultOpenVrPathsFile: String;
begin
  Result := ExpandConstant('{localappdata}\openvr\openvrpaths.vrpath');
end;

{ Extract the first runtime directory from openvrpaths.vrpath and locate vrpathreg.exe inside it. }
function ParseSteamVrRuntimeFromPaths(OpenVrPathsFile: String): String;
var
  Raw: AnsiString;
  Text, RuntimeDir, Candidate: String;
  P, Bracket, Q1, Q2, I, Len: Integer;
  Escaped: Boolean;
  Ch: Char;
begin
  Result := '';
  if (OpenVrPathsFile = '') or (not FileExists(OpenVrPathsFile)) then
    exit;
  if not LoadStringFromFile(OpenVrPathsFile, Raw) then
    exit;
  Text := String(Raw);
  P := Pos('"runtime"', Text);
  if P = 0 then
    exit;
  Delete(Text, 1, P + 8);
  Bracket := Pos('[', Text);
  if Bracket = 0 then
    exit;
  Delete(Text, 1, Bracket);
  Q1 := Pos('"', Text);
  if Q1 = 0 then
    exit;
  RuntimeDir := '';
  Escaped := False;
  Len := Length(Text);
  Q2 := 0;
  for I := Q1 + 1 to Len do begin
    Ch := Text[I];
    if Escaped then begin
      if Ch = '/' then
        RuntimeDir := RuntimeDir + '\'
      else
        RuntimeDir := RuntimeDir + Ch;
      Escaped := False;
    end else if Ch = '\' then begin
      Escaped := True;
    end else if Ch = '"' then begin
      Q2 := I;
      break;
    end else begin
      RuntimeDir := RuntimeDir + Ch;
    end;
  end;
  if (Q2 = 0) or (RuntimeDir = '') then
    exit;
  RuntimeDir := RemoveBackslashUnlessRoot(RuntimeDir);
  Candidate := RuntimeDir + '\bin\win64\vrpathreg.exe';
  if FileExists(Candidate) then begin
    Result := Candidate;
    exit;
  end;
  Candidate := RuntimeDir + '\bin\win32\vrpathreg.exe';
  if FileExists(Candidate) then
    Result := Candidate;
end;

function FindSteamVrPathRegFromRegistry: String;
var
  SteamDir, Candidate: String;
begin
  Result := '';
  SteamDir := '';
  if not RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', SteamDir) then
    RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Valve\Steam', 'InstallPath', SteamDir);
  if SteamDir = '' then
    exit;
  StringChangeEx(SteamDir, '/', '\', True);
  SteamDir := RemoveBackslashUnlessRoot(SteamDir);
  Candidate := SteamDir + '\steamapps\common\SteamVR\bin\win64\vrpathreg.exe';
  if FileExists(Candidate) then begin
    Result := Candidate;
    exit;
  end;
  Candidate := SteamDir + '\steamapps\common\SteamVR\bin\win32\vrpathreg.exe';
  if FileExists(Candidate) then
    Result := Candidate;
end;

function FindSteamVrPathReg(OpenVrPathsFile: String; AllowRegistryFallback: Boolean): String;
begin
  Result := ParseSteamVrRuntimeFromPaths(OpenVrPathsFile);
  if (Result = '') and AllowRegistryFallback then
    Result := FindSteamVrPathRegFromRegistry;
end;

function WriteSteamVrManifest(ManifestPath, Exe, WorkDir, ImagePath: String): Boolean;
var
  ImageField, Json: String;
begin
  ImageField := '';
  if (ImagePath <> '') and FileExists(ImagePath) then
    ImageField := ',"image_path":' + SteamVrJsonText(ImagePath);
  Json := '{"source":"builtin","applications":[{'
    + '"app_key":"free-flight-lab.pcvr",'
    + '"launch_type":"binary",'
    + '"binary_path_windows":' + SteamVrJsonText(Exe) + ','
    + '"working_directory":' + SteamVrJsonText(WorkDir) + ','
    + '"arguments":"-vr"'
    + ImageField + ','
    + '"strings":{'
    + '"en_us":{"name":"Free Flight Lab","description":"Paragliding simulator (PC and PCVR)"},'
    + '"fr_fr":{"name":"Free Flight Lab","description":"Simulateur de parapente (PC et PCVR)"}'
    + '}}]}';
  Result := SteamVrSaveJson(ManifestPath, Json);
end;

{ Writes the .vrmanifest and registers it with SteamVR via vrpathreg.exe.
  Returns False when SteamVR is not installed or registration fails. }
function RegisterSteamVr(ManifestPath, Exe, WorkDir, ImagePath, PathRegExe: String): Boolean;
var
  ResultCode: Integer;
begin
  Result := False;
  if (PathRegExe = '') or (not FileExists(PathRegExe)) then
    exit;
  if not WriteSteamVrManifest(ManifestPath, Exe, WorkDir, ImagePath) then
    exit;
  if Exec(PathRegExe, 'addmanifest "' + ManifestPath + '"', '', SW_HIDE,
      ewWaitUntilTerminated, ResultCode) and (ResultCode = 0) then
    Result := True;
end;

{ Unregisters the .vrmanifest from SteamVR (if installed) and deletes the file. }
procedure UnregisterSteamVr(ManifestPath, PathRegExe: String);
var
  ResultCode: Integer;
begin
  if (PathRegExe <> '') and FileExists(PathRegExe) and FileExists(ManifestPath) then
    Exec(PathRegExe, 'removemanifest "' + ManifestPath + '"', '', SW_HIDE,
      ewWaitUntilTerminated, ResultCode);
  if FileExists(ManifestPath) then
    DeleteFile(ManifestPath);
end;
