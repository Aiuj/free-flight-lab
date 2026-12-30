[Code]
{ Site packs in an installed game (P4-B16, ADR-0036). Included by installer.iss and by the test. }

procedure RemoveSitePack(App, Site: String);
begin
  DelTree(App + '\sites\' + Site, True, True, True);
  DelTree(App + '\WindSimUE\Content\Paks\sites\' + Site, True, True, True);
  DelTree(App + '\scenarios\' + Site + '-*.json', False, True, False);
end;

function IsSitePack(App, Site: String): Boolean;
begin
  Result := FileExists(App + '\sites\' + Site + '\pack.json');
end;

{ True when the game that has the key Compat can open the pack. }
function SitePackFits(App, Site, Compat: String): Boolean;
var
  Text: AnsiString;
begin
  Result := LoadStringFromFile(App + '\sites\' + Site + '\pack.json', Text) and
    (Pos('"compat": "' + Compat + '"', String(Text)) > 0);
end;

{ Names of the sites in the folder of the game, one on each line, without the one of the base game. }
function InstalledSites(App: String): TStringList;
var
  Found: TFindRec;
begin
  Result := TStringList.Create;
  if FindFirst(App + '\sites\*', Found) then
  try
    repeat
      if (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Found.Name <> '.') and
        (Found.Name <> '..') and (Found.Name <> 'romaniere-barres-rouges') then
        Result.Add(Found.Name);
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

{ Before an update: keeps the packs that the new game can open, removes the others, and the sites
  that came inside the installer before there were packs. Returns the names of the removed ones. }
function RemoveOldSites(App, Compat: String): String;
var
  Sites: TStringList;
  I: Integer;
begin
  Result := '';
  if not FileExists(App + '\package.json') then
    exit;  { Not a folder of the game }
  Sites := InstalledSites(App);
  try
    for I := 0 to Sites.Count - 1 do
      if not SitePackFits(App, Sites[I], Compat) then begin
        RemoveSitePack(App, Sites[I]);
        Result := Result + #13#10 + '- ' + Sites[I];
      end;
  finally
    Sites.Free;
  end;
end;

{ The uninstaller knows only the files of the installer. }
procedure RemoveSitePacks(App: String);
var
  Sites: TStringList;
  I: Integer;
begin
  Sites := InstalledSites(App);
  try
    for I := 0 to Sites.Count - 1 do
      if IsSitePack(App, Sites[I]) then
        RemoveSitePack(App, Sites[I]);
  finally
    Sites.Free;
  end;
end;
