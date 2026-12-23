/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the live race, see race.h. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <io.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "race.h"
#include "cheat.h"
#include "n1car.h"
#include "log.h"
#include "audio.h"
#include "n1track.h"
#include "n1arms.h"
#include "../engine/world.h"
#include "../engine/items_ai.h"
#include "../engine/items_fire.h"
#include "../engine/items_proj.h"
#include "../engine/race.h"
#include "../engine/road.h"
#include "../engine/sound.h"

/* ---- the engine's 32-bit address space, used from address 0 of a reserved range ---- */
#define SPACE     0x80000000u
#define SCRATCH   0x7eff8000u            /* where the item code keeps hit points */
#define IMAGE     0x00400000u
#define IMAGE_END 0x00540000u
uint8_t *n2_base;

int n2_heap_commit(uint32_t a, uint32_t n)
{
    return n < 0x10000000u && a < SPACE - 0x10000000u && (!n || VirtualAlloc(n2_base + a, n, MEM_COMMIT, PAGE_READWRITE) != NULL);
}

static race_files g_files;
static unsigned *g_into;                                 /* which check sum the files belong to now */

static unsigned mix(unsigned h, const uint8_t *b, size_t n)
{
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

uint8_t *n2_load_file(const char *path, size_t *size)
{
    size_t n = 0;
    uint8_t *b = n2d_load(path, &n);
    if (g_into)
        *g_into = mix(*g_into * 31 + (unsigned)n + 1, b, b ? n : 0);
    if (size)
        *size = n;
    return b;
}

void race_loaded(race_files *out) { *out = g_files; }

static int fresh_memory(void)                             /* the engine's address space, all zero */
{
    if (!n2_base && (n2_base = VirtualAlloc(NULL, SPACE, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE)) == NULL)
        return 0;
    VirtualFree(n2_base, SPACE, MEM_DECOMMIT);
    return VirtualAlloc(n2_base + IMAGE, IMAGE_END - IMAGE, MEM_COMMIT, PAGE_READWRITE) != NULL
        && VirtualAlloc(n2_base + N2_OWN, SCRATCH + 0x8000 - N2_OWN, MEM_COMMIT, PAGE_READWRITE) != NULL;
}

/* link times of version 1.0.4: the GOG games (German with the Tune-Up, English) and the German KingSize edition */
#define GERMAN   0x3b137b62u
#define ENGLISH  0x3b1f8318u
#define KINGSIZE 0x3b137bd0u
#define KNOWN(at) ((at) == GERMAN || (at) == ENGLISH || (at) == KINGSIZE)

/* The other n2_arc.exe are the same program with other texts; these have other lengths, so some of the data
 * the engine reads lie a few bytes elsewhere. They are found through the code of both builds (the same instruction
 * names the German and the other place) and copied to the German places; the strings of three lists go to the
 * page of the resources, which the engine does not read. */
static int moves(const uint8_t *b, size_t n, uint32_t data, int king)
{
    static const uint32_t move[][4] = {                  /* German place, English place, KingSize's, bytes */
        {0x46b924, 0x46b958, 0x46b924, 3}, {0x46d254, 0x46d25c, 0x46d2a4, 4}, {0x46d7a0, 0x46d7a8, 0x46d7f0, 16}, {0x46d950, 0x46d958, 0x46d9a0, 18},
        {0x46de30, 0x46de30, 0x46de90, 52}, {0x46e0c0, 0x46e0b0, 0x46e120, 0x30}, {0x46e358, 0x46e348, 0x46e3b8, 0x54}, {0x46f5dc, 0x46f5cc, 0x46f64c, 4}};
    static const uint32_t list[][4] = {{0x46d258, 0x46d260, 0x46d2a8, 2}, {0x46e040, 0x46e030, 0x46e0a0, 32}, {0x46e428, 0x46e418, 0x46e498, 8}};
    uint32_t pool = 0x53f000, i, j;
#define AT(a) ((a) - 0x46b000u + data)
    if (!data || AT(0x472800u) > n)
        return 0;
    for (i = 0; i < sizeof move / sizeof *move; i++)
        memcpy(n2_base + move[i][0], b + AT(move[i][1 + king]), move[i][3]);
    for (i = 0; i < sizeof list / sizeof *list; i++)
        for (j = 0; j < list[i][3]; j++) {
            uint32_t p, len;
            memcpy(&p, b + AT(list[i][1 + king]) + 4 * j, 4);
            if (p && (p < 0x46b000u || p >= 0x472800u))
                return 0;
            len = p ? (uint32_t)strnlen((const char *)b + AT(p), 64) + 1 : 0;
            if (pool + len > IMAGE_END)
                return 0;
            memcpy(n2_base + pool, b + AT(p), len);
            n2_put_u32(list[i][0] + 4 * j, p ? pool : 0), pool += len;
        }
#undef AT
    return 1;
}

const char *race_check_program(const char *dir)          /* at the start: n2_arc.exe there and of a known build? */
{
    char path[300];
    uint8_t b[0x400];
    uint32_t pe, at;
    size_t n = 0;
    FILE *f;
    snprintf(path, sizeof path, "%s\\n2_arc.exe", dir);
    if ((f = fopen(path, "rb")) == NULL)
        return "n2_arc.exe is missing in the game folder|n2_arc.exe fehlt im Spielordner";
    n = fread(b, 1, sizeof b, f), fclose(f);
    memcpy(&pe, b + 0x3c, 4);
    if (n < 0x200 || pe > n - 0x10 || memcmp(b + pe, "PE\0\0", 4))
        return "n2_arc.exe is damaged|n2_arc.exe ist besch\xe4" "digt";
    memcpy(&at, b + pe + 8, 4);
    return KNOWN(at) ? NULL
        : "this n2_arc.exe is not version 1.0.4 (the GOG version, German or English, or KingSize with the update 1.0.4a); please update the game to 1.0.4"
          "|diese n2_arc.exe ist nicht Version 1.0.4 (die GOG-Fassung, deutsch oder englisch, oder KingSize mit dem Update 1.0.4a); bitte das Spiel auf 1.0.4 bringen";
}

static const char *load_program(const char *dir)         /* the original's constant tables: from the player's own n2_arc.exe */
{
    char path[300];
    size_t n;
    uint8_t *b;
    uint32_t pe, at, data = 0;
    int i, count;
    snprintf(path, sizeof path, "%s\\n2_arc.exe", dir);
    if ((b = n2d_load_file(path, &n)) == NULL)
        return "n2_arc.exe is missing in the game folder";
    memcpy(&pe, b + 0x3c, 4);
    if (n < 0x400 || pe > n - 0x200 || memcmp(b + pe, "PE\0\0", 4))
        goto bad;
    memcpy(&at, b + pe + 8, 4);
    if (!KNOWN(at)) {
        free(b);
        return "this version of n2_arc.exe is not supported yet (only 1.0.4, German or English, and KingSize 1.0.4a)";
    }
    count = b[pe + 6];
    for (i = 0; i < count; i++) {
        uint32_t h[4];                                   /* size in memory, address, size in the file, place in the file */
        uint32_t s = pe + 0xf8 + 40u * (uint32_t)i;
        if (s + 40 > n)
            goto bad;
        memcpy(h, b + s + 8, 16);
        if (h[2] > n || h[3] > n - h[2] || h[1] > IMAGE_END - IMAGE || h[2] > IMAGE_END - IMAGE - h[1])
            goto bad;
        memcpy(n2_base + IMAGE + h[1], b + h[3], h[2]);
        if (h[1] == 0x6b000)
            data = h[3];
    }
    if (at != GERMAN && !moves(b, n, data, at == KINGSIZE))
        goto bad;
    free(b);
    return NULL;
bad:
    free(b);
    return "n2_arc.exe is damaged";
}

/* ---- what the engine calls: the rest of the original program ---- */
static n2d_replay *g_rec;
static int g_room, g_skid_room, g_cloud_room, g_spark_room, g_noise_room, g_shot_room;
static race_input g_in;
static race_hand g_hand[RACE_CARS];                      /* race between computers: everybody's */
static int g_before;                                     /* keys of the step before */
static const char *g_error;

static void *grow(void *p, int *room, int need, size_t size)     /* doubles; the old block stays valid on failure */
{
    void *q;
    int n = *room ? *room : 256;
    if (need <= *room)
        return p;
    while (n < need)
        n *= 2;
    if ((q = realloc(p, size * (size_t)n)) == NULL)
        return NULL;
    *room = n;
    return q;
}

static int g_seat;                                       /* the car of this computer; outside it is car 0 */
static int own(int c) { return c == 0 ? g_seat : c == g_seat ? 0 : c; }

static float now(void) { return (float)g_rec->nframes / RACE_RATE; }

static void add_skid(uint32_t q)                         /* 0x43b820: normal, then 4 corners with their strength */
{
    n2d_skid *s = grow(g_rec->skid, &g_skid_room, g_rec->nskids + 1, sizeof *s);
    uint32_t k;
    if (!s)
        return;
    g_rec->skid = s;
    s += g_rec->nskids++;
    s->time = now();
    for (k = 0; k < 4; k++)
        n2_rd(q + 12 + 16 * k, s->p[k], 12), n2_rd(q + 24 + 16 * k, &s->dark[k], 4);
}

static void add_cloud(uint32_t p)                        /* 0x43b8d0 */
{
    n2d_cloud *c = grow(g_rec->cloud, &g_cloud_room, g_rec->nclouds + 1, sizeof *c);
    if (!c)
        return;
    g_rec->cloud = c;
    c += g_rec->nclouds++;
    c->time = now();
    n2_rd(p + 4, c->pos, 12), n2_rd(p + 0x10, c->vel, 12);
    c->size = (float)n2_f32(p + 0x1c), c->life = (float)n2_f32(p + 0x20);
    c->angle = (float)n2_f32(p + 0x28), c->spin = (float)n2_f32(p + 0x2c), c->color = n2_u16(p + 2);
}

static void add_noise(float range, float volume, const uint32_t *pos, int sound, int channel, int c)      /* 0x43b610, 0x43b6b0 */
{
    n2d_noise *o = grow(g_rec->noise, &g_noise_room, g_rec->nnoises + 1, sizeof *o);
    if (!o)
        return;
    g_rec->noise = o;
    o += g_rec->nnoises++;
    memset(o, 0, sizeof *o);
    o->time = now(), o->range = range, o->volume = volume, o->sound = sound, o->channel = channel, o->car = c;
    if (pos)
        memcpy(o->pos, pos, 12);
}

/* ---- sound: the engine's handles count the files it found, as in the original ---- */
static int g_sound, g_handle[1024], g_nhandle, g_away;   /* g_away: the camera does not travel with the car */
static float g_volume[3] = {1, 1, 1}, g_ear[12];
static int g_speaker, g_around, g_call;                  /* the track's sounds are made now; its single call */
static int g_boost = -1;
static float g_boost_loud;
static double g_heard;                                   /* recordings: time of the last frame */
static int g_channel[32], g_channel_sound[32], g_inside; /* voices of the recording's channels, + 1, and what they play */

int n2_load_sample(const char *path, int always)
{
    int s = g_sound == 1 ? audio_load(path) : -1;
    if (g_sound == 2) {                                  /* for checks: only whether the file is there */
        uint8_t *b = n2d_load(path, NULL);
        s = b ? 0 : -1;
        free(b);
    }
    if ((s < 0 && !always) || g_nhandle == 1024)
        return -1;
    g_handle[g_nhandle] = s;
    return g_nhandle++;
}

static float fl(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }

/* Steps are computed several times, their sounds are to be heard once: what a step starts is remembered, and when it is
 * computed again it gets the same voice. What is missing then had been guessed wrong; a lasting sound is ended. */
static struct { int step, voice, loop, again; uint32_t what, how; } g_played[64];
static int g_nplayed, g_newest, g_listening, g_last_heard;             /* newest step so far; the sounds that go on are made now */

static int together_play(uint32_t fn, const uint32_t *a)
{
    int step = n2_i32(N2_OWN + 0xc), i, c;
    for (i = 0; i < g_nplayed; i++)
        if (!g_played[i].again && g_played[i].what == a[0] && g_played[i].how == a[2] && g_played[i].loop == (a[1] != 0) && abs(g_played[i].step - step) < 4)
            return g_played[i].again = 1, g_played[i].voice;
    if (step < g_newest - 30 && !a[1])                   /* long past: after a break */
        return -1;
    c = audio_play(g_handle[a[0]], a[1] != 0, (int)a[2], fn == 0x452540 ? fl(a[3]) : 0);
    if (g_nplayed < 64)
        g_played[g_nplayed].step = step, g_played[g_nplayed].voice = c, g_played[g_nplayed].loop = a[1] != 0, g_played[g_nplayed].again = 2,
        g_played[g_nplayed].what = a[0], g_played[g_nplayed++].how = a[2];
    return c;
}

static struct { int step, voice; } g_ended[64];
static int g_nended;
static int together_ended(int voice)                     /* the end of a sound is often learned late; 1 = done already, the voice may be another's now */
{
    int step = n2_i32(N2_OWN + 0xc), i;
    for (i = 0; i < g_nended; i++)
        if (g_ended[i].voice == voice && abs(g_ended[i].step - step) < 4)
            return 1;
    if (g_nended < 64)
        g_ended[g_nended].step = step, g_ended[g_nended++].voice = voice;
    return 0;
}

static int together_known(int voice)                     /* this step has already done it */
{
    int i;
    if (n2_i32(N2_OWN + 0xc) > g_newest)
        return 0;
    for (i = 0; i < g_nplayed; i++)
        if (g_played[i].voice == voice && g_played[i].again == 2)
            return 0;
    return 1;
}

void race_heard(int step)
{
    int i, n = 0;
    for (i = 0; i < g_nplayed; i++)
        if (g_played[i].step > step)
            g_played[n] = g_played[i], g_played[n++].again = 0;
    g_nplayed = n;
    for (i = n = 0; i < g_nended; i++)
        if (g_ended[i].step > step)
            g_ended[n++] = g_ended[i];
    g_nended = n;
}

static int g_mute;
void race_mute(int on) { g_mute = on; }

static uint32_t sound_call(uint32_t fn, const uint32_t *a)
{
    static const float still[3];
    int c = (int)a[0];
    if (g_mute && n2_together() && !g_listening)
        return fn == 0x452540 || fn == 0x452580 ? 0xffffffffu : 0;
    if (n2_together() && !g_listening && fn != 0x452540 && fn != 0x452580 && (fn == 0x452760 ? together_ended(c) : together_known(c)))
        return 0;
    switch (fn) {
    case 0x452540: case 0x452580:
        if (c < 0 || c >= g_nhandle || g_handle[c] < 0)
            return 0xffffffffu;
        if (n2_together() && !g_listening)
            return (uint32_t)together_play(fn, a);
        c = audio_play(g_handle[c], a[1] != 0, (int)a[2], fn == 0x452540 ? fl(a[3]) : 0);
        g_call = g_around && !a[1] ? c : -1;
        return (uint32_t)c;
    case 0x452760: audio_stop(c); break;
    case 0x4527b0: audio_range(c, fl(a[1])); break;
    case 0x452800:                                       /* the original forgets its volume setting for single calls */
        audio_volume(c, c == g_call ? fl(a[1]) * g_volume[2] : fl(a[1]));
        break;
    case 0x452890: audio_pan(c, fl(a[1])); break;
    case 0x452900: audio_pitch(c, fl(a[1])); break;
    case 0x4529a0: audio_mode(c, (int)a[1]); break;
    case 0x452b70: audio_place(c, (const float *)(a + 1), (const float *)(a + 4)); break;
    case 0x452a20: g_around = 1, audio_listener(g_ear, g_ear + 3, g_ear + 9, g_away ? still : (const float *)(a + 4)); break;
    case 0x452c90: g_around = 0, g_call = -1, audio_update(); break;
    case 0x4522f0: audio_echo(a[0] != 0); break;
    default: return 0xffffffffu;
    }
    return 0;
}

static void volumes(void)
{
    uint32_t word;
    if (!n2_base || !n2_i32(CAR_COUNT))
        return;
    word = n2_u32(0x4d3e3c) & ~0x400000u;
    n2_put_f32(0x4c16f8, g_volume[0]), n2_put_f32(0x4c3100, g_volume[1]), n2_put_f32(0x4c3188, g_volume[2]);
    n2_put_u32(0x4d3e3c, word | (g_speaker ? 0x400000u : 0));
}

void race_volumes(int own, int others, int track, int speaker)
{
    g_volume[0] = own / 100.0f, g_volume[1] = others / 100.0f, g_volume[2] = track / 100.0f, g_speaker = speaker;
    if (g_sound == 1)
        volumes();
}

void race_ears(const float *pos, const float *right, const float *up, const float *fwd)
{
    memcpy(g_ear, pos, 12), memcpy(g_ear + 3, right, 12), memcpy(g_ear + 6, up, 12), memcpy(g_ear + 9, fwd, 12);
}

uint32_t n2_fx(uint32_t fn, int n, const uint32_t *a)
{
    static const uint32_t none[8];
    if (fn >= 0x4522f0 && fn < 0x453000)
        return g_sound == 1 ? sound_call(fn, n ? a : none) : 0xffffffffu;
    switch (fn) {
    case 0x43b610: if (g_rec) add_noise(fl(a[4]), fl(a[5]), a + 1, (int)a[0], -1, 0); break;
    case 0x43b6b0: if (g_rec && (int)a[1] >= 0) add_noise(60, 1, NULL, (int)a[0], (int)a[1], (int)a[2] < 0 ? -1 : own((int)a[2])); break;
    case 0x42c0f0: n2_ai_items(a[0]); return 0;
    case 0x442b50: n2_item_fire((int)a[0]); return 0;
    case 0x44bf30: return 0;                             /* network: nobody there */
    case 0x43b820: if (g_rec) add_skid(a[0]); break;
    case 0x43b8d0: if (g_rec) add_cloud(a[0]); break;
    case 0x448e30:                                       /* input */
        if (n2_people()) {
            int c = n2_i32(N2_PLAYER) & 7, keys = g_hand[c].keys, changed = keys ^ n2_i32(N2_SEAT(c));
            n2_put_u32(N2_SEAT(c), (uint32_t)keys);
            n1arms_input(c, &keys, &changed);            /* N1's ball bearings, chosen like an item */
            n2_put_i16(0x4d8164, (int16_t)keys), n2_put_i16(0x4d8166, (int16_t)changed);
            n2_put_f32(0x4d8158, (float)g_hand[c].steer / RACE_AXIS), n2_put_f32(0x4d815c, -(float)g_hand[c].pedal / RACE_AXIS);
            return 0;
        } else {
            int keys = g_in.keys, changed = g_in.keys ^ g_before;
            g_before = g_in.keys;
            n1arms_input(n2_i32(N2_PLAYER), &keys, &changed);
            n2_put_i16(0x4d8164, (int16_t)keys), n2_put_i16(0x4d8166, (int16_t)changed);
            n2_put_f32(0x4d8158, g_in.steer), n2_put_f32(0x4d815c, -g_in.pedal);
        }
        return 0;
    }
    return 0xffffffffu;                                  /* sounds: no free voice */
}

/* pi/2 - acos(h) for 0 <= h < 1 as the original's x87 code has it: acos to 64 bits, the difference to 53.
 * Computed in pairs of doubles (value + small rest). */
typedef struct { double hi, lo; } dd;
static dd two_sum(double a, double b) { dd r; double t; r.hi = a + b, t = r.hi - a, r.lo = (a - (r.hi - t)) + (b - t); return r; }
static dd dd_mul(dd a, dd b)
{
    dd r, s;
    r.hi = a.hi * b.hi, r.lo = fma(a.hi, b.hi, -r.hi) + (a.hi * b.lo + a.lo * b.hi);
    s.hi = r.hi + r.lo, s.lo = r.lo - (s.hi - r.hi);
    return s;
}
static dd dd_add(dd a, dd b)
{
    dd r = two_sum(a.hi, b.hi), s;
    r.lo += a.lo + b.lo;
    s.hi = r.hi + r.lo, s.lo = r.lo - (s.hi - r.hi);
    return s;
}
static dd dd_div(dd a, double b)
{
    dd r, p;
    r.hi = a.hi / b, p.hi = r.hi * b, p.lo = fma(r.hi, b, -p.hi);
    r.lo = ((a.hi - p.hi) - p.lo + a.lo) / b;
    return r;
}
static void dd_sincos(dd x, dd *s, dd *c)                /* Taylor; |x| <= pi/2 */
{
    dd t = {1, 0}, sum[2] = {{0, 0}, {0, 0}};
    int k;
    for (k = 0; k < 34; k++) {
        dd u = t;
        if (k & 2)
            u.hi = -u.hi, u.lo = -u.lo;
        sum[k & 1] = dd_add(sum[k & 1], u);
        t = dd_div(dd_mul(t, x), k + 1);
    }
    *c = sum[0], *s = sum[1];
}

double n2_acos_sub(double h)
{
    double y, q, e;
    dd th, s, c, r;
    int k;
    if (h == 1.0)
        return 1.570796326795;
    if (!(h >= 0.0 && h < 1.0))
        return NAN;
    y = sqrt((1.0 + h) * (1.0 - h));                     /* the angle of (h, y): sin(angle - guess) = (y c - h s) / |.| */
    th.hi = n2_atan2(y, h), th.lo = 0;
    dd_sincos(th, &s, &c);
    r = dd_mul(c, (dd){y, 0}), s = dd_mul(s, (dd){-h, 0});
    r = dd_add(r, s);
    th = two_sum(th.hi, r.hi / (h * h + y * y));
    frexp(th.hi, &k);
    q = ldexp(1.0, k - 64);                              /* to the 64-bit mantissa of the register */
    th.lo = nearbyint(th.lo / q) * q;
    e = 1.570796326795 - th.hi;                          /* exact enough: both are close to 1, or the rest does not matter */
    r = two_sum(1.570796326795, -th.hi);
    e = r.hi + (r.lo - th.lo);
    return e;
}

/* ---- race ---- */
static int by_name(const void *a, const void *b)         /* like the game finds them: upper case order */
{
    const char *x = *(const char *const *)a, *y = *(const char *const *)b;
    for (; *x && toupper((unsigned char)*x) == toupper((unsigned char)*y); x++, y++)
        ;
    return toupper((unsigned char)*x) - toupper((unsigned char)*y);
}

static int load_cars(const char *dir, const race_options *o)
{
    char path[300], *name[256];
    struct _finddata_t f;
    intptr_t h;
    int n = 0, i, got;
    if (o && o->people) {                                /* only those that race, so that other cars in somebody's folder do not matter */
        const char *one[RACE_CARS];
        for (i = 0; i < o->ncars; i++)
            one[i] = o->car[i].car;
        qsort((void *)one, (size_t)o->ncars, sizeof *one, by_name);
        for (i = 0; i < o->ncars; i++)
            if (!n || by_name(&one[i], &one[n - 1]))
                one[n++] = one[i];
        return n2_load_car_types(one, n);
    }
    snprintf(path, sizeof path, "%s\\Autos\\*", dir);
    if ((h = _findfirst(path, &f)) == -1)
        return 0;
    do
        if (f.attrib & _A_SUBDIR && f.name[0] != '.' && n < 256 && (name[n] = _strdup(f.name)) != NULL)
            n++;
    while (!_findnext(h, &f));
    _findclose(h);
    if (n2d_extra()[0])                                  /* the two cars that only the demo has */
        for (i = 0; i < 2 && n < 256; i++)
            if ((name[n] = _strdup(i ? "vw" : "ford")) != NULL)
                n++;
    for (i = 0; i < n1_cars() && n < 256; i++)           /* the cars of N.I.C.E. 1 (n1car.c) */
        if ((name[n] = _strdup(n1_car(i))) != NULL)
            n++;
    qsort(name, (size_t)n, sizeof *name, by_name);
    got = n2_load_car_types((const char *const *)name, n);
    for (i = 0; i < n; i++)
        free(name[i]);
    return got;
}

static uint32_t car(int c) { return CARS + CAR_SIZE * (uint32_t)own(c); }
static uint32_t driver(int c) { return N2_DRIVERS + 372u * (uint32_t)own(c); }
static void put_name(uint32_t a, const char *s)
{
    char b[12] = {0};
    strncpy(b, s, 11);
    n2_wr(a, b, 12);
}

/* the item pools (docs/hook.md "Items"): address, number, size, live ones, place, matrix, shown as */
static const struct { uint32_t at; int n; uint32_t size, count, pos, rot, value; int kind; } pool[8] = {
    {0x4c3998, 32, 0x48, 0x4c47f4, 0x14, 0x24, 0x20, SHOT_OIL}, {0x4c47f8, 32, 0x48, 0x4c47f0, 8, 0x24, 0, SHOT_TRACER},
    {0x4c42b0, 16, 0x54, 0x4c42a4, 0x10, 0x30, 0, SHOT_ROCKET}, {0x4c3198, 32, 0x40, 0x4c3194, 0xc, 0x1c, 0, SHOT_MINE},
    {0x4c50f8, 32, 0x50, 0x4c42a8, 0x10, 0x2c, 0, SHOT_GRENADE}, {0x49c788, 32, 0x18, 0x49930c, 0xc, 0, 4, SHOT_BOOM},
    {0x49ca90, 8, 0x38, 0x4a3a80, 0, 8, 4, SHOT_LIGHTNING}, {0x49c710, 6, 0x14, 0x49ca8c, 4, 0, 0x10, SHOT_BEAM}};

static void record_shots(n2d_replay *r)
{
    int p, i, j, k, n = r->shot_at[r->nframes];
    for (p = 0; p < 8; p++)
        for (i = 0; i < pool[p].n && n2_i32(pool[p].count) > 0; i++) {
            uint32_t s = pool[p].at + pool[p].size * (uint32_t)i;
            n2d_shot *o;
            if (n2_i16(s) < 0)
                continue;
            if ((o = grow(r->shot, &g_shot_room, n + 1, sizeof *o)) == NULL)
                return;
            r->shot = o, o += n++;
            memset(o, 0, sizeof *o);
            o->kind = pool[p].kind + (p == 0 && n2_i16(s)), o->slot = i, o->car = p > 5 && n2_i16(s + 2) >= 0 ? own(n2_i16(s + 2)) : -1;
            if (pool[p].pos)
                n2_rd(s + pool[p].pos, o->pos, 12);
            if (pool[p].value)
                o->size = (float)n2_f32(s + pool[p].value);
            for (j = 0; j < 3 && pool[p].rot; j++)
                for (k = 0; k < 3; k++)
                    o->rot[3 * j + k] = (float)n2_f32(s + pool[p].rot + 4u * (uint32_t)(3 * k + j));
            r->shot_at[r->nframes + 1] = n;
        }
    for (i = 0; i < N1_PATCHES; i++) {                   /* N1's ball bearings */
        n2d_shot *o;
        float pos[3], way[2], size;
        if (!n1arms_patch(i, pos, way, &size) || (o = grow(r->shot, &g_shot_room, n + 1, sizeof *o)) == NULL)
            continue;
        r->shot = o, o += n++;
        memset(o, 0, sizeof *o);
        o->kind = SHOT_BALLS, o->slot = i, o->car = -1, o->size = size, memcpy(o->pos, pos, 12);
        o->rot[0] = way[1], o->rot[2] = -way[0], o->rot[4] = 1, o->rot[6] = way[0], o->rot[8] = way[1];   /* rows: across, up, along */
        r->shot_at[r->nframes + 1] = n;
    }
}

static int g_dent_room, g_corner_room;

static void record_dents(n2d_replay *r)                  /* the engine pushes the corners of a hard hit car in; a new entry whenever something has moved */
{
    int c, i, j;
    for (c = 0; c < r->ncars; c++) {
        uint32_t e = N2_MESHES + 28u * (uint32_t)n2_i16(car(c) + 0x5e), v = n2_u32(e + 0x10) + 4;
        int n = n2_i32(e), same = 0;
        const n2d_dent *was = NULL;
        n2d_dent *d;
        float (*to)[4];
        for (i = r->ndents - 1; i >= 0 && !was; i--)
            was = r->dent[i].car == c ? &r->dent[i] : NULL;
        if (n <= 0 || n > 20000 || r->ncorners + n > 4000000 || (was && was->n != n))
            continue;
        for (i = 0, same = was != NULL; same && i < n; i++)
            for (j = 0; j < 4; j++)
                same &= r->corner[was->first + i][j] == (float)n2_f32(v + 36u * (uint32_t)i + (j < 3 ? 4u * (uint32_t)j : 0x1c));
        if (same || (d = grow(r->dent, &g_dent_room, r->ndents + 1, sizeof *d)) == NULL)
            continue;
        r->dent = d;
        if ((to = grow(r->corner, &g_corner_room, r->ncorners + n, sizeof *to)) == NULL)
            continue;
        r->corner = to, to += r->ncorners;
        for (i = 0; i < n; i++)
            for (j = 0; j < 4; j++)
                to[i][j] = (float)n2_f32(v + 36u * (uint32_t)i + (j < 3 ? 4u * (uint32_t)j : 0x1c));
        d += r->ndents++, d->frame = r->nframes, d->car = c, d->first = r->ncorners, d->n = n;
        r->ncorners += n;
    }
}

static int record(void)                                  /* one frame of the recording */
{
    n2d_replay *r = g_rec;
    int need = r->nframes + 2, room = g_room, i, k, j, n = 0;
    void *p;
    if ((p = grow(r->tick, &room, need, sizeof *r->tick)) == NULL) return 0;
    r->tick = p, room = g_room;
    if ((p = grow(r->spark_at, &room, need, sizeof *r->spark_at)) == NULL) return 0;
    r->spark_at = p, room = g_room;
    if ((p = grow(r->shot_at, &room, need, sizeof *r->shot_at)) == NULL) return 0;
    r->shot_at = p, room = g_room;
    if ((p = grow(r->pose, &room, need, sizeof *r->pose * (size_t)r->ncars)) == NULL) return 0;
    r->pose = p, g_room = room;
    r->tick[r->nframes] = (uint32_t)r->nframes;
    for (i = 0; i < r->ncars; i++) {
        n2d_pose *q = &r->pose[(size_t)r->nframes * r->ncars + i];
        uint32_t a = car(i);
        for (j = 0; j < 3; j++)                          /* the local axes are the matrix's columns */
            for (k = 0; k < 3; k++)
                q->rot[3 * j + k] = (float)n2_f32(a + 0xf0 + 4u * (uint32_t)(3 * k + j));
        n2_rd(a + 0xac, q->pos, 12);
        for (j = 0; j < 4; j++)
            q->wheel[j][0] = (float)n2_f32(a + 0x190 + 4u * (uint32_t)j), q->wheel[j][1] = (float)n2_f32(a + 0x154 + 4u * (uint32_t)j);
        q->steer = (float)n2_f32(a + 0x17c), q->brake = (float)n2_f32(a + 0x22c);
        q->rpm = (float)n2_f32(a + 0x224), q->throttle = (float)n2_f32(a + 0x278), q->slip = (float)n2_f32(a + 0x1a8);
    }
    if (!r->nframes)
        r->spark_at[0] = r->shot_at[0] = 0;
    r->shot_at[r->nframes + 1] = r->shot_at[r->nframes];
    record_shots(r);
    record_dents(r);
    r->nshots = r->shot_at[r->nframes + 1];
    for (i = 0; i < 256 && n2_i32(0x4a3a78); i++) {
        uint32_t s = N2_SPARKS + 0x34u * (uint32_t)i;
        n2d_spark *o;
        double total = n2_f32(s + 0x30), al;
        if (!n2_u16(s))
            continue;
        if ((o = grow(r->spark, &g_spark_room, r->nsparks + n + 1, sizeof *o)) == NULL)
            break;
        r->spark = o, o += r->nsparks + n++;
        al = total > 0 ? n2_f32(s + 0x2c) / total * 1.4 : 0;     /* 0x4111c0 */
        o->alpha = (float)(al > 1 ? 1 : al < 0.2 ? al * 5 : al);
        o->size = (float)n2_f32(s + 0x28);
        n2_rd(s + 4, o->pos, 12), n2_rd(s + 16, o->prev, 12);
    }
    r->nsparks += n;
    r->spark_at[++r->nframes] = r->nsparks;
    return 1;
}

static int guard(EXCEPTION_POINTERS *e)
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION)
        return EXCEPTION_CONTINUE_SEARCH;
    log_crash("engine broke off", e);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* ---- N.I.C.E. 1's jumps and loops: N2's physics stays as it is, this helps after each of its steps (only on N1 tracks,
 * the same on every computer). In the gap of a jump the air carries a car (gravity there N1_LIFT of the race's); a car that
 * fell into it is put behind it. Through a loop a car drives as in N.I.C.E. 1 (loop_ride). Switched off with n1plain.
 * Every car is to get round every track: gravity over a gap goes by the car's speed (gap_ride), a slow car is pushed
 * through a loop, the road before a loop holds a car, and no car is put where the road leans (n1_place). */
#define N1_LIFT 0.55f
#define N1_AT(c) (N2_OWN + 0xe00 + 16 * (uint32_t)(c))   /* per car: farthest road point, time of the picture, last road point,
                                                            seconds without getting farther */
#define N1_MARK(c) (N2_OWN + 0xe80 + 4 * (uint32_t)(c))  /* per car: the farthest road point when its clock (N1_AT + 12) began */
#define N1_ON 10                                         /* so many road points farther: getting on, the clock begins anew */
#define N1_PAST 8                                        /* where to: so many road points (some 270 units) farther */
#define N1_STUCK 15.0f                                   /* a computer driver no farther for so long: put back (N1 resets a car
                                                            off the road after 0.5 s; this only catches what the rest misses) */
