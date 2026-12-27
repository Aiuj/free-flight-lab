#Requires -Version 5.1
<#
.SYNOPSIS
    Configures and builds libwindsim, windsim-cli, and C++ tests using CMake presets.
.PARAMETER Preset
    CMake preset name: win-debug, win-release (default), win-dev (linked by Unreal
    Development and Editor builds), or win-release-core.
.PARAMETER Clean
    Removes the preset build directory before configuring.
.PARAMETER Jobs
    Optional limit on parallel build jobs (useful when Unreal is also running).
#>
param(
    [ValidateSet('win-debug', 'win-release', 'win-dev', 'win-release-core')]
    [string]$Preset = 'win-release',
    [switch]$Clean,
    [int]$Jobs = 0
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'env.ps1')
. (Join-Path $PSScriptRoot 'dev-env.ps1')
. (Join-Path $PSScriptRoot 'build-deps.ps1')

Push-Location $env:WINDSIM_ROOT
try {
    if ($Clean) {
        $buildDir = Join-Path $env:WINDSIM_ROOT "build\$Preset"
        if (Test-Path -LiteralPath $buildDir) {
            Write-Host "Cleaning $buildDir ..."
            Remove-Item -LiteralPath $buildDir -Recurse -Force
        }
    }
    else {
        # A folder configured for another compiler output would not track headers.
        Reset-WindSimStaleBuildDir $Preset (Get-WindSimShowIncludesPrefix) | Out-Null
    }

    Write-Host "=== CMake configure ($Preset) ==="
    $configured = Invoke-WindSimConfigure $Preset
    if ($configured -ne 0) {
        exit $configured
    }

    Write-Host "=== CMake build ($Preset) ==="
    $buildArgs = @('--build', '--preset', $Preset)
    if ($Jobs -gt 0) {
        $buildArgs += @('--parallel', "$Jobs")
    }
    & cmake @buildArgs
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }

    Write-Host "Build succeeded ($Preset)."
}
finally {
    Pop-Location
}
