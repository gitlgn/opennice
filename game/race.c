/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the live race, see race.h. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <io.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "race.h"
#include "../engine/world.h"
#include "../engine/items_ai.h"
#include "../engine/items_fire.h"
#include "../engine/race.h"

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

uint8_t *n2_load_file(const char *path, size_t *size) { return n2d_load(path, size); }

static const char *load_program(const char *dir)         /* the original's constant tables: from the player's own n2_arc.exe */
{
    char path[300];
    size_t n;
    uint8_t *b;
    uint32_t pe, at;
    int i, count;
    snprintf(path, sizeof path, "%s\\n2_arc.exe", dir);
    if ((b = n2d_load_file(path, &n)) == NULL)
        return "n2_arc.exe is missing in the game folder";
    memcpy(&pe, b + 0x3c, 4);
    if (n < 0x400 || pe > n - 0x200 || memcmp(b + pe, "PE\0\0", 4))
        goto bad;
    memcpy(&at, b + pe + 8, 4);
    if (at != 0x3b137b62u) {                             /* link time of version 1.0.4 (German) */
        free(b);
        return "this version of n2_arc.exe is not supported yet (only the German 1.0.4)";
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
    }
    free(b);
    return NULL;
bad:
    free(b);
    return "n2_arc.exe is damaged";
}

/* ---- what the engine calls: the rest of the original program ---- */
static n2d_replay *g_rec;
static int g_room, g_skid_room, g_cloud_room, g_spark_room;
static race_input g_in;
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