static signed char *g_zone;
static int *g_land, g_nzone, g_n1cars;

static void n1_ready(const char *track, const char *level, int cars, int plain)
{
    g_n1cars = cars;
    free(g_zone), free(g_land), g_zone = NULL, g_land = NULL;
    g_nzone = n2_i32(ROAD_COUNT);
    if (plain || g_nzone <= 0 || (g_zone = malloc((size_t)g_nzone)) == NULL || (g_land = malloc(sizeof *g_land * (size_t)g_nzone)) == NULL ||
        !n1_zones(track, level, g_nzone, g_zone, g_land))
        free(g_zone), free(g_land), g_zone = NULL, g_land = NULL;
    else {
        int i, jump = 0, loop = 0;
        for (i = 0; i < g_nzone; i++) {
            jump += g_zone[i] == N1_JUMP, loop += g_zone[i] == N1_LOOP;
            if (g_zone[i] == N1_LOOP)                    /* the engine's curve radius is taken on the map (world.c, road_radius),
                                                            where a loop is a point: no radius, so computer drivers do not brake */
                n2_put_f32(n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)i + 0x44, -1.0f);
        }
        log_line("N.I.C.E. 1 track: %d road points over jumps, %d in loops", jump, loop);
        for (i = 0; i < RACE_CARS; i++)
            n2_put_u32(N1_AT(i), 0xffffffffu), n2_put_f32(N1_AT(i) + 4, 0), n2_put_u32(N1_AT(i) + 8, 0xffffffffu), n2_put_f32(N1_AT(i) + 12, 0),
                n2_put_u32(N1_MARK(i), 0xffffffffu);
    }
}

