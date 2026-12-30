#Requires -Version 5.1
<#
.SYNOPSIS
    Wraps Unreal Engine 5.8 build, headless automation tests, level generation, packaging and the
    Windows installer.
.DESCRIPTION
    Follows AGENTS.md §6:
      - Never modifies engine files in Program Files.
      - Refuses to build/package while UnrealEditor is running.
      - Requires Visual Studio 2026 / MSVC (prerequisite X0) for build and package.
.PARAMETER Action
    One of: build, test, package, installer, profile, generate-level, generate-p1, generate-site, generate-region,
    generate-pilot, generate-clouds. `generate-clouds` makes the material of the cumulus. `generate-region` makes the relief map of the start page (tools.site_pipeline.region).
.PARAMETER Site
    Site id for `generate-site` (tools/site_pipeline/site_defs/<id>.json). `generate-p1` is La Romaniere.
.PARAMETER Configuration
    Build configuration: Development (default), DebugGame, or Shipping.
.PARAMETER ArchiveDir
    Output directory for `package` (defaults to %WINDSIM_ROOT%\build\packages).
.PARAMETER Standalone
    With `package`: a game for a machine without this repository (P4-B4), in build\standalone.
    build\standalone\Windows holds the game and La Romaniere, build\standalone\packs\<id> each other
    site of tools\release\site_packs.json (ADR-0036).
.PARAMETER Version
    With `installer`: the version shown by Windows and in the file name, such as 0.1.0-alpha.
    `installer` makes build\installer from the package of `package -Standalone` (Inno Setup 6):
    the setup program, one archive for each site pack and site-packs.json;
    -ArchiveDir names that package folder when it is not build\standalone.
.PARAMETER QualityProfile
    Optional quality profile for `profile`: VrComfort72Hz, VrQuality90Hz, or FlatScreen.
.PARAMETER ProfileFrames
    Total frames to capture in `profile` action (default 1800).
#>
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('build', 'test', 'package', 'installer', 'profile', 'generate-level', 'generate-p1', 'generate-site', 'generate-region', 'generate-pilot', 'generate-clouds')]
    [string]$Action,

    [ValidateSet('Development', 'DebugGame', 'Shipping')]
    [string]$Configuration = 'Development',

    [string]$ArchiveDir = '',

    [switch]$Standalone,

    [string]$Version = '0.1.0-alpha',

    [ValidatePattern('^[a-z0-9][a-z0-9-]*$')]
    [string]$Site = 'romaniere-barres-rouges',

    [ValidateSet('', 'VrComfort72Hz', 'VrQuality90Hz', 'FlatScreen')]
    [string]$QualityProfile = 'FlatScreen',

    [int]$ProfileFrames = 1800
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'env.ps1')

$ueEngineDir = Join-Path $env:WINDSIM_UE_DIR 'Engine'
$projectPath = Join-Path $env:WINDSIM_ROOT 'unreal\WindSimUE\WindSimUE.uproject'

if (-not (Test-Path -LiteralPath $ueEngineDir)) {
    Write-Error "Unreal Engine 5.8 not found at: $ueEngineDir (check WINDSIM_UE_DIR or docs/setup/local-setup.md §2.2)"
    exit 1
}

if (-not (Test-Path -LiteralPath $projectPath)) {
    Write-Error "Unreal project not found at: $projectPath"
    exit 1
}

function Assert-NoRunningUnrealEditor {
    $procs = Get-Process -Name 'UnrealEditor' -ErrorAction SilentlyContinue
    if ($procs) {
        Write-Error 'UnrealEditor is currently running. Close the editor before building or packaging C++ (AGENTS.md §6).'
        exit 1
    }
}

function Update-WindSimLibraryForUnreal {
    # WindSimUE.Build.cs links build\win-release for Shipping and build\win-dev
    # otherwise. Build that preset first so Unreal never links a stale libwindsim.
    $libPreset = if ($Configuration -eq 'Shipping') { 'win-release' } else { 'win-dev' }
    Write-Host "=== Building libwindsim ($libPreset) for Unreal $Configuration ==="
    & (Join-Path $PSScriptRoot 'build.ps1') -Preset $libPreset
    if ($LASTEXITCODE -ne 0) {
        Write-Error "libwindsim build failed for $libPreset; not building Unreal against an old library."
        exit $LASTEXITCODE
    }
}

