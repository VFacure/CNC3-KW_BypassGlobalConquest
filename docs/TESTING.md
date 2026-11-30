# Live test (the owner's)

Nothing below can be run by an agent. The offline checks (`test.ps1`) prove the plugin installs on the KW 1.2
image, reads the right engine fields, puts its strings and callback in the right slots, and calls the right
engine functions with the right conventions. They do not prove what the game does on screen.

## 0. Before you start

1. `RetailExe\1.2\KWEnginePlugins\BypassGlobalConquest.dll` and `.ini` are present (deployed by the agent;
   otherwise run `install.ps1` with the game closed).
2. `RetailExe\1.2\KWEngine.ini` has `[Plugins] Enabled=1`.
3. Start Kane's Wrath, then open `RetailExe\1.2\KWEngine.log`. It must contain:
   - `plugin BypassGlobalConquest.dll: loaded`
   - `plugin: BypassGlobalConquest: installed (GlobalConquest=1, Skirmish=0)`

   If it says `not installed`, the line before says why. Send that line.

## 1. Global Conquest, custom map (the case that matters)

1. Start or load a Global Conquest campaign and enter a battle, ideally one on a map where the enemy gets stuck.
2. Press **Esc**. The menu shows **VICTORY** (where the greyed-out RESTART was) directly above **SURRENDER**.
   Nothing else moved, and SURRENDER is unchanged.
3. Press **VICTORY**. A Yes/No box titled **VICTORY?** asks you to confirm. Press **No**: nothing happens.
4. Press **Esc**, **VICTORY**, then **Yes**. The menu closes and the game resumes. Within a moment every enemy
   structure and unit dies, including the unreachable ones, and the battle ends as a **victory**.
5. Back on the Global Conquest map, the battle counts as **won**: the territory is captured, and no
   retreat or loss is recorded.
6. In `KWEngine.log`: `VICTORY confirmed ...`, then `VICTORY - local player N, enemy players mask ...`,
   `killPlayer(player ...)` and `VICTORY executed ...`.

Also check: SURRENDER in a Global Conquest battle still works exactly as before.

## 2. Skirmish against the AI

1. By default, a skirmish shows the normal **RESTART** (it is a real button there). Check that it still restarts.
2. Optional: set `Skirmish=1` in `KWEnginePlugins\BypassGlobalConquest.ini`, then restart the game. In a
   skirmish against AI opponents, VICTORY replaces RESTART: press it, confirm, and the AI enemies die and you
   win. AI allies and neutral civilians survive. Set it back to `Skirmish=0` afterwards if you want RESTART.

## 3. With Flaming Resonance

Repeat test 1 (and 2 if you like) with the game started on `Flaming_Resonance.skudef`. Flaming Resonance does
not replace the pause dialog, so the result should be identical.

## 4. Where it must not appear

- Campaign mission: RESTART is unchanged.
- LAN or online game: RESTART/EXIT are unchanged, and the log shows `VICTORY network game`.
- Watching a replay: unchanged.

## 5. Switching it off

`Enabled=0` in `BypassGlobalConquest.ini` (then restart the game), or uninstall:
`install.ps1 -Uninstall` with the game closed.

## If something goes wrong

| What you see | Most likely cause | Send |
|---|---|---|
| No VICTORY button in a Global Conquest battle | the plugin did not load, or this battle is not a Global Conquest battle to the engine | the KWEngine.log lines with `BypassGlobalConquest` |
| VICTORY confirmed, menu stays open | the engine did not close the menu after the confirmation | press RESUME; the victory runs when the game resumes. Report it |
| Enemies die but the battle does not end | an enemy object that `killPlayer` does not destroy, or an AI takeover pairing (see DESIGN.md "Risks") | log lines, and what is still alive |
| The battle ends, but Global Conquest records it wrongly | GC reads the result differently from a normal annihilation win | the log, and what the GC screen showed |

The cheapest decisive experiment, if the battle does not end, is a stock KW skirmish with `Skirmish=1`. If
VICTORY ends that skirmish, killing the enemies works, and the problem is specific to Global Conquest.