static float rf(uint32_t a) { return (float)n2_f32(a); }
static void wf32(uint32_t a, float v) { n2_put_f32(a, v); }

/* N.I.C.E. 1's putting back (nice1.exe 0x40da8c): the car on a road point facing along, at rest; the player sees
 * "Let's try again! Get back on the track!" for 3.5 s (0x40daac, 0x406c5f). Per car in the engine's memory (going back
 * over LAN): the farthest road point reached (N1's road index only goes forward, 0x40ae04) and the time left for the
 * picture. */
#define N1_RETRY 3.5f
#define N1_LEAP 8                                     /* more road points in one step: put there, not driven */
#define N1_BACK 38
#define N1_FAR (16384.0f / 12)                 /* N1: more than 16384 of its units from the road point */
#define N1_BELOW 150.0f                          /* fallen this far below the road (its lowest point of the next N1_AHEAD) */
#define N1_AHEAD 12                                       /* N1: 16384 units from its road point, some 38 points here */
#define N1_LOST 40.0f                                     /* a player on the gas, and a car put back to run up again: put past the place after so long */
#define N1_AGAIN 400                                      /* so many road points back is a new try at the same place (two loops in a row) */
#define N1_RUN 60                                         /* put back at least so many road points (some 200 m) before a jump */
static int n1_place(int point)                           /* the last road point up to this one where a car stands and has a run-up */
{
    int k, to = (point % g_nzone + g_nzone) % g_nzone;
    for (k = 0; k < g_nzone && g_zone[to]; k++)
        to = (to - 1 + g_nzone) % g_nzone;
    for (k = 1; k < N1_RUN && !g_zone[(to + k) % g_nzone]; k++)
        ;
    if (k < N1_RUN && g_zone[(to + k) % g_nzone] == N1_JUMP)
        for (k = N1_RUN - k; k > 0 && !g_zone[(to - 1 + g_nzone) % g_nzone]; k--)
            to = (to - 1 + g_nzone) % g_nzone;
    return to;
}

