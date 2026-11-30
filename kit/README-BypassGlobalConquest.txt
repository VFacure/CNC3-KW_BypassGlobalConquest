BypassGlobalConquest 1.0.1 - Command & Conquer 3: Kane's Wrath 1.2 (any store: retail, The First Decade, Origin/EA App, Steam)
====================================================================
Adds a VICTORY button to the Esc screen of Global Conquest battles, directly above SURRENDER (in the place
of the RESTART button, which is greyed out in Global Conquest). Press it and confirm: every enemy structure and
unit on the map is destroyed, and the battle ends as a win. This is for Global Conquest battles on custom maps
where enemies spawn out of reach and cannot be beaten.

Requires: KWEngine 1.0.0 installed, with [Plugins] Enabled=1 in RetailExe\1.2\KWEngine.ini.

Install (game closed): run install.ps1, or copy BypassGlobalConquest.dll and BypassGlobalConquest.ini into
  <Kane's Wrath>\RetailExe\1.2\KWEnginePlugins\
Check: after starting the game, RetailExe\1.2\KWEngine.log says "plugin BypassGlobalConquest.dll: loaded".
Remove: install.ps1 -Uninstall, or delete the two files.

Never offered in LAN or online games, replays or the campaign. Offline skirmish against the AI: set Skirmish=1
in BypassGlobalConquest.ini (VICTORY then replaces RESTART there). Works with the stock game and with mods.
Replaces no game file. MIT licence.
