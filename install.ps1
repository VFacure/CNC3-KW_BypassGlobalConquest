<#
.SYNOPSIS
    Installs or removes BypassGlobalConquest (a KWEngine plugin) in a Kane's Wrath 1.2 installation.
.DESCRIPTION
    Install: copies BypassGlobalConquest.dll and BypassGlobalConquest.ini into
    <KW>\RetailExe\1.2\KWEnginePlugins, after checking that Kane's Wrath is closed, that KWEngine is installed
    with [Plugins] Enabled=1, and backing up any older copy of those two files beside them
    (*.bak-<timestamp>). It verifies the copied files' SHA-256 and writes BypassGlobalConquest.install.txt.
    Uninstall (-Uninstall): removes exactly the two files it installed (only if their hashes still match the
    install record, unless -Force), and the record. Nothing else in the game folder is touched.
.EXAMPLE
    .\install.ps1 -GameDir "D:\SteamLibrary\steamapps\common\Command and Conquer 3 - Kane's Wrath"
    .\install.ps1 -GameDir "..." -Uninstall
#>
param(
    [string]$GameDir = "D:\SteamLibrary\steamapps\common\Command and Conquer 3 - Kane's Wrath",
    [string]$SourceDir,
    [switch]$Uninstall,
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
$exeDir = Join-Path $GameDir 'RetailExe\1.2'
$pluginDir = Join-Path $exeDir 'KWEnginePlugins'
$record = Join-Path $pluginDir 'BypassGlobalConquest.install.txt'
$files = @('BypassGlobalConquest.dll', 'BypassGlobalConquest.ini')

if (Get-Process -Name 'cnc3ep1' -ErrorAction SilentlyContinue) { throw "Kane's Wrath is running. Close it first." }
if (-not (Test-Path -LiteralPath (Join-Path $exeDir 'cnc3ep1.dat'))) { throw "No KW 1.2 executable in $exeDir" }

if ($Uninstall) {
    if (-not (Test-Path -LiteralPath $record)) { throw "Not installed (no $record)." }
    $want = @{}
    Get-Content -LiteralPath $record | Where-Object { $_ -match '^file (\S+) ([0-9a-f]{64})$' } | ForEach-Object { $want[$Matches[1]] = $Matches[2] }
    foreach ($f in $files) {
        $p = Join-Path $pluginDir $f
        if (-not (Test-Path -LiteralPath $p)) { continue }
        $h = (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLower()
        if ($want[$f] -and $h -ne $want[$f] -and -not $Force) { throw "$f was changed since it was installed ($h); use -Force to remove it anyway." }
        Remove-Item -LiteralPath $p
        "removed $p"
    }
    Remove-Item -LiteralPath $record
    if (-not (Get-ChildItem -LiteralPath $pluginDir -Force)) { Remove-Item -LiteralPath $pluginDir; "removed empty $pluginDir" }
    'BypassGlobalConquest uninstalled.'
    return
}

if (-not $SourceDir) {
    $SourceDir = $PSScriptRoot
    if (-not (Test-Path -LiteralPath (Join-Path $SourceDir 'BypassGlobalConquest.dll'))) {
        $SourceDir = Join-Path $PSScriptRoot 'build'
        if (-not (Test-Path -LiteralPath (Join-Path $SourceDir 'BypassGlobalConquest.ini'))) {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'kit\BypassGlobalConquest.ini') -Destination $SourceDir
        }
    }
}
$ini = Join-Path $exeDir 'KWEngine.ini'
if (-not (Test-Path -LiteralPath (Join-Path $exeDir 'KWEngine.install.txt')) -or -not (Test-Path -LiteralPath $ini)) {
    throw 'KWEngine is not installed in this game folder. Install KWEngine 1.0.0 first (BypassGlobalConquest is a KWEngine plugin).'
}
$section = ''; $plugins = $null
foreach ($line in Get-Content -LiteralPath $ini) {
    if ($line -match '^\s*\[(.+)\]') { $section = $Matches[1]; continue }
    if ($section -eq 'Plugins' -and $line -match '^\s*Enabled\s*=\s*(\d+)') { $plugins = [int]$Matches[1] }
}
if ($plugins -ne 1) { Write-Warning 'KWEngine.ini has [Plugins] Enabled not equal to 1: set it to 1 or the plugin will not load.' }

New-Item -ItemType Directory -Path $pluginDir -Force | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$lines = @("# BypassGlobalConquest install record. Uninstall with install.ps1 -Uninstall. Do not edit.", "installed $stamp")
foreach ($f in $files) {
    $src = Join-Path $SourceDir $f
    if (-not (Test-Path -LiteralPath $src)) { throw "Missing $src" }
    $dst = Join-Path $pluginDir $f
    if (Test-Path -LiteralPath $dst) {
        if ($f -like '*.ini') { "keeping your existing $f (settings preserved)"; $lines += "file $f $((Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash.ToLower())"; continue }
        Copy-Item -LiteralPath $dst -Destination "$dst.bak-$stamp"
        "backed up $dst -> $dst.bak-$stamp"
    }
    Copy-Item -LiteralPath $src -Destination $dst -Force
    $hs = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash.ToLower()
    $hd = (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash.ToLower()
    if ($hs -ne $hd) { throw "Copy of $f did not verify." }
    "installed $dst  $hd"
    $lines += "file $f $hd"
}
$lines | Set-Content -LiteralPath $record -Encoding ascii
'BypassGlobalConquest installed. Start Kane''s Wrath; KWEngine.log should list "plugin BypassGlobalConquest.dll: loaded".'