static int n1_past(int point)                            /* the first road point from this one on where a car can start from rest: */
{                                                        /* not in a gap or a loop nor just behind it (N1_ON), nor so near before a jump */
    int i, k, j, to = (point % g_nzone + g_nzone) % g_nzone;
    for (i = 0; i < g_nzone; i++, to = (to + 1) % g_nzone) {
        for (k = 0; k < N1_RUN && g_zone[(to + k) % g_nzone] != N1_JUMP; k++)
            ;
        for (j = 0; j < N1_ON && !g_zone[(to - j + g_nzone) % g_nzone]; j++)
            ;
        if (j == N1_ON && k == N1_RUN)
            return to;
    }
    return n1_place(point);
}

static void n1_back(uint32_t car, int point)
{
    uint32_t c = (car - CARS) / CAR_SIZE;
    n2_grid_place(car, point);
    n2_put_u32(N1_AT(c), (uint32_t)point), n2_put_f32(N1_AT(c) + 4, N1_RETRY), n2_put_u32(N1_AT(c) + 8, (uint32_t)point);
}

/* Through a loop a car drives on its own, as in N.I.C.E. 1 (nice1.exe 0x41084f, 0x413554): on the road gravity acts only
 * along the car's way, so it is slower going up, faster coming down, and rolls back when too slow; the road keeps it
 * whatever way up it is. Upside down below N1_LOOP_FALL it lets go and falls; down on something else it is put back before
 * the loop, as the original puts a fallen car back. The engine's own gravity (9.81 down for a wheel on the road, the race's
 * for one in the air, phys_wheel.c) is taken back and the loop's put in its place: N1's 2560 units/s^2 in the km/h the
 * speedometer shows, over a loop twice as big as N1's physics have it (1/12 of an N1 unit here, 1/256 m there). Nothing
 * is kept outside the engine's memory, so going back (LAN) stays right. */
#define N1_LOOP_G (2560.0f / 256 / 256 * 120)           /* 4.69 in the engine's velocity (m/s) a second */
#define N1_LOOP_FALL (5688.89f / 256)                   /* 80 km/h */
#define N1_LOOP_AI (N1_LOOP_FALL * 1.3f)                /* a computer driver in a loop at least: 104 km/h */
#define N1_LOOP_PUSH 40.0f                               /* m/s^2 for a player on the gas, up to N1_LOOP_CARRY; who lets go falls */
#define N1_LOOP_CARRY (N1_LOOP_FALL * 1.5f)             /* 120 km/h */
#define N1_LOOP_RUN 80                                   /* put back this many road points (36) before the loop, to run up */
#define N1_LOOP_AWAY 200.0f                              /* farther from the road point it belongs to: fallen (the road is
                                                            some 210 wide, its points 36 apart) */
static void loop_ride(uint32_t car, int seg, float dt, float air_g)
{
    uint32_t road = n2_u32(ROAD_BASE), p = road + ROAD_SIZE * (uint32_t)seg;
    float d[3], above = 0, v = 0, fw[3], up[3], g, ru[3], rfw[3], dot = 0, len = 0;
    int c = (int)((car - CARS) / CAR_SIZE), computer = n2_u32(N2_TOGETHER) ? !(n2_u32(N2_PEOPLE) >> c & 1) : c || n2_u32(0x4d8338),
        k, wheels = n2_u32(car + 4 * FLAGS) & 0xf, start = seg, on = (wheels & 1) + (wheels >> 1 & 1) + (wheels >> 2 & 1) + (wheels >> 3);
    for (k = 0; k < 3; k++) {
        d[k] = rf(car + 4 * (POS + (unsigned)k)) - rf(p + 4 * (unsigned)k);
        ru[k] = rf(p + 0xc + 4 * (3 * (unsigned)k + 1)), rfw[k] = rf(p + 0xc + 4 * (3 * (unsigned)k + 2));
        dot += ru[k] * rfw[k];
        up[k] = rf(car + 4 * (ROT + 3 * (unsigned)k + 1)), fw[k] = rf(car + 4 * (ROT + 3 * (unsigned)k + 2));
        v += rf(car + 4 * (VEL + (unsigned)k)) * rf(car + 4 * (VEL + (unsigned)k));
    }
    for (k = 0; k < 3; k++)                              /* the road's up square to its way, so the way does not count */
        ru[k] -= dot * rfw[k], len += ru[k] * ru[k];
    for (k = 0; k < 3; k++)
        above += d[k] * ru[k] / (len > 0 ? sqrtf(len) : 1);
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > N1_LOOP_AWAY * N1_LOOP_AWAY) {   /* fell off, far from its road point */
        while (g_zone[(start - 1 + g_nzone) % g_nzone] == N1_LOOP && start != (seg + 1) % g_nzone)
            start = (start - 1 + g_nzone) % g_nzone;
        n1_back(car, n1_place(start - N1_LOOP_RUN));
        return;
    }
    if (computer && sqrtf(v) < N1_LOOP_AI && wheels) {   /* computer drivers keep the speed N1's give them in loops (its road
                                                            points carry their target speeds there) */
        float f = N1_LOOP_AI / (sqrtf(v) > 1 ? sqrtf(v) : 1);
        for (k = 0; k < 3; k++)
            wf32(car + 4 * (VEL + (unsigned)k), sqrtf(v) > 1 ? rf(car + 4 * (VEL + (unsigned)k)) * f : fw[k] * N1_LOOP_AI);
        v = N1_LOOP_AI * N1_LOOP_AI;
    }
    for (k = 0, len = 0; k < 3; k++)
        len += rf(car + 4 * (VEL + (unsigned)k)) * fw[k];
    if (!computer && fabsf(above) < 30 && len >= 0 && len < N1_LOOP_CARRY && rf(car + 0x228) > 0.3f) {   /* a player on the gas: */
        float push = fminf(N1_LOOP_PUSH * dt, N1_LOOP_CARRY - len);      /* any car gets fast enough (it hops, so not only with a */
        for (k = 0, v = 0; k < 3; k++) {                                 /* wheel on the road) */
            float now = rf(car + 4 * (VEL + (unsigned)k)) + push * fw[k];
            wf32(car + 4 * (VEL + (unsigned)k), now), v += now * now;
        }
    }
    if (up[1] < 0 && sqrtf(v) < N1_LOOP_FALL)            /* upside down and slow: the road lets go */
        return;
    if (!wheels && (above > 30 || above < -30))          /* off the road (bump or fall): the engine's air */
        return;
    g = (9.81f * (float)on + air_g * (float)(4 - on)) / 4;  /* per wheel: on the road or in the air */
    for (k = 0; k < 3; k++)                              /* out: the engine's world gravity; in: the loop's along the way,
                                                            pressing towards the road as hard as the engine's */
        wf32(car + 4 * (VEL + (unsigned)k), rf(car + 4 * (VEL + (unsigned)k))
             + dt * ((k == 1 ? g : 0) - N1_LOOP_G * fw[1] * fw[k] - g * up[k]));
}

/* Over a gap: the gravity that sets a car down just behind it at the speed it has, never more than N1_LIFT of the race's, so
 * a fast car flies as before and a slow one is carried; below N1_GAP_SLOW it falls. */
#define N1_GAP_SLOW 15.0f                                /* 54 km/h */
static float gap_ride(uint32_t car, int seg, float g)    /* the gravity (m/s^2, down) */
{
    uint32_t road = n2_u32(ROAD_BASE), p = road + ROAD_SIZE * (uint32_t)seg, q = road + ROAD_SIZE * (uint32_t)((g_land[seg] - 2 + g_nzone) % g_nzone);
    float way = 0, v = 0, t, a;
    int k;
    for (k = 0; k < 3; k += 2) {
        float fw = rf(p + 0xc + 4 * (3 * (unsigned)k + 2));
        way += (rf(q + 4 * (unsigned)k) - rf(car + 4 * (POS + (unsigned)k))) * fw / 10, v += rf(car + 4 * (VEL + (unsigned)k)) * fw;
    }
    if (way < 2 || v < N1_GAP_SLOW)
        return N1_LIFT * g;
    t = way / v;
    a = -2 * ((rf(q + 4) + 8 - rf(car + 4 * (POS + 1))) / 10 - rf(car + 4 * (VEL + 1)) * t) / (t * t);
    return a > N1_LIFT * g ? N1_LIFT * g : a < -0.5f * g ? -0.5f * g : a;
}

#define N1_HOLD 60                                       /* road points before a loop where the road holds a car: a crest there */
#define N1_HOLD_G 3.0f                                   /* (Swiss II) threw fast cars against the wall beside the loop */
static int before_loop(int seg)
{
    int k;
    for (k = 1; k <= N1_HOLD && g_zone[(seg + k) % g_nzone] != N1_JUMP; k++)
        if (g_zone[(seg + k) % g_nzone] == N1_LOOP)
            return 1;
    return 0;
}

static void n1_help(float dt)
{
    float g = 9.81f * n2_i16(0x4d3e58) / 100.0f;         /* the engine's gravity on a car in the air (phys_wheel.c), 0.1 units / s^2 */
    uint32_t c, road = n2_u32(ROAD_BASE);
    for (c = 0; c < (uint32_t)g_n1cars && c < RACE_CARS; c++) {
        uint32_t car = CARS + CAR_SIZE * c, p;
        int seg = n2_i32(car + 4 * 0x3b), ground = (n2_u32(car + 4 * FLAGS) & 0xf) != 0, top = n2_i32(N1_AT(c)), last,
            computer = n2_u32(N2_TOGETHER) ? !(n2_u32(N2_PEOPLE) >> c & 1) : c || n2_u32(0x4d8338);
        float still, patience;
        float left = (float)n2_f32(N1_AT(c) + 4);
        if (left > 0)
            n2_put_f32(N1_AT(c) + 4, left - dt > 0 ? left - dt : 0);
        if (seg < 0 || seg >= g_nzone)
            continue;
        last = n2_i32(N1_AT(c) + 8), n2_put_u32(N1_AT(c) + 8, (uint32_t)seg);
        if (last >= 0 && (seg - last + g_nzone) % g_nzone > N1_LEAP && (last - seg + g_nzone) % g_nzone > N1_LEAP)
            top = -1;                                    /* put elsewhere at once (the engine's own putting back): from there on */
        if (top < 0 || top >= g_nzone || (seg - top + g_nzone) % g_nzone < g_nzone / 2)
            n2_put_u32(N1_AT(c), (uint32_t)seg), top = seg;     /* forward: the farthest point */
        else if ((top - seg + g_nzone) % g_nzone > N1_BACK) {   /* too far against the way: back where it was */
            n1_back(car, n1_place(top - 1));
            continue;
        }
        {                                                /* getting on: N1_ON points past the mark (a car put back
                                                            and falling again a little farther does not count) */
            int mark = n2_i32(N1_MARK(c)), on = (top - mark + g_nzone) % g_nzone;
            still = (float)n2_f32(N1_AT(c) + 12) + dt;
            if (mark < 0 || mark >= g_nzone || (on >= N1_ON && on < g_nzone - N1_AGAIN))      /* or put far back */
                n2_put_u32(N1_MARK(c), (uint32_t)top), still = 0;
            patience = computer && (on < N1_ON || on >= g_nzone - 2 * N1_ON) ? N1_STUCK : N1_LOST;     /* longer for a new run-up */
        }
        if (!(n2_u32(car + 4 * FLAGS) & 0x21000) && still > patience && (computer || rf(car + 0x228) > 0.3f)) {   /* not finished, not a wreck: */
            int to = n1_past((patience < N1_LOST ? top : n2_i32(N1_MARK(c)) + N1_ON) + N1_PAST);          /* past the place (back there it stuck again, on a climb) */
            n1_back(car, to), n2_put_f32(N1_AT(c) + 12, 0), n2_put_u32(N1_MARK(c), (uint32_t)to);
            continue;
        }
        n2_put_f32(N1_AT(c) + 12, still);
        p = road + ROAD_SIZE * (uint32_t)seg;
        if ((g_zone[seg] == N1_BANK || (!g_zone[seg] && rf(car + 4 * 0xaf) > 0)) && !left) {
            float v = 0;                                 /* the engine puts a car back 2 s after it left the road (+0x2bc), and where */
            int k;                                       /* the road leans it would slide off again and again: to a better place */
            for (k = 0; k < 3; k++)
                v += rf(car + 4 * (VEL + (unsigned)k)) * rf(car + 4 * (VEL + (unsigned)k));
            if (rf(car + 4 * 0xaf) > 1.9f || (v < 1 && g_zone[seg] == N1_BANK && !(n2_u32(car + 4 * FLAGS) & 0x21000) && still > 1)) {
                n1_back(car, n1_place(top));
                continue;
            }
        }
        if (g_zone[seg] != N1_JUMP && g_zone[seg] != N1_LOOP) {      /* N1's putting back: far from its road point, or fallen below it */
            float dx = rf(car + 4 * POS) - rf(p), dy = rf(car + 4 * (POS + 1)) - rf(p + 4), dz = rf(car + 4 * (POS + 2)) - rf(p + 8), low = rf(p + 4);
            int k;
            for (k = 1; k <= N1_AHEAD; k++)              /* a step down the way (a jump driven the other way round) is no fall */
                low = fminf(low, rf(road + ROAD_SIZE * (uint32_t)((seg + k) % g_nzone) + 4));
            if (dx * dx + dy * dy + dz * dz > N1_FAR * N1_FAR || (rf(car + 4 * (POS + 1)) < low - N1_BELOW && !ground))
                n1_back(car, n1_place(seg));
            else if (!ground && rf(car + 4 * (VEL + 1)) > -3 && rf(car + 4 * (POS + 1)) > rf(p + 4) - 10 && before_loop(seg))
                wf32(car + 4 * (VEL + 1), rf(car + 4 * (VEL + 1)) - N1_HOLD_G * g * dt);
            continue;
        }
        if (g_zone[seg] == N1_LOOP)
            loop_ride(car, seg, dt, g);
        else if (rf(car + 4 * (POS + 1)) < rf(p + 4) - 40)      /* down in the gap: behind it */
            n1_back(car, g_land[seg]);
        else if (!ground)
            wf32(car + 4 * (VEL + 1), rf(car + 4 * (VEL + 1)) + (g - gap_ride(car, seg, g)) * dt);
    }
}

