/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 *
 * open2h.dll: phase 1 hook DLL for n2_arc.exe (German GOG build 1.0.4).
 *
 * Loaded by renaming the exe's DINPUT.dll import to OPEN2H.dll (same length);
 * DirectInputCreateA is forwarded to the system dinput.dll.
 *
 * Test mode (open2h.ini, [test] Enable=1): skips the front end and starts the
 * engine's own record-lap mode (dead code in the shipped game): one car, driven
 * by the game's autopilot, on the configured track. Every physics step of every
 * car is logged to open2h_physics.csv. The game writes the lap time to
 * rekord.txt and exits when the race is over.
 *
 * All addresses are for the German n2_arc.exe; every patch checks the bytes it
 * replaces and does nothing if they differ.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>

/* ---- engine addresses (n2_arc.exe, German 1.0.4) ---- */
#define CALL_MENU        0x0044a053u  /* call 0x40ecd0 (stub, returns 1) before the front end */
#define FN_MENU_STUB     0x0040ecd0u
#define FN_RECORD_LAP    0x0044a0a0u  /* record-lap mode: 1 car, autopilot, writes rekord.txt */
#define CALL_PHYSICS     0x0041ff9eu  /* call 0x431a80 in the race loop */
#define FN_PHYSICS       0x00431a80u  /* void __cdecl physics(float *car, float dt) */
#define REC_TRACK        0x004d82d0u  /* char[32] track folder, e.g. "Austria" */
#define REC_LEVEL        0x004d82f0u  /* char[40] level, e.g. "austria1" ('r...' = reversed) */
#define REC_CAR          0x004d8318u  /* char[32] car code; non-empty enables record mode */
#define REC_FLAG         0x004d8338u  /* int, forces autopilot in the race setup */
#define OPT_PCT_A        0x004d3e58u  /* short percent, race setup scale (menu, 0 without it) */
#define OPT_GRIP_PCT     0x004d3e5au  /* short percent, global grip scale (menu, 0 without it) */
#define CARS_BASE        0x004ab8d8u  /* runtime car states */
#define CAR_STRIDE       0x778u

typedef void (__cdecl *physics_fn)(float *car, float dt);
typedef void (__cdecl *void_fn)(void);
typedef HRESULT (WINAPI *dicreate_fn)(HINSTANCE, DWORD, void **, void *);

static char g_dir[MAX_PATH];
static FILE *g_log;      /* open2h.log */
static FILE *g_csv;      /* open2h_physics.csv */
static double g_time;    /* summed dt of car 0 */
static unsigned g_steps;
static int g_csv_every = 1;

static void hlog(const char *fmt, ...)
{
    va_list ap;
    if (!g_log)
        return;
    va_start(ap, fmt);
    fprintf(g_log, "[%8lu] ", GetTickCount());
    vfprintf(g_log, fmt, ap);
    fputc('\n', g_log);
    fflush(g_log);
    va_end(ap);
}

static void path_in_dir(char *out, const char *name)
{
    snprintf(out, MAX_PATH, "%s\\%s", g_dir, name);
}

static int ini_int(const char *key, int def)
{
    char ini[MAX_PATH];
    path_in_dir(ini, "open2h.ini");
    return GetPrivateProfileIntA("test", key, def, ini);
}

static void ini_str(const char *key, const char *def, char *out, DWORD n)
{
    char ini[MAX_PATH];
    path_in_dir(ini, "open2h.ini");
    GetPrivateProfileStringA("test", key, def, out, n, ini);
}

/* Rewrite the target of an E8 call after checking the old target. */
static int patch_call(DWORD site, DWORD expect, void *target)
{
    BYTE *p = (BYTE *)site;
    DWORD old, cur;
    if (p[0] != 0xE8) {
        hlog("patch %08lx: no call there (%02x), skipped", site, p[0]);
        return 0;
    }
    cur = site + 5 + *(DWORD *)(p + 1);
    if (cur != expect) {
        hlog("patch %08lx: calls %08lx, expected %08lx, skipped", site, cur, expect);
        return 0;
    }
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD *)(p + 1) = (DWORD)target - (site + 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    hlog("patch %08lx: %08lx -> %p", site, expect, target);
    return 1;
}

