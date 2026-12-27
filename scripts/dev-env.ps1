#Requires -Version 5.1
<#
.SYNOPSIS
    Locates Visual Studio via vswhere and loads the x64 MSVC developer environment.
.DESCRIPTION
    Each agent shell starts with a fresh environment (AGENTS.md §5).
    Dot-source this script to import MSVC (cl), CMake, Ninja, and clang-format into PATH,
    or pass -CheckOnly to test whether the Visual Studio C++ toolchain (prerequisite X0) is installed.
#>
param(
    [switch]$CheckOnly,
    [switch]$Quiet
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Find-WindSimVisualStudio {
    $pf86 = ${env:ProgramFiles(x86)}
    if (-not $pf86) {
        return $null
    }
    $vswhere = Join-Path $pf86 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        return $null
    }

    $vsPath = & $vswhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath 2>$null

    if (-not $vsPath) {
        return $null
    }
    $vsPath = ($vsPath | Select-Object -First 1).Trim()
    if (-not (Test-Path -LiteralPath $vsPath)) {
        return $null
    }
    return $vsPath
}

$vsInstallPath = Find-WindSimVisualStudio

if (-not $vsInstallPath) {
    $env:WINDSIM_VS_AVAILABLE = '0'
    if ($CheckOnly) {
        if (-not $Quiet) {
            Write-Warning 'Visual Studio C++ toolchain (prerequisite X0) is not installed.'
        }
        return
    }

    Write-Error (@"
Visual Studio C++ toolchain (prerequisite X0) was not found.

Required by Unreal Engine 5.8.4 and libwindsim:
  - Visual Studio 2026 with MSVC 14.50 (build 35723 or later)
  - Windows 11 SDK 10.0.22621.0
  - Bundled CMake, Ninja, and clang-format

Follow docs/setup/local-setup.md section 2.1 (admin install) to install the toolchain,
then retry in a new PowerShell window.
"@)
    exit 1
}

$env:WINDSIM_VS_AVAILABLE = '1'
$env:WINDSIM_VS_PATH = $vsInstallPath

if ($CheckOnly) {
    if (-not $Quiet) {
        Write-Host "Visual Studio found: $vsInstallPath"
    }
    return
}

$devShellDll = Join-Path $vsInstallPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
if (-not (Test-Path -LiteralPath $devShellDll)) {
    Write-Error "Visual Studio DevShell module not found at: $devShellDll"
    exit 1
}

Import-Module $devShellDll -Force
# VsDevCmd calls vswhere by name; without the Installer folder on PATH every build
# prints "'vswhere.exe' is not recognized" (harmless, but it hides real errors).
$vsInstallerDir = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
if ((Test-Path -LiteralPath $vsInstallerDir) -and ($env:Path -notlike "*$vsInstallerDir*")) {
    $env:Path = "$env:Path;$vsInstallerDir"
}
Enter-VsDevShell -VsInstallPath $vsInstallPath -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null

# Ensure VS-bundled LLVM clang-format is on PATH if installed
$vsLlvmBin = Join-Path $vsInstallPath 'VC\Tools\Llvm\x64\bin'
if ((Test-Path -LiteralPath $vsLlvmBin) -and ($env:Path -notlike "*$vsLlvmBin*")) {
    $env:Path = "$vsLlvmBin;$env:Path"
}

if (-not $Quiet) {
    Write-Host "Loaded Visual Studio developer environment from: $vsInstallPath"
}