static void tune(int c, int spring, int gears, int tyres)       /* the F12 window, 0x4246d8..0x4248bb */
{
    uint32_t d = N2_DRIVERS + 372u * (uint32_t)c;
    int sky = n2_i16(0x4d3e30), wet = sky == 2 || sky == 3;
    n2_put_i16(d + 0x58, (int16_t)(spring < -2 ? -2 : spring > 2 ? 2 : spring));
    n2_put_i16(d + 0x5a, (int16_t)(gears < -2 ? -2 : gears > 2 ? 2 : gears));
    n2_put_i16(d + 0x5c, (int16_t)(tyres ? tyres == 2 : wet));
}

/* What the engine reads of the program: the constants (.rdata) and the few data of .data that the engine names, the
 * lists through their strings; not the texts of the messages. So the German and the English game race together.
 * The constants lie between the table and the names of the imports, which no race reads and which differ in KingSize
 * and in a program with the Community Patch: with the right constants (SAME) the sum of the untouched German .rdata counts. */
#define SAME 0x90623929u
#define AS_GERMAN 0x8065c6a7u
static unsigned program_sum(void)
{
    static const uint32_t part[][2] = {{0x46b924, 3}, {0x46d254, 4}, {0x46de30, 52}, {0x46e0c0, 0x30}, {0x46e358, 0x54},
        {0x46f5dc, 4}, {0x46b030, 240}};
    static const uint32_t list[][2] = {{0x46e040, 32}, {0x46e428, 8}};
    unsigned h = mix(1, n2_base + 0x468000, 0x3000), i, j;
    if (mix(1, n2_base + 0x4681c0, 0x1358) == SAME)
        h = AS_GERMAN;
    for (i = 0; i < sizeof part / sizeof *part; i++)
        h = mix(h * 31, n2_base + part[i][0], part[i][1]);
    for (i = 0; i < sizeof list / sizeof *list; i++)
        for (j = 0; j < list[i][1]; j++) {
            uint32_t a = n2_u32(list[i][0] + 4 * j);
            char t[64];
            t[0] = 0;
            if (a >= IMAGE && a < IMAGE_END - 64)
                n2_text(a, t, sizeof t);
            h = mix(h * 31, (const uint8_t *)t, strlen(t) + 1);
        }
    return h;
}

static const char *set_up(const char *dir, const race_options *o)
{
    const char *bad = load_program(dir);
    unsigned *sums = o->people ? &g_files.program : NULL;
    char level[24];
    int mirrored = o->mirrored;
    uint32_t word = 0x83ab98u & ~0x4000u;                /* the original's default options without CD music */
    int c;
    if (bad)
        return bad;
    memset(&g_files, 0, sizeof g_files);
    g_files.program = program_sum();
    n2_heap_reset();
    n2_startup_drivers();
    if (o->manual_gears)
        word &= ~0x100u;
    if (!o->damage)
        word &= ~0x820000u;
    if (o->items)
        word |= 0x40;
    word |= (o->nitro ? 0x4000000u : 0) | (o->trees ? 2u : 0) | (o->realistic ? 0x80000u : 0);
    word &= ~((o->alone ? 0x2000u : 0) | (o->pedals ? 0x10000u : 0));
    if (o->autopilot == 2)                               /* the set-up tools/native_check.py compares with */
        word = (uint32_t)o->word;
    snprintf(level, sizeof level, "%s", o->level);
    if (n2d_unmirror(level))                             /* of a recording */
        mirrored = 1;
    put_name(0x4d3e14, o->track), put_name(0x4d3e20, level);
    n2_put_i16(0x4d3e2c, (int16_t)(mirrored != 0));
    n2_put_i16(0x4d3e30, (int16_t)o->weather), n2_put_i16(0x4d3e34, (int16_t)o->laps);
    n2_put_u32(0x4d3e3c, word), n2_put_i16(0x4d3e50, (int16_t)o->strength);
    n2_put_i16(0x4d3e58, (int16_t)(o->gravity ? o->gravity : 180)), n2_put_i16(0x4d3e5a, (int16_t)(o->grip ? o->grip : 100));
    n2_put_i16(0x4d3e2e, (int16_t)(o->reversed != 0)), n2_put_i16(0x4d3e32, (int16_t)(o->hunt ? 5 : o->death ? 4 : o->endless != 0));
    for (c = 0; c < o->ncars; c++) {
        uint32_t d = N2_DRIVERS + 372u * (uint32_t)c;
        put_name(d, o->car[c].car);
        n2_put_u32(d + 0xc, (uint32_t)o->car[c].paint);
        n2_put_i16(d + 0x92, (int16_t)o->grid[c]);
    }
    if (!n2_race_setup(o->ncars, level))
        return "this kind of race is not supported";
    if (o->hunt || o->death)                             /* these modes would let everybody drive at 100 % */
        n2_put_u32(0x46d254, (uint32_t)o->strength), n2_put_f32(0x4af528, o->strength * 0.01);
    for (c = 0; c < o->ncars; c++)
        if (!c || o->people >> c & 1)
            tune(c, o->spring, o->gears, o->tyres);
    for (c = 0; c < 5; c++)                              /* the order of the original's tuning window (0x57d840 in std): +0x50 suspension, +0x52 body */
        n2_put_i16(N2_DRIVERS + 0x4a + 2u * (uint32_t)c, (int16_t)o->part[c]);
    for (c = !o->people; c < o->ncars && c < 8; c++) {
        size_t i, n = strlen(o->name[c]);
        for (i = 0; n && i < sizeof o->name[c]; i++)
            n2_put_u8(N2_DRIVERS + 372u * (uint32_t)c + 0x38 + (uint32_t)i, (uint8_t)(i < n ? o->name[c][i] : 0));
    }
    g_into = sums ? &g_files.track : NULL;
    n1_set_plateau(o->n1plain ? 0 : 2);                  /* the land up on N.I.C.E. 1's plateaus holds the cars, seen or not (LAN) */
    c = n2_build_track(o->track, level) != 0;
    n1_set_plateau(0);
    if (!c)
        return "the track cannot be loaded for the race";
    n1_ready(o->track, level, o->ncars, o->n1plain);
    n2_world_reset();
    n2_put_u32(0x4c5afc, 0x40c90fdbu);                   /* 2 pi */
    n2_put_u32(0x4e2cf8, 1);                             /* dust and sparks */
    n2_put_u32(SEED, o->seed | 1);
    n2_put_u32(0x485710, n2_heap_alloc(0x46500));
    g_into = sums ? &g_files.types : NULL;
    if (!load_cars(dir, o))
        return "no cars found";
    n2_put_u32(CAR_COUNT, 0);
    if (o->items || o->nitro)
        for (c = 0; c < o->ncars; c++)
            n2_give_items(c);
    for (c = 0; c < o->ncars && o->items && o->armed; c++) {               /* instead of everything for everybody */
        uint32_t d = N2_DRIVERS + 372u * (uint32_t)c + 0x96;
        int j, key = 0;
        for (j = 0; j < 22; j++, d += 8) {
            int has = o->load[c][j] > 0;
            n2_put_i16(d, (int16_t)(has ? 0 : -1)), n2_put_i16(d + 2, (int16_t)(has ? o->load[c][j] : 0));
            n2_put_i16(d + 6, (int16_t)(has && key < 8 ? key++ : -1));
        }
    }
    n1arms_start(o->ncars, o->items && !o->armed && !o->n1arms_off, o->seed);
    for (c = 0; c < 12; c++)                             /* after the items: handing them out repairs the cars */
        n2_put_i16(N2_DRIVERS + 0x62 + 2u * (uint32_t)c, (int16_t)o->wear[c]);
    for (c = 0; c < o->ncars; c++) {
        g_into = sums ? &g_files.car[c] : NULL;
        if (n2_add_car(c) < 0)
            return "a car cannot be loaded for the race";
    }
    g_into = NULL;
    n2_put_u32(0x46f5dc, g_sound != 0 && !o->people);    /* together: race_listen */
    if (g_sound) {
        char folder[12];
        snprintf(folder, sizeof folder, "%s", o->track);
        if (g_sound == 1)
            volumes();
        n2_load_sounds(folder, level);
    }
    if (o->autopilot == 2)
        n2_put_u32(0x4ab8c0, 0xffffffffu);
    else
        n2_put_u32(0x4d4f60, 1);                         /* steering: progressive */
    n2_put_u32(0x4d8338, o->autopilot != 0);
    n2_session_start(o->autopilot != 0);
    if (o->autopilot != 2)
        n2_put_f32(0x4ab880, 0);                         /* it would name the kind of controls */
    if (o->people) {
        n2_put_u32(0x4990c0, 1);                         /* the view from outside for all: it decides about smoke */
        n2_put_u32(N2_TOGETHER, 1), n2_put_u32(N2_PLAYER, 0xffffffffu), n2_put_u32(N2_PEOPLE, (uint32_t)o->people & ((1u << o->ncars) - 1));
        for (c = 0; c < RACE_CARS; c++)
            n2_put_u32(N2_SEAT(c) + 4, (o->gears_by_hand[c] ? N2_SEAT_GEARS : 0) | (o->pedals_apart[c] ? N2_SEAT_PEDAL : 0)), n2_put_u32(N2_SEAT(c) + 8, 0xffffffffu);
        n2_put_u32(0x4af498, (uint32_t)o->seat);
    }
    return NULL;
}

/* ---- what the player's hands feel ---- */
static struct { float vel[3], turn[3], pos[3], travel[4], blow, ground, slide; int known; } g_feel;

/* ---- keeping the race and going back ----
 * A step changes few pages of the engine's memory. Windows notes which were written (write watch); once written, a
 * page is in the list for good. A kept state holds all pages of the list as it was; pages that came later were still
 * as at the start (g_floor). */
#define PAGE      0x1000u
#define MOST      1024
static struct { uint32_t at, size; uint8_t *data; } g_floor[1024];
static int g_nfloor, g_nlist;
static uint32_t g_list[MOST];
struct race_kept { int n, room, nframes, nskids, nclouds, nsparks, nnoises, nshots, ndents, ncorners; uint8_t *page; };

