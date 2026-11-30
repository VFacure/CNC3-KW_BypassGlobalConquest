<#
.SYNOPSIS
    Assembles the player package dist\BypassGlobalConquest-<version>\ (DLL, ini, README, install script,
    SHA256SUMS.txt) and its zip. A version folder that already exists is never overwritten.
#>
param([string]$ZigPath, [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$version = (Get-Content -LiteralPath (Join-Path $root 'VERSION') -Raw).Trim()
if (-not $SkipBuild) { & (Join-Path $root 'build.ps1') -ZigPath $ZigPath | Out-Null }
$out = Join-Path $root "dist\BypassGlobalConquest-$version"
if (Test-Path -LiteralPath $out) { throw "$out already exists; bump VERSION for a new package." }
New-Item -ItemType Directory -Path $out | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'build\BypassGlobalConquest.dll') -Destination $out
Copy-Item -LiteralPath (Join-Path $root 'kit\BypassGlobalConquest.ini') -Destination $out
Copy-Item -LiteralPath (Join-Path $root 'kit\README-BypassGlobalConquest.txt') -Destination $out
Copy-Item -LiteralPath (Join-Path $root 'install.ps1') -Destination $out
Copy-Item -LiteralPath (Join-Path $root 'LICENSE') -Destination $out
$sums = Get-ChildItem -LiteralPath $out -File | Sort-Object Name | ForEach-Object {
    '{0}  {1}' -f (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLower(), $_.Name }
$sums | Set-Content -LiteralPath (Join-Path $out 'SHA256SUMS.txt') -Encoding ascii
$zip = "$out.zip"
Compress-Archive -Path (Join-Path $out '*') -DestinationPath $zip
$sums
'{0}  {1}' -f (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLower(), (Split-Path $zip -Leaf)
