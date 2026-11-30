# Building

Requirements: Windows, PowerShell 7, Python 3 (for the site check), and Zig 0.13.0. Pass Zig with `-ZigPath`
or `ZIG_EXE`, or put it on PATH. If none is given, the scripts use the copy in
`..\Minimap_Rotator\tools\compiler\zig-windows-x86_64-0.13.0` (read-only).

For the tests, copy the Kane's Wrath 1.2 executable to `sandbox\exe\cnc3ep1.dat`. It is gitignored: never
commit game files.

```powershell
Copy-Item "D:\SteamLibrary\steamapps\common\Command and Conquer 3 - Kane's Wrath\RetailExe\1.2\cnc3ep1.dat" sandbox\exe\
.\build.ps1      # build\BypassGlobalConquest.dll and build\test_plugin.exe
.\test.ps1       # reproducible-build check, site check, plugin test (default ini and Skirmish=1)
.\package.ps1    # dist\BypassGlobalConquest-<VERSION>\ and .zip, with SHA256SUMS.txt
.\install.ps1    # deploy into the game (game closed); -Uninstall to remove
```

| Path | What |
|---|---|
| `src\bgc.c` | the plugin |
| `src\kw12_sites.h` | every KW 1.2 address, field offset and byte gate the plugin uses |
| `src\twengine_plugin.h` | the KWEngine plugin API (copied from the KWEngine 1.0.0 SDK) |
| `tests\test_plugin.c` | maps the real KW image at its own address and drives the plugin through the engine's vtable slots |
| `tools\verify_sites.py` | checks `kw12_sites.h` against the executable: gates, slots, strings, return conventions |
| `kit\` | what the package ships beside the DLL (ini, player README) |

The build is reproducible: `test.ps1` builds twice and compares the DLL hash. The DLL depends on no CRT
beyond what Zig's MinGW target links statically, and on no game file at build time.