static const uint8_t *floor_page(uint32_t a)
{
    int i;
    for (i = 0; i < g_nfloor; i++)
        if (a >= g_floor[i].at && a < g_floor[i].at + g_floor[i].size)
            return g_floor[i].data + (a - g_floor[i].at);
    return NULL;
}

static int written(int note)                             /* brings the list up to date */
{
    static void *hit[4096];
    static uint8_t known[SPACE / PAGE / 8];
    uint32_t from[2] = {IMAGE, N2_HEAP}, to[2] = {SPACE - PAGE, 0};
    ULONG_PTR n = sizeof hit / sizeof *hit, i;
    DWORD grain;
    to[0] = IMAGE_END, to[1] = n2_heap_top();
    if (!note)
        memset(known, 0, sizeof known), g_nlist = 0;
    for (int part = 0; part < 3; part++) {
        uint32_t a = part < 2 ? from[part] : N2_OWN, e = part < 2 ? to[part] : SCRATCH + 0x8000;
        do {
            n = sizeof hit / sizeof *hit;
            if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, n2_base + a, e - a, hit, &n, &grain))
                return 0;
            for (i = 0; note && i < n; i++) {
                uint32_t p = (uint32_t)((uint8_t *)hit[i] - n2_base) / PAGE;
                if (known[p / 8] >> (p & 7) & 1)
                    continue;
                if (g_nlist == MOST)
                    return 0;
                known[p / 8] |= 1 << (p & 7), g_list[g_nlist++] = p * PAGE;
            }
        } while (n == sizeof hit / sizeof *hit);
    }
    return 1;
}

static int ground_floor(void)                            /* the race as it starts */
{
    uint32_t a = 0;
    MEMORY_BASIC_INFORMATION m;
    while (g_nfloor)
        free(g_floor[--g_nfloor].data);
    while (a < SPACE && VirtualQuery(n2_base + a, &m, sizeof m)) {
        uint32_t size = (uint32_t)(m.RegionSize < SPACE - a ? m.RegionSize : SPACE - a);
        if (m.State == MEM_COMMIT) {
            if (g_nfloor == sizeof g_floor / sizeof *g_floor || (g_floor[g_nfloor].data = malloc(size)) == NULL)
                return 0;
            memcpy(g_floor[g_nfloor].data, n2_base + a, size), g_floor[g_nfloor].at = a, g_floor[g_nfloor++].size = size;
        }
        a += size;
    }
    return written(0);
}

race_kept *race_keep(race_kept *k)
{
    int i;
    if (!written(1))
        return NULL;
    if (!k && (k = calloc(1, sizeof *k)) == NULL)
        return NULL;
    if (k->room < g_nlist) {
        uint8_t *p = realloc(k->page, (size_t)(g_nlist + 16) * PAGE);
        if (!p)
            return NULL;
        k->page = p, k->room = g_nlist + 16;
    }
    for (i = 0; i < g_nlist; i++)
        memcpy(k->page + (size_t)i * PAGE, n2_base + g_list[i], PAGE);
    k->n = g_nlist;
    if (g_rec)
        k->nframes = g_rec->nframes, k->nskids = g_rec->nskids, k->nclouds = g_rec->nclouds, k->nsparks = g_rec->nsparks,
        k->nnoises = g_rec->nnoises, k->nshots = g_rec->nshots, k->ndents = g_rec->ndents, k->ncorners = g_rec->ncorners;
    return k;
}

void race_back(const race_kept *k)
{
    int i;
    written(1);
    for (i = 0; i < g_nlist; i++)
        memcpy(n2_base + g_list[i], i < k->n ? k->page + (size_t)i * PAGE : floor_page(g_list[i]), PAGE);
    if (g_rec)                                           /* the recording, too */
        g_rec->nframes = k->nframes, g_rec->nskids = k->nskids, g_rec->nclouds = k->nclouds, g_rec->nsparks = k->nsparks,
        g_rec->nnoises = k->nnoises, g_rec->nshots = k->nshots, g_rec->ndents = k->ndents, g_rec->ncorners = k->ncorners;
}

void race_forget(race_kept *k) { if (k) free(k->page), free(k); }
size_t race_kept_size(const race_kept *k) { return (size_t)k->n * PAGE; }

/* what only concerns the picture and the speakers of one computer, by place: the watched car and what follows from it */
static const struct { uint32_t at, size; } aside[] = {{0x4af498, 4}, {0x4ab808, 4}, {0x4ab880, 4}, {0x4ab81c, 4}, {0x4ab8ac, 4},       /* car, message, its time, its gaps */
    {0x4d3e3e, 1}, {0x4ab860, 4}, {0x4ab828, 4}, {0x4ab830, 4}, {0x4c16f0, 0x1a9c},                   /* announcements on, sounds of the track */
#define OF_CAR(c) {CARS + CAR_SIZE * c + 0x4e0, 4}, {CARS + CAR_SIZE * c + 0x71c, 0x54}                 /* announced damage, voices */
    OF_CAR(0), OF_CAR(1), OF_CAR(2), OF_CAR(3), OF_CAR(4), OF_CAR(5), OF_CAR(6), OF_CAR(7)};

unsigned race_sum(int all)                               /* pages in any order: the lists of two computers differ */
{
    uint8_t page[PAGE], before[PAGE];
    uint64_t sum = 0;
    int i;
    size_t k, j;
    written(1);
    for (i = 0; i < g_nlist; i++) {
        uint32_t a = g_list[i];
        uint64_t h = 0xcbf29ce484222325u ^ a, w;
        memcpy(page, n2_base + a, PAGE), memcpy(before, floor_page(a), PAGE);
        for (k = 0; !all && k < sizeof aside / sizeof *aside; k++)
            for (j = 0; j < aside[k].size; j++)
                if (aside[k].at + j - a < PAGE)
                    page[aside[k].at + j - a] = before[aside[k].at + j - a] = 0;
        if (!memcmp(page, before, PAGE))          /* never written elsewhere */
            continue;
        for (k = 0; k < PAGE; k += 8)
            memcpy(&w, page + k, 8), h = (h ^ w) * 0x100000001b3u, h ^= h >> 29;
        sum += h;
    }
    return (unsigned)(sum ^ sum >> 32);
}

/* the cheats at the start of a race on one computer (cheat.h): MACHTHREE gives the player the car of the folder CHEAT
 * (0x4231e5), IMPACT the endless ammunition of 0x4d4658 bit 0, OVERKILL weapons for the player alone (0x41edc1) */
static const race_options *funny_car(const race_options *o, race_options *t)
{
    n2d_car info;
    if (o->people || !(cheat_bits() & CHEAT_MACHTHREE) || !n2d_car_load("cheat", &info) || !info.npaints)
        return o;
    *t = *o;
    snprintf(t->car[0].car, sizeof t->car[0].car, "%s", "cheat");
    if (t->car[0].paint < 0 || t->car[0].paint >= info.npaints)
        t->car[0].paint = 0;
    return t;
}

static void cheats_at_start(const race_options *o)
{
    if (o->people)
        return;
    if (cheat_bits())
        log_line("cheats: %d (car %s)", cheat_bits(), o->car[0].car);
    n2_put_u8(0x4d4658, (uint8_t)(cheat_bits() & CHEAT_IMPACT));
    if (cheat_bits() & CHEAT_OVERKILL) {                 /* once, as the original's bit 8 */
        cheat_clear(CHEAT_OVERKILL);
        n2_put_u32(0x4d3e3c, n2_u32(0x4d3e3c) | 0x40);
        n2_give_items(n2_i16(0x4d3e40));
        n2_item_slots();
    }
}

int race_cheat(int what)
{
    int32_t c, v;
    uint32_t a;
    if (g_error || !n2_base || n2_people())
        return -1;
    c = n2_i32(0x4af498);                                /* the car in view */
    if (c < 0 || c >= n2_i32(CAR_COUNT))
        c = 0;
    a = CARS + CAR_SIZE * (uint32_t)c;
    switch (what) {
    case RACE_CHEAT_REPAIR:
        if (n2_i32(0x4ab894) == 4)                       /* death match */
            return -1;
        n2_put_u32(a + 0xa8, n2_u32(a + 0xa8) & 0xfffc7fffu);
        for (v = 0; v < 12; v++)
            n2_put_u32(a + 0x514 + 4u * (uint32_t)v, 0);
        return 1;
    case RACE_CHEAT_PILOT:
        n2_put_u32(N2_PLAYER, n2_i32(N2_PLAYER) < 0 ? (uint32_t)c : 0xffffffffu);
        return n2_i32(N2_PLAYER) < 0;
    case RACE_CHEAT_HARDER: case RACE_CHEAT_EASIER:
        v = n2_i32(0x46d254) + (what == RACE_CHEAT_HARDER ? 1 : -1);
        n2_put_u32(0x46d254, (uint32_t)v), n2_put_f32(0x4af528, (float)v * 0.01);
        return v;
    }
    return -1;
}

const char *race_start(const char *dir, const race_options *o, n2d_replay *rec)
{
    race_options t;
    int c;
    cheat_begin(o->people != 0);
    o = funny_car(o, &t);
    g_rec = NULL, g_error = NULL, g_into = NULL, g_nplayed = g_nended = g_newest = g_listening = g_last_heard = 0, g_seat = o->people ? o->seat : 0;
    g_room = g_skid_room = g_cloud_room = g_spark_room = g_noise_room = g_shot_room = g_dent_room = g_corner_room = g_before = 0;
    audio_silence();
    g_boost = -1, g_boost_loud = 0;
    g_sound = o->sound, g_nhandle = g_away = g_inside = 0, g_heard = -1;
    memset(g_channel, 0, sizeof g_channel);
    memset(&g_in, 0, sizeof g_in), memset(g_hand, 0, sizeof g_hand);
    memset(&g_feel, 0, sizeof g_feel);
    if (o->ncars < 1 || o->ncars > RACE_CARS)
        return g_error = "wrong number of cars";
    if (!fresh_memory())
        return g_error = "not enough memory";
    __try {
        g_error = set_up(dir, o);
        if (!g_error)
            cheats_at_start(o), n2_race_frame(0.0);                          /* the first frame only looks around */
    } __except (guard(GetExceptionInformation())) {
        g_error = "the race broke off while loading";
    }
    if (!g_error && o->people && !ground_floor())
        g_error = "not enough memory";
    if (g_error || !rec)
        return g_error;
    memset(rec, 0, sizeof *rec);
    strncpy(rec->track, o->track, sizeof rec->track - 1), strncpy(rec->level, o->level, sizeof rec->level - 1);
    if (o->reversed)
        rec->level[0] = 'R';                             /* every track has such a twin */
    if (o->mirrored && strlen(rec->level) < sizeof rec->level - 2)
        strcat(rec->level, "-m");
    rec->ncars = o->ncars, rec->rate = RACE_RATE;
    for (c = 0; c < o->ncars; c++)
    {
        rec->driver[c] = o->car[own(c)];
        rec->driver[c].name[0] = 0;                      /* the player needs none */
        if (c)
            n2_text(driver(c) + 0x38, rec->driver[c].name, sizeof rec->driver[c].name);
    }
    g_rec = rec;
    return record() ? NULL : (g_error = "not enough memory");
}

/* The original feeds a force feedback wheel (0x438020: blows, full at a change of speed of 30, and the pull of the front
 * wheels). A gamepad only has motors, so here: blows = speed changes that driving alone does not make, rough ground =
 * movement of the suspension, sliding = slip over what the tyres hold. Measured in races: driving stays below 0.48,
 * a brush along a wall 1 to 2, a crash 4 to 6 and more; suspension 0.1 on a smooth road, 0.5 on sand. Only reads. */
