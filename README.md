# Bypass Global Conquest: a VICTORY button for Kane's Wrath

**No more Global Conquest battles you can never finish.**

Some custom maps spawn enemy units where you can't reach them, and the battle never ends. Your campaign is stuck. This
mod adds a **VICTORY** button to the Esc screen of Global Conquest battles, right above SURRENDER. Confirm it, every
enemy force on the map is destroyed, and the battle ends as your win. Global Conquest goes on.

<!-- Screenshot: the Esc screen of a Global Conquest battle, with VICTORY above SURRENDER. -->

## What you get

- **VICTORY, one click away.** A new button on the Esc screen of Global Conquest battles, using the game's own button
  and its Yes/No confirmation, so nothing fires by accident.
- **SURRENDER stays exactly as it was.**
- **Fair play kept.** Single player only: the button never appears in LAN or online games, replays or the campaign.
- **Skirmish too, if you want it.** Turn it on for offline skirmish against the AI with one setting (off by default).
- **Works with your mods.** It replaces no game file and adds no `.big`. It runs with the stock game and with any mod,
  Flaming Resonance included.
- **Your words.** The button and confirmation text can be changed in the settings file.

Play-tested on Kane's Wrath 1.2: working.

## Install

You need **Kane's Wrath 1.2** with **KWEngine 1.0.0** installed, and `[Plugins] Enabled=1` in
`RetailExe\1.2\KWEngine.ini`.

1. Close Kane's Wrath.
2. Download the ZIP from [Releases](https://github.com/VFacure/CNC3-KW_BypassGlobalConquest/releases/latest) and unzip
   it.
3. In PowerShell, run:
   ```powershell
   .\install.ps1 -GameDir "<your Kane's Wrath folder>"
   ```
   It copies `BypassGlobalConquest.dll` and `BypassGlobalConquest.ini` into `RetailExe\1.2\KWEnginePlugins` and checks
   them.
4. Start the game. `KWEngine.log` shows `plugin BypassGlobalConquest.dll: loaded`.

**Uninstall:** close the game and run `.\install.ps1 -Uninstall`, or delete the two files. Nothing else was changed.

## Settings (`BypassGlobalConquest.ini`)

| Key | Default | Meaning |
|---|---|---|
| `[General] Enabled` | 1 | 0 = install nothing |
| `[Modes] GlobalConquest` | 1 | VICTORY in Global Conquest battles |
| `[Modes] Skirmish` | 0 | VICTORY instead of RESTART in offline skirmish |
| `[Text] Button`, `ConfirmTitle`, `ConfirmText` | English | what the button and confirmation say (`\n` = new line) |

## Compatibility

- **Kane's Wrath 1.2** (`RetailExe\1.2\cnc3ep1.dat`), from any store: retail, The First Decade, Origin/EA App or
  Steam. No file hash is checked; the plugin checks the engine code itself. On another build (such as 1.3, the 2025
  update, which mods do not use) it stays off and says so in `KWEngine.log`. Tiberium Wars is not affected.
- Needs KWEngine 1.0.0 with plugins enabled.

## Credits

- Command & Conquer 3 is a trademark of Electronic Arts. This mod is not affiliated with or endorsed by EA.

---

## For modders / building from source

It is a **KWEngine plugin**: one small DLL in `RetailExe\1.2\KWEnginePlugins`. How it works, and why it is a plugin
rather than a data mod: [docs/DESIGN.md](docs/DESIGN.md). The live test: [docs/TESTING.md](docs/TESTING.md). Building:
[BUILDING.md](BUILDING.md).

Released as [v1.0.0](https://github.com/VFacure/CNC3-KW_BypassGlobalConquest/releases/tag/v1.0.0). Verified offline
(the site check against the KW 1.2 executable, and the plugin test on the real engine image, 2 × 53 checks) and
play-tested live on 2026-11-17. See `STATUS.json`.

MIT licence (`LICENSE`). No game files or third-party binaries are in this repository.
