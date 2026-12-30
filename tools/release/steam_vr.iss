[Code]
// Entry of the game in SteamVR (appconfig.json + .vrmanifest) and in the Steam desktop library
// (userdata/<id>/config/shortcuts.vdf with OpenVR=1 and LaunchOptions="-vr") (P4-B15).
// Included by installer.iss and by the harness of tests/test_release_steam_vr.py.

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

{ Extract all JSON string values inside the array following KeyName (e.g. "config" or "manifest_paths"). }
function ParseJsonStringArray(const JsonText, KeyName: String; var Items: TArrayOfString): Boolean;
var
  Text, Val: String;
  P, Bracket, I, Len, Count: Integer;
  InString, Escaped: Boolean;
  Ch: Char;
begin
  Result := False;
  SetArrayLength(Items, 0);
  Text := JsonText;
  P := Pos('"' + KeyName + '"', Text);
  if P = 0 then
    exit;
  Delete(Text, 1, P + Length(KeyName) + 1);
  Bracket := Pos('[', Text);
  if Bracket = 0 then
    exit;
  Delete(Text, 1, Bracket);

  Result := True;
  InString := False;
  Escaped := False;
  Val := '';
  Count := 0;
  Len := Length(Text);
  for I := 1 to Len do begin
    Ch := Text[I];
    if InString then begin
      if Escaped then begin
        if Ch = '/' then
          Val := Val + '\'
        else
          Val := Val + Ch;
        Escaped := False;
      end else if Ch = '\' then begin
        Escaped := True;
      end else if Ch = '"' then begin
        InString := False;
        SetArrayLength(Items, Count + 1);
        Items[Count] := Val;
        Count := Count + 1;
        Val := '';
      end else begin
        Val := Val + Ch;
      end;
    end else begin
      if Ch = '"' then begin
        InString := True;
        Val := '';
      end else if Ch = ']' then begin
        break;
      end;
    end;
  end;
end;

function FindSteamInstallDir: String;
var
  SteamDir: String;