static void feel(void)
{
    uint32_t a = car(0);
    float v[3], p[3], t[4], jolt = 0, gone = 0, move = 0, hit, rough, slip, dt = 1.0f / RACE_RATE;
    int i;
    n2_rd(a + 0x114, v, 12), n2_rd(a + 0xac, p, 12), n2_rd(a + 0x154, t, 16);
    for (i = 0; i < 3; i++) {
        float dv = v[i] - g_feel.vel[i], d = dv - g_feel.turn[i];
        jolt += d * d, gone += (p[i] - g_feel.pos[i]) * (p[i] - g_feel.pos[i]);
        g_feel.turn[i] += 0.2f * d;
    }
    for (i = 0; i < 4; i++)
        move += fabsf(t[i] - g_feel.travel[i]);
    if (!g_feel.known || gone > 400) {                    /* the start, or put back onto the road */
        memset(&g_feel, 0, sizeof g_feel);
        jolt = move = 0;
    }
    memcpy(g_feel.vel, v, 12), memcpy(g_feel.pos, p, 12), memcpy(g_feel.travel, t, 16), g_feel.known = 1;
    hit = sqrtf(jolt) > 0.5f ? sqrtf(fminf((sqrtf(jolt) - 0.5f) / 10, 1)) : 0;
    g_feel.blow *= expf(-dt / (0.08f + 0.25f * g_feel.blow));            /* a hard one lasts longer */
    g_feel.blow = fmaxf(g_feel.blow, hit);
    rough = fminf(fmaxf(move - 0.25f, 0) * 0.5f, 0.45f);
    g_feel.ground += (rough - g_feel.ground) * (rough > g_feel.ground ? 0.5f : 0.15f);
    slip = n2_f32(a + 0x184) > 0 && (n2_u32(a + 0xa8) & 0xf) ? (float)(n2_f32(a + 0x1a8) / n2_f32(a + 0x184)) : 0;
    slip = fminf(fmaxf(slip - 0.95f, 0) * 0.5f, 0.4f);   /* tyre marks begin at 1.1 */
    g_feel.slide += (slip - g_feel.slide) * 0.3f;
}

void race_shake(float *heavy, float *fine)               /* what lasts stays weak, so that a blow stands out */
{
    *heavy = fminf(fmaxf(g_feel.blow, 0.7f * g_feel.ground), 1);
    *fine = fminf(fmaxf(0.6f * g_feel.blow, fmaxf(g_feel.slide, g_feel.ground)), 1);
}

int race_step(const race_input *in)
{
    if (g_error || !n2_base)
        return 0;
    if (in) {                                            /* the original's display counts the message's time */
        double left = n2_f32(0x4ab880) - 1.0 / RACE_RATE;
        g_in = *in;
        n2_put_f32(0x4ab880, left > 0 ? left : 0);
    }
    if (!n2_people())                                    /* IMPACT works at once, as in the original */
        n2_put_u8(0x4d4658, (uint8_t)(cheat_bits() & CHEAT_IMPACT));
    __try {
        n1arms_before();
        n2_race_frame(1.0f / RACE_RATE);
        n1arms_after(1.0f / RACE_RATE);
        if (g_zone)
            n1_help(1.0f / RACE_RATE);
        feel();
        if (g_rec && !record())
            g_error = "not enough memory";
    } __except (guard(GetExceptionInformation())) {
        g_error = "the race broke off: the engine left its memory";
    }
    return !g_error && !n2_i16(0x4ab838u + 2u * (uint32_t)n2_i16(0x4d3e40));
}

race_hand race_to_hand(const race_input *in)
{
    race_hand h;
    float s = fminf(fmaxf(in->steer, -1), 1) * RACE_AXIS, p = fminf(fmaxf(in->pedal, -1), 1) * RACE_AXIS;
    h.keys = (unsigned short)in->keys, h.steer = (signed char)lroundf(s), h.pedal = (signed char)lroundf(p);
    return h;
}

int race_step_all(const race_hand in[RACE_CARS], int people)
{
    int c;
    if (g_error || !n2_base)
        return 0;
    memcpy(g_hand, in, sizeof g_hand);
    n2_put_u32(N2_PEOPLE, (uint32_t)people & ~n2_u32(N2_THROUGH));
    n2_put_u32(N2_OWN + 0xc, n2_u32(N2_OWN + 0xc) + 1);
    c = race_step(NULL);
    if (n2_i32(N2_OWN + 0xc) > g_newest)
        g_newest = n2_i32(N2_OWN + 0xc);
    return c;
}

/* engines, tyres, wind and the track's sounds keep their voices and clocks in the engine's memory. Going back would lose
 * them, so they are kept here. */
void race_listen(void)
{
    static const struct { uint32_t at, size; } ears[] = {{0x4ab860, 4}, {0x4ab828, 4}, {0x4ab830, 4}, {0x4c16f0, 0x1a9c}};
    static uint8_t kept[0x1b00 + 8 * RACE_CARS];
    static n2_cam_loc loc;
    uint32_t seed = n2_u32(SEED), n, i;
    int c, now = n2_i32(N2_OWN + 0xc);
    for (i = 0; i < (uint32_t)g_nplayed;)                /* guessed wrong */
        if (!g_played[i].again) {
            if (g_played[i].loop)
                audio_stop(g_played[i].voice);
            g_played[i] = g_played[--g_nplayed];
        } else
            i++;
    if (g_sound != 1 || g_error || !n2_base || !n2_together())
        return;
    if (now > 1 && g_last_heard)
        for (n = i = 0; i < 4; n += ears[i++].size)
            n2_wr(ears[i].at, kept + n, ears[i].size);
    for (c = 0; c < RACE_CARS && g_last_heard; c++)
        n2_wr(CARS + CAR_SIZE * (uint32_t)c + 0x734, kept + 0x1b00 + 8 * c, 8);
    if (!g_last_heard)
        memset(&loc, 0, sizeof loc);
    volumes();
    g_listening = 1;
    __try {
        n2_put_u32(0x46f5dc, 1);
        n2_car_sounds(&loc);
        n2_ambient_frame(n2_u32(CARS + CAR_SIZE * n2_u32(0x4af498) + 0xec));
    } __except (guard(GetExceptionInformation())) {
        g_error = "the race broke off: the engine left its memory";
    }
    g_listening = 0, g_last_heard = 1;
    n2_put_u32(0x46f5dc, 0), n2_put_u32(SEED, seed);
    for (n = i = 0; i < 4; n += ears[i++].size)
        n2_rd(ears[i].at, kept + n, ears[i].size);
    for (c = 0; c < RACE_CARS; c++)
        n2_rd(CARS + CAR_SIZE * (uint32_t)c + 0x734, kept + 0x1b00 + 8 * c, 8);
}

void race_watch(int c) { n2_put_u32(0x4af498, (uint32_t)c); }
static void stop(uint32_t a);
void race_quiet(void)                                    /* own: the live race's loops (items that hum on 0x740..0x754, tyres) would go on into the replay */
{
    int c, k;
    for (c = 0; n2_base && !g_error && c < n2_i32(CAR_COUNT); c++)
        for (k = 0x738; k <= 0x754; k += 4)
            stop(car(c) + (uint32_t)k);
    for (k = 0; k < 32; k++)
        if (g_channel[k])
            audio_stop(g_channel[k] - 1), g_channel[k] = 0;
}
int race_people_left(void)
{
    int c, n = 0;
    for (c = 0; n2_base && c < n2_i32(CAR_COUNT); c++)
        n += n2_people() >> c & 1 && !(n2_u32(CARS + CAR_SIZE * (uint32_t)c + 0xa8) & 0x21000);
    return n;
}
int race_people(void) { return n2_base ? (int)n2_people() : 0; }

/* ---- a recording's sound ---- */

const char *race_stage(const char *dir, const n2d_replay *r)
{
    race_options o = {0};
    int c;
    snprintf(o.track, sizeof o.track, "%s", r->track), snprintf(o.level, sizeof o.level, "%s", r->level);
    o.laps = 3, o.strength = 100, o.autopilot = 1, o.seed = 1, o.sound = 1, o.ncars = r->ncars;
    for (c = 0; c < r->ncars && c < RACE_CARS; c++)
        o.car[c] = r->driver[c], o.grid[c] = c + 1;
    return race_start(dir, &o, NULL);
}

static int nearest(const float *p)
{
    uint32_t r = n2_u32(ROAD_BASE);
    double best = 1e30;
    int i, at = 0;
    for (i = 0; i < n2_i32(ROAD_COUNT); i++, r += ROAD_SIZE) {
        double x = n2_f32(r) - p[0], y = n2_f32(r + 4) - p[1], z = n2_f32(r + 8) - p[2], d = x * x + y * y + z * z;
        if (d < best)
            best = d, at = i;
    }
    return at;
}

static void stop(uint32_t a)
{
    if (n2_i32(a) >= 0)
        audio_stop(n2_i32(a));
    n2_put_u32(a, 0xffffffffu);
}

