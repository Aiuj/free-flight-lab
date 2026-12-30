#Requires -Version 5.1
<#
.SYNOPSIS
    Runs the full local CI pipeline for Free Flight Lab (AGENTS.md §5, P0-A4).
.DESCRIPTION
    Checks:
      1. Module dependency rules (core/world never include sports, Unreal, or Python;
         sports never include each other; Unreal includes windsim.h only).
      2. Python lint, format check, and pytest via `uv run`.
      3. C++ clang-format check, CMake build and CTest for all presets
         (`win-debug`, `win-release`, `win-dev`, `win-release-core`).

    When Visual Studio 2026 / MSVC (prerequisite X0) is not installed:
      - By default, reports C++ steps as BLOCKED (X0) and exits with code 2
        so CI never falsely reports full pass.
      - With -AllowMissingToolchain, reports C++ steps as SKIPPED (X0) and exits 0
        if all non-C++ checks pass.
#>
param(
    [switch]$AllowMissingToolchain
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'env.ps1')

function Test-DependencyRule {
    param(
        [Parameter(Mandatory = $true)]
        [string]$RepoRoot
    )

    $violations = New-Object System.Collections.Generic.List[string]
    $includeRegex = '^\s*#\s*include\s*["<]([^">]+)[">]'

    $rules = @(
        @{
            Dir      = 'libwindsim\core'
            Desc     = 'core cannot depend on sports/Unreal/Python'
            Patterns = @(
                '(^|/)sports/',
                'paragliding',
                'drift_point',
                '(^|/)Python\.h$',
                '(^|/)pybind11/',
                '(^|/)CoreMinimal\.h$',
                '(^|/)Engine/',
                '(^|/)UObject/',
                '(^|/)Unreal',
                '(^|/)Modules/ModuleManager\.h$'
            )
        },
        @{
            Dir      = 'libwindsim\world'
            Desc     = 'world cannot depend on sports/Unreal/Python'
            Patterns = @(
                '(^|/)sports/',
                'paragliding',
                'drift_point',
                '(^|/)Python\.h$',
                '(^|/)pybind11/',
                '(^|/)CoreMinimal\.h$',
                '(^|/)Engine/',
                '(^|/)UObject/',
                '(^|/)Unreal',
                '(^|/)Modules/ModuleManager\.h$'
            )
        },
        @{
            Dir      = 'libwindsim\sports\paragliding'
            Desc     = 'paragliding cannot depend on test sports'
            Patterns = @(
                '(^|/)testing/',
                'drift_point'
            )
        },
        @{
            Dir      = 'libwindsim\sports\testing\drift_point'
            Desc     = 'drift_point cannot depend on paragliding'
            Patterns = @(
                '(^|/)paragliding'
            )
        },
        @{
            Dir      = 'unreal\WindSimUE\Source'
            Desc     = 'Unreal must include windsim.h only'
            Patterns = @(
                '(^|/)libwindsim/(core|world|sports)/',
                '(^|/)windsim/(core|world|sports)/'
            )
        }
    )

    $resolvedRoot = (Resolve-Path -LiteralPath $RepoRoot).Path
    foreach ($rule in $rules) {
        $absDir = Join-Path $resolvedRoot $rule.Dir
        if (-not (Test-Path -LiteralPath $absDir)) {
            continue
        }

        $files = Get-ChildItem -LiteralPath $absDir -Recurse -File |
            Where-Object { $_.Extension -in @('.h', '.hpp', '.c', '.cpp') }

        foreach ($file in $files) {
            $relPath = $file.FullName.Substring($resolvedRoot.Length).TrimStart('\', '/')
            $lines = Get-Content -LiteralPath $file.FullName -Encoding UTF8
            $lineNum = 0
            foreach ($line in $lines) {
                $lineNum++
                if ($line -match $includeRegex) {
                    $inc = $Matches[1]
                    foreach ($pat in $rule.Patterns) {
                        if ($inc -match $pat) {
                            $violations.Add("${relPath}:${lineNum}: forbidden include '$inc' ($($rule.Desc))")
                            break
                        }
                    }
                }
            }
        }
    }

    return $violations
}

Push-Location $env:WINDSIM_ROOT
try {
    $hardFailures = New-Object System.Collections.Generic.List[string]
    $cppBlocked = $false

    # 1. Dependency rule check (always runs, even without CMake/MSVC)
    Write-Host '=== [1/4] Dependency-rule check (AGENTS.md §3) ==='
    $violations = @(Test-DependencyRule -RepoRoot $env:WINDSIM_ROOT)
    if ($violations.Count -gt 0) {
        foreach ($v in $violations) {
            Write-Host "  [VIOLATION] $v" -ForegroundColor Red
        }
        $hardFailures.Add("Dependency rule check failed ($($violations.Count) violation(s))")
    }
    else {
        Write-Host '  PASS: No forbidden #include dependencies found.' -ForegroundColor Green
    }

    # 2. Python checks (uv run ruff + pytest)
    Write-Host '=== [2/4] Python lint, format, and tests (uv) ==='
    $pyproject = Join-Path $env:WINDSIM_ROOT 'pyproject.toml'
    if (Test-Path -LiteralPath $pyproject) {
        $uvCmd = Get-Command uv -ErrorAction SilentlyContinue
        if (-not $uvCmd) {
            $hardFailures.Add('uv not found on PATH (see docs/setup/local-setup.md §2.3)')
        }
        else {
            Write-Host '  Running: uv run ruff check'
            & uv run ruff check
            if ($LASTEXITCODE -ne 0) {
                $hardFailures.Add('uv run ruff check failed')
            }

            Write-Host '  Running: uv run ruff format --check'
            & uv run ruff format --check
            if ($LASTEXITCODE -ne 0) {
                $hardFailures.Add('uv run ruff format --check failed')
            }

            Write-Host '  Running: uv run pytest'
            & uv run pytest
            if ($LASTEXITCODE -ne 0) {
                $hardFailures.Add('uv run pytest failed')
            }
        }
    }
    else {
        Write-Host '  SKIP: pyproject.toml not present yet.' -ForegroundColor Yellow
    }

    # 3 & 4. C++ checks (clang-format + CMake presets + CTest)
    Write-Host '=== [3/4] C++ toolchain check (X0) ==='
    . (Join-Path $PSScriptRoot 'dev-env.ps1') -CheckOnly -Quiet

    if ($env:WINDSIM_VS_AVAILABLE -ne '1') {
        $cppBlocked = $true
        $statusWord = if ($AllowMissingToolchain) { 'SKIPPED' } else { 'BLOCKED' }
        Write-Host "  ${statusWord} (X0): Visual Studio 2026 / MSVC / CMake / Ninja / clang-format not installed." -ForegroundColor Yellow
        Write-Host '  C++ format check, preset builds (win-debug, win-release, win-dev, win-release-core), and CTest did not run.' -ForegroundColor Yellow
        Write-Host '  Install X0 following docs/setup/local-setup.md §2.1.' -ForegroundColor Yellow
    }
    else {
        . (Join-Path $PSScriptRoot 'dev-env.ps1') -Quiet

        # clang-format check
        Write-Host '=== [3/4] C++ format check (clang-format) ==='
        $clangFormat = Get-Command clang-format -ErrorAction SilentlyContinue
        if (-not $clangFormat) {
            $hardFailures.Add('clang-format not found in Visual Studio developer environment')
        }
        else {
            $cppFiles = @()
            foreach ($dir in @('libwindsim', 'apps')) {
                $abs = Join-Path $env:WINDSIM_ROOT $dir
                if (Test-Path -LiteralPath $abs) {
                    $cppFiles += Get-ChildItem -LiteralPath $abs -Recurse -File |
                        Where-Object { $_.Extension -in @('.h', '.hpp', '.c', '.cpp') } |
                        Select-Object -ExpandProperty FullName
                }
            }
            if ($cppFiles.Count -gt 0) {
                & clang-format --dry-run --Werror @cppFiles
                if ($LASTEXITCODE -ne 0) {
                    $hardFailures.Add('clang-format check failed')
                }
                else {
                    Write-Host "  PASS: $($cppFiles.Count) C/C++ file(s) formatted cleanly." -ForegroundColor Green
                }
            }
            else {
                Write-Host '  SKIP: No C/C++ source files found yet.' -ForegroundColor Yellow
            }
        }

        # Build & test all presets. win-dev is the library Unreal Development and
        # Editor builds link, so it must not lag behind the presets CI tests.
        Write-Host '=== [4/4] CMake builds and CTest (all presets) ==='
        . (Join-Path $PSScriptRoot 'build-deps.ps1')
        $showIncludesPrefix = Get-WindSimShowIncludesPrefix
        foreach ($preset in @('win-debug', 'win-release', 'win-dev', 'win-release-core')) {
            Write-Host "  --- Preset: $preset ---"
            if (Reset-WindSimStaleBuildDir $preset $showIncludesPrefix) {
                Write-Host "  Reconfiguring $preset from scratch (stale include-note prefix)." -ForegroundColor Yellow
            }
            $configured = Invoke-WindSimConfigure $preset
            if ($configured -ne 0) {
                $hardFailures.Add("CMake configure failed for $preset")
                continue
            }
            & cmake --build --preset $preset
            if ($LASTEXITCODE -ne 0) {
                $hardFailures.Add("CMake build failed for $preset")
                continue
            }
            if (-not (Test-WindSimHeaderDeps $preset)) {
                $hardFailures.Add("Ninja recorded no header dependencies for $preset (header edits would not rebuild)")
            }
            # Run CTest in parallel across available cores. Run the long autopilot
            # route flights once on win-release (already covered on optimised code).
            $ctestArgs = @('--preset', $preset, '--parallel', '4', '--output-on-failure')
            if ($preset -in @('win-debug', 'win-dev')) {
                $ctestArgs += @('--exclude-regex', 'route_flights|lake_tour_flights')
            }
            & ctest @ctestArgs
            if ($LASTEXITCODE -ne 0) {
                $hardFailures.Add("CTest failed for $preset")
            }
        }
    }

    Write-Host ''
    Write-Host '=== CI Summary ==='
    if ($hardFailures.Count -gt 0) {
        foreach ($f in $hardFailures) {
            Write-Host "  [FAIL] $f" -ForegroundColor Red
        }
        exit 1
    }

    if ($cppBlocked) {
        if ($AllowMissingToolchain) {
            Write-Host '  PASS (partial): Dependency-rule and Python checks passed; C++ checks SKIPPED due to -AllowMissingToolchain (X0).' -ForegroundColor Yellow
            exit 0
        }
        else {
            Write-Host '  BLOCKED (X0): Non-C++ checks passed, but C++ checks could not run because Visual Studio 2026 (X0) is not installed.' -ForegroundColor Yellow
            Write-Host '  Re-run with -AllowMissingToolchain to run only dependency-rule + Python checks.' -ForegroundColor Yellow
            exit 2
        }
    }

    Write-Host '  PASS: All CI checks passed.' -ForegroundColor Green
    exit 0
}
finally {
    Pop-Location
}
