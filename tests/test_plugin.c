/* Offline test of BypassGlobalConquest.dll against the real Kane's Wrath 1.2 engine image.

   usage: test_plugin.exe <cnc3ep1.dat> <BypassGlobalConquest.dll> [skirmish]
   The parent re-launches itself suspended, reserves the engine's address range (0x400000...) in the child
   before the child's runtime can use it, and resumes it. The child maps the KW image there (headers and
   sections, no imports run), loads the plugin and calls TWE_PluginInit with a fake KWEngine API whose
   patch/hook calls behave like KWEngine's (byte-checked). It then replaces the five engine functions the
   plugin calls with recording stubs (after the plugin has verified their real bytes) and drives the
   plugin through the engine's own vtable slots, as the game would:
     - refusals: wrong executable hash, one changed engine byte -> declined, nothing written;
     - install: both vtable slots redirected, isRestartAllowed hooked, a logic-tick callback registered;
     - which game modes offer VICTORY (Global Conquest yes; LAN, online, replay, campaign, shell no;
       offline skirmish only with Skirmish=1);
     - the three pause-menu strings while offered, and pass-through of every other string;
     - the restart click: VICTORY callback swapped in only while offered, original restored afterwards;
     - No does nothing; Yes runs PLAYER_KILL semantics on the next logic tick (enemies mask of the local
       player with flag 4, killPlayer once per enemy), once, and not if the game changed meanwhile. */
#include <windows.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "twengine_plugin.h"
#include "kw12_sites.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ------------------------------------------------------------ parent: reserve and relaunch */
static int run_child(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("SKIP engine image not found: %s\n", argv[1]); return 2; }
    uint8_t hdr[4096]; size_t got = fread(hdr, 1, sizeof hdr, f); fclose(f);
    if (got < 1024) { printf("FAIL short image\n"); return 1; }
    IMAGE_NT_HEADERS32 *nt = (void *)(hdr + ((IMAGE_DOS_HEADER *)hdr)->e_lfanew);
    uint32_t base = nt->OptionalHeader.ImageBase, size = nt->OptionalHeader.SizeOfImage;
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH);
    char cmd[3 * MAX_PATH + 64];
    snprintf(cmd, sizeof cmd, "\"%s\" --child \"%s\" \"%s\"%s", exe, argv[1], argv[2], argc > 3 ? " skirmish" : "");
    for (int attempt = 0; attempt < 10; attempt++) {
        STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
        if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) { printf("FAIL CreateProcess %lu\n", GetLastError()); return 1; }
        if (VirtualAllocEx(pi.hProcess, (void *)(uintptr_t)base, size, MEM_RESERVE, PAGE_EXECUTE_READWRITE)) {
            ResumeThread(pi.hThread); WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            return (int)code;
        }
        if (attempt == 9) {
            MEMORY_BASIC_INFORMATION mb;
            for (uintptr_t a = base; a < base + size && VirtualQueryEx(pi.hProcess, (void *)a, &mb, sizeof mb); a = (uintptr_t)mb.BaseAddress + mb.RegionSize)
                if (mb.State != MEM_FREE) printf("  occupied %08x +%08lx type %lx\n", (unsigned)(uintptr_t)mb.BaseAddress, (unsigned long)mb.RegionSize, mb.Type);
        }
        TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    printf("FAIL could not reserve the engine range in the child\n");
    return 1;
}

