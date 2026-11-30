function Get-ZigCompiler([string]$ZigPath) {
    if (-not $ZigPath) { $ZigPath = $env:ZIG_EXE }
    if (-not $ZigPath) {
        $command = Get-Command zig -ErrorAction SilentlyContinue
        if ($command) { $ZigPath = $command.Source }
    }
    if (-not $ZigPath) {
        $shared = Join-Path $PSScriptRoot '..\..\Minimap_Rotator\tools\compiler\zig-windows-x86_64-0.13.0\zig.exe'
        if (Test-Path -LiteralPath $shared) { $ZigPath = $shared }
    }
    if (-not $ZigPath -or -not (Test-Path -LiteralPath $ZigPath)) {
        throw 'Install Zig 0.13.0 and pass -ZigPath, set ZIG_EXE, or add zig to PATH.'
    }
    $version = & $ZigPath version
    if ($LASTEXITCODE -ne 0 -or $version -ne '0.13.0') { throw 'Zig 0.13.0 is required.' }
    return (Resolve-Path -LiteralPath $ZigPath).Path
}
$CompileFlags = @('-target', 'x86-windows-gnu', '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2')