begin
  Result := '';
  SteamDir := '';
  if not RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', SteamDir) then
    RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Valve\Steam', 'InstallPath', SteamDir);
  if SteamDir = '' then
    exit;
  StringChangeEx(SteamDir, '/', '\', True);
  Result := RemoveBackslashUnlessRoot(SteamDir);
end;

{ --- Steam that is open: it reads shortcuts.vdf only when it starts --- }

function SteamOpenProcess(Access: LongWord; Inherit: BOOL; Pid: LongWord): LongWord;
  external 'OpenProcess@kernel32.dll stdcall';
function SteamWaitForProcess(Handle, Milliseconds: LongWord): LongWord;
  external 'WaitForSingleObject@kernel32.dll stdcall';
function SteamCloseHandle(Handle: LongWord): BOOL;
  external 'CloseHandle@kernel32.dll stdcall';
function SteamProcessImage(Handle, Flags: LongWord; Name: String; var Size: LongWord): BOOL;
  external 'QueryFullProcessImageNameW@kernel32.dll stdcall';

{ Handle of the process Pid when it is SteamDir\steam.exe and still runs, else 0.
  Steam leaves its last number in the registry, and Windows may give it to another program. }
function OpenRunningSteam(SteamDir: String; Pid: LongWord): LongWord;
var
  Name: String;
  Size: LongWord;
begin
  Result := 0;
  if (SteamDir = '') or (Pid = 0) then
    exit;
  { SYNCHRONIZE and PROCESS_QUERY_LIMITED_INFORMATION }
  Result := SteamOpenProcess($00101000, False, Pid);
  if Result = 0 then
    exit;
  Size := 1024;
  Name := StringOfChar(' ', Size);
  if SteamProcessImage(Result, 0, Name, Size) then
    Name := Copy(Name, 1, Size)
  else
    Name := '';
  { 258 is WAIT_TIMEOUT: the process has not ended. }
  if (CompareText(Name, RemoveBackslashUnlessRoot(SteamDir) + '\steam.exe') <> 0)
     or (SteamWaitForProcess(Result, 0) <> 258) then begin
    SteamCloseHandle(Result);
    Result := 0;
  end;
end;

function IsSteamRunning(SteamDir: String; Pid: LongWord): Boolean;
var
  Handle: LongWord;
begin
  Handle := OpenRunningSteam(SteamDir, Pid);
  Result := Handle <> 0;
  if Result then
    SteamCloseHandle(Handle);
end;

function SteamProcessId: LongWord;
begin
  if not RegQueryDWordValue(HKCU, 'Software\Valve\Steam\ActiveProcess', 'pid', Result) then
    Result := 0;
end;

{ A game or SteamVR started from Steam: closing Steam would disturb it. }
function IsSteamPlaying: Boolean;
var
  AppId: Cardinal;
begin
  Result := RegQueryDWordValue(HKCU, 'Software\Valve\Steam', 'RunningAppID', AppId) and (AppId <> 0);
end;

{ Asks Steam to quit, as its own menu does, and waits. It is never killed. True once it has ended. }
function CloseSteam(SteamDir: String; Pid, TimeoutMs: LongWord): Boolean;
var
  Handle: LongWord;
  Code: Integer;
begin
  Handle := OpenRunningSteam(SteamDir, Pid);
  Result := Handle = 0;
  if Result then
    exit;
  if ExecAsOriginalUser(RemoveBackslashUnlessRoot(SteamDir) + '\steam.exe', '-shutdown', SteamDir,
     SW_SHOWNORMAL, ewNoWait, Code) then
    Result := SteamWaitForProcess(Handle, TimeoutMs) = 0;
  SteamCloseHandle(Handle);
end;

procedure StartSteam(SteamDir: String);
var
  Code: Integer;
begin
  ExecAsOriginalUser(RemoveBackslashUnlessRoot(SteamDir) + '\steam.exe', '', SteamDir,
    SW_SHOWNORMAL, ewNoWait, Code);
end;

{ Locate SteamVR's config directory (which holds appconfig.json). }
function FindSteamVrConfigDir(OpenVrPathsFile: String; AllowRegistryFallback: Boolean): String;
var
  Raw: AnsiString;
  Items: TArrayOfString;
  SteamDir, Candidate: String;
begin
  Result := '';
  if (OpenVrPathsFile <> '') and FileExists(OpenVrPathsFile) then begin
    if LoadStringFromFile(OpenVrPathsFile, Raw) then begin
      if ParseJsonStringArray(String(Raw), 'config', Items) and (GetArrayLength(Items) > 0) then begin
        Candidate := RemoveBackslashUnlessRoot(Items[0]);
        if DirExists(Candidate) then begin
          Result := Candidate;
          exit;
        end;
      end;
    end;
  end;
  if AllowRegistryFallback then begin
    SteamDir := FindSteamInstallDir;
    if (SteamDir <> '') and DirExists(SteamDir + '\steamapps\common\SteamVR')
       and DirExists(SteamDir + '\config') then
      Result := SteamDir + '\config';
  end;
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

function UpdateSteamVrAppConfig(ConfigDir, ManifestPath: String; AddEntry: Boolean): Boolean;
var
  AppConfigPath, Json, OutPaths: String;
  Raw: AnsiString;
  Existing, Kept: TArrayOfString;
  I, KeptCount: Integer;
begin
  Result := False;
  if (ConfigDir = '') or (not DirExists(ConfigDir)) then
    exit;
  AppConfigPath := RemoveBackslashUnlessRoot(ConfigDir) + '\appconfig.json';
  SetArrayLength(Existing, 0);
  if FileExists(AppConfigPath) then begin
    if LoadStringFromFile(AppConfigPath, Raw) then
      ParseJsonStringArray(String(Raw), 'manifest_paths', Existing);
  end else if not AddEntry then begin
    Result := True;
    exit;
  end;

  KeptCount := 0;
  SetArrayLength(Kept, 0);
  for I := 0 to GetArrayLength(Existing) - 1 do begin
    if CompareText(Existing[I], ManifestPath) <> 0 then begin
      SetArrayLength(Kept, KeptCount + 1);
      Kept[KeptCount] := Existing[I];
      KeptCount := KeptCount + 1;
    end;
  end;
  if AddEntry then begin
    SetArrayLength(Kept, KeptCount + 1);
    Kept[KeptCount] := ManifestPath;
    KeptCount := KeptCount + 1;
  end;

  OutPaths := '';
  for I := 0 to KeptCount - 1 do begin
    if I > 0 then
      OutPaths := OutPaths + ', ';
    OutPaths := OutPaths + SteamVrJsonText(Kept[I]);
  end;
  Json := '{"manifest_paths":[' + OutPaths + ']}';
  Result := SteamVrSaveJson(AppConfigPath, Json);
end;

{ Writes the .vrmanifest and registers it in SteamVR's appconfig.json.
  Returns False when SteamVR is not installed or registration fails. }
function RegisterSteamVr(ManifestPath, Exe, WorkDir, ImagePath, ConfigDir: String): Boolean;
begin
  Result := False;
  if (ConfigDir = '') or (not DirExists(ConfigDir)) then
    exit;
  if not WriteSteamVrManifest(ManifestPath, Exe, WorkDir, ImagePath) then
    exit;
  Result := UpdateSteamVrAppConfig(ConfigDir, ManifestPath, True);
end;

{ Unregisters the .vrmanifest from SteamVR's appconfig.json and deletes the file. }
procedure UnregisterSteamVr(ManifestPath, ConfigDir: String);
begin
  if (ConfigDir <> '') and DirExists(ConfigDir) then
    UpdateSteamVrAppConfig(ConfigDir, ManifestPath, False);
  if FileExists(ManifestPath) then
    DeleteFile(ManifestPath);
end;

{ --- Steam desktop library Non-Steam Game shortcut (userdata/<id>/config/shortcuts.vdf) --- }

function VdfReadCString(const Data: AnsiString; var PosIdx: Integer): AnsiString;
var
  StartIdx, Len: Integer;
begin
  StartIdx := PosIdx;
  Len := Length(Data);
  while (PosIdx <= Len) and (Data[PosIdx] <> #0) do
    PosIdx := PosIdx + 1;
  Result := Copy(Data, StartIdx, PosIdx - StartIdx);
  if PosIdx <= Len then
    PosIdx := PosIdx + 1;
end;

{ Skip a binary VDF map body (after its opening #0+name+#0) up to and including its closing #8. }
function VdfSkipMap(const Data: AnsiString; var PosIdx: Integer; var FoundAppName: AnsiString): Boolean;
var
  Len: Integer;
  T: AnsiChar;
  Key, Val, Dummy: AnsiString;
begin
  Result := False;
  Len := Length(Data);
  while PosIdx <= Len do begin
    T := Data[PosIdx];
    PosIdx := PosIdx + 1;
    if T = #8 then begin
      Result := True;
      exit;
    end else if T = #0 then begin
      VdfReadCString(Data, PosIdx);
      Dummy := '';
      if not VdfSkipMap(Data, PosIdx, Dummy) then
        exit;
    end else if T = #1 then begin
      Key := VdfReadCString(Data, PosIdx);
      Val := VdfReadCString(Data, PosIdx);
      if CompareText(String(Key), 'AppName') = 0 then
        FoundAppName := Val;
    end else if T = #2 then begin
      VdfReadCString(Data, PosIdx);
      if PosIdx + 3 > Len then
        exit;
      PosIdx := PosIdx + 4;
    end else begin
      exit;
    end;
  end;
end;

function VdfIntField(const Name: AnsiString; B0, B1, B2, B3: Byte): AnsiString;
begin
  Result := Chr(2) + Name + Chr(0) + Chr(B0) + Chr(B1) + Chr(B2) + Chr(B3);
end;

function VdfStrField(const Name, Value: AnsiString): AnsiString;
begin
  Result := Chr(1) + Name + Chr(0) + Value + Chr(0);
end;

function BuildSteamShortcutBody(const AppName, Exe, WorkDir, Args: AnsiString): AnsiString;
begin
  Result :=
    VdfIntField('appid', $1C, $2B, $4A, $9F) +
    VdfStrField('AppName', AppName) +
    VdfStrField('Exe', '"' + Exe + '"') +
    VdfStrField('StartDir', '"' + WorkDir + '"') +
    VdfStrField('icon', '') +
    VdfStrField('ShortcutPath', '') +
    VdfStrField('LaunchOptions', Args) +
    VdfIntField('IsHidden', 0, 0, 0, 0) +
    VdfIntField('AllowDesktopConfig', 1, 0, 0, 0) +
    VdfIntField('AllowOverlay', 1, 0, 0, 0) +
    VdfIntField('OpenVR', 1, 0, 0, 0) +
    VdfIntField('Devkit', 0, 0, 0, 0) +
    VdfStrField('DevkitGameID', '') +
    VdfIntField('DevkitOverrideAppID', 0, 0, 0, 0) +
    VdfIntField('LastPlayTime', 0, 0, 0, 0) +
    VdfStrField('FlatpakAppID', '') +
    Chr(0) + 'tags' + Chr(0) + Chr(8) +
    Chr(8);
end;

function UpdateSingleSteamShortcutsFile(ShortcutsPath, Exe, WorkDir: String; AddEntry: Boolean): Boolean;
var
  Raw, OutData, EntryBody, FoundName: AnsiString;
  KeptBodies: array of AnsiString;
  PosIdx, BodyStart, Len, KeptCount, I: Integer;
  T: AnsiChar;
  RootKey: AnsiString;
begin
  Result := False;
  KeptCount := 0;
  SetArrayLength(KeptBodies, 0);

  if FileExists(ShortcutsPath) then begin
    if not LoadStringFromFile(ShortcutsPath, Raw) then
      exit;
    Len := Length(Raw);
    if Len > 0 then begin
      PosIdx := 1;
      if Raw[PosIdx] <> #0 then
        exit;
      PosIdx := PosIdx + 1;
      RootKey := VdfReadCString(Raw, PosIdx);
      if CompareText(String(RootKey), 'shortcuts') <> 0 then
        exit;
      while PosIdx <= Len do begin
        T := Raw[PosIdx];
        PosIdx := PosIdx + 1;
        if T = #8 then
          break;
        if T <> #0 then
          exit;
        VdfReadCString(Raw, PosIdx);
        BodyStart := PosIdx;
        FoundName := '';
        if not VdfSkipMap(Raw, PosIdx, FoundName) then
          exit;
        EntryBody := Copy(Raw, BodyStart, PosIdx - BodyStart);
        if CompareText(String(FoundName), 'Free Flight Lab') <> 0 then begin
          SetArrayLength(KeptBodies, KeptCount + 1);
          KeptBodies[KeptCount] := EntryBody;
          KeptCount := KeptCount + 1;
        end;
      end;
    end;
  end else if not AddEntry then begin
    Result := True;
    exit;
  end;

  if AddEntry then begin
    SetArrayLength(KeptBodies, KeptCount + 1);
    KeptBodies[KeptCount] := BuildSteamShortcutBody('Free Flight Lab', AnsiString(Exe), AnsiString(WorkDir), '-vr');
    KeptCount := KeptCount + 1;
  end;

  OutData := #0 + 'shortcuts' + #0;
  for I := 0 to KeptCount - 1 do
    OutData := OutData + #0 + AnsiString(IntToStr(I)) + #0 + KeptBodies[I];
  OutData := OutData + #8 + #8;

  if not ForceDirectories(ExtractFileDir(ShortcutsPath)) then
    exit;
  Result := SaveStringToFile(ShortcutsPath, OutData, False);
end;

procedure UpdateSteamGridImages(ConfigDir, GridSrcDir: String; AddEntry: Boolean);
var
  GridDstDir: String;
  Found: TFindRec;
begin
  GridDstDir := ConfigDir + '\grid';
  if AddEntry then begin
    if (GridSrcDir = '') or (not DirExists(GridSrcDir)) then
      exit;
    if not ForceDirectories(GridDstDir) then
      exit;
    if FindFirst(GridSrcDir + '\2672438044*', Found) then begin
      try
        repeat
          if Found.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0 then
            CopyFile(GridSrcDir + '\' + Found.Name, GridDstDir + '\' + Found.Name, False);
        until not FindNext(Found);
      finally
        FindClose(Found);
      end;
    end;
  end else begin
    DeleteFile(GridDstDir + '\2672438044p.jpg');
    DeleteFile(GridDstDir + '\2672438044.jpg');
    DeleteFile(GridDstDir + '\2672438044_hero.jpg');
    DeleteFile(GridDstDir + '\2672438044_logo.png');
  end;
end;

{ Adds or removes Free Flight Lab in every Steam user's shortcuts.vdf and grid/ artwork. }
function UpdateSteamLibraryShortcuts(SteamDir, Exe, WorkDir, GridSrcDir: String; AddEntry: Boolean): Boolean;
var
  UserDataDir, ConfigDir: String;
  Found: TFindRec;
  AnyUpdated: Boolean;
begin
  Result := False;
  if (SteamDir = '') or (not DirExists(SteamDir)) then
    exit;
  UserDataDir := RemoveBackslashUnlessRoot(SteamDir) + '\userdata';
  if not DirExists(UserDataDir) then
    exit;
  AnyUpdated := False;
  if FindFirst(UserDataDir + '\*', Found) then begin
    try
      repeat
        if (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0)
           and (Found.Name <> '.') and (Found.Name <> '..')
           and (Found.Name <> '0') and (Found.Name <> 'ac') then begin
          ConfigDir := UserDataDir + '\' + Found.Name + '\config';
          if DirExists(ConfigDir) then begin
            if UpdateSingleSteamShortcutsFile(ConfigDir + '\shortcuts.vdf', Exe, WorkDir, AddEntry) then
              AnyUpdated := True;
            UpdateSteamGridImages(ConfigDir, GridSrcDir, AddEntry);
          end;
        end;
      until not FindNext(Found);
    finally
      FindClose(Found);
    end;
  end;
  Result := AnyUpdated;
end;