static void play_recording(const n2d_replay *r, double frame, int follow, int inside, float dt)
{
    int i = (int)frame, c, k, rate = r->rate ? r->rate : 15, state[32];
    float t = (float)(frame - i);
    double time, step;
    if (i >= r->nframes - 1)
        i = r->nframes - 2, t = 1;
    time = (r->tick[i] + t) / (double)rate, step = time - g_heard;
    if (inside != g_inside)                              /* the squealing tyres change between here and there */
        for (c = 0; c < r->ncars; c++)
            stop(car(c) + 0x738);
    g_inside = inside, g_away = !inside;
    n2_put_f32(0x4d404c, dt);
    n2_put_u32(0x4af498, (uint32_t)follow), n2_put_u32(0x4c01dc, !inside), n2_put_u32(0x4d4664, !inside);
    for (c = 0; c < r->ncars; c++) {
        const n2d_pose *a = &r->pose[(size_t)i * r->ncars + c], *b = a + r->ncars;
        uint32_t o = car(c);
        float p[3], v[3], far_off = 0;
        for (k = 0; k < 3; k++)
            p[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * t, v[k] = (b->pos[k] - a->pos[k]) * 0.1f * rate, far_off += fabsf(v[k]);
        if (far_off > 250)
            v[0] = v[1] = v[2] = 0;                      /* a jump in the recording */
        n2_wr(o + 0xac, p, 12), n2_wr(o + 0x114, v, 12);
        n2_put_f32(o + 0x224, a->rpm + (b->rpm - a->rpm) * t), n2_put_f32(o + 0x278, a->throttle + (b->throttle - a->throttle) * t);
        n2_put_f32(o + 0x1a8, a->slip + (b->slip - a->slip) * t), n2_put_f32(o + 0x248, 0);
        n2_put_u32(o + 0xec, (uint32_t)(step < 0 || step > 0.5 ? nearest(p) : n2_road_segment(p[0], p[1], p[2], n2_i32(o + 0xec))));
    }
    for (k = 0; k < 32; k++)
        state[k] = -1;
    for (k = 0; k < r->nnoises && r->noise[k].time <= time; k++) {
        const n2d_noise *e = &r->noise[k];
        if (e->channel >= 0 && e->channel < 32)
            state[e->channel] = e->sound < 0 || e->car < 0 || e->car >= r->ncars ? -1 : k;
        else if (e->channel < 0 && e->time > g_heard && step < 0.5 && e->sound >= 0 && e->sound < g_nhandle) {
            static const float still[3];
            int v = audio_play(g_handle[e->sound], 0, AUDIO_PLACED, e->volume);
            audio_place(v, e->pos, still), audio_range(v, e->range);
        }
    }
    for (k = 0; k < 32; k++) {
        const n2d_noise *e = state[k] < 0 ? NULL : &r->noise[state[k]];
        if (e && g_channel[k] && g_channel_sound[k] != e->sound)      /* the voice went on to another sound, the end of the first was not seen */
            audio_stop(g_channel[k] - 1), g_channel[k] = 0;
        if (e && !g_channel[k] && e->sound < g_nhandle) {
            g_channel[k] = audio_play(g_handle[e->sound], 1, AUDIO_PLACED, 1) + 1, g_channel_sound[k] = e->sound;
            audio_range(g_channel[k] - 1, 60);
        } else if (!e && g_channel[k])
            audio_stop(g_channel[k] - 1), g_channel[k] = 0;
        if (e && g_channel[k]) {
            float at[6];
            n2_rd(car(e->car) + 0xac, at, 12), n2_rd(car(e->car) + 0x114, at + 3, 12);
            audio_place(g_channel[k] - 1, at, at + 3);
        }
    }
    g_heard = time;
    n2_ambient_frame(n2_u32(car(follow) + 0xec));
}

void race_hear(const n2d_replay *r, double frame, int follow, int inside, float dt)
{
    if (g_sound != 1 || g_error || !n2_base || r->nframes < 2 || r->ncars != n2_i32(CAR_COUNT) || follow >= r->ncars)
        return;
    __try {
        play_recording(r, frame, follow, inside, dt);
    } __except (guard(GetExceptionInformation())) {
        g_sound = 0;
        audio_silence();
    }
}

void race_tune(int spring, int gears, int tyres)
{
    if (!n2_base || g_error || n2_i32(CAR_COUNT) < 1)
        return;
    tune(0, spring, gears, tyres);
    n2_car_constants(0);
}

int race_power(const char *dir, const char *code, int *power)        /* 0x406f02..0x406f93 */
{
    static int n, with;                                  /* the demo may come in later */
    static struct { char code[13]; int power; } car_power[64];
    int i, k;
    if (!n || with != (n2d_extra()[0] != 0)) {
        with = n2d_extra()[0] != 0;
        if (!fresh_memory() || load_program(dir))
            return 0;
        n2_heap_reset();
        n = load_cars(dir, NULL);
        for (i = 0; i < n; i++) {
            uint32_t t = N2_CAR_TYPES + 512u * (uint32_t)i;
            float most = 0, p;
            for (k = 0; k < 16; k++)
                if ((p = (float)(n2_f32(t + 0xbc + 4 * (uint32_t)k) * k)) > most)
                    most = p;
            p = (float)(n2_f32(t + 0x124) * most / (n2_f32(t + 0x134) + 0.5));
            n2_text(t, car_power[i].code, sizeof car_power[i].code);
            car_power[i].power = n2_f32(t + 0x138) > 0 ? (int)(p / n2_f32(t + 0x138)) : 0;
        }
    }
    for (i = 0; i < n; i++)
        if (!_stricmp(car_power[i].code, code)) {
            *power = car_power[i].power;
            return 1;
        }
    return 0;
}

void race_fame(const char *dir, int i, char *name, int size, int *score)         /* 0x46b030 */
{
    *name = 0, *score = 0;
    if (i < 0 || i > 9 || (!n2_base && (!fresh_memory() || load_program(dir))))
        return;
    n2_text(0x46b030 + 24u * (uint32_t)i, name, size);
    *score = n2_i32(0x46b030 + 24u * (uint32_t)i + 20);
}

int race_in_pit(void) { return n2_base && n2_i32(CAR_COUNT) > 0 && n2_u32(car(0) + 0x1c) != 0; }

int race_adapt(int strength)                             /* 0x423be6..0x423d12: time far behind as the last, time in front */
{
    uint32_t a = car(0), d = N2_DRIVERS;
    double total, behind, ahead;
    int p = strength;
    if (!n2_base || !((total = n2_f32(d + 0x15c)) > 0))
        return strength;
    behind = n2_f32(a + 0x54) / total, ahead = n2_f32(a + 0x58) / total;
    if (behind > 0 && ahead < 0.1 && (int)(behind * 100) > 30 && p > 50)
        p -= ((int)(behind * 100) - 30) / 3, p = p < 50 ? 50 : p;
    if (ahead > 0.05 && p < 100)
        p += ((int)(ahead * 100) - 5) / 3, p = p > 100 ? 100 : p;
    return p;
}

void race_stand(int c, race_standing *o)
{
    uint32_t a = car(c), d = driver(c), fl;
    memset(o, 0, sizeof *o);
    if (!n2_base || c < 0 || c >= n2_i32(CAR_COUNT))
        return;
    fl = n2_u32(a + 0xa8);
    o->place = n2_i32(a + 0x14), o->lap = n2_i32(a + 8);
    o->finished = (fl & 0x1000) != 0, o->rank = o->finished ? n2_i16(a + 0x50) + 1 : 0;
    o->wrecked = (fl & 0x20000) != 0;
    o->lap_time = (float)n2_f32(a + 0x20), o->last_lap = (float)n2_f32(a + 0x24), o->best_lap = (float)n2_f32(d + 0x158);
    o->total = (float)n2_f32(d + 0x15c);
    o->speed = (float)(n2_f32(a + 0x238) * 3.6), o->rpm = (float)n2_f32(a + 0x224), o->rpm_max = (float)n2_f32(a + 0x23c);
    o->gear = n2_i16(a + 0x220), o->heat = (float)n2_f32(a + 0x280);
    n2_text(d + 0x38, o->name, sizeof o->name);
}

void race_eye(int seat, int c, float *height, float *forward)
{
    uint32_t at = car(c) + (seat ? 0x80 : 0x88);
    *height = (float)n2_f32(at), *forward = (float)n2_f32(at + 4);
}

void race_boost(int on, double dt)                       /* own addition: the original's nitro is silent. The rocket's sound, deeper */
{
    if (!on && g_boost_loud <= 0)
        return;
    if (on && g_boost < 0) {                             /* again and again while all voices are taken */
        int s = audio_load("Sounds\\Rocket2.wav");
        g_boost = s < 0 ? -1 : audio_play(s, 1, 0, 0);
    }
    g_boost_loud += (float)dt * (on ? 8 : -5), g_boost_loud = g_boost_loud > 1 ? 1 : g_boost_loud;
    if (g_boost >= 0 && g_boost_loud > 0)
        audio_volume(g_boost, 0.55f * g_boost_loud), audio_pitch(g_boost, 0.6f + 0.15f * g_boost_loud);
    else if (g_boost_loud <= 0) {
        if (g_boost >= 0)
            audio_stop(g_boost);
        g_boost = -1, g_boost_loud = 0;
    }
}

static int g_cricket = -1, g_no_cricket;
static float g_cricket_loud;
static char g_cricket_track[24];
void race_crickets(const char *track, float loud, double dt)         /* own addition: zirpen.wav lies in three tracks' folders, but none of their lists has it */
{
    if (track && strcmp(track, g_cricket_track))
        snprintf(g_cricket_track, sizeof g_cricket_track, "%s", track), g_no_cricket = 0;
    if (track && g_cricket < 0 && !g_no_cricket) {
        char path[64];
        int s;
        size_t n;
        uint8_t *b;
        snprintf(path, sizeof path, "%s\\Sounds\\zirpen.wav", track);
        if ((b = n2d_load(path, &n)) == NULL) {
            g_no_cricket = 1;
            return;
        }
        free(b);
        g_cricket = (s = audio_load(path)) < 0 ? -1 : audio_play(s, 1, 0, 0), g_cricket_loud = 0;
    }
    if (g_cricket < 0)
        return;
    g_cricket_loud += track ? (float)dt * 0.5f : -1, g_cricket_loud = g_cricket_loud > 1 ? 1 : g_cricket_loud;
    if (track)
        audio_volume(g_cricket, loud * g_cricket_loud);
    else
        audio_stop(g_cricket), g_cricket = -1;
}

int race_arrow(int c, float *over)                       /* 0x421ed0..0x4220c8 */
{
    uint32_t a = car(c), r;
    int n, at, i, curve;
    double speed = 0, along = 0, facing = 0, square = 0, sq, least = 5000;
    *over = 0;
    if (!n2_base || (n = n2_i32(ROAD_COUNT)) < 1 || (at = n2_i32(a + 0xec)) < 0 || at >= n)
        return 0;
    r = n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)at;
    for (i = 0; i < 3; i++) {                            /* the matrices hold the forward axis in their third column */
        double f = n2_f32(r + 0x14 + 12u * (uint32_t)i), v = n2_f32(a + 0x114 + 4u * (uint32_t)i);
        along += v * f, square += v * v, facing += n2_f32(a + 0xf8 + 12u * (uint32_t)i) * f;
    }
    if (facing < 0) {
        *over = 10;
        return square >= 0.1 && along < 0 ? 4 : 0;
    }
    if (n2_f32(0x4ab814) != 0 || n2_u32(a + 0xa8) & 0x10)
        return 0;
    curve = n2_i16(r + 0x4c);
    if (!curve)
        return 0;
    sq = sqrt(n2_f32(a + 0x1b0));
    for (i = 0; i < 32; i++, at = at + 1 < n ? at + 1 : 0) {
        double v;
        r = n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)at;
        v = n2_f32(r + 0x44) * sq * n2_f32(a + 0x404) * 0.96;
        if (v < 0 || v > n2_f32(r + 0x48))               /* below 0: straight; the original shows red there */
            v = n2_f32(r + 0x48);
        least = v < least ? v : least;
    }
    speed = n2_f32(a + 0x238);
    *over = (float)(speed - 1.1 * least);
    return n2_i32(0x4b2d98) ? -curve : curve;
}

int race_ammo(int j) { return n2_i16(driver(0) + 0x96 + 8u * (uint32_t)j + 2); }

int race_items(int c, int slot[3], float *left, int *active)      /* 0x421e50, 0x40d497 */
{
    uint32_t d = driver(c) + 0x96;
    int i, n = 1, at, full;
    slot[0] = slot[1] = slot[2] = -1, *left = 0, *active = 0;
    if (!n2_base || !(n2_u32(0x4d3e3c) & 0x40) || n2_i16(car(c) + 0x3dc) <= 0)
        return 0;
    at = n2_i16(car(c) + 0x3da);
    for (i = 0; i < 22 && n < 3; i++)
        if (i != at && n2_i16(d + 8u * (uint32_t)i) == 1)
            slot[n++] = i;
    if (at >= 0 && at < 22) {
        slot[0] = at, *active = n2_i16(d + 8u * (uint32_t)at) == 1, full = n2_i16(0x46e358 + 2u * (uint32_t)at);
        *left = full > 0 ? (float)n2_i16(d + 8u * (uint32_t)at + 2) / full : 0;
    }
    if (n1arms_chosen(own(c)))                           /* N1's ball bearings */
        slot[0] = N1_BALLS_SLOT, *active = 0, *left = n1arms_balls(own(c)) / 5.0f;
    return 1;
}

int race_aim(float *pos)                                 /* 0x40d42b */
{
    if (n2_base && n2_together()) {
        uint32_t s = N2_SEAT(g_seat);
        if (n2_u32(s + 0x18) & 2 && n2_i32(s + 8) >= 0)
            return n2_rd(s + 0xc, pos, 12), 2;
        return n2_u32(s + 0x18) & 1;
    }
    int how = n2_base ? n2_base[0x4c42ac] : 0;
    if (how & 2 && n2_i32(0x4c3190) >= 0)
        return n2_rd(0x4c4298, pos, 12), 2;
    return how & 1;
}

float race_damage(int c, int part) { return n2_base ? (float)n2_f32(car(c) + 0x514 + 4u * (uint32_t)part) : 0; }
float race_n1_retry(int c) { return n2_base && g_zone ? (float)n2_f32(N1_AT(own(c)) + 4) : 0; }
int race_flat(int c) { return n2_base ? (int)(n2_u32(car(c) + 0xa8) >> 15 & 3) : 0; }
int race_out(int c) { return n2_base && (n2_u32(car(c) + 0xa8) & 0x21000) != 0; }

int race_message(char *out, int size)
{
    uint32_t a = n2_base ? n2_u32(0x4ab808) : 0;
    out[0] = 0;
    if (a >= IMAGE && a < IMAGE_END - 256 && n2_f32(0x4ab880) > 0.0)
        n2_text(a, out, size);
    return out[0] != 0;
}

float race_safe(void) { return n2_base ? 8 - (float)n2_f32(0x4d4048) : 0; }
float race_survived(int c) { return n2_base ? (float)n2_f32(car(c) + 0x4c) : 0; }

int race_hunt(float *lost, float *wait)                  /* 0x426f..: the engine counts as long as the fox is not the first */
{
    int c = n2_base && n2_i32(0x4ab894) == 5 ? n2_i32(0x4ab88c) : -1;
    c = c < 0 ? c : own(c);
    *lost = c < 0 ? 0 : (float)n2_f32(car(c) + 0x48), *wait = c < 0 ? 0 : 15 - (float)n2_f32(0x4d4048);
    return c;
}

float race_clock_left(void) { return n2_base ? (float)-n2_f32(0x4ab814) : 0; }
int race_over(void) { return n2_base && n2_f32(0x4ab814) > 0.0; }
const char *race_error(void) { return g_error; }

int race_dump(const char *file)                          /* blocks of: address, size, bytes */
{
    FILE *f = fopen(file, "wb");
    uint32_t a = 0;
    MEMORY_BASIC_INFORMATION m;
    if (!f)
        return 0;
    while (a < SPACE && VirtualQuery(n2_base + a, &m, sizeof m)) {
        uint32_t h[2];
        h[0] = a, h[1] = (uint32_t)(m.RegionSize < SPACE - a ? m.RegionSize : SPACE - a);
        if (m.State == MEM_COMMIT)
            fwrite(h, 4, 2, f), fwrite(n2_base + a, 1, h[1], f);
        a += h[1];
    }
    return !fclose(f);
}