/* ------------------------------------------------------------ child: engine image */
static int map_image(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    uint8_t *raw = malloc((size_t)n);
    if (!raw || fread(raw, 1, (size_t)n, f) != (size_t)n) { fclose(f); return 0; }
    fclose(f);
    IMAGE_NT_HEADERS32 *nt = (void *)(raw + ((IMAGE_DOS_HEADER *)raw)->e_lfanew);
    uint32_t base = nt->OptionalHeader.ImageBase, size = nt->OptionalHeader.SizeOfImage;
    uint8_t *img = VirtualAlloc((void *)(uintptr_t)base, size, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (img != (uint8_t *)(uintptr_t)base) { printf("FAIL cannot map the engine at %08x\n", base); return 0; }
    memcpy(img, raw, nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        uint32_t len = sh[i].SizeOfRawData;
        if (sh[i].Misc.VirtualSize && sh[i].Misc.VirtualSize < len) len = sh[i].Misc.VirtualSize;
        memcpy(img + sh[i].VirtualAddress, raw + sh[i].PointerToRawData, len);
    }
    free(raw);
    return 1;
}
static void put_jmp(uintptr_t at, void *to) {
    uint8_t *p = (uint8_t *)at; p[0] = 0xE9; *(int32_t *)(p + 1) = (int32_t)((uintptr_t)to - (at + 5));
}
#define W32(addr, v) (*(volatile uint32_t *)(uintptr_t)(addr) = (uint32_t)(v))
#define R32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* ------------------------------------------------------------ fake KWEngine API */
static int n_patches, n_hooks, n_ticks;
static uintptr_t hooked_at; static void *hooked_detour;
static TWE_TickFn tick_fn;
static char __cdecl stub_allowed(void) { return 0; }   /* the "original" isRestartAllowed: 0 in GC */
static void __cdecl api_log(const char *fmt, ...) {
    va_list a; va_start(a, fmt); printf("  log: "); vprintf(fmt, a); printf("\n"); va_end(a);
}
static int __cdecl api_patch(uintptr_t at, const void *expect, const void *bytes, uint32_t n) {
    if (memcmp((void *)at, expect, n)) return 0;
    memcpy((void *)at, bytes, n); n_patches++; return 1;
}
static int __cdecl api_hook(uintptr_t at, const void *expect, uint32_t n, void *detour, void **original) {
    if (n < 5 || memcmp((void *)at, expect, n)) return 0;
    hooked_at = at; hooked_detour = detour; *original = (void *)stub_allowed; n_hooks++; return 1;
}
static int __cdecl api_on_logic_tick(TWE_TickFn fn, void *ctx) { (void)ctx; tick_fn = fn; n_ticks++; return 1; }
static int __cdecl api_on_frame(TWE_FrameFn fn, void *ctx) { (void)fn; (void)ctx; return 1; }
static void *__cdecl api_game_logic(void) { return (void *)(uintptr_t)R32(KW_THE_GAME_LOGIC); }
static uint32_t test_frame;
static uint32_t __cdecl api_logic_frame(void) { return test_frame; }

/* ------------------------------------------------------------ engine stubs and fake state */
static uint8_t fake_gl[0x400], fake_gl2[0x400], fake_rec[0x40], fake_pl[0x40], fake_local[0x100], fake_enemy[2][0x100];
static void set_mode(int mode, int kind, int playback) {
    *(int *)(fake_gl + GL_GAME_MODE) = mode; *(int *)(fake_gl + GL_BATTLE_KIND) = kind; *(int *)(fake_rec + REC_MODE) = playback;
}

static int fetch_passthrough; static const char *last_passthrough;
static const wchar_t *const pass_text = L"passthrough";
static const void *__fastcall stub_fetch(void *self, void *edx, const char *label, char *exists) {
    (void)self; (void)edx; fetch_passthrough++; last_passthrough = label; if (exists) *exists = 1; return &pass_text;
}

typedef void (__fastcall *InvokeFn)(void *self, void *edx, int yes);
typedef const void *(__fastcall *FetchFn)(void *self, void *edx, const char *label, char *exists);
static uint8_t fake_owner[0x80];
static void *original_functor = (void *)0x12345678;
static int restart_calls, restart_saw_original, confirm_answer;
static const wchar_t *confirm_title, *confirm_body;
static void *fake_gametext[2];
/* Emulates PauseMenuOwner::onRestartClicked: fetches the two confirmation strings through the GameText
   vtable and calls the stored callback's vfunc[1] with the player's answer (the engine does that later,
   from the confirmation's Yes/No; doing it here checks the same pointer and calling convention). */
static void __fastcall stub_on_restart(void *owner, void *edx) {
    (void)edx; restart_calls++;
    void *functor = *(void **)((uint8_t *)owner + OWNER_RESTART_FUNC);
    restart_saw_original = functor == original_functor;
    FetchFn fetch = (FetchFn)(uintptr_t)R32(KW_GAMETEXT_VT_FETCH_SLOT);
    confirm_body = *(const wchar_t *const *)fetch(fake_gametext, NULL, "GUI:AreYouSureYouWantToRestartMessage", NULL);
    confirm_title = *(const wchar_t *const *)fetch(fake_gametext, NULL, "GUI:RestartMission", NULL);
    if (!restart_saw_original && confirm_answer >= 0) {
        void **vt = *(void ***)functor;
        ((InvokeFn)vt[1])(functor, NULL, confirm_answer);
    }
}

static int rel_calls, rel_index, rel_flags, rel_other, kills; static void *killed[4];
static uint32_t __fastcall stub_get_rel(void *pl, void *edx, int index, int flags, int other) {
    (void)edx; rel_calls++; rel_index = index; rel_flags = flags; rel_other = other;
    return pl == fake_pl ? 0x0Cu : 0;        /* players 2 and 3 are enemies */
}
static void *__fastcall stub_from_mask(void *pl, void *edx, uint32_t *mask) {   /* same semantics as 0x570769 */
    (void)pl; (void)edx;
    for (int i = 0; i < 26; i++) if (*mask & (1u << i)) {
        *mask &= ~(1u << i);
        if (i == 2) return fake_enemy[0];
        if (i == 3) return fake_enemy[1];
    }
    *mask = 0; return NULL;
}
static void __fastcall stub_kill(void *player, void *edx) { (void)edx; if (kills < 4) killed[kills] = player; kills++; }

/* ------------------------------------------------------------ the test */
static int child(const char *exe_path, const char *dll_path, int skirmish_ini) {
    if (!map_image(exe_path)) return 1;
    printf("engine image mapped\n");
    TWE_Api api; memset(&api, 0, sizeof api);
    api.api_version = 2; api.size = sizeof api; api.engine_version = "1.0.0"; api.exe_kind = BGC_EXE_KIND_KW12;
    api.exe_sha256 = BGC_EXE_SHA256_CANON; api.main_thread_id = GetCurrentThreadId(); api.log = api_log;
    api.patch = api_patch; api.hook = api_hook; api.on_logic_tick = api_on_logic_tick; api.on_frame = api_on_frame;
    api.game_logic = api_game_logic; api.logic_frame = api_logic_frame;

    /* Settings: the ini beside the DLL. The skirmish run copies the DLL into a temp folder with an ini. */
    char dll[MAX_PATH]; snprintf(dll, sizeof dll, "%s", dll_path);
    if (skirmish_ini) {
        char dir[MAX_PATH]; GetTempPathA(MAX_PATH, dir);
        strncat(dir, "bgc_test", MAX_PATH - strlen(dir) - 1); CreateDirectoryA(dir, NULL);
        snprintf(dll, sizeof dll, "%s\\BypassGlobalConquest.dll", dir);
        if (!CopyFileA(dll_path, dll, FALSE)) { printf("FAIL copy dll\n"); return 1; }
        char ini[MAX_PATH]; snprintf(ini, sizeof ini, "%s\\BypassGlobalConquest.ini", dir);
        FILE *f = fopen(ini, "w");
        fputs("[General]\nEnabled=1\n[Modes]\nGlobalConquest=0\nSkirmish=1\n[Text]\nButton=WIN\n", f); fclose(f);
    }
    HMODULE m = LoadLibraryA(dll);
    CHECK(m != NULL, "plugin loads (error %lu)", GetLastError());
    if (!m) return 1;
    typedef int (__cdecl *InitFn)(const TWE_Api *);
    InitFn init = (InitFn)(void *)GetProcAddress(m, "TWE_PluginInit");
    CHECK(init != NULL, "TWE_PluginInit exported");
    if (!init) return 1;

    /* Refusals first: nothing may be written. */
    api.exe_sha256 = "0000";
    CHECK(init(&api) == 0 && n_patches == 0 && n_hooks == 0 && n_ticks == 0, "declines another executable, writes nothing");
    api.exe_sha256 = BGC_EXE_SHA256_CANON;
    uint8_t keep = *(uint8_t *)(uintptr_t)(0x98BA17 + 17);
    *(uint8_t *)(uintptr_t)(0x98BA17 + 17) = 2;
    CHECK(init(&api) == 0 && n_patches == 0 && n_hooks == 0 && n_ticks == 0, "declines when one engine byte differs, writes nothing");
    *(uint8_t *)(uintptr_t)(0x98BA17 + 17) = keep;

    /* Install. */
    CHECK(init(&api) == 1, "installs on the KW 1.2 image");
    CHECK(n_patches == 2 && n_hooks == 1 && n_ticks == 1, "two slot patches, one hook, one tick callback (%d %d %d)", n_patches, n_hooks, n_ticks);
    CHECK(hooked_at == KW_IS_RESTART_ALLOWED, "hook target isRestartAllowed");
    CHECK(R32(KW_OWNER_VT_RESTART_SLOT) != KW_OWNER_ON_RESTART && R32(KW_GAMETEXT_VT_FETCH_SLOT) != KW_GAMETEXT_FETCH, "both slots redirected");
    uintptr_t plugin_lo = (uintptr_t)m, plugin_hi = plugin_lo + 0x100000;
    CHECK(R32(KW_OWNER_VT_RESTART_SLOT) >= plugin_lo && R32(KW_OWNER_VT_RESTART_SLOT) < plugin_hi, "restart slot points into the plugin");
    CHECK(R32(KW_GAMETEXT_VT_FETCH_SLOT) >= plugin_lo && R32(KW_GAMETEXT_VT_FETCH_SLOT) < plugin_hi, "fetch slot points into the plugin");

    /* From here the engine functions the plugin calls are stubs (their real bytes were verified above). */
    put_jmp(KW_GAMETEXT_FETCH, (void *)stub_fetch);
    put_jmp(KW_OWNER_ON_RESTART, (void *)stub_on_restart);
    put_jmp(KW_GET_PLAYERS_WITH_REL, (void *)stub_get_rel);
    put_jmp(KW_PLAYER_FROM_MASK, (void *)stub_from_mask);
    put_jmp(KW_KILL_PLAYER, (void *)stub_kill);
    W32(KW_THE_GAME_LOGIC, fake_gl); W32(KW_THE_RECORDER, fake_rec); W32(KW_THE_PLAYER_LIST, fake_pl);
    *(void **)(fake_pl + PL_LOCAL_PLAYER) = fake_local; *(int *)(fake_local + PLAYER_INDEX) = 1;
    *(int *)(fake_enemy[0] + PLAYER_INDEX) = 2; *(int *)(fake_enemy[1] + PLAYER_INDEX) = 3;
    *(void **)(fake_owner + OWNER_RESTART_FUNC) = original_functor;

    typedef char (__cdecl *AllowedFn)(void);
    AllowedFn allowed = (AllowedFn)hooked_detour;
    FetchFn fetch = (FetchFn)(uintptr_t)R32(KW_GAMETEXT_VT_FETCH_SLOT);
    typedef void (__fastcall *ClickFn)(void *, void *);
    ClickFn click = (ClickFn)(uintptr_t)R32(KW_OWNER_VT_RESTART_SLOT);

    /* Which modes offer VICTORY. */
    struct { int mode, kind, playback, expect_gc, expect_sk; const char *what; } cases[] = {
        { 0, 1, 0, 1, 0, "Global Conquest battle (single-player mode)" },
        { 2, 1, 0, 1, 0, "Global Conquest battle (skirmish mode)" },
        { 2, 2, 0, 0, 1, "offline skirmish" },
        { 0, 2, 0, 0, 0, "campaign mission" },
        { 0, 0, 0, 0, 0, "single player, battle kind 0" },
        { 1, 1, 0, 0, 0, "LAN game" },
        { 5, 1, 0, 0, 0, "online game" },
        { 5, 2, 0, 0, 0, "online skirmish" },
        { 3, 1, 0, 0, 0, "replay mode" },
        { 2, 1, 1, 0, 0, "recorder playing back" },
        { 4, 1, 0, 0, 0, "shell" },
        { 6, 1, 0, 0, 0, "no game" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        set_mode(cases[i].mode, cases[i].kind, cases[i].playback);
        int expect = skirmish_ini ? cases[i].expect_sk : cases[i].expect_gc;
        CHECK(allowed() == expect, "%s: VICTORY %s", cases[i].what, expect ? "offered" : "not offered");
        int before = fetch_passthrough;
        const wchar_t *label = *(const wchar_t *const *)fetch(fake_gametext, NULL, "GUI:TacticalPauseDialogRestartButton", NULL);
        if (expect) CHECK(fetch_passthrough == before && !wcscmp(label, skirmish_ini ? L"WIN" : L"VICTORY"), "%s: button reads VICTORY", cases[i].what);
        else CHECK(fetch_passthrough == before + 1 && label == pass_text, "%s: button text untouched", cases[i].what);
    }
    W32(KW_THE_GAME_LOGIC, 0);
    CHECK(allowed() == 0, "no GameLogic: not offered");
    W32(KW_THE_GAME_LOGIC, fake_gl);

    /* The offered state used below. */
    if (skirmish_ini) set_mode(2, 2, 0); else set_mode(0, 1, 0);
    CHECK(allowed() == 1, "offered for the click tests");

    /* String objects: the engine's UnicodeString header. */
    char exists = 0;
    const wchar_t *const *h = fetch(fake_gametext, NULL, "GUI:TacticalPauseDialogRestartButton", &exists);
    const uint8_t *hdr = (const uint8_t *)*h - 8;
    CHECK(exists == 1, "label reported as existing");
    CHECK(*(const int32_t *)hdr >= 0x10000000 && *(const uint16_t *)(hdr + 4) == wcslen(*h) && *(const uint16_t *)(hdr + 6) == wcslen(*h) + 1,
          "UnicodeString header: permanent refcount, length, capacity");
    int before = fetch_passthrough;
    fetch(fake_gametext, NULL, "GUI:TacticalPauseDialogTitle", NULL);
    fetch(fake_gametext, NULL, "GUI:Victory", NULL);
    fetch(fake_gametext, NULL, NULL, NULL);
    CHECK(fetch_passthrough == before + 3, "other strings pass through to the game");

    /* Click, answer No. */
    confirm_answer = 0; tick_fn(100, NULL);
    click(fake_owner, NULL);
    CHECK(restart_calls == 1 && !restart_saw_original, "confirmation built with the VICTORY callback");
    CHECK(*(void **)(fake_owner + OWNER_RESTART_FUNC) == original_functor, "restart callback restored after the click");
    CHECK(!wcsncmp(confirm_title, skirmish_ini ? L"VICTORY?" : L"VICTORY?", 8), "confirmation title reads VICTORY?");
    CHECK(wcsstr(confirm_body, L"victory") != NULL, "confirmation text asks to claim victory");
    tick_fn(101, NULL);
    CHECK(rel_calls == 0 && kills == 0, "No: nothing happens");

    /* Click, answer Yes: nothing until the next logic tick, then the enemies die once. */
    confirm_answer = 1;
    click(fake_owner, NULL);
    CHECK(rel_calls == 0 && kills == 0, "Yes: nothing runs inside the menu");
    tick_fn(102, NULL);
    CHECK(rel_calls == 1 && rel_index == 1 && rel_flags == 4 && rel_other == 0, "enemies of local player 1 asked with flag 4 (%d %d %d %d)", rel_calls, rel_index, rel_flags, rel_other);
    CHECK(kills == 2 && killed[0] == fake_enemy[0] && killed[1] == fake_enemy[1], "killPlayer on both enemy players (%d)", kills);
    tick_fn(103, NULL);
    CHECK(rel_calls == 1 && kills == 2, "runs once");

    /* Yes, then the game changes before the tick: dropped. */
    click(fake_owner, NULL);
    W32(KW_THE_GAME_LOGIC, fake_gl2);
    tick_fn(104, NULL);
    CHECK(kills == 2, "dropped when the game changed");
    W32(KW_THE_GAME_LOGIC, fake_gl);

    /* Yes at frame 500, then a new map starts (frame counter restarted) before the tick: dropped. */
    test_frame = 500;
    click(fake_owner, NULL);
    tick_fn(3, NULL);
    CHECK(kills == 2, "dropped when a new map started (frame went back)");
    test_frame = 0;

    /* Yes, then the mode is no longer eligible (e.g. this became a network game state): dropped. */
    click(fake_owner, NULL);
    set_mode(1, 1, 0);
    tick_fn(105, NULL);
    CHECK(kills == 2, "dropped when no longer offered");

    /* Not offered: the click is the game's own restart, untouched. */
    set_mode(1, 1, 0); restart_calls = 0;
    click(fake_owner, NULL);
    CHECK(restart_calls == 1 && restart_saw_original, "LAN: the original restart callback is used");
    CHECK(confirm_title == pass_text && confirm_body == pass_text, "LAN: the original restart strings are used");

    typedef const char *(__cdecl *VerFn)(void);
    VerFn ver = (VerFn)(void *)GetProcAddress(m, "BGC_Version");
    printf("plugin version %s\n", ver ? ver() : "?");
    printf("%s: %d checks, %d failed%s\n", fails ? "FAIL" : "PASS", checks, fails, skirmish_ini ? " (Skirmish=1 ini)" : " (default settings)");
    return fails ? 1 : 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc >= 4 && !strcmp(argv[1], "--child")) return child(argv[2], argv[3], argc > 4);
    if (argc < 3) { printf("usage: test_plugin <cnc3ep1.dat> <BypassGlobalConquest.dll> [skirmish]\n"); return 2; }
    return run_child(argc, argv);
}
