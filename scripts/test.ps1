#Requires -Version 5.1
<#
.SYNOPSIS
    Runs C++ (CTest) and Python (uv run pytest) test suites.
.PARAMETER Preset
    CMake preset to test: win-debug, win-release (default), or win-release-core.
.PARAMETER SkipCpp
    Skip CTest execution (useful when only testing Python tools).
.PARAMETER SkipPython
    Skip pytest execution.
#>
param(
    [ValidateSet('win-debug', 'win-release', 'win-dev', 'win-release-core')]
    [string]$Preset = 'win-release',
    [switch]$SkipCpp,
    [switch]$SkipPython
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'env.ps1')

Push-Location $env:WINDSIM_ROOT
try {
    $failed = $false

    if (-not $SkipCpp) {
        . (Join-Path $PSScriptRoot 'dev-env.ps1')
        $buildDir = Join-Path $env:WINDSIM_ROOT "build\$Preset"
        if (-not (Test-Path -LiteralPath $buildDir)) {
            Write-Host "Build directory for '$Preset' not found; building first..."
            & (Join-Path $PSScriptRoot 'build.ps1') -Preset $Preset
            if ($LASTEXITCODE -ne 0) {
                exit $LASTEXITCODE
            }
        }

        Write-Host "=== CTest ($Preset) ==="
        & ctest --preset $Preset --output-on-failure
        if ($LASTEXITCODE -ne 0) {
            $failed = $true
        }
    }

    if (-not $SkipPython) {
        $pyproject = Join-Path $env:WINDSIM_ROOT 'pyproject.toml'
        if (Test-Path -LiteralPath $pyproject) {
            Write-Host '=== Python tests (uv run pytest) ==='
            & uv run pytest
            if ($LASTEXITCODE -ne 0) {
                $failed = $true
            }
        }
        else {
            Write-Warning 'pyproject.toml not found; skipping Python tests.'
        }
    }

    if ($failed) {
        Write-Error 'One or more test suites failed.'
        exit 1
    }

    Write-Host 'All selected test suites passed.'
}
finally {
    Pop-Location
}
