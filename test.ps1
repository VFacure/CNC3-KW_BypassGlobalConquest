<#
.SYNOPSIS
    Offline validation: site check against the KW 1.2 executable, the plugin test (default settings and
    Skirmish=1), and a reproducibility check (two builds give the same DLL bytes).
.DESCRIPTION
    Needs sandbox\exe\cnc3ep1.dat (gitignored; copy it from <KW>\RetailExe\1.2) or -GameExecutable.
    Nothing here starts the game or touches the game folder.
#>
param([string]$ZigPath, [string]$GameExecutable, [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not $GameExecutable) { $GameExecutable = Join-Path $root 'sandbox\exe\cnc3ep1.dat' }
if (-not (Test-Path -LiteralPath $GameExecutable)) { throw "KW 1.2 executable not found: $GameExecutable" }
$dll = Join-Path $root 'build\BypassGlobalConquest.dll'
$failed = 0

if (-not $SkipBuild) {
    & (Join-Path $root 'build.ps1') -ZigPath $ZigPath | Out-Null
    $first = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
    & (Join-Path $root 'build.ps1') -ZigPath $ZigPath | Out-Null
    $second = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
    if ($first -ne $second) { Write-Host "FAIL reproducible build ($first vs $second)"; $failed++ } else { Write-Host "ok    reproducible build $($first.ToLower())" }
}

& python -I (Join-Path $root 'tools\verify_sites.py') $GameExecutable
if ($LASTEXITCODE -ne 0) { $failed++ }

$test = Join-Path $root 'build\test_plugin.exe'
& $test $GameExecutable $dll | Select-Object -Last 1
if ($LASTEXITCODE -ne 0) { $failed++ }
& $test $GameExecutable $dll skirmish | Select-Object -Last 1
if ($LASTEXITCODE -ne 0) { $failed++ }

if ($failed) { throw "$failed test step(s) failed" }
Write-Host 'ALL PASS'
