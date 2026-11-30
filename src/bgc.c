/* BypassGlobalConquest: a KWEngine plugin for Command & Conquer 3: Kane's Wrath 1.2.

   In a Global Conquest battle the pause (Esc) menu shows SURRENDER and a greyed-out RESTART button directly
   above it. This plugin turns that dead RESTART slot into VICTORY: same menu, same button style, the game's
   own Yes/No confirmation. Confirming it resumes the game and, on the next logic tick, does exactly what the
   map-script action PLAYER_KILL "<Local Player's Enemies>" does: Player::killPlayer() on every player that
   is an enemy of the local player. The battle then ends through the game's normal victory rules, so Global
   Conquest records it as a battle the player won.

   Never offered in LAN or online games, never in replays, never in the campaign. Skirmish (offline, so
   every opponent is an AI) is off by default because there RESTART is a real button; Skirmish=1 in the ini
   turns RESTART into VICTORY there too.

   What it changes in memory (all byte-checked through KWEngine; any mismatch and the plugin declines):
     - hook   isRestartAllowed (0x973C41): true while VICTORY is offered, so the RESTART slot is enabled;
     - vtable PauseMenuOwner slot 5 (onRestartClicked): while VICTORY is offered, the confirmation is built
              with this plugin's callback instead of the restart callback;
     - vtable GameTextManager::fetch: while VICTORY is offered, the three restart strings of the pause menu
              read VICTORY instead;
     - logic-tick callback (KWEngine): runs the pending victory inside the simulation step.
   Nothing is written to any game file. Delete the DLL (or set Enabled=0) to remove it. */
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <stddef.h>
#include "twengine_plugin.h"
#include "kw12_sites.h"

#define BGC_VERSION "1.0.0"

static const TWE_Api *g;

/* ---------------------------------------------------------------- settings */
static struct {
    int enabled, gc, skirmish;
} cfg = { 1, 1, 0 };

/* The engine's UnicodeString: a pointer to the characters, with a header just before them:
   [-8] int reference count, [-4] uint16 length, [-2] uint16 capacity. These are permanent strings with a
   reference count no amount of copying can bring to zero, so the engine never frees or edits them in place
   (it copies a string before it changes one whose count is not 1). */
typedef struct { volatile LONG refs; uint16_t len, cap; wchar_t text[256]; } StaticUStr;
typedef struct { StaticUStr s; const wchar_t *handle; } UStr;
static UStr txt_button, txt_title, txt_body;

static void ustr_set(UStr *u, const wchar_t *w) {
    size_t n = wcslen(w);
    if (n > 255) n = 255;
    memcpy(u->s.text, w, n * sizeof(wchar_t));
    u->s.text[n] = 0;
    u->s.refs = 0x3FFFFFFF;
    u->s.len = (uint16_t)n;
    u->s.cap = (uint16_t)(n + 1);
    u->handle = u->s.text;
}

/* "\n" in the ini text becomes a line break. */
static void unescape(wchar_t *s) {
    wchar_t *r = s, *w = s;
    while (*r) {
        if (r[0] == L'\\' && r[1] == L'n') { *w++ = L'\n'; r += 2; }
        else *w++ = *r++;
    }
    *w = 0;
}

static void load_settings(void) {
    wchar_t ini[MAX_PATH], buf[512];
    HMODULE self = NULL;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)(void *)load_settings, &self);
    DWORD n = GetModuleFileNameW(self, ini, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) ini[0] = 0;
    else {
        wchar_t *dot = wcsrchr(ini, L'.');
        if (dot && (size_t)(dot - ini) + 5 < MAX_PATH) wcscpy(dot, L".ini");
        else ini[0] = 0;
    }
    if (ini[0]) {
        cfg.enabled  = GetPrivateProfileIntW(L"General", L"Enabled", 1, ini) != 0;
        cfg.gc       = GetPrivateProfileIntW(L"Modes", L"GlobalConquest", 1, ini) != 0;
        cfg.skirmish = GetPrivateProfileIntW(L"Modes", L"Skirmish", 0, ini) != 0;
    }
    GetPrivateProfileStringW(L"Text", L"Button", L"VICTORY", buf, 512, ini[0] ? ini : NULL);
    unescape(buf); ustr_set(&txt_button, buf[0] ? buf : L"VICTORY");
    GetPrivateProfileStringW(L"Text", L"ConfirmTitle", L"VICTORY?", buf, 512, ini[0] ? ini : NULL);
    unescape(buf); ustr_set(&txt_title, buf[0] ? buf : L"VICTORY?");
    GetPrivateProfileStringW(L"Text", L"ConfirmText",
        L"Are you sure you want to claim victory?\\nEvery enemy force on this map will be destroyed and the battle will be won.",
        buf, 512, ini[0] ? ini : NULL);
    unescape(buf); ustr_set(&txt_body, buf[0] ? buf : L"Are you sure you want to claim victory?");
}

