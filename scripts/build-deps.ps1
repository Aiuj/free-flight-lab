#Requires -Version 5.1
<#
.SYNOPSIS
    Guards Ninja header-dependency tracking for the CMake presets.
.DESCRIPTION
    Dot-source after dev-env.ps1. Ninja learns which headers an object includes by
    parsing the compiler's /showIncludes notes, whose prefix CMake detects once, when
    a build folder is first configured. On this fr-FR machine the prefix is localized
    ("Remarque : inclusion du fichier :", with non-breaking spaces). If the compiler's
    output changes later (Visual Studio update, language pack, encoding), the cached
    prefix no longer matches: Ninja then records no headers for new objects, and
    editing a header silently stops rebuilding the files that include it.

    Reset-WindSimStaleBuildDir removes a preset folder whose cached prefix differs
    from what the compiler prints now, so CMake detects it again.
    Invoke-WindSimConfigure runs CMake with a UTF-8 console, so that it reads the prefix right.
    Test-WindSimHeaderDeps checks that Ninja recorded windsim.h for the C API test.
#>

Set-StrictMode -Version Latest

function Get-WindSimShowIncludesPrefix {
    $probeDir = Join-Path $env:WINDSIM_ROOT 'build\.showincludes-probe'
    New-Item -ItemType Directory -Force -Path $probeDir | Out-Null
    $header = Join-Path $probeDir 'probe.h'
    Set-Content -LiteralPath $header -Value '/* probe */' -Encoding ascii
    Set-Content -LiteralPath (Join-Path $probeDir 'probe.c') -Value '#include "probe.h"' -Encoding ascii
    $out = Join-Path $probeDir 'out.txt'
    # Redirect to a file via cmd so cl writes raw UTF-8 bytes without PowerShell Start-Process stdio deadlocks.
    Push-Location $probeDir
    try {
        & cmd /c "cl /nologo /showIncludes /Zs probe.c > out.txt 2>&1"
        $clExit = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }
    if ($clExit -ne 0) {
        throw "showIncludes probe failed to compile (exit $clExit); see $out"
    }
    foreach ($line in [IO.File]::ReadAllLines($out, [Text.Encoding]::UTF8)) {
        $at = $line.IndexOf($header, [StringComparison]::OrdinalIgnoreCase)
        if ($at -gt 0) {
            return $line.Substring(0, $at).TrimEnd()
        }
    }
    throw "showIncludes probe printed no include note; see $out"
}

function Get-WindSimCachedDepsPrefix([string]$Preset) {
    $rules = Join-Path $env:WINDSIM_ROOT "build\$Preset\CMakeFiles\rules.ninja"
    if (-not (Test-Path -LiteralPath $rules)) {
        return $null
    }
    foreach ($line in [IO.File]::ReadAllLines($rules, [Text.Encoding]::UTF8)) {
        if ($line.StartsWith('msvc_deps_prefix = ')) {
            return $line.Substring('msvc_deps_prefix = '.Length).TrimEnd()
        }
    }
    return $null
}

function Reset-WindSimStaleBuildDir([string]$Preset, [string]$CurrentPrefix) {
    $cached = Get-WindSimCachedDepsPrefix $Preset
    if ($null -eq $cached -or $cached -ceq $CurrentPrefix) {
        return $false
    }
    $buildDir = Join-Path $env:WINDSIM_ROOT "build\$Preset"
    Write-Warning ("build\$Preset was configured for include notes '$cached' but the compiler now " +
        "prints '$CurrentPrefix'. Header changes would not trigger rebuilds; removing the folder.")
    Remove-Item -LiteralPath $buildDir -Recurse -Force
    return $true
}

function Invoke-WindSimConfigure([string]$Preset) {
    # CMake reads the notes of the compiler, which are UTF-8, with the code page of the console.
    # A console of another code page (850 on French Windows) garbles the non-breaking spaces,
    # so the first configuration of a new folder would store a prefix that never matches.
    $before = $null
    try {
        $before = @([Console]::InputEncoding, [Console]::OutputEncoding)
        [Console]::InputEncoding = [Text.UTF8Encoding]::new($false)
        [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    }
    catch [IO.IOException] {
        Write-Verbose 'No console: nothing to set.'
    }
    try {
        & cmake --preset $Preset | Out-Host
        return $LASTEXITCODE
    }
    finally {
        if ($before) {
            try {
                [Console]::InputEncoding = $before[0]
                [Console]::OutputEncoding = $before[1]
            }
            catch [IO.IOException] {
                Write-Verbose 'No console: nothing to restore.'
            }
        }
    }
}

function Test-WindSimHeaderDeps([string]$Preset) {
    $buildDir = Join-Path $env:WINDSIM_ROOT "build\$Preset"
    $obj = 'libwindsim/tests/CMakeFiles/windsim_test_capi_c.dir/test_capi_c.c.obj'
    $deps = & ninja -C $buildDir -t deps $obj 2>$null
    return [bool]($deps | Select-String -SimpleMatch 'windsim/capi/windsim.h' -Quiet)
}
