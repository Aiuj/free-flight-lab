#Requires -Version 7.0
<#
.SYNOPSIS
    Gives the packaged simulator a name and a card in the app list of Meta Quest Link.
.DESCRIPTION
    Link lists apps from outside its store with two small manifests and a folder of images in
    `Oculus\CoreData`. It writes them itself, with a black placeholder, the first time it sees the
    app. This script fills in the entry of this package only, or creates it. The first run keeps
    a copy of what was there. Link has no description field for such apps, so the short
    description is drawn on the wide images (tools/link_card/build.py).

    Restart Link afterwards, from the settings of the Link app, or restart Windows.
.PARAMETER Restore
    Puts back the entry saved by the first run, or removes the entry if there was none.
.PARAMETER CoreData
    Folder of the Link app. Another folder serves for tests.
.EXAMPLE
    ./scripts/link-card.ps1
    ./scripts/link-card.ps1 -Restore
#>
param(
    [switch]$Restore,
    [string]$CoreData = (Join-Path $env:ProgramFiles 'Oculus\CoreData'),
    [string]$BackupDir
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'env.ps1')

$exe = Join-Path $env:WINDSIM_ROOT 'build\packages\Windows\WindSimUE\Binaries\Win64\FreeFlightLab.exe'
# Link names an entry after the path of the program: C:\Dev\a b\c.exe becomes C_Dev_ab_c
$name = ([IO.Path]::ChangeExtension($exe, $null).TrimEnd('.')) -replace ':\\', '_' -replace '\\', '_' -replace ' ', ''
$manifests = Join-Path $CoreData 'Manifests'
$appManifest = Join-Path $manifests "$name.json"
$cardManifest = Join-Path $manifests "${name}_assets.json"
$images = Join-Path $CoreData "Software\StoreAssets\${name}_assets"
if (-not $BackupDir) { $BackupDir = Join-Path $env:WINDSIM_ROOT 'build\link-card-backup' }

if (-not (Test-Path -LiteralPath $manifests)) {
    throw "Meta Quest Link was not found in $CoreData (docs/setup/local-setup.md)"
}

function Save-Json {
    param([string]$Path, $Value)
    [IO.File]::WriteAllText($Path, ($Value | ConvertTo-Json -Depth 5 -Compress), [Text.UTF8Encoding]::new($false))
}

if ($Restore) {
    if (-not (Test-Path -LiteralPath $BackupDir)) { throw "No saved entry in $BackupDir" }
    foreach ($path in @($appManifest, $cardManifest, $images)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force -Confirm:$false }
        $saved = Join-Path $BackupDir (Split-Path $path -Leaf)
        if (Test-Path -LiteralPath $saved) { Copy-Item -LiteralPath $saved -Destination $path -Recurse }
    }
    Write-Host "Restored the entry saved in $BackupDir. Restart Link to see it."
    exit 0
}

if (-not (Test-Path -LiteralPath $exe)) { throw 'No package. Run scripts/unreal.ps1 package first.' }

$built = Join-Path $env:WINDSIM_ROOT 'build\link-card'
Push-Location $env:WINDSIM_ROOT
try { & uv run python -m tools.link_card.build --out $built | Out-Null }
finally { Pop-Location }
if ($LASTEXITCODE -ne 0) { throw 'The images were not built' }

if (-not (Test-Path -LiteralPath $BackupDir)) {
    New-Item -ItemType Directory -Path $BackupDir | Out-Null
    foreach ($path in @($appManifest, $cardManifest, $images)) {
        if (Test-Path -LiteralPath $path) { Copy-Item -LiteralPath $path -Destination $BackupDir -Recurse }
    }
}

$app = if (Test-Path -LiteralPath $appManifest) {
    Get-Content -LiteralPath $appManifest -Raw | ConvertFrom-Json
}
else {
    [pscustomobject][ordered]@{
        canonicalName = $name; displayName = ''; files = @{ $exe = '' }; firewallExceptionsRequired = $false
        isCore = $false; launchFile = $exe; launchParameters = ' WindSimUE -vr'; manifestVersion = 0
        packageType = 'APP'; thirdParty = $true; version = '1'; versionCode = 1
    }
}
$app.displayName = 'Free Flight Lab'

New-Item -ItemType Directory -Force -Path $images | Out-Null
$hashes = [ordered]@{}
foreach ($file in Get-ChildItem -LiteralPath $built -File | Sort-Object Name) {
    Copy-Item -LiteralPath $file.FullName -Destination (Join-Path $images $file.Name) -Force
    $hashes[$file.Name] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
}
$version = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds() # Link reads the images again when it grows
$card = [ordered]@{
    dominantColor = '#061222'; files = $hashes; packageType = 'ASSET_BUNDLE'; isCore = $false; appId = $null
    canonicalName = "${name}_assets"; launchFile = $null; launchParameters = $null; launchFile2D = $null
    launchParameters2D = $null; version = "$version"; versionCode = $version; redistributables = $null
    firewallExceptionsRequired = $false; thirdParty = $true; manifestVersion = 0
}
Save-Json $cardManifest $card
Save-Json $appManifest $app
Write-Host "Card installed for '$($app.displayName)' ($($hashes.Count) images). Restart Link to see it."
Write-Host "Undo with: ./scripts/link-card.ps1 -Restore"
