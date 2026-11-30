# Design: a VICTORY button for Kane's Wrath Global Conquest

## The problem

In Global Conquest battles on custom or modded maps, enemy units often spawn out of reach (at the map edge, on
unreachable ground). Fixing the map's spawn points does not cure it, so the battle can never be won and the
campaign stalls. The owner asked for a **VICTORY** button next to **SURRENDER** on the in-game Esc screen that
ends the battle as a win, with Global Conquest recording it as won.

## Route chosen: C (engine plugin), and why A and B were rejected

The routes were tried in the order the brief asked: cheapest first.

**A. Pure data/UI mod: not possible.** The Esc screen is the APT movie `data\aptui\tacticalpausedialog`
(Core\1.0\Apt.big, RefPack-compressed, not overridden by patch1/patch2 or Flaming Resonance). Its buttons are
`Resume, Settings, SaveGame, LoadGame, Restart, ExitMission`, and each sends an FSCommand to the engine class
`InGameUI::Gadget::TacticalPauseDialog`. The engine registers handlers only for those names
(`OnResumeClicked`, `OnOptionsClicked`, `OnSaveClicked`, `OnLoadClicked`, `OnRestartClicked`,
`OnExitMissionClicked`). No existing callback ends a battle as a win, so a new APT button would have
nothing to call. Adding a seventh button would also need a rebuilt APT binary: a relocatable memory image,
with no verified authoring path in this workspace.

**B. Lua: not reachable from the menu.** KW's Lua layer (`ExecuteAction`, `Object*` functions) runs only from
object events and map scripts. Nothing on the pause screen can call it. Calling `ExecuteAction("PLAYER_KILL",
"<Local Player's Enemies>")` from outside a script would also fail: the player-mask resolver
(`0x6118E8`) first asks the script engine for the "current script player" (`ScriptEngine+0x1D9D4`). It returns
an empty mask when no script is running, so nothing would die.