uint32_t n2_fx(uint32_t fn, int n, const uint32_t *a)
{
    (void)n;
    switch (fn) {
    case 0x42c0f0: n2_ai_items(a[0]); return 0;
    case 0x442b50: n2_item_fire((int)a[0]); return 0;
    case 0x44bf30: return 0;                             /* network: nobody there */
    case 0x43b820: if (g_rec) add_skid(a[0]); break;
    case 0x43b8d0: if (g_rec) add_cloud(a[0]); break;
    case 0x448e30:                                       /* input */
        n2_put_i16(0x4d8164, (int16_t)g_in.keys), n2_put_i16(0x4d8166, (int16_t)(g_in.keys ^ g_before));
        n2_put_f32(0x4d8158, g_in.steer), n2_put_f32(0x4d815c, -g_in.pedal);
        g_before = g_in.keys;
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
    th.hi = atan2(y, h), th.lo = 0;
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

static int load_cars(const char *dir)
{
    char path[300], *name[256];
    struct _finddata_t f;
    intptr_t h;
    int n = 0, i, got;
    snprintf(path, sizeof path, "%s\\Autos\\*", dir);
    if ((h = _findfirst(path, &f)) == -1)
        return 0;
    do
        if (f.attrib & _A_SUBDIR && f.name[0] != '.' && n < 256 && (name[n] = _strdup(f.name)) != NULL)
            n++;
    while (!_findnext(h, &f));
    _findclose(h);
    qsort(name, (size_t)n, sizeof *name, by_name);
    got = n2_load_car_types((const char *const *)name, n);
    for (i = 0; i < n; i++)
        free(name[i]);
    return got;
}

static uint32_t car(int c) { return CARS + CAR_SIZE * (uint32_t)c; }
static void put_name(uint32_t a, const char *s)
{
    char b[12] = {0};
    strncpy(b, s, 11);
    n2_wr(a, b, 12);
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
    }
    if (!r->nframes)
        r->spark_at[0] = 0;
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

static int guard(unsigned code) { return code == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH; }

static const char *set_up(const char *dir, const race_options *o)
{
    const char *bad = load_program(dir);
    char level[13];
    uint32_t word = 0x83ab98u & ~0x4000u;                /* the original's default options without CD music */
    int c;
    if (bad)
        return bad;
    n2_heap_reset();
    n2_startup_drivers();
    if (o->manual_gears)
        word &= ~0x100u;
    if (!o->damage)
        word &= ~0x820000u;
    if (o->items)
        word |= 0x40;
    if (o->autopilot == 2)                               /* the set-up tools/native_check.py compares with */
        word = 0;
    put_name(0x4d3e14, o->track), put_name(0x4d3e20, o->level);
    n2_put_i16(0x4d3e30, (int16_t)o->weather), n2_put_i16(0x4d3e34, (int16_t)o->laps);
    n2_put_u32(0x4d3e3c, word), n2_put_i16(0x4d3e50, (int16_t)o->strength);
    n2_put_i16(0x4d3e58, 180), n2_put_i16(0x4d3e5a, 100);
    for (c = 0; c < o->ncars; c++) {
        uint32_t d = N2_DRIVERS + 372u * (uint32_t)c;
        put_name(d, o->car[c].car);
        n2_put_u32(d + 0xc, (uint32_t)o->car[c].paint);
        n2_put_i16(d + 0x92, (int16_t)o->grid[c]);
    }
    if (!n2_race_setup(o->ncars, level))
        return "this kind of race is not supported";
    if (!n2_build_track(o->track, level))
        return "the track cannot be loaded for the race";
    n2_world_reset();
    n2_put_u32(0x4c5afc, 0x40c90fdbu);                   /* 2 pi */
    n2_put_u32(0x4e2cf8, 1);                             /* dust and sparks */
    n2_put_u32(SEED, o->seed | 1);
    n2_put_u32(0x485710, n2_heap_alloc(0x46500));
    if (!load_cars(dir))
        return "no cars found";
    n2_put_u32(CAR_COUNT, 0);
    if (o->items)
        for (c = 0; c < o->ncars; c++)
            n2_give_items(c);
    for (c = 0; c < o->ncars; c++)
        if (n2_add_car(c) < 0)
            return "a car cannot be loaded for the race";
    if (o->autopilot == 2)
        n2_put_u32(0x4ab8c0, 0xffffffffu);
    else
        n2_put_u32(0x4d4f60, 1);                         /* steering: progressive */
    n2_put_u32(0x4d8338, o->autopilot != 0);
    n2_session_start(o->autopilot != 0);
    if (o->autopilot != 2)
        n2_put_f32(0x4ab880, 0);                         /* it would name the kind of controls */
    return NULL;
}

const char *race_start(const char *dir, const race_options *o, n2d_replay *rec)
{
    int c;
    g_rec = NULL, g_error = NULL;
    g_room = g_skid_room = g_cloud_room = g_spark_room = g_before = 0;
    memset(&g_in, 0, sizeof g_in);
    if (o->ncars < 1 || o->ncars > RACE_CARS)
        return g_error = "wrong number of cars";
    if (!n2_base && (n2_base = VirtualAlloc(NULL, SPACE, MEM_RESERVE, PAGE_READWRITE)) == NULL)
        return g_error = "not enough memory";
    VirtualFree(n2_base, SPACE, MEM_DECOMMIT);           /* everything back to zero */
    if (!VirtualAlloc(n2_base + IMAGE, IMAGE_END - IMAGE, MEM_COMMIT, PAGE_READWRITE)
        || !VirtualAlloc(n2_base + SCRATCH, 0x8000, MEM_COMMIT, PAGE_READWRITE))
        return g_error = "not enough memory";
    __try {
        g_error = set_up(dir, o);
        if (!g_error)
            n2_race_frame(0.0);                          /* the first frame only looks around */
    } __except (guard(GetExceptionCode())) {
        g_error = "the race broke off while loading";
    }
    if (g_error || !rec)
        return g_error;
    memset(rec, 0, sizeof *rec);
    strncpy(rec->track, o->track, sizeof rec->track - 1), strncpy(rec->level, o->level, sizeof rec->level - 1);
    rec->ncars = o->ncars, rec->rate = RACE_RATE;
    for (c = 0; c < o->ncars; c++)
        rec->driver[c] = o->car[c];
    g_rec = rec;
    return record() ? NULL : (g_error = "not enough memory");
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
    __try {
        n2_race_frame(1.0f / RACE_RATE);
        if (g_rec && !record())
            g_error = "not enough memory";
    } __except (guard(GetExceptionCode())) {
        g_error = "the race broke off: the engine left its memory";
    }
    return !g_error && !n2_i16(0x4ab838u + 2u * (uint32_t)n2_i16(0x4d3e40));
}

void race_stand(int c, race_standing *o)
{
    uint32_t a = car(c), d = N2_DRIVERS + 372u * (uint32_t)c, fl;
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
    o->gear = n2_i16(a + 0x220);
    n2_text(d + 0x38, o->name, sizeof o->name);
}

void race_eye(int c, float *height, float *forward)
{
    *height = (float)n2_f32(car(c) + 0x88), *forward = (float)n2_f32(car(c) + 0x8c);
}

int race_message(char *out, int size)
{
    uint32_t a = n2_base ? n2_u32(0x4ab808) : 0;
    out[0] = 0;
    if (a >= IMAGE && a < IMAGE_END - 256 && n2_f32(0x4ab880) > 0.0)
        n2_text(a, out, size);
    return out[0] != 0;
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
