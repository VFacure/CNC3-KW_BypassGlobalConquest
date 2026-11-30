<#
.SYNOPSIS
    Builds build\BypassGlobalConquest.dll (the KWEngine plugin) and build\test_plugin.exe (the offline test).
.DESCRIPTION
    Needs Zig 0.13.0: -ZigPath, or env ZIG_EXE, or zig on PATH, or the copy in
    ..\Minimap_Rotator\tools\compiler\zig-windows-x86_64-0.13.0\zig.exe (read only, never modified).
    The build is reproducible: same source and compiler, same DLL bytes (stripped; tools\normalize_pe.py zeroes
    the link timestamp).
#>
param([string]$ZigPath)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'tools\common.ps1')
$zig = Get-ZigCompiler $ZigPath
$build = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Path $build -Force | Out-Null
$src = Join-Path $PSScriptRoot 'src'

$dll = Join-Path $build 'BypassGlobalConquest.dll'
& $zig cc @CompileFlags -shared -s -I $src (Join-Path $src 'bgc.c') -o $dll
if ($LASTEXITCODE -ne 0) { throw 'Plugin build failed.' }
& python -I (Join-Path $PSScriptRoot 'tools\normalize_pe.py') $dll
if ($LASTEXITCODE -ne 0) { throw 'PE normalization failed.' }
Remove-Item -LiteralPath (Join-Path $build 'BypassGlobalConquest.lib'), (Join-Path $build 'BypassGlobalConquest.pdb') -ErrorAction SilentlyContinue

$test = Join-Path $build 'test_plugin.exe'
& $zig cc @CompileFlags -I $src (Join-Path $PSScriptRoot 'tests\test_plugin.c') -o $test '-Wl,--image-base=0x30000000' '-Wl,--no-dynamicbase' '-Wl,--stack,0x100000'
if ($LASTEXITCODE -ne 0) { throw 'Test build failed.' }
Remove-Item -LiteralPath (Join-Path $build 'test_plugin.pdb') -ErrorAction SilentlyContinue

Get-FileHash -LiteralPath $dll -Algorithm SHA256 | ForEach-Object { "{0}  {1}" -f $_.Hash.ToLower(), (Split-Path $_.Path -Leaf) }
