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
 * rekord.txt and exits when the race is over. [test] Cars=A,B,C adds AI drivers
 * 1.. with those car codes (the record-lap mode's driver count is patched).
 *
 * All addresses are for the German n2_arc.exe; every patch checks the bytes it
 * replaces and does nothing if they differ.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <intrin.h>
#include <stdlib.h>
#include "../engine/road.h"
#include "../engine/physics.h"
#include "../engine/race.h"
#include "../engine/items_ai.h"
#include "../engine/tail_fx.h"
#include "../engine/tail_misc.h"
#include "../engine/controls.h"
#include "../engine/recorder.h"
#include "../engine/camera.h"
#include "../engine/sound.h"
#include "../engine/playback.h"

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
#define FN_GIVE_ITEMS    0x0044a1d0u  /* void __cdecl give_items(int driver): item slots for the race */
#define OPT_WORD         0x004d3e3cu  /* u32 race options word (0x40 = items), from the registry */
#define OPT_GRIP_PCT     0x004d3e5au  /* short percent, global grip scale (menu, 0 without it) */
#define REC_NDRIVERS_IMM 0x0044a0bau  /* imm32 of 'mov [0x4c66cc], 1' in the record-lap mode */
#define DRIVERS_BASE     0x004c5b2cu  /* driver records, 372 bytes each, name first */
#define DRIVER_STRIDE    372u
#define CARS_BASE        0x004ab8d8u  /* runtime car states */
#define CAR_STRIDE       0x778u
#define IAT_GETTICKCOUNT 0x00468108u  /* the exe's import slot for GetTickCount */
#define FN_ROAD_SEGMENT  0x004169d0u  /* int __cdecl road_segment(float x, float y, float z, int idx) */

typedef void (__cdecl *physics_fn)(float *car, float dt);
typedef void (__cdecl *void_fn)(void);
typedef HRESULT (WINAPI *dicreate_fn)(HINSTANCE, DWORD, void **, void *);

static char g_dir[MAX_PATH];
static FILE *g_log;      /* open2h.log */
static FILE *g_csv;      /* open2h_physics.csv */
static double g_time;    /* summed dt of car 0 */
static unsigned g_steps;
static int g_csv_every = 1;
static int g_exit_after;   /* end the game after this many car-0 steps (0 = race to the end) */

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

/* Overwrite one byte after checking the old one. */
static int patch_byte(DWORD at, BYTE expect, BYTE val)
{
    BYTE *p = (BYTE *)at;
    DWORD old;
    if (*p != expect) {
        hlog("patch %08lx: byte %02x, expected %02x, skipped", at, *p, expect);
        return 0;
    }
    VirtualProtect(p, 1, PAGE_EXECUTE_READWRITE, &old);
    *p = val;
    VirtualProtect(p, 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 1);
    return 1;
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

/* ---- probes: hardware execution breakpoints inside the engine ----
 *
 * Up to 4 addresses ([probe] Addr1..Addr4 in open2h.ini). A vectored exception
 * handler arms the CPU debug registers on the game thread; when one fires it
 * writes a record (registers, x87 stack, stack frame, car state) and resumes.
 * The engine code is not modified. Records also come from the physics wrapper
 * (probe id 0xFFFF0000 = before the call, 0xFFFF0001 = after it).
 */
#define PROBE_EXC_ARM   0xE0DE0001u
#define PROBE_MAGIC     0x31425250u   /* "PRB1" */
#define PROBE_STACK     0x400
#define PROBE_BEFORE    0xFFFF0000u
#define PROBE_AFTER     0xFFFF0001u

#pragma pack(push, 1)
typedef struct {
    DWORD magic, probe, step, car;
    DWORD eip, eax, ebx, ecx, edx, esi, edi, ebp, esp, eflags;
    DWORD fcw, fsw, ftw;               /* x87 control, status, tag word */
    BYTE st[80];                       /* x87 registers R0..R7, 10 bytes each (physical order) */
    BYTE stack[PROBE_STACK];           /* memory from esp upwards */
    BYTE state[CAR_STRIDE];            /* the car being simulated */
} probe_rec;
#pragma pack(pop)

static FILE *g_prb;
static void swap_report(void);
static FILE *g_clk;                   /* wall clock log (clock_setup) */
static DWORD g_probe_addr[4];
static int g_probe_n;
static int g_probe_from, g_probe_to;   /* car-0 step range to record */
static int g_probe_armed;
static float *g_cur_car;
static probe_rec g_rec;

static int probe_active(void)
{
    return g_prb && (int)g_steps >= g_probe_from && (int)g_steps < g_probe_to;
}

static void probe_write(DWORD id, const CONTEXT *c, const float *car)
{
    probe_rec *r = &g_rec;
    memset(r, 0, sizeof *r);
    r->magic = PROBE_MAGIC;
    r->probe = id;
    r->step = g_steps;
    r->car = car ? (DWORD)(((DWORD)car - CARS_BASE) / CAR_STRIDE) : 0xFFFFFFFFu;
    if (c) {
        r->eip = c->Eip; r->eax = c->Eax; r->ebx = c->Ebx; r->ecx = c->Ecx; r->edx = c->Edx;
        r->esi = c->Esi; r->edi = c->Edi; r->ebp = c->Ebp; r->esp = c->Esp; r->eflags = c->EFlags;
        r->fcw = c->FloatSave.ControlWord;
        r->fsw = c->FloatSave.StatusWord;
        r->ftw = c->FloatSave.TagWord;
        memcpy(r->st, c->FloatSave.RegisterArea, 80);
        memcpy(r->stack, (void *)c->Esp, PROBE_STACK);
    }
    if (car)
        memcpy(r->state, car, CAR_STRIDE);
    fwrite(r, sizeof *r, 1, g_prb);
}

static LONG CALLBACK probe_veh(EXCEPTION_POINTERS *ep)
{
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    CONTEXT *c = ep->ContextRecord;
    if (er->ExceptionCode == PROBE_EXC_ARM) {
        int arm = (int)er->ExceptionInformation[0], i;
        DWORD dr7 = 0;
        if (arm)
            for (i = 0; i < g_probe_n; i++)
                dr7 |= 1u << (2 * i);          /* local enable, execute, length 1 */
        c->Dr0 = g_probe_addr[0]; c->Dr1 = g_probe_addr[1];
        c->Dr2 = g_probe_addr[2]; c->Dr3 = g_probe_addr[3];
        c->Dr7 = dr7;
        c->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && g_log) {
        /* first-chance access violation: log the game-code return addresses on the stack */
        DWORD *sp = (DWORD *)c->Esp;
        int i, n = 0;
        hlog("ACCESS VIOLATION at %08lx (%s %08lx), esp %08lx", c->Eip,
             er->ExceptionInformation[0] ? "write" : "read", (DWORD)er->ExceptionInformation[1], c->Esp);
        for (i = 0; i < 0x400 && n < 16; i++) {
            DWORD v = sp[i];
            if (v >= 0x401000 && v < 0x468000) {
                hlog("  [esp+%03x] %08lx", i * 4, v);
                n++;
            }
        }
    }
    if (er->ExceptionCode == EXCEPTION_SINGLE_STEP) {
        int i;
        for (i = 0; i < g_probe_n; i++) {
            if (c->Eip == g_probe_addr[i]) {
                if (probe_active())
                    probe_write(c->Eip, c, g_cur_car);
                c->EFlags |= 0x10000;           /* RF: resume without re-trigger */
                return EXCEPTION_CONTINUE_EXECUTION;
            }
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* one dump of the exe's .data/.bss (0x46b000..0x53f000) when the probes are armed */
static void dump_globals(void)
{
    char path[MAX_PATH];
    FILE *f;
    path_in_dir(path, "open2h_globals.bin");
    f = fopen(path, "wb");
    if (f) {
        fwrite((void *)0x46b000, 1, 0x53f000 - 0x46b000, f);
        fclose(f);
        hlog("globals dumped at step %u", g_steps);
    }
}

/* full snapshot of the readable committed memory before car 0's step `step`:
   open2h_mem_<step>.bin = records (u32 base, u32 size, bytes) */
static int g_snap[16], g_snap_n;

static void snapshot(unsigned step)
{
    char path[MAX_PATH], name[40];
    FILE *f;
    BYTE *a = (BYTE *)0x10000;
    MEMORY_BASIC_INFORMATION mi;
    unsigned long total = 0, n = 0;
    snprintf(name, sizeof name, "open2h_mem_%u.bin", step);
    path_in_dir(path, name);
    f = fopen(path, "wb");
    if (!f)
        return;
    setvbuf(f, NULL, _IOFBF, 4 << 20);
    while ((ULONG_PTR)a < 0x7fff0000 && VirtualQuery(a, &mi, sizeof mi)) {
        DWORD p = mi.Protect & 0xff;
        int ok = mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE))
            && (p == PAGE_READONLY || p == PAGE_READWRITE || p == PAGE_WRITECOPY || p == PAGE_EXECUTE_READ
                || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY);
        if (ok) {
            DWORD hdr[2];
            hdr[0] = (DWORD)(ULONG_PTR)mi.BaseAddress;
            hdr[1] = (DWORD)mi.RegionSize;
            fwrite(hdr, 4, 2, f);
            fwrite(mi.BaseAddress, 1, mi.RegionSize, f);
            total += (unsigned long)mi.RegionSize;
            n++;
        }
        a = (BYTE *)mi.BaseAddress + mi.RegionSize;
    }
    fclose(f);
    hlog("snapshot before step %u: %lu regions, %lu MB", step, n, total >> 20);
}

static void probe_arm(int on)
{
    ULONG_PTR a = (ULONG_PTR)on;
    if (on)
        dump_globals();
    RaiseException(PROBE_EXC_ARM, 0, 1, &a);
    g_probe_armed = on;
    hlog("probes %s at step %u", on ? "armed" : "disarmed", g_steps);
}

static void probe_setup(void)
{
    char key[16], buf[128], path[MAX_PATH], ini[MAX_PATH];
    int i;
    path_in_dir(ini, "open2h.ini");
    for (i = 0; i < 4; i++) {
        snprintf(key, sizeof key, "Addr%d", i + 1);
        GetPrivateProfileStringA("probe", key, "", buf, sizeof buf, ini);
        if (buf[0])
            g_probe_addr[g_probe_n++] = strtoul(buf, NULL, 16);
    }
    GetPrivateProfileStringA("probe", "Snapshot", "", buf, sizeof buf, ini);
    {
        char *s = buf, *e;
        while (*s && g_snap_n < 16) {
            long v = strtol(s, &e, 10);
            if (e == s)
                break;
            g_snap[g_snap_n++] = (int)v;
            s = *e ? e + 1 : e;
        }
    }
    g_probe_from = GetPrivateProfileIntA("probe", "FromStep", 300, ini);
    g_probe_to = g_probe_from + GetPrivateProfileIntA("probe", "Steps", 0, ini);
    if (g_probe_to <= g_probe_from)
        return;
    path_in_dir(path, "open2h_probe.bin");
    g_prb = fopen(path, "wb");
    if (g_prb)
        setvbuf(g_prb, NULL, _IOFBF, 4 << 20);
    for (i = 0; i < g_probe_n; i++)
        hlog("probe %d at %08lx", i + 1, g_probe_addr[i]);
    hlog("probe steps %d..%d, record %u bytes", g_probe_from, g_probe_to, (unsigned)sizeof(probe_rec));
}

/* ---- physics logging ---- */
static void __cdecl phys_run(float *car, float dt);

static void __cdecl physics_hook(float *car, float dt)
{
    int idx = (int)(((DWORD)car - CARS_BASE) / CAR_STRIDE);
    int rec = probe_active();
    if (g_prb && !g_probe_armed && rec && g_probe_n)
        probe_arm(1);
    if (g_prb && g_probe_armed && !rec)
        probe_arm(0);
    if (idx == 0) {
        int i;
        for (i = 0; i < g_snap_n; i++)
            if (g_snap[i] == (int)g_steps)
                snapshot(g_steps);
    }
    g_cur_car = car;
    if (rec) {
        probe_write(PROBE_BEFORE, NULL, car);
        fwrite(&dt, 4, 1, g_prb);              /* the step's dt follows a BEFORE record */
    }
    phys_run(car, dt);
    if (rec)
        probe_write(PROBE_AFTER, NULL, car);
    g_cur_car = NULL;
    if (g_exit_after && (int)g_steps >= g_exit_after && idx == 0) {
        hlog("ExitAfterStep %d reached, %.2f s simulated, ending the game", g_exit_after, g_time);
        swap_report();
        if (g_prb) fclose(g_prb);
        if (g_clk) fclose(g_clk);
        if (g_csv) fclose(g_csv);
        if (g_log) fclose(g_log);
        TerminateProcess(GetCurrentProcess(), 0);
    }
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

/* ---- wall clock: every GetTickCount the game code reads ----
 * [probe] Clock=1 wraps the exe's import slot; each call from the exe writes
 * u32 step, u32 return address, u32 value to open2h_clock.bin (the CD music
 * poll 0x454c90 returns to 0x454cb8, the track pick 0x454bb0 to 0x454c32). */
#pragma intrinsic(_ReturnAddress)
typedef DWORD (WINAPI *gtc_fn)(void);
static gtc_fn g_real_gtc;

static DWORD WINAPI gtc_hook(void)
{
    DWORD v = g_real_gtc(), ra = (DWORD)_ReturnAddress();
    if (g_clk && ra >= 0x401000 && ra < 0x468000) {
        DWORD r[3];
        r[0] = g_steps; r[1] = ra; r[2] = v;
        fwrite(r, 4, 3, g_clk);
    }
    return v;
}

/* The track's ambient sounds (0x442130, once a frame after the drawing, argument: the
 * camera's road point) draw intervals from the race's random generator (0x4481a0,
 * seed 0x46e384) while the camera is inside some zones. The camera is presentation
 * code, so the replay cannot follow it: with Clock=1 the call is wrapped and the clock
 * log gets three more records (same layout, marker return addresses): 0x80442130 the
 * argument, 0x80442131 the seed before, 0x80442132 the seed after. */
#define CALL_AMBIENT 0x00422cffu
#define FN_AMBIENT   0x00442130u
#define RACE_SEED    0x0046e384u

static void (__cdecl *g_amb_shadow)(int road);    /* [swap] Sound=2: the shadow call */

static void __cdecl ambient_hook(int road)
{
    DWORD r[9];
    r[0] = g_steps; r[1] = 0x80442130u; r[2] = (DWORD)road;
    r[3] = g_steps; r[4] = 0x80442131u; r[5] = *(DWORD *)RACE_SEED;
    if (g_amb_shadow)
        g_amb_shadow(road);
    else
        ((void (__cdecl *)(int))FN_AMBIENT)(road);
    r[6] = g_steps; r[7] = 0x80442132u; r[8] = *(DWORD *)RACE_SEED;
    if (g_clk)
        fwrite(r, 4, 9, g_clk);
}

/* The rain / snow particles (0x412a70, frame tail at 0x4219c7, only with 0x485724 set)
 * respawn the particles that leave a box around the camera with new random positions
 * from the same generator, so their draws follow the camera too. With Clock=1 the call
 * (whatever it calls by then: the original or the [swap] Tail wrapper) is wrapped and
 * the clock log gets 0x80412a70 the seed before and 0x80412a71 the seed after. */
#define CALL_PRECIP 0x004219c7u
static DWORD g_precip_next;

static void __cdecl precip_log_hook(void)
{
    DWORD r[6];
    r[0] = g_steps; r[1] = 0x80412a70u; r[2] = *(DWORD *)RACE_SEED;
    ((void (__cdecl *)(void))g_precip_next)();
    r[3] = g_steps; r[4] = 0x80412a71u; r[5] = *(DWORD *)RACE_SEED;
    if (g_clk)
        fwrite(r, 4, 6, g_clk);
}

static void clock_setup(void)
{
    char path[MAX_PATH], ini[MAX_PATH];
    DWORD old, *slot = (DWORD *)IAT_GETTICKCOUNT;
    path_in_dir(ini, "open2h.ini");
    if (!GetPrivateProfileIntA("probe", "Clock", 0, ini))
        return;
    if ((void *)*slot != (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetTickCount")) {
        hlog("clock: import slot %08lx is not GetTickCount (%08lx), not logged", IAT_GETTICKCOUNT, *slot);
        return;
    }
    path_in_dir(path, "open2h_clock.bin");
    g_clk = fopen(path, "wb");
    if (!g_clk)
        return;
    setvbuf(g_clk, NULL, _IOFBF, 1 << 16);
    g_real_gtc = (gtc_fn)*slot;
    if (VirtualProtect(slot, 4, PAGE_READWRITE, &old)) {
        *slot = (DWORD)gtc_hook;
        VirtualProtect(slot, 4, old, &old);
        hlog("clock: GetTickCount calls logged to open2h_clock.bin");
    }
    patch_call(CALL_AMBIENT, FN_AMBIENT, (void *)ambient_hook);
    if (*(BYTE *)CALL_PRECIP == 0xE8) {
        g_precip_next = CALL_PRECIP + 5 + *(DWORD *)(CALL_PRECIP + 1);
        patch_call(CALL_PRECIP, g_precip_next, (void *)precip_log_hook);
    }
}

/* ---- test mode: replaces the call to the front-end check ---- */
/* ---- test mode: a scripted player ([test] Player=1) ----
 * The record-lap race leaves no player (the session start 0x41ed31 sets 0x4ab8c0 to -1
 * while the record flag is on); with Player=1 that jump is taken always, so car 0 is
 * driven by the player's controls 0x428340. The input poll 0x448e30 (DirectInput) is
 * replaced at all its call sites (session start 0x41ed15, 0x41ed2c, 0x41ef24; the
 * controls 0x42834b) by a scripted driver that writes the poll's outputs: key bits
 * 0x4d8164, changed bits 0x4d8166, steering axis 0x4d8158 (+0x174, clamped to 0.8) and
 * pedal axis 0x4d815c (negative = throttle, positive = brake). It never reads the real
 * keyboard, so a background test race cannot pick up keys meant for another program.
 * The driver uses only the race state and the poll count (no random numbers of the
 * game). With Clock=1 each poll is logged: 0x80448e30 bits | changed << 16,
 * 0x80448e31 steering, 0x80448e32 pedal (f32 bits). Key bits (binding entry k at
 * 0x4d5000 = bit k): 0x10 item fire on press, 0x20 next item slot, 0x100 back onto
 * the road. */
#define FN_POLL      0x00448e30u
#define G_KEYS       0x004d8164u
#define G_KEYS_CHG   0x004d8166u
#define G_AX_STEER   0x004d8158u
#define G_AX_PEDAL   0x004d815cu
#define G_PLAYER_CAR 0x004ab8c0u
#define G_ROAD_PTS   0x004b2fb0u
#define G_ROAD_N     0x004b2e70u
static const DWORD poll_site[4] = {0x0041ed15u, 0x0041ed2cu, 0x0041ef24u, 0x0042834bu};
static unsigned g_polls, g_stuck_polls;
static float g_steer_sign = 1.0f;
static int g_player;

static void __cdecl player_poll(void)
{
    int pl = *(int *)G_PLAYER_CAR, n = *(int *)G_ROAD_N;
    WORD keys = 0, old = *(WORD *)G_KEYS;
    float steer = 0.0f, pedal = 0.0f;
    g_polls++;
    if ((DWORD)_ReturnAddress() == 0x0041ef29u) {
        /* the end screen (0x41ef24) waits for key 0x1 or 0x2: tap 0x1 */
        keys = g_polls % 20u < 10u ? 0x1 : 0;
        pl = -1;
    }
    if (pl >= 0 && pl < 8 && n > 0 && *(DWORD *)G_ROAD_PTS) {
        BYTE *a = (BYTE *)(CARS_BASE + CAR_STRIDE * (DWORD)pl);
        const float *r = (const float *)(*(DWORD *)G_ROAD_PTS + 0x68u * (DWORD)((*(int *)(a + 0xec) + 4) % n));
        float dx = r[0] - *(float *)(a + 0xac), dy = r[1] - *(float *)(a + 0xb0), dz = r[2] - *(float *)(a + 0xb4);
        float len = (float)sqrt(dx * dx + dy * dy + dz * dz);
        float speed = *(float *)(a + 0x238);
        if (len > 0.001f) {
            /* side axis of the car's matrix (0xf0, 0xfc, 0x108) against the way ahead */
            float side = (dx * *(float *)(a + 0xf0) + dy * *(float *)(a + 0xfc) + dz * *(float *)(a + 0x108)) / len;
            steer = g_steer_sign * side * 3.0f;
            if (steer > 1.0f) steer = 1.0f;
            if (steer < -1.0f) steer = -1.0f;
            pedal = (side > 0.6f || side < -0.6f) && speed > 20.0f ? 0.6f : -1.0f;
        }
        if ((g_polls / 300u) % 2u == 1u && g_polls % 300u < 4u)
            keys |= 0x10;                       /* fire: pressed for 4 polls every 600 */
        if (g_polls % 900u == 450u)
            keys |= 0x20;                       /* next item slot */
        /* stuck: slow for 300 polls once the start flag 0x40000 (countdown) is off */
        g_stuck_polls = speed < 1.0f && speed > -1.0f && !(*(DWORD *)(a + 0xa8) & 0x40000u) ? g_stuck_polls + 1 : 0;
        if (g_stuck_polls > 300u && g_stuck_polls < 306u)
            keys |= 0x100;                      /* back onto the road */
    }
    *(WORD *)G_KEYS = keys;
    *(WORD *)G_KEYS_CHG = (WORD)(keys ^ old);
    *(float *)G_AX_STEER = steer;
    *(float *)G_AX_PEDAL = pedal;
    if (g_clk) {
        DWORD rec[9];
        rec[0] = g_steps; rec[1] = 0x80448e30u; rec[2] = keys | (DWORD)(WORD)(keys ^ old) << 16;
        rec[3] = g_steps; rec[4] = 0x80448e31u; memcpy(&rec[5], &steer, 4);
        rec[6] = g_steps; rec[7] = 0x80448e32u; memcpy(&rec[8], &pedal, 4);
        fwrite(rec, 4, 9, g_clk);
    }
}

static void __cdecl no_flare(void) {}

static void player_setup(void)
{
    char s[16];
    int k, ok;
    if (!ini_int("Player", 0))
        return;
    ini_str("PlayerSteerSign", "1", s, sizeof s);
    g_steer_sign = (float)atof(s);
    ok = patch_byte(0x0041ed37u, 0x74, 0xEB);   /* keep the player slot in record-lap mode */
    for (k = 0; k < 4; k++)
        ok &= patch_call(poll_site[k], FN_POLL, (void *)player_poll);
    g_player = ok;
    hlog("scripted player in car 0 (steer sign %.0f): %s", g_steer_sign, ok ? "yes" : "patch failed");
}

/* [test] Replay=<file> (relative to the game folder): instead of a test race the
 * game's own replay viewer plays the file (0x43cd20(path, 1), as the game does for
 * Div\bench.rpy; it loads the level and runs the viewer loop 0x43d570). Its playback
 * call 0x43e452 is wrapped: the frame goes through the [swap] Playback setting (2 =
 * shadow), and once the file has played to its end (0x4c01d0 = 1, the viewer would
 * wait for ESC) or after ExitAfterStep viewer frames the game ends. The viewer's
 * clock runs on real time, so frame times differ between runs. */
static unsigned g_view_frames;
static void __cdecl play_hook(void);
static int g_swap_play_any;

static void __cdecl replay_frame_hook(void)
{
    if (g_swap_play_any == 2)
        play_hook();
    else
        ((void (__cdecl *)(void))0x0043f8f0u)();
    g_view_frames++;
    if (*(int *)0x004c01d0u == 1 || (g_exit_after && (int)g_view_frames >= g_exit_after)) {
        hlog("replay viewer: %u frames, playback frame %d, at end %d, ending the game", g_view_frames,
             *(int *)0x004bbd90u, *(int *)0x004c01d0u);
        swap_report();
        if (g_log) fclose(g_log);
        TerminateProcess(GetCurrentProcess(), 0);
    }
}

static int __cdecl test_main(void)
{
    char track[32], level[40], car[32], path[MAX_PATH];
    char replay[MAX_PATH];
    ini_str("Replay", "", replay, sizeof replay);
    if (replay[0]) {
        static char rpath[MAX_PATH];
        g_exit_after = ini_int("ExitAfterStep", 0);
        lstrcpynA(rpath, replay, MAX_PATH);
        patch_call(0x0043e452u, 0x0043f8f0u, (void *)replay_frame_hook);
        hlog("test replay: %s", rpath);
        return ((int (__cdecl *)(const char *, int))0x0043cd20u)(rpath, 1);
    }
    ini_str("Track", "Austria", track, sizeof track);
    ini_str("Level", "austria1", level, sizeof level);
    ini_str("Car", "MARK5", car, sizeof car);
    g_csv_every = ini_int("LogEvery", 1);
    g_exit_after = ini_int("ExitAfterStep", 0);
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
    {
        /* extra drivers: names into driver records 1.., driver count in the mode's code */
        char list[256], *t, *ctx = NULL;
        int n = 1;
        ini_str("Cars", "", list, sizeof list);
        for (t = strtok_s(list, ", ", &ctx); t && n < 8; t = strtok_s(NULL, ", ", &ctx), n++) {
            /* only the car code: the rest (grid position +0x92, item slots +0x96 = -1,
               display name +0x38) was set up by the game's start-up (0x44a1d0 etc.) */
            char *d = (char *)(DRIVERS_BASE + DRIVER_STRIDE * n);
            memset(d, 0, 12);
            lstrcpynA(d, t, 12);
        }
        if (n > 1) {
            DWORD old, *imm = (DWORD *)REC_NDRIVERS_IMM;
            if (*imm == 1 && VirtualProtect(imm, 4, PAGE_EXECUTE_READWRITE, &old)) {
                *imm = (DWORD)n;
                VirtualProtect(imm, 4, old, &old);
                FlushInstructionCache(GetCurrentProcess(), imm, 4);
                hlog("record-lap mode with %d drivers", n);
            } else {
                hlog("driver count patch at %08lx: unexpected bytes, one driver", REC_NDRIVERS_IMM);
            }
        }
    }
    if (*(short *)OPT_PCT_A == 0)
        *(short *)OPT_PCT_A = (short)ini_int("PercentA", 100);
    if (*(short *)OPT_GRIP_PCT == 0)
        *(short *)OPT_GRIP_PCT = (short)ini_int("GripPercent", 100);
    {
        /* bits to set in the options word the race setup reads (0x40 = items) */
        char opt[32];
        ini_str("Options", "", opt, sizeof opt);
        if (opt[0])
            *(DWORD *)OPT_WORD |= strtoul(opt, NULL, 0);
    }
    {
        /* race conditions of the options block (i16 +0x1c, 0x4d3e30): 0 day, 1 night,
           2 rain, 3 snow, 4 fog, 5 evening, 6 morning; -1 = keep the registry's */
        int w = ini_int("Weather", -1);
        if (w >= 0 && w <= 6)
            *(short *)0x004d3e30u = (short)w;
    }
    if (ini_int("Items", 0)) {
        /* the front end hands items (0x44a1d0) to the player only; give them to every
           driver of the test race (needs the items option 0x40) */
        /* it also clears +0x62..+0x79 of all 8 drivers, which the start-up filled
           (the front end sets them again later); keep them */
        static BYTE keep[8][24];
        int d, nd = *(int *)REC_NDRIVERS_IMM;
        for (d = 0; d < 8; d++)
            memcpy(keep[d], (BYTE *)(DRIVERS_BASE + DRIVER_STRIDE * d + 0x62), 24);
        for (d = 0; d < nd && d < 8; d++)
            ((void (__cdecl *)(int))FN_GIVE_ITEMS)(d);
        for (d = 0; d < 8; d++)
            memcpy((BYTE *)(DRIVERS_BASE + DRIVER_STRIDE * d + 0x62), keep[d], 24);
        hlog("items handed out to %d drivers", nd);
    }
    hlog("test race: track %s, level %s, car %s, pctA %d, grip %d, options %08lx",
         track, level, car, *(short *)OPT_PCT_A, *(short *)OPT_GRIP_PCT, *(DWORD *)OPT_WORD);

    ((void_fn)FN_RECORD_LAP)();

    hlog("race returned after %u physics steps, %.2f s simulated", g_steps, g_time);
    if (g_csv) {
        fclose(g_csv);
        g_csv = NULL;
    }
    if (g_prb) {
        fclose(g_prb);
        g_prb = NULL;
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

/* ---- [swap]: original routines replaced by the C port (engine/) ----
 * 1 = the C port runs instead of the original; 2 = shadow: both run, the
 * original's result is used and every difference is logged. */
typedef int (__cdecl *road_fn)(float, float, float, int);
static road_fn g_road_orig;     /* trampoline to the original */
static int g_swap_road;
static unsigned g_road_calls, g_road_bad;

static int __cdecl road_hook(float x, float y, float z, int idx)
{
    int r = n2_road_segment(x, y, z, idx);
    if (g_swap_road == 2) {
        int o = g_road_orig(x, y, z, idx);
        g_road_calls++;
        if (o != r && ++g_road_bad <= 20)
            hlog("swap road_segment differs: (%.9g %.9g %.9g %d) original %d, C %d", x, y, z, idx, o, r);
        return o;
    }
    return r;
}

/* Jump from a function's entry to `target`. The first n bytes (checked against
 * `expect`; they must be whole, position-independent instructions) move to a
 * trampoline, which is returned: calling it runs the original. */
static void *hook_entry(DWORD fn, const BYTE *expect, unsigned n, void *target)
{
    BYTE *p = (BYTE *)fn, *t;
    DWORD old;
    if (memcmp(p, expect, n) != 0) {
        hlog("hook %08lx: unexpected bytes, skipped", fn);
        return NULL;
    }
    t = (BYTE *)VirtualAlloc(NULL, n + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t)
        return NULL;
    memcpy(t, p, n);
    t[n] = 0xE9;
    *(DWORD *)(t + n + 1) = (fn + n) - ((DWORD)t + n + 5);
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9;
    *(DWORD *)(p + 1) = (DWORD)target - (fn + 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    hlog("hook %08lx -> %p (original via %p)", fn, target, t);
    return t;
}

/* Effect calls of the C physics step (engine/phys_fx.c): the game's function
 * fn with n dword arguments; esp is restored after the call, so stdcall and
 * cdecl functions both work. Muted during the C half of a shadow step. */
static int g_fx_mute;

static int g_swap_items;

static uint32_t cam_mouse_fx(uint32_t *buf);
static uint32_t cam_acquire_fx(void);

uint32_t n2_fx(uint32_t fn, int n, const uint32_t *a)
{
    uint32_t r;
    if (fn == N2_FX_MOUSE_STATE)                          /* the C camera's mouse read */
        return cam_mouse_fx((uint32_t *)a[1]);
    if (fn == N2_FX_MOUSE_ACQUIRE)
        return cam_acquire_fx();
    if (g_swap_items == 1 && fn == 0x0042c0f0u) {     /* C race code -> C items */
        n2_ai_items(a[0]);
        return 0;
    }
    if (g_swap_items == 1 && fn == 0x00442b50u) {
        n2_item_fire((int)a[0]);
        return 0;
    }
    if (g_player && fn == FN_POLL) {
        /* the C controls' input poll: the scripted driver. In a shadow run (muted, the
           original runs next and polls for real) the same values without counting
           the poll or logging it */
        if (g_fx_mute) {
            unsigned p = g_polls, st = g_stuck_polls;
            FILE *clk = g_clk;
            g_clk = NULL;
            player_poll();
            g_polls = p, g_stuck_polls = st, g_clk = clk;
        } else
            player_poll();
        return 0;
    }
    /* pure game routines (no output, only memory the shadow restores) run for real
       even when muted: 0x4253c0 = car constants (option test 0x448070 + sqrt) */
    if (g_fx_mute && fn != 0x004253c0u)
        return 0xFFFFFFFFu;
    __asm {
        mov esi, esp
        mov ecx, n
        mov edx, a
    push_args:
        test ecx, ecx
        jz do_call
        push dword ptr [edx + ecx * 4 - 4]
        dec ecx
        jmp push_args
    do_call:
        mov eax, fn
        call eax
        mov esp, esi
        mov r, eax
    }
    return r;
}

/* [swap] Physics: 1 = the C step (n2_physics_step) instead of 0x431a80;
 * 2 = shadow: the C step runs first with effects muted, its result is kept,
 * memory is put back and the original runs (the game goes on with the
 * original). Compared: .data and the vertex/polygon arrays of the cars' meshes,
 * in 64-byte blocks; differing blocks are counted per address. */
#define DATA_LO   0x0046b000u
#define DATA_HI   0x0053e914u
#define MESH_TAB  0x004af548u
#define SH_MAX_R  40
#define SH_HASH   4096
static int g_swap_phys;
static BYTE *g_sh_a, *g_sh_b;
static size_t g_sh_cap;

/* one shadowed routine: calls, differing calls, differing 64-byte blocks */
typedef struct {
    const char *name;
    unsigned calls, bad, logged;
    DWORD addr[SH_HASH];
    unsigned cnt[SH_HASH];
} sh_tab;

static void sh_count(sh_tab *t, DWORD blk)
{
    unsigned h = ((blk >> 6) * 2654435761u) >> 20, i;
    for (i = 0; i < SH_HASH; i++, h = (h + 1) & (SH_HASH - 1)) {
        if (t->addr[h] == blk || t->addr[h] == 0) {
            t->addr[h] = blk;
            t->cnt[h]++;
            return;
        }
    }
}

static int sh_ranges(DWORD *lo, DWORD *len, int meshes)
{
    int n = 0, j, k;
    lo[n] = DATA_LO; len[n++] = DATA_HI - DATA_LO;
    for (j = 0; meshes && j < 8; j++)
        for (k = 0; k < 2; k++) {
            short ty = *(short *)(CARS_BASE + CAR_STRIDE * j + (k ? 0x60 : 0x5e));
            DWORD rec = MESH_TAB + 28u * (DWORD)(int)ty, vp, pp;
            int nv, np, i, dup = 0;
            if (rec < DATA_LO || rec + 28 > DATA_HI)
                continue;
            nv = *(int *)rec; np = *(int *)(rec + 4);
            vp = *(DWORD *)(rec + 0x10); pp = *(DWORD *)(rec + 0x14);
            if (!(nv > 0 && nv < 5000 && np > 0 && np < 5000) || !vp || !pp)
                continue;
            for (i = 1; i < n; i++)
                if (lo[i] == vp)
                    dup = 1;
            if (dup || n + 2 > SH_MAX_R)
                continue;
            lo[n] = vp; len[n++] = 36u * (DWORD)nv;
            lo[n] = pp; len[n++] = 76u * (DWORD)np;
        }
    return n;
}

/* Shadow call: the C routine first with effects muted, its memory kept, memory
 * put back, then the original (the game goes on with the original's result);
 * both cdecl, called with (car, dt) - the race routines ignore what they do not
 * take. The physics step also writes the cars' mesh arrays (meshes = 1). */
typedef void (__cdecl *sh_fn)(uint32_t car, float dt);

static void shadow_call(sh_tab *t, sh_fn c_fn, sh_fn o_fn, uint32_t car, float dt, int meshes)
{
    DWORD lo[SH_MAX_R], len[SH_MAX_R], tot = 0, off;
    int n = sh_ranges(lo, len, meshes), i, bad = 0;
    for (i = 0; i < n; i++)
        tot += len[i];
    if (tot > g_sh_cap) {
        free(g_sh_a); free(g_sh_b);
        g_sh_a = (BYTE *)malloc(tot); g_sh_b = (BYTE *)malloc(tot);
        g_sh_cap = (g_sh_a && g_sh_b) ? tot : 0;
        if (!g_sh_cap) {
            o_fn(car, dt);
            return;
        }
    }
    for (i = 0, off = 0; i < n; off += len[i++])
        memcpy(g_sh_a + off, (void *)lo[i], len[i]);
    g_fx_mute = 1;
    c_fn(car, dt);
    g_fx_mute = 0;
    for (i = 0, off = 0; i < n; off += len[i++]) {
        memcpy(g_sh_b + off, (void *)lo[i], len[i]);
        memcpy((void *)lo[i], g_sh_a + off, len[i]);
    }
    o_fn(car, dt);
    t->calls++;
    for (i = 0, off = 0; i < n; off += len[i++]) {
        DWORD b;
        if (memcmp(g_sh_b + off, (void *)lo[i], len[i]) == 0)
            continue;
        for (b = 0; b < len[i]; b += 64) {
            DWORD k = len[i] - b < 64 ? len[i] - b : 64;
            if (memcmp(g_sh_b + off + b, (BYTE *)lo[i] + b, k) != 0) {
                sh_count(t, lo[i] + b);
                if (!bad && t->logged < 20) {
                    DWORD x;
                    for (x = 0; x < k && g_sh_b[off + b + x] == ((BYTE *)lo[i])[b + x]; x++)
                        ;
                    hlog("swap %s differs: call %u car %d dt %.9g, first at %08lx", t->name,
                         t->calls, car ? (int)((car - CARS_BASE) / CAR_STRIDE) : -1, dt, lo[i] + b + x);
                    t->logged++;
                }
                bad = 1;
            }
        }
    }
    if (bad)
        t->bad++;
}

static void sh_report(const sh_tab *t)
{
    int i, shown = 0;
    hlog("swap %s: %u calls, %u differ", t->name, t->calls, t->bad);
    for (i = 0; i < SH_HASH && shown < 200; i++)
        if (t->cnt[i]) {
            hlog("swap %s block %08lx: %u calls", t->name, t->addr[i], t->cnt[i]);
            shown++;
        }
}

static sh_tab g_sh_phys = {"physics"};

static void __cdecl phys_run(float *car, float dt)
{
    if (g_swap_phys == 1)
        n2_physics_step((uint32_t)car, dt);
    else if (g_swap_phys == 2)
        shadow_call(&g_sh_phys, (sh_fn)n2_physics_step, (sh_fn)FN_PHYSICS, (uint32_t)car, dt, 1);
    else
        ((physics_fn)FN_PHYSICS)(car, dt);
}

/* pi/2 - acos(h) as at 0x42b344 / 0x42b3c0 (engine/race.h): the game's CRT acos
 * and the same fsubr, in the game's x87 state */
#define FN_ACOS     0x0045c894u
#define PI_HALF_F64 0x00468c48u
double n2_acos_sub(double h)
{
    double r;
    __asm {
        sub esp, 8
        fld h
        fstp qword ptr [esp]
        mov eax, FN_ACOS
        call eax
        add esp, 8
        mov eax, PI_HALF_F64
        fsubr qword ptr [eax]
        fstp r
    }
    return r;
}

/* [swap] Race: the race logic and driver AI between the physics steps
 * (engine/race_ai.c) at their call sites in the race loop. 1 = C port, 2 = shadow
 * (like Physics=2, .data only). Network races and replays keep the originals. */
#define NET_MODE    0x004c5b00u
#define REPLAY_MODE 0x004ba188u
#define RACE_N 6
static int g_swap_race;
static unsigned g_race_orig_calls;
static const DWORD race_site[RACE_N] = {0x0041fc7cu, 0x00420182u, 0x0042019au, 0x004219ebu, 0x0041faceu, 0x0041fad3u};
static const DWORD race_orig[RACE_N] = {0x00429570u, 0x00426ee0u, 0x00427520u, 0x004290f0u, 0x0043a060u, 0x00428ee0u};
static sh_tab g_sh_race[RACE_N] = {{"driver_ai"}, {"lap_update"}, {"ranking"}, {"pit_stop"}, {"slipstream"}, {"road_extents"}};

static void race_run(int k, uint32_t car)
{
    static const sh_fn c_fn[RACE_N] = {(sh_fn)n2_driver_ai, (sh_fn)n2_lap_update, (sh_fn)n2_ranking,
                                       (sh_fn)n2_pit_stop, (sh_fn)n2_slipstream, (sh_fn)n2_road_extents};
    sh_fn o_fn = (sh_fn)race_orig[k];
    if (*(DWORD *)NET_MODE || *(DWORD *)REPLAY_MODE) {
        g_race_orig_calls++;
        o_fn(car, 0.0f);
    } else if (g_swap_race == 2)
        shadow_call(&g_sh_race[k], c_fn[k], o_fn, car, 0.0f, 0);
    else
        c_fn[k](car, 0.0f);
}

static void __cdecl race_hook0(uint32_t car) { race_run(0, car); }
static void __cdecl race_hook1(uint32_t car) { race_run(1, car); }
static void __cdecl race_hook2(void) { race_run(2, 0); }
static void __cdecl race_hook3(uint32_t car) { race_run(3, car); }
static void __cdecl race_hook4(void) { race_run(4, 0); }
static void __cdecl race_hook5(void) { race_run(5, 0); }

static void race_install(void)
{
    static void *const hook[RACE_N] = {(void *)race_hook0, (void *)race_hook1, (void *)race_hook2,
                                       (void *)race_hook3, (void *)race_hook4, (void *)race_hook5};
    int k;
    for (k = 0; k < RACE_N; k++)
        patch_call(race_site[k], race_orig[k], hook[k]);
}

/* [swap] Items: the item code (engine/items_*.c) at the original's call sites
 * outside the item code: the frame tail's item timers and object pools
 * (0x42199a..0x4219c2), item use 0x443ef0, item fire 0x442b50 (player controls,
 * driver AI) and the computer drivers' item use 0x42c0f0; with Race=1 the C race
 * code calls the C items through n2_fx. 1 = C port, 2 = shadow (like Physics=2,
 * .data and the cars' meshes). Network races and replays keep the originals. */
#define ITEM_N 12
typedef struct { DWORD site, orig; int routine; } item_site;
static const item_site g_item_site[] = {
    {0x0042199au, 0x00443fa0u, 0}, {0x0042199fu, 0x00413240u, 1}, {0x004219a4u, 0x00447210u, 2},
    {0x004219a9u, 0x004461e0u, 3}, {0x004219aeu, 0x00413620u, 4}, {0x004219b3u, 0x00444ef0u, 5},
    {0x004219b8u, 0x004454d0u, 6}, {0x004219bdu, 0x00413840u, 7}, {0x004219c2u, 0x00413350u, 8},
    {0x0041f182u, 0x00443ef0u, 9}, {0x00428b73u, 0x00443ef0u, 9}, {0x00428e21u, 0x00443ef0u, 9},
    {0x00428e95u, 0x00443ef0u, 9}, {0x00428b53u, 0x00442b50u, 10}, {0x00429914u, 0x00442b50u, 10},
    {0x0042ae81u, 0x0042c0f0u, 11},
};
static const DWORD item_orig[ITEM_N] = {0x00443fa0u, 0x00413240u, 0x00447210u, 0x004461e0u, 0x00413620u,
                                        0x00444ef0u, 0x004454d0u, 0x00413840u, 0x00413350u, 0x00443ef0u,
                                        0x00442b50u, 0x0042c0f0u};
static sh_tab g_sh_item[ITEM_N] = {{"item_frame"}, {"proj_frame"}, {"fxobj_frame"}, {"pickup_frame"},
                                   {"boom_frame"}, {"pool5_frame"}, {"pool8_frame"}, {"fx_frame"},
                                   {"mark_frame"}, {"item_use"}, {"item_fire"}, {"ai_items"}};
static unsigned g_item_orig_calls;

static void __cdecl c_item_use(uint32_t c, float dt) { (void)dt; n2_item_use((int)c); }
static void __cdecl c_item_fire(uint32_t c, float dt) { (void)dt; n2_item_fire((int)c); }

static void item_run(int k, uint32_t arg)
{
    static const sh_fn c_fn[ITEM_N] = {(sh_fn)n2_item_frame, (sh_fn)n2_proj_frame, (sh_fn)n2_fxobj_frame,
                                       (sh_fn)n2_pickup_frame, (sh_fn)n2_boom_frame, (sh_fn)n2_pool5_frame,
                                       (sh_fn)n2_pool8_frame, (sh_fn)n2_fx_frame, (sh_fn)n2_mark_frame,
                                       c_item_use, c_item_fire, (sh_fn)n2_ai_items};
    sh_fn o_fn = (sh_fn)item_orig[k];
    if (*(DWORD *)NET_MODE || *(DWORD *)REPLAY_MODE) {
        g_item_orig_calls++;
        o_fn(arg, 0.0f);
    } else if (g_swap_items == 2)
        shadow_call(&g_sh_item[k], c_fn[k], o_fn, arg, 0.0f, 1);
    else
        c_fn[k](arg, 0.0f);
}

#define ITEM_HOOK(k) static void __cdecl item_hook##k(uint32_t a) { item_run(k, a); }
ITEM_HOOK(0) ITEM_HOOK(1) ITEM_HOOK(2) ITEM_HOOK(3) ITEM_HOOK(4) ITEM_HOOK(5)
ITEM_HOOK(6) ITEM_HOOK(7) ITEM_HOOK(8) ITEM_HOOK(9) ITEM_HOOK(10) ITEM_HOOK(11)

static void item_install(void)
{
    static void *const hook[ITEM_N] = {(void *)item_hook0, (void *)item_hook1, (void *)item_hook2,
                                       (void *)item_hook3, (void *)item_hook4, (void *)item_hook5,
                                       (void *)item_hook6, (void *)item_hook7, (void *)item_hook8,
                                       (void *)item_hook9, (void *)item_hook10, (void *)item_hook11};
    int i;
    for (i = 0; i < (int)(sizeof g_item_site / sizeof g_item_site[0]); i++)
        patch_call(g_item_site[i].site, g_item_site[i].orig, hook[g_item_site[i].routine]);
}

/* [swap] Tail: the rest of the frame tail (engine/tail_fx.c, tail_misc.c) at its call
 * sites: dust 0x411460 (0x421990), sparks 0x411020 (0x421995), rain / snow particles
 * 0x412a70 (0x4219c7; its replay caller 0x43f593 keeps the original) and the player's
 * target lock 0x447d00 (0x4219cc). 1 = C port, 2 = shadow (.data). Network races and
 * replays keep the originals. */
#define TAIL_N 4
static int g_swap_tail;
static unsigned g_tail_orig_calls;
static const DWORD tail_site[TAIL_N] = {0x00421990u, 0x00421995u, 0x004219c7u, 0x004219ccu};
static const DWORD tail_orig[TAIL_N] = {0x00411460u, 0x00411020u, 0x00412a70u, 0x00447d00u};
static sh_tab g_sh_tail[TAIL_N] = {{"dust_frame"}, {"spark_frame"}, {"precip_frame"}, {"target_lock"}};

static void tail_run(int k)
{
    static const sh_fn c_fn[TAIL_N] = {(sh_fn)n2_dust_frame, (sh_fn)n2_spark_frame, (sh_fn)n2_precip_frame,
                                       (sh_fn)n2_target_lock};
    sh_fn o_fn = (sh_fn)tail_orig[k];
    if (*(DWORD *)NET_MODE || *(DWORD *)REPLAY_MODE) {
        g_tail_orig_calls++;
        o_fn(0, 0.0f);
    } else if (g_swap_tail == 2)
        shadow_call(&g_sh_tail[k], c_fn[k], o_fn, 0, 0.0f, 0);
    else
        c_fn[k](0, 0.0f);
}

static void __cdecl tail_hook0(void) { tail_run(0); }
static void __cdecl tail_hook1(void) { tail_run(1); }
static void __cdecl tail_hook2(void) { tail_run(2); }
static void __cdecl tail_hook3(void) { tail_run(3); }

static void tail_install(void)
{
    static void *const hook[TAIL_N] = {(void *)tail_hook0, (void *)tail_hook1, (void *)tail_hook2,
                                       (void *)tail_hook3};
    int k;
    for (k = 0; k < TAIL_N; k++)
        patch_call(tail_site[k], tail_orig[k], hook[k]);
}

/* [swap] Controls: the player's controls 0x428340 (engine/controls.c) at the driver
 * loop's call 0x41fc5d. Its input poll goes through n2_fx (with [test] Player=1 the
 * scripted driver; muted in the shadow's C run, the same values without counting the
 * poll). 1 = C port, 2 = shadow (.data). Network races and replays keep the original. */
#define CALL_CONTROLS 0x0041fc5du
#define FN_CONTROLS   0x00428340u
static int g_swap_ctl;
static unsigned g_ctl_orig_calls;
static sh_tab g_sh_ctl = {"player_controls"};

static void __cdecl c_controls(uint32_t car, float dt) { (void)dt; n2_player_controls(car); }

static void __cdecl ctl_hook(uint32_t car)
{
    sh_fn o_fn = (sh_fn)FN_CONTROLS;
    if (*(DWORD *)NET_MODE || *(DWORD *)REPLAY_MODE) {
        g_ctl_orig_calls++;
        o_fn(car, 0.0f);
    } else if (g_swap_ctl == 2)
        shadow_call(&g_sh_ctl, c_controls, o_fn, car, 0.0f, 1);
    else
        n2_player_controls(car);
}

/* [swap] Recorder: the replay recorder (engine/recorder.c). 1 = the C port at the
 * entries of the frame routine 0x43a260 and the event routines 0x43b610 (sound) and
 * 0x43b6b0 (looped channel) - a jmp, so every caller (game and C code) gets it; the
 * port does the original's mode checks itself. 2 = shadow of the frame routine at its
 * call 0x421ced (.data), the events stay original. Its file writes (fwrite 0x45c270)
 * go through n2_fx (muted in the shadow's C run). */
#define CALL_RECORD 0x00421cedu
#define FN_RECORD   0x0043a260u
static int g_swap_rec;
static sh_tab g_sh_rec = {"record_frame"};

static void __cdecl c_record(uint32_t car, float dt) { (void)car; (void)dt; n2_record_frame(); }
static void __cdecl o_record(uint32_t car, float dt) { (void)car; (void)dt; ((void (__cdecl *)(void))FN_RECORD)(); }
static void __cdecl rec_hook(void) { shadow_call(&g_sh_rec, c_record, o_record, 0, 0.0f, 0); }

static int patch_jmp(DWORD fn, void *target)
{
    BYTE *p = (BYTE *)fn;
    DWORD old;
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    p[0] = 0xE9;
    *(DWORD *)(p + 1) = (DWORD)target - (fn + 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    hlog("jmp %08lx -> %p", fn, target);
    return 1;
}

/* [swap] Camera: the race loop's inline camera block 0x421164..0x421982 (engine/camera.c,
 * locals of the race function by esp offset). The mouse read inside it (DirectInput
 * GetDeviceState at 0x4492d2) goes through cam_mouse_get, which keeps the last state for
 * the shadow and logs it with Clock=1 (0x804492c0 hr, 0x804492c1..c4 dx, dy, dz, buttons).
 * 1 = jmp at 0x421164 to the C block, back at 0x421982.
 * 2 = shadow: the original block runs; at its end the C block runs on the state saved at
 * its start (mouse = the original's read), .data and the locals are compared, then the
 * original's result is put back. */
#define CAM_START   0x00421164u
#define CAM_END     0x00421982u
#define CAM_LOC     0x110u
static int g_swap_cam;
static sh_tab g_sh_cam = {"camera"};
static BYTE *g_cam_a, *g_cam_b;
static BYTE g_cam_la[CAM_LOC], g_cam_lb[CAM_LOC];
static DWORD g_cam_hr = 0xFFFFFFFFu, g_cam_ms[4];
static unsigned g_cam_loc_bad;

static HRESULT __stdcall cam_mouse_get(void *dev, DWORD size, void *buf)
{
    typedef HRESULT (__stdcall *gds_fn)(void *, DWORD, void *);
    gds_fn f = (gds_fn)(*(void ***)dev)[9];
    HRESULT hr = f(dev, size, buf);
    g_cam_hr = (DWORD)hr;
    memcpy(g_cam_ms, buf, size < 16 ? size : 16);
    if (g_clk) {
        DWORD rec[15];
        int k;
        rec[0] = g_steps; rec[1] = 0x804492c0u; rec[2] = (DWORD)hr;
        for (k = 0; k < 4; k++) {
            rec[3 + 3 * k] = g_steps; rec[4 + 3 * k] = 0x804492c1u + (DWORD)k; rec[5 + 3 * k] = g_cam_ms[k];
        }
        fwrite(rec, 4, 15, g_clk);
    }
    return hr;
}

/* the C block's mouse read (n2_fx FN_MOUSE_DEV): the device call itself, or in the shadow
   the state the original block just read */
static uint32_t cam_mouse_fx(uint32_t *buf)
{
    if (g_fx_mute) {
        memcpy(buf, g_cam_ms, 16);
        return g_cam_hr;
    }
    return (uint32_t)cam_mouse_get(*(void **)0x004d4accu, 16, buf);
}

static uint32_t cam_acquire_fx(void)
{
    typedef HRESULT (__stdcall *acq_fn)(void *);
    void *dev = *(void **)0x004d4accu;
    if (g_fx_mute)
        return 0;
    return (uint32_t)((acq_fn)(*(void ***)dev)[7])(dev);
}

static void __cdecl cam_save(BYTE *esp)
{
    if (!g_cam_a)
        g_cam_a = (BYTE *)malloc(DATA_HI - DATA_LO), g_cam_b = (BYTE *)malloc(DATA_HI - DATA_LO);
    if (!g_cam_a || !g_cam_b)
        return;
    memcpy(g_cam_a, (void *)DATA_LO, DATA_HI - DATA_LO);
    memcpy(g_cam_la, esp, CAM_LOC);
}

static void __cdecl cam_check(BYTE *esp)
{
    DWORD b;
    int bad = 0;
    if (!g_cam_a || !g_cam_b)
        return;
    memcpy(g_cam_b, (void *)DATA_LO, DATA_HI - DATA_LO);       /* the original's result */
    memcpy(g_cam_lb, esp, CAM_LOC);
    memcpy((void *)DATA_LO, g_cam_a, DATA_HI - DATA_LO);       /* back to the start */
    memcpy(esp, g_cam_la, CAM_LOC);
    g_fx_mute = 1;
    n2_camera_frame((n2_cam_loc *)esp);
    g_fx_mute = 0;
    g_sh_cam.calls++;
    for (b = 0; b < DATA_HI - DATA_LO; b += 64) {
        DWORD k = DATA_HI - DATA_LO - b < 64 ? DATA_HI - DATA_LO - b : 64;
        if (memcmp(g_cam_b + b, (BYTE *)DATA_LO + b, k) != 0) {
            sh_count(&g_sh_cam, DATA_LO + b);
            if (!bad && g_sh_cam.logged < 20) {
                DWORD x;
                for (x = 0; x < k && g_cam_b[b + x] == ((BYTE *)DATA_LO)[b + x]; x++)
                    ;
                hlog("swap camera differs: call %u, first at %08lx", g_sh_cam.calls, DATA_LO + b + x);
                g_sh_cam.logged++;
            }
            bad = 1;
        }
    }
    if (memcmp(g_cam_lb, esp, CAM_LOC) != 0) {
        DWORD x;
        for (x = 0; g_cam_lb[x] == esp[x]; x++)
            ;
        if (g_cam_loc_bad++ < 20)
            hlog("swap camera locals differ: call %u, first at esp+%02lx", g_sh_cam.calls, x);
        bad = 1;
    }
    if (bad)
        g_sh_cam.bad++;
    memcpy((void *)DATA_LO, g_cam_b, DATA_HI - DATA_LO);       /* the game goes on with the original */
    memcpy(esp, g_cam_lb, CAM_LOC);
}

/* live: the block in C, then on at 0x421982 (ebx / ebp are not changed by the block,
   esi / edi are dead after it) */
static __declspec(naked) void cam_live_stub(void)
{
    __asm {
        mov eax, esp
        push eax
        call n2_camera_frame
        add esp, 4
        mov eax, CAM_END
        jmp eax
    }
}

/* shadow: save at the start (then the displaced mov eax, [ebp+4]; mov esi, [ebp+8]) */
static __declspec(naked) void cam_pre_stub(void)
{
    __asm {
        pushad
        lea eax, [esp + 32]
        push eax
        call cam_save
        add esp, 4
        popad
        mov eax, [ebp + 4]
        mov esi, [ebp + 8]
        push 0x0042116a
        ret
    }
}

/* shadow: compare at the end (then the displaced mov eax, [ebx+0x30]; mov ecx, [ebp+0x44]) */
static __declspec(naked) void cam_post_stub(void)
{
    __asm {
        pushad
        lea eax, [esp + 32]
        push eax
        call cam_check
        add esp, 4
        popad
        mov eax, [ebx + 0x30]
        mov ecx, [ebp + 0x44]
        push 0x00421988
        ret
    }
}

static int g_cam_mouse_on;

static int cam_mouse_install(void)
{
    /* 0x4492cc: mov ecx,[eax]; push edx; push 0x10; push eax; call [ecx+0x24]
       -> push edx; push 0x10; push eax; call cam_mouse_get */
    static const BYTE want[9] = {0x8B, 0x08, 0x52, 0x6A, 0x10, 0x50, 0xFF, 0x51, 0x24};
    BYTE *p = (BYTE *)0x004492ccu;
    DWORD old;
    if (g_cam_mouse_on)
        return 1;
    if (memcmp(p, want, 9) != 0 || !VirtualProtect(p, 9, PAGE_EXECUTE_READWRITE, &old)) {
        hlog("mouse read site 0x4492cc does not match, not wrapped");
        return 0;
    }
    p[0] = 0x52; p[1] = 0x6A; p[2] = 0x10; p[3] = 0x50; p[4] = 0xE8;
    *(DWORD *)(p + 5) = (DWORD)cam_mouse_get - (0x004492ccu + 9);
    VirtualProtect(p, 9, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 9);
    g_cam_mouse_on = 1;
    hlog("mouse read 0x4492d2 wrapped");
    return 1;
}

static void cam_install(void)
{
    if (!cam_mouse_install()) {
        hlog("[swap] Camera off");
        g_swap_cam = 0;
        return;
    }
    if (g_swap_cam == 1)
        patch_jmp(CAM_START, (void *)cam_live_stub);
    else {
        patch_jmp(CAM_START, (void *)cam_pre_stub);
        patch_jmp(CAM_END, (void *)cam_post_stub);
    }
}

/* [swap] Sound: the race frame's sound logic (engine/sound.c).
 * 1 = the C port: jmp at the ambient sounds' entry 0x442130 (n2_ambient_frame; the
 *     Clock=1 wrapper at 0x422cff still logs around it) and at the camera car's sound
 *     block 0x4201a4..0x42041f (inline, race locals; after it the original has ebx = the
 *     camera car, ebp = its body, esi = 0, edi = 1).
 * 2 = shadow of the ambient sounds (needs [probe] Clock=1, whose wrapper makes the
 *     call): the C routine muted first, then the original, .data compared. Muted
 *     sound-library calls return -1 (no channel), so the channel fields the original
 *     fills from the device differ by design (zone / point channels 0x4c1f10.., 0x4c171a..,
 *     0x4c16f4); everything else must be equal. The sound library 0x452xxx stays the
 *     game's (n2_fx). */
#define CS_START 0x004201a4u
#define CS_END   0x0042041fu
static int g_swap_snd;
static sh_tab g_sh_amb = {"ambient_sounds"};

static void __cdecl c_amb(uint32_t road, float dt) { (void)dt; n2_ambient_frame(road); }
static void __cdecl o_amb(uint32_t road, float dt) { (void)dt; ((void (__cdecl *)(int))FN_AMBIENT)((int)road); }
static void __cdecl amb_shadow(int road) { shadow_call(&g_sh_amb, c_amb, o_amb, (uint32_t)road, 0.0f, 0); }

static __declspec(naked) void cs_live_stub(void)
{
    __asm {
        mov eax, esp
        push eax
        call n2_car_sounds
        add esp, 4
        mov eax, dword ptr ds:[0x004af498]
        imul eax, eax, 0x778
        lea ebx, [eax + 0x004ab8d8]
        lea ebp, [ebx + 0xa8]
        xor esi, esi
        mov edi, 1
        mov eax, CS_END
        jmp eax
    }
}

/* [swap] Playback: replay playback (engine/playback.c). 1 = jmp at the entries of the
 * playback frame 0x43f8f0, its event players 0x4412c0 (skids), 0x4413b0 (clouds),
 * 0x441610 (objects), 0x4410c0 (sounds) and the lap ghost 0x43bf40 to the C port;
 * 2 = shadow of the playback frame at its race-loop call 0x421d49 (.data; muted sound
 * calls make the channel fields differ). Only runs when the playback mode 0x4ba188 is
 * set (viewer / ghosts), never in a plain test race. */
#define CALL_PLAYBACK 0x00421d49u
#define FN_PLAYBACK   0x0043f8f0u
static int g_swap_play;
static sh_tab g_sh_play = {"playback_frame"};
static void __cdecl c_play(uint32_t car, float dt) { (void)car; (void)dt; n2_playback_frame(); }
static void __cdecl o_play(uint32_t car, float dt) { (void)car; (void)dt; ((void (__cdecl *)(void))FN_PLAYBACK)(); }
static void __cdecl play_hook(void) { shadow_call(&g_sh_play, c_play, o_play, 0, 0.0f, 0); }

static void swap_setup(void)
{
    /* mov ecx, [esp+0x10]; mov eax, [road table] */
    static const BYTE road_entry[9] = {0x8B, 0x4C, 0x24, 0x10, 0xA1, 0xB0, 0x2F, 0x4B, 0x00};
    char ini[MAX_PATH];
    path_in_dir(ini, "open2h.ini");
    g_swap_road = GetPrivateProfileIntA("swap", "RoadSegment", 0, ini);
    if (g_swap_road) {
        g_road_orig = (road_fn)hook_entry(FN_ROAD_SEGMENT, road_entry, 9, (void *)road_hook);
        if (!g_road_orig)
            g_swap_road = 0;
        hlog("[swap] RoadSegment=%d (%s), MXCSR %08x", g_swap_road,
             g_swap_road == 2 ? "shadow" : g_swap_road ? "C port" : "off", _mm_getcsr());
    }
    g_swap_phys = GetPrivateProfileIntA("swap", "Physics", 0, ini);
    if (g_swap_phys < 0 || g_swap_phys > 2)
        g_swap_phys = 0;
    if (g_swap_phys)
        hlog("[swap] Physics=%d (%s)", g_swap_phys, g_swap_phys == 2 ? "shadow" : "C port");
    g_swap_race = GetPrivateProfileIntA("swap", "Race", 0, ini);
    if (g_swap_race < 0 || g_swap_race > 2)
        g_swap_race = 0;
    if (g_swap_race) {
        hlog("[swap] Race=%d (%s)", g_swap_race, g_swap_race == 2 ? "shadow" : "C port");
        race_install();
    }
    g_swap_items = GetPrivateProfileIntA("swap", "Items", 0, ini);
    if (g_swap_items < 0 || g_swap_items > 2)
        g_swap_items = 0;
    if (g_swap_items) {
        hlog("[swap] Items=%d (%s)", g_swap_items, g_swap_items == 2 ? "shadow" : "C port");
        item_install();
    }
    g_swap_tail = GetPrivateProfileIntA("swap", "Tail", 0, ini);
    if (g_swap_tail < 0 || g_swap_tail > 2)
        g_swap_tail = 0;
    if (g_swap_tail) {
        hlog("[swap] Tail=%d (%s)", g_swap_tail, g_swap_tail == 2 ? "shadow" : "C port");
        tail_install();
    }
    g_swap_ctl = GetPrivateProfileIntA("swap", "Controls", 0, ini);
    if (g_swap_ctl < 0 || g_swap_ctl > 2)
        g_swap_ctl = 0;
    if (g_swap_ctl) {
        hlog("[swap] Controls=%d (%s)", g_swap_ctl, g_swap_ctl == 2 ? "shadow" : "C port");
        patch_call(CALL_CONTROLS, FN_CONTROLS, (void *)ctl_hook);
    }
    g_swap_rec = GetPrivateProfileIntA("swap", "Recorder", 0, ini);
    if (g_swap_rec == 1) {
        hlog("[swap] Recorder=1 (C port)");
        patch_jmp(FN_RECORD, (void *)n2_record_frame);
        patch_jmp(0x0043b610u, (void *)n2_record_sound);
        patch_jmp(0x0043b6b0u, (void *)n2_record_channel);
    } else if (g_swap_rec == 2) {
        hlog("[swap] Recorder=2 (shadow of the frame routine)");
        patch_call(CALL_RECORD, FN_RECORD, (void *)rec_hook);
    }
    g_swap_play = GetPrivateProfileIntA("swap", "Playback", 0, ini);
    g_swap_play_any = g_swap_play;
    if (g_swap_play == 1) {
        hlog("[swap] Playback=1 (C port)");
        patch_jmp(FN_PLAYBACK, (void *)n2_playback_frame);
        patch_jmp(0x004412c0u, (void *)n2_playback_skids);
        patch_jmp(0x004413b0u, (void *)n2_playback_clouds);
        patch_jmp(0x00441610u, (void *)n2_playback_objects);
        patch_jmp(0x004410c0u, (void *)n2_playback_sounds);
        patch_jmp(0x0043bf40u, (void *)n2_playback_lap_ghost);
    } else if (g_swap_play == 2) {
        hlog("[swap] Playback=2 (shadow of the playback frame)");
        patch_call(CALL_PLAYBACK, FN_PLAYBACK, (void *)play_hook);
    }
    g_swap_snd = GetPrivateProfileIntA("swap", "Sound", 0, ini);
    if (g_swap_snd == 1) {
        hlog("[swap] Sound=1 (C port)");
        patch_jmp(FN_AMBIENT, (void *)n2_ambient_frame);
        patch_jmp(CS_START, (void *)cs_live_stub);
    } else if (g_swap_snd == 2) {
        hlog("[swap] Sound=2 (shadow of the ambient sounds, through the Clock=1 wrapper)");
        g_amb_shadow = amb_shadow;
    }
    g_swap_cam = GetPrivateProfileIntA("swap", "Camera", 0, ini);
    if (g_swap_cam < 0 || g_swap_cam > 2)
        g_swap_cam = 0;
    if (g_swap_cam) {
        hlog("[swap] Camera=%d (%s)", g_swap_cam, g_swap_cam == 2 ? "shadow" : "C port");
        cam_install();
    }
}

static void swap_report(void)
{
    if (g_swap_road == 2)
        hlog("swap road_segment: %u calls, %u differ, MXCSR %08x", g_road_calls, g_road_bad, _mm_getcsr());
    if (g_swap_phys == 2)
        sh_report(&g_sh_phys);
    if (g_swap_race) {
        int k;
        hlog("swap race: %u calls kept the original (network or replay)", g_race_orig_calls);
        for (k = 0; g_swap_race == 2 && k < RACE_N; k++)
            sh_report(&g_sh_race[k]);
    }
    if (g_swap_items) {
        int k;
        hlog("swap items: %u calls kept the original (network or replay)", g_item_orig_calls);
        for (k = 0; g_swap_items == 2 && k < ITEM_N; k++)
            sh_report(&g_sh_item[k]);
    }
    if (g_swap_tail) {
        int k;
        hlog("swap tail: %u calls kept the original (network or replay)", g_tail_orig_calls);
        for (k = 0; g_swap_tail == 2 && k < TAIL_N; k++)
            sh_report(&g_sh_tail[k]);
    }
    if (g_swap_rec == 2)
        sh_report(&g_sh_rec);
    if (g_swap_snd == 2)
        sh_report(&g_sh_amb);
    if (g_swap_play == 2)
        sh_report(&g_sh_play);
    if (g_swap_cam == 2) {
        sh_report(&g_sh_cam);
        hlog("swap camera: locals differ in %u calls", g_cam_loc_bad);
    }
    if (g_swap_ctl) {
        hlog("swap controls: %u calls kept the original (network or replay)", g_ctl_orig_calls);
        if (g_swap_ctl == 2)
            sh_report(&g_sh_ctl);
    }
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
    swap_setup();
    if (ini_int("Enable", 0)) {
        AddVectoredExceptionHandler(1, probe_veh);
        probe_setup();
        clock_setup();
        if (g_clk)
            cam_mouse_install();       /* the mouse state goes to the clock log */
        patch_call(CALL_MENU, FN_MENU_STUB, (void *)test_main);
        player_setup();
        if (ini_int("Background", 1)) {
            /* WM_ACTIVATEAPP stores the focus state at 0x52afe4 (0x45531d); while it is
               0 the message loop parks in WaitMessage (tests at 0x4493bb, 0x449484), so
               an unfocused test race barely moves. jne -> jmp keeps it running. */
            int ok = patch_byte(0x004493bbu, 0x75, 0xEB) & patch_byte(0x00449484u, 0x75, 0xEB);
            /* the frame's flip (surface vtable +0x2c at 0x40e48c) is retried at 0x40e497
               until it succeeds, which it does not while the window is minimized: one
               retry only (jne 0x40e497 -> 2 nops) */
            ok &= patch_byte(0x0040e4a6u, 0x75, 0x90) &
                  patch_byte(0x0040e4a7u, 0xEF, 0x90);
            /* 0x411e60 (called at 0x40ccca by day without fog) reads back pixels of a
               locked 16-bit surface around the sun's screen position (lens flare);
               hidden or minimized, the lock fails and it reads through a null pointer
               (run22: access violation at 0x4121a1). Drawing only: skipped */
            ok &= patch_call(0x0040cccau, 0x00411e60u, (void *)no_flare);
            hlog("test race keeps running in the background: %s", ok ? "yes" : "patch failed");
        }
        patch_call(CALL_PHYSICS, FN_PHYSICS, (void *)physics_hook);
    } else {
        hlog("test mode off");
        if (g_swap_phys)
            patch_call(CALL_PHYSICS, FN_PHYSICS, (void *)phys_run);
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
        if (g_prb)
            fclose(g_prb);
        if (g_clk)
            fclose(g_clk);
        swap_report();
        hlog("unloaded");
        if (g_log)
            fclose(g_log);
    }
    return TRUE;
}