/* ---------------------------------------------------------------- engine access */
#define RD32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define RDPTR(addr) ((uint8_t *)(uintptr_t)RD32(addr))

typedef uint32_t (__fastcall *GetPlayersWithRelFn)(void *player_list, void *edx, int index, int flags, int use_other);
typedef void *(__fastcall *PlayerFromMaskFn)(void *player_list, void *edx, uint32_t *mask);
typedef void (__fastcall *KillPlayerFn)(void *player, void *edx);
typedef void (__fastcall *OwnerOnRestartFn)(void *owner, void *edx);
typedef const void *(__fastcall *FetchFn)(void *self, void *edx, const char *label, char *exists);
typedef char (__cdecl *AllowedFn)(void);

static AllowedFn orig_allowed;
static const OwnerOnRestartFn orig_on_restart = (OwnerOnRestartFn)(uintptr_t)KW_OWNER_ON_RESTART;
static const FetchFn orig_fetch = (FetchFn)(uintptr_t)KW_GAMETEXT_FETCH;

/* Why VICTORY is or is not offered right now; 0 = offered. */
enum { OK = 0, NO_GAME, NETWORK, OTHER_MODE, REPLAY, NOT_ENABLED, NO_LOCAL_PLAYER };
static const char *const why_text[] = { "offered", "no game", "network game", "not single player/skirmish",
                                         "replay", "mode switched off in the ini", "no local player" };

static int victory_state(int *mode_out, int *kind_out) {
    uint8_t *gl = RDPTR(KW_THE_GAME_LOGIC);
    if (mode_out) *mode_out = -1;
    if (kind_out) *kind_out = -1;
    if (!cfg.enabled) return NOT_ENABLED;
    if (!gl) return NO_GAME;
    int mode = *(volatile int *)(gl + GL_GAME_MODE), kind = *(volatile int *)(gl + GL_BATTLE_KIND);
    if (mode_out) *mode_out = mode;
    if (kind_out) *kind_out = kind;
    if (mode == 1 || mode == 5) return NETWORK;
    if (mode != 0 && mode != 2) return OTHER_MODE;
    uint8_t *rec = RDPTR(KW_THE_RECORDER);
    if (rec && *(volatile int *)(rec + REC_MODE) == 1) return REPLAY;
    uint8_t *pl = RDPTR(KW_THE_PLAYER_LIST);
    if (!pl || !*(void *volatile *)(pl + PL_LOCAL_PLAYER)) return NO_LOCAL_PLAYER;
    if (kind == 1) return cfg.gc ? OK : NOT_ENABLED;
    if (mode == 2) return cfg.skirmish ? OK : NOT_ENABLED;
    return OTHER_MODE;   /* campaign mission */
}
static int victory_offered(void) { return victory_state(NULL, NULL) == OK; }

/* ---------------------------------------------------------------- the victory itself */
static volatile LONG pending;        /* set by the confirmation, consumed by the next logic tick */
static void *pending_game_logic;
static uint32_t pending_frame;       /* logic frame at the confirmation; the counter restarts with every new map */

/* Same as the script action PLAYER_KILL "<Local Player's Enemies>" (ScriptActions 0x61502C): resolve the
   local player's enemies to a player mask, then killPlayer() each of them. */
