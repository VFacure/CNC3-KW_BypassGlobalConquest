# Session state

Read this first after a restart. The detailed evidence is in `docs/DESIGN.md`; the addresses are in
`src/kw12_sites.h`.

## Where it stands

- 1.0.0 is built, packaged (`dist\BypassGlobalConquest-1.0.0`, gitignored) and verified offline by `test.ps1`:
  the site check, 2 × 53 plugin checks on the real KW 1.2 image, and a reproducible build.
- Deployment target: `<KW>\RetailExe\1.2\KWEnginePlugins\` through `install.ps1`, run only while `cnc3ep1` is not
  running. `STATUS.json` "deployed" records whether it is done.
- Live test: passed (owner, 2026-11-17: "working perfectly"). GitHub release `v1.0.0` published the same day with
  `BypassGlobalConquest-1.0.0.zip` and `SHA256SUMS`; the downloaded asset hash and its DLL match `dist` and the deployed copy.

## Decisions taken

- **Route C, as a KWEngine plugin.** A data mod is impossible: the APT pause dialog can only call six fixed
  engine handlers. Lua is impossible: it is unreachable from the menu, and the mask resolver needs a script
  context. A plugin rather than a standalone proxy: no free proxy slot is cheap (`d3d9`, `dinput8` and
  `dsound` are taken), and KWEngine gives byte-checked patch/hook and a logic tick.
- **VICTORY takes the RESTART slot.** In a Global Conquest battle RESTART is disabled by the engine, and it sits
  directly above SURRENDER. The game's own button and Yes/No dialog are reused, and no APT is edited.
- **Victory = PLAYER_KILL "<Local Player's Enemies>" semantics** on the next logic tick. The battle then ends
  through the normal victory rules.
- **Skirmish off by default** (`Skirmish=1` to enable), because RESTART is a real button there. The campaign
  and all network games and replays are never offered VICTORY.

## Open

Nothing. The owner's live test confirmed the Global Conquest win and the Esc-screen flow.