Push-Location $env:WINDSIM_ROOT
try {
    switch ($Action) {
        'build' {
            Assert-NoRunningUnrealEditor
            . (Join-Path $PSScriptRoot 'dev-env.ps1') -CheckOnly -Quiet
            if ($env:WINDSIM_VS_AVAILABLE -ne '1') {
                Write-Error 'Cannot build WindSimUEEditor: Visual Studio 2026 / MSVC (X0) is not installed (docs/setup/local-setup.md §2.1).'
                exit 1
            }

            Update-WindSimLibraryForUnreal
            $buildBat = Join-Path $ueEngineDir 'Build\BatchFiles\Build.bat'
            Write-Host "=== Building WindSimUEEditor (Win64 $Configuration) ==="
            & $buildBat WindSimUEEditor Win64 $Configuration "-Project=$projectPath" -WaitMutex
            exit $LASTEXITCODE
        }

        'test' {
            $editorCmd = Join-Path $ueEngineDir 'Binaries\Win64\UnrealEditor-Cmd.exe'
            Write-Host '=== Running Unreal headless automation tests (WindSim) ==='
            & $editorCmd $projectPath `
                '-ExecCmds=Automation RunTests WindSim; Quit' `
                -unattended -nopause -nullrhi -nosound -log `
                '-TestExit=Automation Test Queue Empty'
            exit $LASTEXITCODE
        }

        'package' {
            Assert-NoRunningUnrealEditor
            . (Join-Path $PSScriptRoot 'dev-env.ps1') -CheckOnly -Quiet
            if ($env:WINDSIM_VS_AVAILABLE -ne '1') {
                Write-Error 'Cannot package WindSimUE: Visual Studio 2026 / MSVC (X0) is not installed (docs/setup/local-setup.md §2.1).'
                exit 1
            }

            if (-not $ArchiveDir) {
                $ArchiveDir = Join-Path $env:WINDSIM_ROOT $(if ($Standalone) { 'build\standalone' } else { 'build\packages' })
            }
            if (-not (Test-Path -LiteralPath $ArchiveDir)) {
                New-Item -ItemType Directory -Force -Path $ArchiveDir | Out-Null
            }

            if ($Standalone) {
                $ArchiveDir = (Resolve-Path -LiteralPath $ArchiveDir).ProviderPath
                & uv run python -m tools.release.stage --package (Join-Path $ArchiveDir 'Windows') --prepare-archive
                if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
            }
            Update-WindSimLibraryForUnreal
            $runUat = Join-Path $ueEngineDir 'Build\BatchFiles\RunUAT.bat'
            # Unreal cooks only the maps it is told about. Include every site generated on this machine.
            $maps = @(Get-ChildItem -Path (Join-Path (Split-Path $projectPath) 'Content\Maps\*') -Include 'P1_*.umap', 'Site_*.umap' |
                Sort-Object Name | ForEach-Object { "/Game/Maps/$($_.BaseName)" })
            $extra = @()
            if ($Standalone) {
                $register = Get-Content -LiteralPath (Join-Path $env:WINDSIM_ROOT 'tools\release\site_packs.json') -Raw -Encoding UTF8 | ConvertFrom-Json
                $sites = @($register.packs | ForEach-Object { $_.site })
                $wanted = @('/Game/Maps/P1_Romaniere') + @($sites | ForEach-Object { "/Game/Maps/Site_$_" })
                $maps = @($maps | Where-Object { $_ -in $wanted })
                if ($maps.Count -ne $wanted.Count) {
                    Write-Error "The standalone package needs the levels of La Romaniere and of $($sites -join ', ') (generate-site)."
                    exit 1
                }
                $others = @(Get-ChildItem -Directory (Join-Path (Split-Path $projectPath) 'Content\Generated\Sites') |
                    Where-Object Name -notin $sites | ForEach-Object { "/Game/Generated/Sites/$($_.Name)" })
                # The C++ runtime goes beside the game, so the tester installs nothing.
                $extra = @('-nodebuginfo', "-applocaldirectory=$ueEngineDir\Binaries\ThirdParty\AppLocalDependencies")
                if ($others.Count -gt 0) {
                    $extra += "-AdditionalCookerOptions=-NeverCookDir=$($others -join '+')"
                }
            }
            if ($maps.Count -eq 0) {
                Write-Error 'No site level to package. Run ./scripts/unreal.ps1 generate-p1 first.'
                exit 1
            }
            Write-Host "=== Packaging Free Flight Lab (Win64 $Configuration) -> $ArchiveDir ==="
            Write-Host "Site levels: $($maps -join ', ')"
            & $runUat BuildCookRun `
                "-project=$projectPath" `
                -platform=Win64 `
                "-clientconfig=$Configuration" `
                "-map=$($maps -join '+')" `
                -build -cook -stage -pak -archive `
                "-archivedirectory=$ArchiveDir" `
                -unattended -utf8output @extra
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
            # The program was named after the Unreal project until P4-B12 (ADR-0035). Unreal leaves the old one there.
            foreach ($old in 'WindSimUE.exe', 'WindSimUE\Binaries\Win64\WindSimUE.exe', 'WindSimUE\Binaries\Win64\WindSimUE.pdb') {
                $path = Join-Path $ArchiveDir "Windows\$old"
                if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Confirm:$false }
            }
            if (-not $Standalone) { exit 0 }
            Write-Host '=== Adding the site data, the generic wing and the tester texts ==='
            & uv run python -m tools.release.stage --package (Join-Path $ArchiveDir 'Windows') --cli "build\$(if ($Configuration -eq 'Shipping') { 'win-release' } else { 'win-dev' })\apps\windsim-cli\windsim-cli.exe"
            exit $LASTEXITCODE
        }

        'installer' {
            if (-not $ArchiveDir) {
                $ArchiveDir = Join-Path $env:WINDSIM_ROOT 'build\standalone'
            }
            & uv run python -m tools.release.installer --package (Join-Path $ArchiveDir 'Windows') --version $Version
            exit $LASTEXITCODE
        }

        'profile' {
            if (-not $ArchiveDir) {
                $ArchiveDir = Join-Path $env:WINDSIM_ROOT 'build\packages'
            }
            $exePath = Join-Path $ArchiveDir 'Windows\FreeFlightLab.exe'
            if (-not (Test-Path -LiteralPath $exePath)) {
                Write-Error "Packaged executable not found at: $exePath. Run ./scripts/unreal.ps1 package first."
                exit 1
            }

            $argsList = @(
                '-nohmd',
                '-graphicsadapter=0',
                '-RenderOffscreen',
                '-windowed',
                '-ResX=1600',
                '-ResY=900',
                '-nosound',
                '-unattended',
                '-csvGpuStats',
                '-csvCompression=0',
                "`"-ExecCmds=csvprofile exitoncompletion,csvprofile frames=$ProfileFrames`""
            )
            if ($QualityProfile) {
                $argsList += "-WindSimProfile=$QualityProfile"
            }

            Write-Host "=== Capturing desktop CSV profile ($QualityProfile, $ProfileFrames frames) ==="
            Write-Host "NOTE: Desktop offscreen sample on local GPU (RTX 5080) does not validate VR stereo or RTX 4070/5070 target."
            $proc = Start-Process -FilePath $exePath -ArgumentList $argsList -Wait -PassThru
            exit $proc.ExitCode
        }

        'generate-pilot' {
            Assert-NoRunningUnrealEditor
            $editorCmd = Join-Path $ueEngineDir 'Binaries\Win64\UnrealEditor-Cmd.exe'
            $pyScript = Join-Path $env:WINDSIM_ROOT 'unreal\WindSimUE\Scripts\generate_pilot.py'
            $work = Join-Path $env:WINDSIM_ROOT 'build\pilot-generation'
            New-Item -ItemType Directory -Force -Path $work | Out-Null
            $log = Join-Path $work 'generation.log'
            if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log }
            # The MetaHuman plugin is needed only to make the body, so the project does not enable it.
            & $editorCmd $projectPath '-EnablePlugins=MetaHumanCharacter' `
                "-ExecutePythonScript=$pyScript" "-abslog=$log" `
                -unattended -nopause -RenderOffscreen -nosound -log
            if (!(Select-String -LiteralPath $log -SimpleMatch 'Successfully generated the pilots' -Quiet)) {
                Write-Error "Pilot generation failed. See $log"
                exit 1
            }
            exit 0
        }

        'generate-clouds' {
            Assert-NoRunningUnrealEditor
            $editorCmd = Join-Path $ueEngineDir 'Binaries\Win64\UnrealEditor-Cmd.exe'
            $pyScript = Join-Path $env:WINDSIM_ROOT 'unreal\WindSimUE\Scripts\generate_cumulus.py'
            $work = Join-Path $env:WINDSIM_ROOT 'build\cloud-generation'
            New-Item -ItemType Directory -Force -Path $work | Out-Null
            $log = Join-Path $work 'generation.log'
            if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log }
            & $editorCmd $projectPath '/Engine/Maps/Entry' `
                "-ExecutePythonScript=$pyScript" "-abslog=$log" `
                -unattended -nopause -RenderOffscreen -nosound -log
            if (!(Select-String -LiteralPath $log -SimpleMatch 'Successfully generated the cloud material' -Quiet)) {
                Write-Error "Cloud material generation failed. See $log"
                exit 1
            }
            exit 0
        }

        'generate-region' {
            Assert-NoRunningUnrealEditor
            $editorCmd = Join-Path $ueEngineDir 'Binaries\Win64\UnrealEditor-Cmd.exe'
            $pyScript = Join-Path $env:WINDSIM_ROOT 'unreal\WindSimUE\Scripts\generate_region_map.py'
            $work = Join-Path $env:WINDSIM_ROOT 'build\region-generation'
            New-Item -ItemType Directory -Force -Path $work | Out-Null
            $log = Join-Path $work 'generation.log'
            if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log }
            & $editorCmd $projectPath '/Engine/Maps/Entry' `
                "-ExecutePythonScript=$pyScript" "-abslog=$log" `
                -unattended -nopause -nullrhi -nosound -log
            if (!(Select-String -LiteralPath $log -SimpleMatch 'Successfully generated the region map' -Quiet)) {
                Write-Error "Region map generation failed. See $log"
                exit 1
            }
            exit 0
        }

        'generate-level' {
            Assert-NoRunningUnrealEditor
            $editorCmd = Join-Path $ueEngineDir 'Binaries\Win64\UnrealEditor-Cmd.exe'
            $pyScript = Join-Path $env:WINDSIM_ROOT 'unreal\WindSimUE\Scripts\generate_p0_level.py'
            if (-not (Test-Path -LiteralPath $pyScript)) {
                Write-Error "Level generator script not found at: $pyScript"
                exit 1
            }
            Write-Host "=== Generating P0 minimal Unreal level via $pyScript ==="
            & $editorCmd $projectPath `
                "-ExecutePythonScript=$pyScript" `
                -unattended -nopause -nullrhi -nosound -log
            exit $LASTEXITCODE
        }

        { $_ -in 'generate-p1', 'generate-site' } {
            Assert-NoRunningUnrealEditor
            $editorCmd = Join-Path $ueEngineDir 'Binaries\Win64\UnrealEditor-Cmd.exe'
            $pyScript = Join-Path $env:WINDSIM_ROOT 'unreal\WindSimUE\Scripts\generate_site_level.py'
            if (-not (Test-Path -LiteralPath $pyScript)) {
                Write-Error "Site level generator script not found at: $pyScript"
                exit 1
            }
            if ($Action -eq 'generate-p1') { $Site = 'romaniere-barres-rouges' }
            $defPath = Join-Path $env:WINDSIM_ROOT "tools\site_pipeline\site_defs\$Site.json"
            if (-not (Test-Path -LiteralPath $defPath)) {
                Write-Error "Unknown site '$Site': no $defPath"
                exit 1
            }
            $def = Get-Content -LiteralPath $defPath -Raw -Encoding UTF8 | ConvertFrom-Json
            $mapAsset = if ($def.PSObject.Properties['unreal']) { $def.unreal.map } else { "/Game/Maps/Site_$Site" }
            $env:WINDSIM_SITE = $Site
            Write-Host "=== Generating the Unreal level of $Site via $pyScript ==="
            # NewLevel refuses to overwrite a map. Keep the previous generated map
            # outside Content until Python confirms that the final save succeeded.
            $mapFile = $mapAsset.Substring('/Game/'.Length).Replace('/', '\')
            $map = Join-Path $env:WINDSIM_ROOT "unreal\WindSimUE\Content\$mapFile.umap"
            $work = Join-Path $env:WINDSIM_ROOT "build\site-generation\$Site"
            New-Item -ItemType Directory -Force -Path $work | Out-Null
            $backup = Join-Path $work 'previous.umap'
            $log = Join-Path $work 'generation.log'
            if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log }
            if (Test-Path -LiteralPath $map) {
                Move-Item -LiteralPath $map -Destination $backup -Force
            }
            try {
                & $editorCmd $projectPath '/Engine/Maps/Entry' `
                    "-ExecutePythonScript=$pyScript" "-abslog=$log" `
                    -unattended -nopause -nullrhi -nosound -log
                # The editor may exit zero even when the Python script raised.
                if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $map) -or
                    !(Select-String -LiteralPath $log -SimpleMatch "Successfully generated site level $Site" -Quiet)) {
                    throw "Level generation for $Site failed. See $log"
                }
            } catch {
                if (Test-Path -LiteralPath $backup) {
                    Copy-Item -LiteralPath $backup -Destination $map -Force
                }
                throw
            }
            exit 0
        }
    }
}
finally {
    Pop-Location
}