**C. Engine plugin (taken).** The owner expected a DLL mod like the Minimap Rotator. Kane's Wrath already
carries the owner's KWEngine (`RetailExe\1.2\d3d9.dll`, hash-gated installer, byte-exact uninstall). KWEngine
loads plugins from `RetailExe\1.2\KWEnginePlugins` (`[Plugins] Enabled=1` on the owner's install) and gives
them byte-checked `patch`/`hook` calls and a logic-tick callback. A plugin needs no new proxy DLL slot:
`d3d9`, `dinput8` and `dsound` are taken, and the free imports (`winmm`, `d3dx9_29`) would need hundreds of
forwarded exports. Its uninstall is deleting one file, and it reuses KWEngine's MinHook instance, so it
cannot collide with KWEngine's own hooks. It also replaces no game file and loads under the stock game and
any mod.

## Where the button comes from

In a Global Conquest battle `GameLogic+0x128 == 1`. There the pause dialog labels its exit button
`APT:Forfeit` ("SURRENDER") (`0x98BA22`). It also **disables RESTART**, because `isRestartAllowed()` (`0x973C41`)
requires `GameLogic+0x128 == 2`. So in exactly the place the owner wants, directly above SURRENDER, sits a
greyed-out button the engine never uses in Global Conquest. The plugin turns that button into VICTORY. It is
the game's own button and confirmation dialog, so the look is native and nothing on the screen moves.

1. **Enable it.** A hook on `isRestartAllowed` returns true while VICTORY is offered. The pause-menu owner's
   constructor passes that to the dialog as `restartEnabled`, so the APT `DisableRestart` call is skipped, and
   the dialog's restart handler (`0x98B3E0`) forwards the click to the owner (`vtable+0x14`).
2. **Label it.** The dialog sets each label through `GameTextManager::fetch` (vtable `0xA336E4` slot `+0x40`).
   While VICTORY is offered, the plugin's replacement returns its own strings for three labels:
   `GUI:TacticalPauseDialogRestartButton` (VICTORY), `GUI:RestartMission` (VICTORY?) and
   `GUI:AreYouSureYouWantToRestartMessage` (the confirmation text). Every other label goes to the original.
   The strings are permanent engine `UnicodeString` objects. Their header is reference count `[-8]`, length
   `[-4]` and capacity `[-2]`, as read from the string code at `0x452F3D`/`0x4535F6`. The reference count
   never reaches zero, so the engine never frees them or edits them in place.
3. **Confirm it.** The owner's `onRestartClicked` (`0x97403A`, vtable `0xADB3C0` slot 5) builds the game's
   Yes/No dialog (`YesNoDialog.swf`) with the callback stored at `owner+0x28`. The plugin's slot-5
   replacement puts its own callback there for the duration of the call, then restores the original. The
   dialog then calls `callback->vfunc[1](yes)` (`0x973FD3`). After the dialog closes, the engine closes the
   pause menu and resumes the game through its own path (`0x973D71` and then `0x98B639`).
4. **Win.** "Yes" only sets a pending flag. On the next logic tick (KWEngine callback, inside the simulation
   step, so never while paused) the plugin does exactly what the map-script action `PLAYER_KILL "<Local
   Player's Enemies>"` does (`ScriptActions` `0x61502C` with the token resolution at `0x611A08`):
   `PlayerList::getPlayersWithRelationship(localIndex, 4 /*enemies*/, 0)` (`0x57DDFB`; flag 4 = enemies,
   8 = neutral, 2 = allies, read from `0x57DE88`), then `Player::killPlayer()` (`0x57FF77`) for each player
   in the mask (`0x570769`). `killPlayer` marks the player dead and deals every one of its structures and
   units lethal damage. That includes the unreachable ones. The battle then ends through the game's normal
   victory rules, as if the player had destroyed everything, so Global Conquest receives an ordinary won
   battle. No special "victory" path is forced. Neutral players (civilians) are spared.

## When VICTORY is offered

| Situation | GameLogic +0x120 / +0x128 | Offered |
|---|---|---|
| Global Conquest battle | 0 or 2 / 1 | yes (`GlobalConquest=1`, default) |
| Offline skirmish (every opponent is an AI) | 2 / not 1 | only with `Skirmish=1` (RESTART is real there) |
| Campaign mission | 0 / not 1 | never |
| LAN, online | 1, 5 | never |
| Replay, recorder playing back | 3, or recorder +0x18 == 1 | never |
| Shell, no game | 4, 6 | never |

Multiplayer is excluded by the engine's own `isInMultiplayerGame` test (`+0x120` is 1 or 5, at `0x4563E5`).
The plugin also accepts only modes 0 and 2. An offline game cannot contain another human, so whatever is
offered is single-player against the AI. The check runs at every point of use: menu, label, click,
confirmation and tick. A pending victory is dropped if the game changed or stopped qualifying before the
tick.

## Safety

- **Identity.** No file hash is checked (since 1.0.1): every KW 1.2 copy (retail, The First Decade, Origin/EA App,
  Steam) holds the same engine code, and the gates below check that code. On any other build they do not match and
  the plugin declines, with the first differing gate in `KWEngine.log`.
- **Gates.** 17 read-only byte gates cover every offset, flag value and calling convention the plugin relies
  on (`src/kw12_sites.h`). Any difference and it declines before writing anything. KWEngine's `patch`/`hook`
  check the bytes again.
- **Init order.** The two pointer patches go first and can be undone. Once the hook and the tick callback
  exist, the DLL stays loaded: a later failure leaves it inert rather than unloaded under a live callback.
- **Switches.** `Enabled=0` in `BypassGlobalConquest.ini`, `[Plugins] Enabled=0` in `KWEngine.ini`, or
  deleting the DLL.
- **Determinism.** It changes the simulation, but only in games that have no other machine to stay in sync
  with: never online, LAN or replay. A replay recorded from a game where VICTORY was used will not reproduce
  the victory, since the kill is not a recorded command. This only matters for watching that replay.

## Risks, and what only a live game can prove

- How Global Conquest's results screen treats a battle won through `killPlayer`. Map scripts use the same
  routine to defeat players. Global Conquest normally ends a battle on its normal victory condition: all enemy
  units and structures destroyed. The code supports "won", but only a live battle proves it.
- `killPlayer` has a branch for AI players in an AI "takeover" pairing (`AIPlayer+0x390 != -1`). There it only
  flags the player dead and does not kill its objects (`0x57FF8E`). An ordinary 1v1 Global Conquest battle
  has no such pairing. If a battle did not end, that branch is the first suspect.
- A mod that ships its own `tacticalpausedialog` APT without a button named `Restart` would show no VICTORY
  button. Flaming Resonance and Resonance use the stock dialog.
