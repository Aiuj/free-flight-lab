; Entry of the game in the app list of Meta Horizon Link (P4-B8). Included by installer.iss and by
; the harness of tests/test_release_meta_link.py.
;
; Link lists apps from outside its store with two small manifests and a folder of images in
; `Oculus\CoreData`, which any signed-in user may write. It creates such an entry itself for a
; program it has seen, but without -vr: started from that entry, the game opens on the screen.
; The format is not documented by Meta.

[Code]
{ Link names an entry after the path of the program: C:\A B\c.exe becomes C_AB_c }
function MetaLinkName(Exe: String): String;
begin
  Result := ChangeFileExt(Exe, '');
  StringChangeEx(Result, ':\', '_', True);
  StringChangeEx(Result, '\', '_', True);
  StringChangeEx(Result, ' ', '', True);
end;

function JsonText(Value: String): String;
begin
  StringChangeEx(Value, '\', '\\', True);
  StringChangeEx(Value, '"', '\"', True);
  Result := '"' + Value + '"';
end;

{ Seconds since 1970. Link reads the images of an entry again when its version grows. }
function MetaLinkVersion: String;
var
  Stamp: String;
  Y, M, D, Days, Seconds: Integer;
begin
  Stamp := GetDateTimeString('yyyymmddhhnnss', #0, #0);
  Y := StrToInt(Copy(Stamp, 1, 4));
  M := StrToInt(Copy(Stamp, 5, 2));
  D := StrToInt(Copy(Stamp, 7, 2));
  if M <= 2 then begin
    Y := Y - 1;
    M := M + 12;
  end;
  Days := 365 * Y + Y div 4 - Y div 100 + Y div 400 + (153 * (M - 3) + 2) div 5 + D - 719469;
  Seconds := StrToInt(Copy(Stamp, 9, 2)) * 3600 + StrToInt(Copy(Stamp, 11, 2)) * 60
    + StrToInt(Copy(Stamp, 13, 2));
  Result := IntToStr(Days * 86400 + Seconds);
end;

function SaveJson(Path, Text: String): Boolean;
var
  Lines: TArrayOfString;
begin
  SetArrayLength(Lines, 1);
  Lines[0] := Text;
  Result := SaveStringsToUTF8FileWithoutBOM(Path, Lines, False);
end;

{ CoreData: folder of the Link app. Exe: the game itself. CardDir: the images of the card.
  False when Link is not there or the entry could not be written. }
function RegisterMetaLink(CoreData, Exe, CardDir: String): Boolean;
var
  Name, Images, Files, Version: String;
  Found: TFindRec;
begin
  Result := False;
  if not DirExists(CoreData + '\Manifests') then
    exit;
  Name := MetaLinkName(Exe);
  Images := CoreData + '\Software\StoreAssets\' + Name + '_assets';
  if not ForceDirectories(Images) then
    exit;
  Files := '';
  if FindFirst(CardDir + '\*', Found) then begin
    try
      repeat
        if Found.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0 then begin
          if not CopyFile(CardDir + '\' + Found.Name, Images + '\' + Found.Name, False) then
            exit;
          if Files <> '' then
            Files := Files + ',';
          Files := Files + JsonText(Found.Name) + ':'
            + JsonText(GetSHA256OfFile(Images + '\' + Found.Name));
        end;
      until not FindNext(Found);
    finally
      FindClose(Found);
    end;
  end;
  Version := MetaLinkVersion;
  if not SaveJson(CoreData + '\Manifests\' + Name + '_assets.json',
    '{"dominantColor":"#061222","files":{' + Files + '},"packageType":"ASSET_BUNDLE",'
    + '"isCore":false,"appId":null,"canonicalName":' + JsonText(Name + '_assets') + ','
    + '"launchFile":null,"launchParameters":null,"launchFile2D":null,"launchParameters2D":null,'
    + '"version":"' + Version + '","versionCode":' + Version + ',"redistributables":null,'
    + '"firewallExceptionsRequired":false,"thirdParty":true,"manifestVersion":0}') then
    exit;
  Result := SaveJson(CoreData + '\Manifests\' + Name + '.json',
    '{"canonicalName":' + JsonText(Name) + ',"displayName":"Free Flight Lab",'
    + '"files":{' + JsonText(Exe) + ':""},"firewallExceptionsRequired":false,"isCore":false,'
    + '"launchFile":' + JsonText(Exe) + ',"launchParameters":" WindSimUE -vr",'
    + '"manifestVersion":0,"packageType":"APP","thirdParty":true,"version":"1",'
    + '"versionCode":1}');
end;

{ Removes the entry of this program only. }
procedure UnregisterMetaLink(CoreData, Exe: String);
var
  Name: String;
begin
  Name := MetaLinkName(Exe);
  DeleteFile(CoreData + '\Manifests\' + Name + '.json');
  DeleteFile(CoreData + '\Manifests\' + Name + '_assets.json');
  DelTree(CoreData + '\Software\StoreAssets\' + Name + '_assets', True, True, True);
end;

function MetaCoreData: String;
var
  Base: String;
begin
  Base := GetEnv('OculusBase');
  if Base = '' then
    Base := ExpandConstant('{commonpf64}\Oculus');
  Result := AddBackslash(Base) + 'CoreData';
end;