static int kill_enemies_of_local_player(void) {
    uint8_t *pl = RDPTR(KW_THE_PLAYER_LIST);
    if (!pl) return -1;
    uint8_t *local = *(uint8_t *volatile *)(pl + PL_LOCAL_PLAYER);
    if (!local) return -1;
    int index = *(volatile int *)(local + PLAYER_INDEX);
    uint32_t mask = ((GetPlayersWithRelFn)(uintptr_t)KW_GET_PLAYERS_WITH_REL)(pl, NULL, index, REL_FLAG_ENEMIES, 0);
    g->log("BypassGlobalConquest: VICTORY - local player %d, enemy players mask %08X", index, (unsigned)mask);
    int killed = 0;
    while (mask && killed < 32) {
        void *p = ((PlayerFromMaskFn)(uintptr_t)KW_PLAYER_FROM_MASK)(pl, NULL, &mask);
        if (!p) break;
        g->log("BypassGlobalConquest: killPlayer(player %d)", *(volatile int *)((uint8_t *)p + PLAYER_INDEX));
        ((KillPlayerFn)(uintptr_t)KW_KILL_PLAYER)(p, NULL);
        killed++;
    }
    return killed;
}

static void __cdecl on_tick(uint32_t frame, void *ctx) {
    (void)ctx;
    if (!pending) return;
    InterlockedExchange(&pending, 0);
    if (RDPTR(KW_THE_GAME_LOGIC) != pending_game_logic || frame < pending_frame || !victory_offered()) {
        g->log("BypassGlobalConquest: pending VICTORY dropped (game changed or no longer offered)");
        return;
    }
    int n = kill_enemies_of_local_player();
    g->log("BypassGlobalConquest: VICTORY executed at logic frame %u, %d enemy player(s) killed", (unsigned)frame, n);
}

/* The callback the Yes/No confirmation calls: vfunc[1](int yes). Only that slot is called by the game;
   the others are harmless stubs. */
static void *__fastcall functor_dtor(void *self, void *edx, int flags) { (void)edx; (void)flags; return self; }
static void __fastcall functor_invoke(void *self, void *edx, int yes) {
    (void)self; (void)edx;
    if (!yes) { g->log("BypassGlobalConquest: VICTORY cancelled"); return; }
    if (!victory_offered()) { g->log("BypassGlobalConquest: VICTORY confirmed but no longer offered; ignored"); return; }
    pending_game_logic = RDPTR(KW_THE_GAME_LOGIC);
    pending_frame = g->logic_frame ? g->logic_frame() : 0;
    InterlockedExchange(&pending, 1);
    g->log("BypassGlobalConquest: VICTORY confirmed; it runs on the next logic tick (when the game resumes)");
}
static void __fastcall functor_stub(void *self, void *edx) { (void)self; (void)edx; }
static void *const functor_vtable[4] = { (void *)functor_dtor, (void *)functor_invoke, (void *)functor_stub, (void *)functor_stub };
static struct { void *const *vtable; } victory_functor = { functor_vtable };

/* ---------------------------------------------------------------- hooks */
static int last_logged = -2;

static char __cdecl allowed_hook(void) {
    int mode, kind, st = victory_state(&mode, &kind);
    if (st != last_logged) {
        last_logged = st;
        g->log("BypassGlobalConquest: pause menu: game mode %d, battle kind %d -> VICTORY %s", mode, kind, why_text[st]);
    }
    if (st == OK) return 1;
    return orig_allowed();
}

static void __fastcall on_restart_hook(void *owner, void *edx) {
    if (!owner || !victory_offered()) { orig_on_restart(owner, edx); return; }
    void **slot = (void **)((uint8_t *)owner + OWNER_RESTART_FUNC);
    void *saved = *slot;
    *slot = &victory_functor;          /* the confirmation copies this pointer while it is built */
    orig_on_restart(owner, edx);
    *slot = saved;
}

static const void *__fastcall fetch_hook(void *self, void *edx, const char *label, char *exists) {
    if (label && label[0] == 'G' && victory_offered()) {
        const UStr *u = NULL;
        if (!strcmp(label, "GUI:TacticalPauseDialogRestartButton")) u = &txt_button;
        else if (!strcmp(label, "GUI:RestartMission")) u = &txt_title;
        else if (!strcmp(label, "GUI:AreYouSureYouWantToRestartMessage")) u = &txt_body;
        if (u) { if (exists) *exists = 1; return &u->handle; }
    }
    return orig_fetch(self, edx, label, exists);
}

static int patch_ptr(uintptr_t slot, uintptr_t expect, uintptr_t value) {
    uint32_t e = (uint32_t)expect, v = (uint32_t)value;
    return g->patch(slot, &e, &v, 4);
}