/* ---- physics logging ---- */
static void __cdecl physics_hook(float *car, float dt)
{
    int idx = (int)(((DWORD)car - CARS_BASE) / CAR_STRIDE);
    ((physics_fn)FN_PHYSICS)(car, dt);
    if (idx == 0) {
        g_time += dt;
        g_steps++;
    }
    if (g_csv && (g_steps % g_csv_every) == 0) {
        float vx = car[0x45], vy = car[0x46], vz = car[0x47];
        fprintf(g_csv, "%.4f,%d,%.5f,%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.3f,%d,%.2f,%.4f,%.4f,%08lx\n",
                g_time, idx, dt,
                car[0x2b], car[0x2c], car[0x2d],          /* position */
                vx, vy, vz, sqrtf(vx * vx + vy * vy + vz * vz),
                *(short *)(car + 0x88),                   /* gear */
                car[0x89],                                /* rpm */
                car[0x69],                                /* wheel spin */
                car[0x91],                                /* throttle / clutch ramp */
                *(DWORD *)(car + 0x2a));                  /* state flags */
    }
}

/* ---- test mode: replaces the call to the front-end check ---- */
static int __cdecl test_main(void)
{
    char track[32], level[40], car[32], path[MAX_PATH];
    ini_str("Track", "Austria", track, sizeof track);
    ini_str("Level", "austria1", level, sizeof level);
    ini_str("Car", "MARK5", car, sizeof car);
    g_csv_every = ini_int("LogEvery", 1);
    if (g_csv_every < 1)
        g_csv_every = 1;

    path_in_dir(path, "open2h_physics.csv");
    g_csv = fopen(path, "w");
    if (g_csv) {
        setvbuf(g_csv, NULL, _IOFBF, 1 << 20);
        fprintf(g_csv, "t,car,dt,x,y,z,vx,vy,vz,speed,gear,rpm,wheel,throttle,flags\n");
    }
    lstrcpynA((char *)REC_TRACK, track, 32);
    lstrcpynA((char *)REC_LEVEL, level, 40);
    lstrcpynA((char *)REC_CAR, car, 32);
    *(int *)REC_FLAG = 1;
    if (*(short *)OPT_PCT_A == 0)
        *(short *)OPT_PCT_A = (short)ini_int("PercentA", 100);
    if (*(short *)OPT_GRIP_PCT == 0)
        *(short *)OPT_GRIP_PCT = (short)ini_int("GripPercent", 100);
    hlog("test race: track %s, level %s, car %s, pctA %d, grip %d",
         track, level, car, *(short *)OPT_PCT_A, *(short *)OPT_GRIP_PCT);

    ((void_fn)FN_RECORD_LAP)();

    hlog("race returned after %u physics steps, %.2f s simulated", g_steps, g_time);
    if (g_csv) {
        fclose(g_csv);
        g_csv = NULL;
    }
    return 0;   /* 0 = skip the front end; the game then shuts down */
}

/* ---- DirectInput forwarder ---- */
HRESULT WINAPI open2h_DirectInputCreateA(HINSTANCE h, DWORD ver, void **out, void *outer)
{
    static dicreate_fn real;
    if (!real) {
        char p[MAX_PATH];
        HMODULE m;
        GetSystemDirectoryA(p, MAX_PATH);
        lstrcatA(p, "\\dinput.dll");
        m = LoadLibraryA(p);
        real = m ? (dicreate_fn)GetProcAddress(m, "DirectInputCreateA") : NULL;
        hlog("dinput: %s -> %p", p, (void *)real);
        if (!real)
            return E_FAIL;
    }
    return real(h, ver, out, outer);
}

static void install(void)
{
    char path[MAX_PATH], exe[MAX_PATH], *s;
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    lstrcpynA(g_dir, exe, MAX_PATH);
    s = strrchr(g_dir, '\\');
    if (s)
        *s = 0;
    path_in_dir(path, "open2h.log");
    g_log = fopen(path, "w");
    hlog("open2h loaded into %s", exe);
    s = strrchr(exe, '\\');
    if (!s || lstrcmpiA(s + 1, "n2_arc.exe") != 0) {
        hlog("not n2_arc.exe, no patches");
        return;
    }
    if (ini_int("Enable", 0)) {
        patch_call(CALL_MENU, FN_MENU_STUB, (void *)test_main);
        patch_call(CALL_PHYSICS, FN_PHYSICS, (void *)physics_hook);
    } else {
        hlog("test mode off");
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)inst; (void)res;
    if (reason == DLL_PROCESS_ATTACH)
        install();
    else if (reason == DLL_PROCESS_DETACH) {
        if (g_csv)
            fclose(g_csv);
        hlog("unloaded");
        if (g_log)
            fclose(g_log);
    }
    return TRUE;
}
