#Requires -Version 5.1
<#
.SYNOPSIS
    Sets Free Flight Lab environment variables and invariant-culture defaults.
.DESCRIPTION
    Dot-source this script from other scripts (`scripts/build.ps1`, `scripts/ci.ps1`, etc.)
    or run it directly to inspect resolved paths.
    See AGENTS.md §2 and docs/setup/local-setup.md §3.2.
#>

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Force invariant culture (decimal point) and UTF-8 output regardless of Windows locale (AGENTS.md §2)
[System.Threading.Thread]::CurrentThread.CurrentCulture = [System.Globalization.CultureInfo]::InvariantCulture
[System.Threading.Thread]::CurrentThread.CurrentUICulture = [System.Globalization.CultureInfo]::InvariantCulture
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$OutputEncoding = [System.Text.Encoding]::UTF8

$env:WINDSIM_ROOT = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

if (-not $env:WINDSIM_DATA) {
    $env:WINDSIM_DATA = 'D:\windsim\data'
}
if (-not $env:WINDSIM_CACHE) {
    $env:WINDSIM_CACHE = 'D:\windsim\cache'
}
if (-not $env:WINDSIM_PRIVATE) {
    $env:WINDSIM_PRIVATE = 'D:\windsim\private'
}
if (-not $env:WINDSIM_UE_DIR) {
    $env:WINDSIM_UE_DIR = 'C:\Program Files\Epic Games\UE_5.8'
}
if (-not $env:WINDSIM_WINDNINJA_CLI) {
    $defaultWindNinja = 'C:\WindNinja\WindNinja-4.0.0\bin\WindNinja_cli.exe'
    if (Test-Path -LiteralPath $defaultWindNinja -PathType Leaf) {
        $env:WINDSIM_WINDNINJA_CLI = $defaultWindNinja
    }
}

# If executed directly (not dot-sourced), print the resolved environment
if ($MyInvocation.InvocationName -ne '.') {
    Write-Host "WINDSIM_ROOT          = $env:WINDSIM_ROOT"
    Write-Host "WINDSIM_DATA          = $env:WINDSIM_DATA"
    Write-Host "WINDSIM_CACHE         = $env:WINDSIM_CACHE"
    Write-Host "WINDSIM_PRIVATE       = $env:WINDSIM_PRIVATE"
    Write-Host "WINDSIM_UE_DIR        = $env:WINDSIM_UE_DIR"
    Write-Host "WINDSIM_WINDNINJA_CLI = $env:WINDSIM_WINDNINJA_CLI"
}