/* ---------------------------------------------------------------- entry point */
__declspec(dllexport) int __cdecl TWE_PluginInit(const TWE_Api *api) {
    if (!api || api->api_version < 1 || api->size < (uint32_t)offsetof(TWE_Api, script_register)) return 0;
    g = api;
    load_settings();
    api->log("BypassGlobalConquest %s: KWEngine %s, exe kind %d", BGC_VERSION, api->engine_version, api->exe_kind);
    if (!cfg.enabled) { api->log("BypassGlobalConquest: Enabled=0 in the ini; not installed"); return 0; }
    if (api->exe_kind != BGC_EXE_KIND_KW12 || !api->exe_sha256 || strcmp(api->exe_sha256, BGC_EXE_SHA256_CANON)) {
        api->log("BypassGlobalConquest: this is not the Kane's Wrath 1.2 executable it was made for; not installed");
        return 0;
    }
    for (size_t i = 0; i < sizeof bgc_gates / sizeof bgc_gates[0]; i++) {
        const BgcGate *gt = &bgc_gates[i];
        if (IsBadReadPtr((const void *)gt->at, gt->n) || memcmp((const void *)gt->at, gt->bytes, gt->n)) {
            api->log("BypassGlobalConquest: engine code differs at %08X (%s); not installed", (unsigned)gt->at, gt->what);
            return 0;
        }
    }
    /* Check both vtable slots before changing anything, so a refusal leaves the game untouched. */
    if (RD32(KW_OWNER_VT_RESTART_SLOT) != KW_OWNER_ON_RESTART || RD32(KW_GAMETEXT_VT_FETCH_SLOT) != KW_GAMETEXT_FETCH) {
        api->log("BypassGlobalConquest: a vtable slot is already redirected by something else; not installed");
        return 0;
    }
    /* Order matters: the two pointer patches can be undone, so they go first and a refusal there declines
       (KWEngine then unloads the DLL). Once the hook and the tick callback exist the DLL must stay loaded;
       a later failure therefore keeps it loaded but inert (Enabled forced to 0). */
    if (!patch_ptr(KW_GAMETEXT_VT_FETCH_SLOT, KW_GAMETEXT_FETCH, (uintptr_t)fetch_hook)) {
        api->log("BypassGlobalConquest: GameText slot refused; not installed");
        return 0;
    }
    if (!patch_ptr(KW_OWNER_VT_RESTART_SLOT, KW_OWNER_ON_RESTART, (uintptr_t)on_restart_hook)) {
        patch_ptr(KW_GAMETEXT_VT_FETCH_SLOT, (uintptr_t)fetch_hook, KW_GAMETEXT_FETCH);
        api->log("BypassGlobalConquest: pause-menu slot refused; not installed");
        return 0;
    }
    if (!api->hook(KW_IS_RESTART_ALLOWED, bgc_restart_allowed_head, sizeof bgc_restart_allowed_head,
                   (void *)allowed_hook, (void **)&orig_allowed)) {
        patch_ptr(KW_OWNER_VT_RESTART_SLOT, (uintptr_t)on_restart_hook, KW_OWNER_ON_RESTART);
        patch_ptr(KW_GAMETEXT_VT_FETCH_SLOT, (uintptr_t)fetch_hook, KW_GAMETEXT_FETCH);
        api->log("BypassGlobalConquest: isRestartAllowed hook refused; not installed");
        return 0;
    }
    if (!api->on_logic_tick(on_tick, NULL)) {
        cfg.enabled = 0;
        patch_ptr(KW_OWNER_VT_RESTART_SLOT, (uintptr_t)on_restart_hook, KW_OWNER_ON_RESTART);
        patch_ptr(KW_GAMETEXT_VT_FETCH_SLOT, (uintptr_t)fetch_hook, KW_GAMETEXT_FETCH);
        api->log("BypassGlobalConquest: KWEngine gave no logic-tick callback; staying loaded but inactive");
        return 1;
    }
    api->log("BypassGlobalConquest: installed (GlobalConquest=%d, Skirmish=%d)", cfg.gc, cfg.skirmish);
    return 1;
}

/* For tests/test_plugin.c only. */
__declspec(dllexport) const char *__cdecl BGC_Version(void) { return BGC_VERSION; }
