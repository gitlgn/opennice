/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * The fourth track of Austria, finished (alps4.h). Road, ground, houses and light are the original's. From here:
 * the way back, racing line, curve hints, trees, cows, spectators, rails, boards, pit lane, tunnels, sounds, land below the roads.
 * Everything is the same on every computer: a race over the network needs that. */
#define _CRT_SECURE_NO_WARNINGS
#include "alps4.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ROAD = 1300, OBJECTS = 960, KINDS = 20, KERB = 72 };
static const int tunnel[3][2] = {{403, 532}, {645, 690}, {1198, 1238}};           /* not marked in the original */
static const float pit[3] = {66, 88, 180}, pit_way[6] = {29315, 29385, 29395, 29530, 29545, 29625}, round_way = 43508.8f;
/* Road point: +0 position, +12 racing line, +16 distance, +20 matrix whose columns are right, up, forward, +56 draw ranges, +68 curve hint */
#define RAIL "LEITPL"                                     /* not in the list of its pictures, in those of the other three */
enum { RX = 20, RZ = 44, FX = 28, FZ = 52 };

static uint32_t u16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static float f32(const uint8_t *p) { float f; memcpy(&f, p, 4); return f; }
static uint32_t g_dice;
static float dice(void) { g_dice = g_dice * 1664525u + 1013904223u; return (float)(g_dice >> 8) / 16777216.0f; }
static float clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- the parts of an LVL ---- */
typedef struct { uint32_t nv, nf, nr, no, ns, shade; uint8_t *vert, *face, *road, *object, *shadow, *end; } parts;
static int part(parts *p, uint8_t *b, size_t n)
{
    if (n < 12)
        return 0;
    p->nv = u16(b), p->nf = u16(b + 2), p->nr = u16(b + 4), p->no = u16(b + 6), p->ns = u16(b + 8), p->shade = u16(b + 10);
    p->vert = b + 12, p->face = p->vert + 16 * p->nv, p->road = p->face + 48 * p->nf, p->object = p->road + 76 * p->nr;
    p->shadow = p->object + 56 * p->no, p->end = p->shadow + 2 * p->ns;
    return p->nr == ROAD && (size_t)(p->end - b) + (p->shade ? 2 * ROAD : 0) <= n;
}
static const uint8_t *point(const parts *p, int i) { return p->road + 76 * ((i % ROAD + ROAD) % ROAD); }

/* ---- the way back, as the other tracks' twins have it ---- */
static void turn_around(const parts *p)
{
    uint8_t *old = malloc(78 * ROAD), *shade = p->shade ? p->end : NULL;
    float dist = 0;
    int i, k;
    if (!old)
        return;
    memcpy(old, p->road, 76 * ROAD);
    if (shade)
        memcpy(old + 76 * ROAD, shade, 2 * ROAD);
    for (i = 0; i < ROAD; i++) {
        int from = (ROAD - i) % ROAD;
        uint8_t *r = p->road + 76 * i;
        float f[14], was[3];
        memcpy(r, old + 76 * from, 76), memcpy(f, r, sizeof f);
        if (i) {
            memcpy(was, r - 76, 12);
            dist += sqrtf((f[0] - was[0]) * (f[0] - was[0]) + (f[1] - was[1]) * (f[1] - was[1]) + (f[2] - was[2]) * (f[2] - was[2]));
        }
        f[4] = dist;
        for (k = 0; k < 9; k++)                          /* right and forward turn round, up stays */
            f[5 + k] = k % 3 == 1 ? f[5 + k] : -f[5 + k];
        memcpy(r, f, sizeof f);
        for (k = 1; k < 3 && from > 1 && from + 2 < ROAD; k++) {          /* a vertex now belongs to the segment on the other side of its point */
            const uint8_t *q = old + 76 * (k == 1 ? from - 1 : from + 1) + 56;
            int e;
            for (e = 0; e < 4; e++)
                if (e & 1 ? u16(q + 2 * e) > u16(r + 56 + 2 * e) : u16(q + 2 * e) < u16(r + 56 + 2 * e))
                    memcpy(r + 56 + 2 * e, q + 2 * e, 2);
        }
        if (shade)
            memcpy(shade + 2 * i, old + 76 * ROAD + 2 * from, 2);
    }
    free(old);
}

/* The last four points lie beyond the start line, on the first ones' road: the last twenty are spread anew up to it. */
static void close_round(const parts *p)
{
    enum { FROM = ROAD - 20 };
    uint8_t old[21 * 76];
    float a[3], z, dist;
    int i, k, j;
    memcpy(old, p->road + 76 * FROM, 20 * 76);
    for (k = 0; k < 3; k++)
        a[k] = f32(old + 4 * k);
    dist = f32(old + 16);
    if (!(a[2] < -300 && a[2] > -900 && f32(old + 19 * 76 + 8) > 0))
        return;                                          /* not the file this was made for */
    for (i = 1; i < 20; i++) {
        uint8_t *r = p->road + 76 * (FROM + i);
        float at[3], d;
        for (k = 0; k < 3; k++)
            at[k] = a[k] * (1 - (float)i / 20);
        z = at[2], d = dist + sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]) * (float)i / 20;
        for (j = 0; j < 19 && f32(old + 76 * (j + 1) + 8) < z; j++)
            ;
        memcpy(r, at, 12), memcpy(r + 16, &d, 4);
        for (k = 0; k < 4; k++)                          /* of the old points before and behind */
            memcpy(r + 56 + 2 * k, old + 76 * (k & 1 ? i > 15 ? 19 : j + 2 > 19 ? 19 : j + 2 : j > 0 ? j - 1 : 0) + 56 + 2 * k, 2);
    }
}

/* ---- racing line and curve hints ---- */
static int in_tunnel(int i, int back, int more)
{
    int k;
    i = back ? (ROAD - i) % ROAD : i;
    for (k = 0; k < 3; k++)
        if (i >= tunnel[k][0] - more && i < tunnel[k][1] + more)
            return 1;
    return 0;
}

static void racing_line(const parts *p, int back)        /* a springy rod between the kerbs: bends as little as it can */
{
    static float at[ROAD][2], right[ROAD][2], off[ROAD];
    int i, k, round, step;
    for (i = 0; i < ROAD; i++) {
        const uint8_t *r = point(p, i);
        at[i][0] = f32(r), at[i][1] = f32(r + 8), right[i][0] = f32(r + RX), right[i][1] = f32(r + RZ), off[i] = 0;
    }
    for (step = 16; step; step /= 2)
        for (round = 0; round < 400; round++)
            for (i = 0; i < ROAD; i++) {
                static const float w[5] = {1, -4, 6, -4, 1};
                float most = in_tunnel(i, back, 4) ? 26.0f : 40.0f, pull = 0;
                for (k = 0; k < 5; k++) {
                    int j = (i + (k - 2) * step + ROAD) % ROAD;
                    pull += w[k] * ((at[j][0] + off[j] * right[j][0]) * right[i][0] + (at[j][1] + off[j] * right[j][1]) * right[i][1]);
                }
                off[i] = clamp(off[i] - pull * 0.12f, -most, most);
            }
    for (i = 0; i < ROAD; i++)
        memcpy(p->road + 76 * i + 12, &off[i], 4);
}

static void hints(const parts *p)                        /* the arrow comes some 22 points before a curve; 1 long, 2 sharp, 3 hairpin */
{
    static float bend[ROAD], soft[ROAD];
    int i, k;
    for (i = 0; i < ROAD; i++) {
        const uint8_t *a = point(p, i), *b = point(p, i + 1);
        float d = atan2f(f32(b + FX), f32(b + FZ)) - atan2f(f32(a + FX), f32(a + FZ));
        bend[i] = (d > 3.14159265f ? d - 6.2831853f : d < -3.14159265f ? d + 6.2831853f : d) * 57.29578f;
        put16(p->road + 76 * i + 68, 0);
    }
    for (i = 0; i < ROAD; i++)
        for (soft[i] = 0, k = -3; k <= 3; k++)
            soft[i] += bend[(i + k + ROAD) % ROAD] / 7;
    for (i = 0; i < ROAD; i++) {
        int sign = soft[i] > 0 ? 1 : -1, n = 0, kind;
        float angle = 0, most = 0;
        if (fabsf(soft[i]) < 0.7f)
            continue;
        for (; n < 120 && soft[(i + n) % ROAD] * sign >= 0.7f; n++)
            angle += bend[(i + n) % ROAD] * sign, most = soft[(i + n) % ROAD] * sign > most ? soft[(i + n) % ROAD] * sign : most;
        if (angle > 28 && most > 1.6f) {
            kind = angle > 125 ? 3 : angle > 60 || most > 4 ? 2 : 1;
            for (k = -22; k < 6; k++)
                put16(p->road + 76 * ((i + k + ROAD) % ROAD) + 68, (uint32_t)(sign * kind));
        }
        i += n;
    }
}

/* ---- what stands beside the road ---- */
static const char kind[KINDS][16] = {"&aust_tanne1_s", "&aust_tanne2_s", "&aust_tanne4_s", "&baum1n",              /* the original's list */
                                     "&aust_baum2_s", "&bush_s1", "&bush_s2", "&aust_baum4", "&baum5n", "&baum6n", "&baum7n", "&aust_rind",
                                     "zusch1", "zusch2", "zusch3", "zusch4", "zusch5", "zusch6", "zusch7", "&aust_tanne3_s"};
typedef struct { float pos[3], light; int snow; } spot;
typedef struct { int8_t sort[256]; const parts *p; } ground; /* per texture: 1 snow, 2 grass, 0 anything else, -1 seen through */

static int fall(const ground *g, int at, float x, float z, spot *s)                 /* the topmost face there; 0 = nothing one can stand on */
{
    const parts *p = g->p;
    uint32_t lo = p->nf, hi = 0, i;
    int k, sort = 0, j;
    float top = -1e9f;
    for (k = -5; k <= 5; k++) {
        const uint8_t *r = point(p, at + k);
        if (at + k < 0 || at + k >= ROAD)
            continue;
        lo = u16(r + 60) < lo ? u16(r + 60) : lo, hi = u16(r + 62) > hi ? u16(r + 62) : hi;
    }
    for (i = lo; i <= hi && i < p->nf; i++) {
        const uint8_t *f = p->face + 48 * i;
        int n = (int)u16(f + 20), what = g->sort[u16(f + 2) & 255];
        float v[4][4];
        if (n < 3 || n > 4 || what < 0)
            continue;
        for (j = 0; j < n; j++) {
            const uint8_t *q = p->vert + 16 * (u16(f + 24 + 6 * j) % p->nv);
            v[j][0] = f32(q + 4), v[j][1] = f32(q + 8), v[j][2] = f32(q + 12), v[j][3] = (float)(int16_t)u16(q);
        }
        for (j = 2; j < n; j++) {
            const float *a = v[0], *b = v[j - 1], *c = v[j];
            float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]), u, w, y;
            if (!(fabsf(d) > 0.01f))
                continue;
            u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d, w = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
            if (u < 0 || w < 0 || u + w > 1)
                continue;
            y = u * a[1] + w * b[1] + (1 - u - w) * c[1];
            if (y > top)
                top = y, sort = what, s->light = u * a[3] + w * b[3] + (1 - u - w) * c[3];
        }
    }
    s->pos[0] = x, s->pos[1] = top, s->pos[2] = z, s->snow = sort == 1;
    return sort;
}

typedef struct { uint8_t *object, *shadow; uint32_t no, ns; int verts[KINDS]; ground g; } planting;

static int plant(planting *t, int at, int side, float away, int what, float size, float steep, float wide)
{
    static const float around[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    const uint8_t *r = point(t->g.p, at);
    float x = f32(r) + f32(r + RX) * away * side, z = f32(r + 8) + f32(r + RZ) * away * side, o[13] = {0}, d, light;
    spot s, e;
    uint8_t *w = t->object + 56 * t->no;
    int i, n = t->verts[what];
    if (t->no >= OBJECTS || !n || !fall(&t->g, at, x, z, &s))
        return 0;
    if (fabsf(s.pos[1] - f32(r + 4)) > 420)
        return 0;
    if (what < KINDS && (kind[what][0] == '&' && (strstr(kind[what], "_s") != NULL) != s.snow))
        return 0;                                        /* snow on it in the snow only */
    for (i = 0; i < 4; i++)
        if (!fall(&t->g, at, x + around[i][0] * wide, z + around[i][1] * wide, &e) || fabsf(e.pos[1] - s.pos[1]) > steep * wide)
            return 0;
    for (i = 0; i < ROAD; i++) {                         /* no road near, neither this one nor another bend of it */
        const uint8_t *q = t->g.p->road + 76 * i;
        float dx = f32(q) - x, dz = f32(q + 8) - z, dy = f32(q + 4) - s.pos[1];
        if (dx * dx + dz * dz < (away < 80 ? (away - 5) * (away - 5) : 76.0f * 76) && dy > -400 && dy < 200)
            return 0;
    }
    for (i = 0; i < (int)t->no; i++) {
        const uint8_t *q = t->object + 56 * i;
        float dx = f32(q) - x, dz = f32(q + 8) - z, room = u16(q + 54) == 0xffff ? 60 : wide * 0.9f;
        if (dx * dx + dz * dz < room * room)
            return 0;
    }
    o[0] = x, o[1] = s.pos[1] - (kind[what][0] == '&' ? 60 * size * steep * 0.1f : 0), o[2] = z, o[3] = size;
    o[4] = o[8] = o[12] = 1;
    if (kind[what][0] != '&') {                          /* spectators look at the road: their third column points away from it */
        d = sqrtf(f32(r + RX) * f32(r + RX) + f32(r + RZ) * f32(r + RZ));
        light = atan2f(side * f32(r + RX) / d, side * f32(r + RZ) / d) + (dice() - 0.5f) * 1.5f;         /* and up or down the road */
        o[12] = o[4] = cosf(light), o[6] = sinf(light), o[10] = -o[6];
    }
    memcpy(w, o, sizeof o), put16(w + 52, t->ns), put16(w + 54, (uint32_t)what);
    light = clamp(s.light * 0.72f + 38, 64, 256);
    for (i = 0; i < n; i++)
        put16(t->shadow + 2 * t->ns++, (uint32_t)light);
    t->no++;
    return 1;
}

static void plants(planting *t)
{
    static const struct { int what, part; float small, big; } snow[7] = {{2, 53, 0.45f, 1.0f}, {1, 18, 0.4f, 0.75f}, {0, 12, 0.4f, 0.75f}, {19, 2, 0.4f, 0.6f}, {4, 3, 0.4f, 0.6f}, {5, 7, 0.3f, 0.6f}, {6, 5, 0.4f, 0.7f}},
        green[5] = {{7, 34, 0.35f, 0.9f}, {3, 20, 0.35f, 0.8f}, {8, 14, 0.28f, 0.6f}, {9, 18, 0.28f, 0.55f}, {10, 14, 0.35f, 0.55f}};
    static const int crowd[4][2] = {{2, 52}, {1268, 1299}, {886, 897}, {908, 922}}, herd[5] = {742, 800, 868, 948, 1050};
    int i, k, side, n;
    g_dice = 4;
    for (k = 0; k < 4; k++)                              /* at the start, in the village and by the petrol station */
        for (i = crowd[k][0]; i < crowd[k][1]; i += 2)
            for (side = -1; side <= 1; side += 2)
                if (dice() < 0.62f)
                    plant(t, i, side, KERB - 4 + 16 * dice(), 12 + (int)(dice() * 6.99f), 0.14f + 0.03f * dice(), 0.7f, 9);
    for (k = 0; k < 5; k++)
        for (side = -1; side <= 1; side += 2)
            for (i = n = 0; i < 24 && n < 5; i++)
                n += plant(t, herd[k] + (int)(dice() * 14), side, 120 + 170 * dice(), 11, 0.34f + 0.1f * dice(), 0.25f, 14);
    for (i = 0; i < ROAD; i++)
        for (side = -1; side <= 1; side += 2) {
            float s = (float)i / 23 + side * 5, dense = 0.5f + 0.5f * sinf(s) * sinf(s * 0.37f + 1);         /* woods and clearings */
            int tries = dice() < 0.45f * dense ? 2 : dice() < 0.4f;
            while (tries--) {
                float u = dice(), away = 82 + 300 * u * sqrtf(u), pick = dice() * 100, size;
                int low, w;
                for (w = 0; w < 6 && (pick -= (float)snow[w].part) >= 0; w++)
                    ;
                size = snow[w].small + (snow[w].big - snow[w].small) * dice(), low = snow[w].what == 5 || snow[w].what == 6;
                if (plant(t, i, side, away, snow[w].what, size, 0.8f, low ? 18.0f : 30.0f))
                    continue;
                for (pick = dice() * 100, w = 0; w < 4 && (pick -= (float)green[w].part) >= 0; w++)
                    ;
                plant(t, i, side, away, green[w].what, green[w].small + (green[w].big - green[w].small) * dice(), 0.8f, 30);
            }
        }
}

static int cmp_object(const void *a, const void *b)
{
    const uint32_t *x = a, *y = b;
    return x[0] != y[0] ? (x[0] < y[0] ? -1 : 1) : x[1] < y[1] ? -1 : 1;
}

static void sort_objects(const parts *p)                 /* along the road, and where each point's begin */
{
    uint32_t (*key)[2] = malloc(sizeof *key * (p->no + 1)), i, k;
    uint8_t *old = malloc(56 * (size_t)p->no + 1);
    if (key && old) {
        memcpy(old, p->object, 56 * (size_t)p->no);
        for (i = 0; i < p->no; i++) {
            const uint8_t *o = old + 56 * i;
            float least = 1e30f;
            key[i][0] = 0, key[i][1] = i;
            for (k = 0; k < ROAD; k++) {
                const uint8_t *r = p->road + 76 * k;
                float x = f32(r) - f32(o), y = f32(r + 4) - f32(o + 4), z = f32(r + 8) - f32(o + 8), d = x * x + y * y + z * z;
                if (d < least)
                    least = d, key[i][0] = k;
            }
        }
        qsort(key, p->no, sizeof *key, cmp_object);
        for (i = 0; i < p->no; i++)
            memcpy(p->object + 56 * i, old + 56 * key[i][1], 56);
        for (i = k = 0; k < ROAD; k++) {
            while (i < p->no && key[i][0] < k)
                i++;
            put16(p->road + 76 * k + 64, i);
        }
    }
    free(key), free(old);
}

static int sort_of(const char *name)
{
    static const char *const thin[] = {"TANNE", "TANNE2", "ZAUN", "BAUM21", "BAUM26", "BAUM13", "BALKON", RAIL};
    int i;
    for (i = 0; i < 8; i++)
        if (!_stricmp(name, thin[i]))
            return -1;
    return !_stricmp(name, "SCHNEE") ? 1 : !_stricmp(name, "GRAS") || !_stricmp(name, "GRAS1") ? 2 : 0;
}

/* ---- guard rails on the outer side of the curves ---- */
/* Faces of the mesh, as in the other tracks: what stops a car is every face of its road point's range (docs/formats.md,
 * lane lists). As there, 1.9 to 5 above the road, since the bumpers are 4 above it. */
static void put32(uint8_t *p, float v) { memcpy(p, &v, 4); }
static float turning(const parts *p, int i)              /* degrees a point, over five; > 0: towards column 0 */
{
    float sum = 0;
    int k;
    for (k = -2; k <= 2; k++) {
        const uint8_t *q = point(p, i + k), *s = point(p, i + k + 1);
        sum += asinf(clamp(f32(s + FX) * f32(q + RX) + f32(s + FZ) * f32(q + RZ), -1, 1)) * 57.29578f / 5;
    }
    return sum;
}

static uint8_t *rails(uint8_t *raw, size_t *size, const ground *g, int tex)      /* the level with them; raw is freed, or given back if nothing can be done */
{
    static float h[ROAD], light[ROAD];
    static int8_t side[ROAD];                            /* of the rail from here to the next point, 0 = none */
    static const int16_t u[4] = {-8, 4072, 4072, -8}, v[4] = {-8, -8, 483, 483};
    parts p, q;
    uint32_t i, k, n, m, z, done = 0, count = 0, *old, *oldv, *from, *corner;
    uint8_t *b;
    if (!part(&p, raw, *size))
        return raw;
    memset(side, 0, sizeof side);
    for (i = 0; i < ROAD; i += n + 1) {
        float angle = 0, most = 0, b0 = turning(&p, (int)i);
        int sign = b0 > 0 ? 1 : -1, e, last = 0;
        for (n = 0; n < 120 && i + n < ROAD && (b0 = turning(&p, (int)(i + n)) * sign) > 0.8f; n++)
            angle += b0, most = fmaxf(most, b0);
        if (angle < 50 || most < 2.4f)
            continue;
        for (e = -3; e <= (int)n + 3; e++) {
            int at = ((int)i + e + ROAD) % ROAD, ok;
            const uint8_t *r = point(&p, at);
            spot road, s;
            fall(g, at, f32(r) - sign * 50 * f32(r + RX), f32(r + 8) - sign * 50 * f32(r + RZ), &road);       /* no ground at all: far below */
            fall(g, at, f32(r) - sign * 63 * f32(r + RX), f32(r + 8) - sign * 63 * f32(r + RZ), &s);
            ok = !in_tunnel(at, 0, 3) && !(at > 894 && at < 910) && fabsf(road.pos[1] - f32(r + 4)) < 9
                 && s.pos[1] - road.pos[1] > -5 && s.pos[1] - road.pos[1] < 3;
            if (ok)                                      /* on a bank it would pass above the bumpers, in a ditch below */
                h[at] = road.pos[1] + clamp(s.pos[1] - road.pos[1], -0.6f, 1.1f), light[at] = s.light;
            if (ok && last && at)
                side[at - 1] = (int8_t)-sign;
            last = ok;
        }
    }
    for (i = 0; i < ROAD; i++)
        count += side[i] != 0;
    b = malloc(*size + count * (4 * 16 + 2 * 48)), old = malloc(sizeof *old * (p.nf + p.nv + 2)), from = malloc(sizeof *from * 2 * (count + 1));
    if (!b || !old || !from || !count || p.nv + 4 * count > 65000 || p.nf + 2 * count > 65000) {
        free(b), free(old), free(from);
        return raw;
    }
    oldv = old + p.nf + 1, corner = from + count + 1;
    memcpy(b, raw, 12);
    put16(b, p.nv + 4 * count), put16(b + 2, p.nf + 2 * count);
    part(&q, b, (size_t)-1);
    memcpy(q.road, p.road, *size - (size_t)(p.road - raw));
    /* faces and corners are sorted along the road, and the engine looks for each corner's road point from the last one's on:
     * each rail goes where the next point's begin */
    for (i = k = n = m = z = 0; i < ROAD; i++) {
        const uint8_t *r = point(&p, (int)i), *s = point(&p, (int)i + 1);
        uint32_t at = i + 1 < ROAD ? u16(s + 60) : p.nf, av = i + 1 < ROAD ? u16(s + 56) : p.nv;
        float away = side[i] * 63.0f, c[4][3], len, nx, nz, turn;
        int e, f;
        if (!side[i])
            continue;
        for (; k < at; k++)
            old[k] = n, memcpy(q.face + 48 * (size_t)n++, p.face + 48 * (size_t)k, 48);
        for (; z < av; z++)
            oldv[z] = m, memcpy(q.vert + 16 * (size_t)m++, p.vert + 16 * (size_t)z, 16);
        from[done] = n, corner[done] = m, m += 4;
        for (e = 0; e < 4; e++) {
            const uint8_t *w = e == 1 || e == 2 ? s : r;
            uint8_t *o = q.vert + 16 * (corner[done] + e);
            int j = (int)(w == s ? i + 1 : i);
            c[e][0] = f32(w) + f32(w + RX) * away, c[e][1] = h[j] + (e < 2 ? 5.0f : 1.9f), c[e][2] = f32(w + 8) + f32(w + RZ) * away;
            put16(o, (uint32_t)(int)(light[j] * 0.9f)), put16(o + 2, 0);
            for (f = 0; f < 3; f++)
                put32(o + 4 + 4 * f, c[e][f]);
        }
        nx = (c[1][2] - c[0][2]), nz = -(c[1][0] - c[0][0]), len = sqrtf(nx * nx + nz * nz);     /* (second - first) x (third - first), the third being below */
        turn = len > 0 ? 1 / len : 0;
        for (f = 0; f < 2; f++, n++) {                   /* both sides; the corners run so that the normal follows from them */
            uint8_t *o = q.face + 48 * (size_t)n;
            memset(o, 0, 48);
            put16(o, 0x120), put16(o + 2, (uint32_t)tex), put16(o + 4, 0xffff), o[6] = 255;
            put32(o + 8, (f ? -nx : nx) * turn), put32(o + 16, (f ? -nz : nz) * turn), put16(o + 20, 4);
            for (e = 0; e < 4; e++) {
                int a = f ? 3 - e : e;
                put16(o + 24 + 6 * e, corner[done] + (uint32_t)a), put16(o + 26 + 6 * e, (uint16_t)u[a]), put16(o + 28 + 6 * e, (uint16_t)v[a]);
            }
        }
        done++;
    }
    for (; k < p.nf; k++)
        old[k] = n, memcpy(q.face + 48 * (size_t)n++, p.face + 48 * (size_t)k, 48);
    for (; z < p.nv; z++)
        oldv[z] = m, memcpy(q.vert + 16 * (size_t)m++, p.vert + 16 * (size_t)z, 16);
    for (i = 0; i < p.nf; i++)
        for (k = 24; k < 48; k += 6) {
            uint8_t *c = q.face + 48 * (size_t)old[i] + k;
            put16(c, oldv[u16(c) < p.nv ? u16(c) : 0]);
        }
    for (i = 0; i < ROAD; i++)
        for (k = 56; k < 64; k += 2) {
            uint32_t was = u16(p.road + 76 * i + k), most = k < 60 ? p.nv : p.nf;
            put16(q.road + 76 * i + k, (k < 60 ? oldv : old)[was < most ? was : most - 1]);
        }
    for (i = k = 0; i < ROAD; i++)
        if (side[i]) {
            int e;
            for (e = (int)i - 1; e <= (int)i + 2; e++)
                if (e >= 0 && e < ROAD) {
                    uint8_t *r = q.road + 76 * e;
                    if (u16(r + 56) > corner[k])
                        put16(r + 56, corner[k]);
                    if (u16(r + 58) < corner[k] + 3)
                        put16(r + 58, corner[k] + 3);
                    if (u16(r + 60) > from[k])
                        put16(r + 60, from[k]);
                    if (u16(r + 62) < from[k] + 1)
                        put16(r + 62, from[k] + 1);
                }
            k++;
        }
    *size += count * (4 * 16 + 2 * 48);
    free(old), free(from), free(raw);
    return b;
}

static uint8_t *level(int back, size_t *size)
{
    size_t n, nt = 0, room;
    uint8_t *raw = n2d_load_packed("Austria\\austria4.LVL", &n), *tex, *out = NULL;
    parts p, q;
    planting t = {0};
    uint32_t i = 0;
    if (!raw || !part(&p, raw, n)) {
bad:
        *size = n;
        return raw;
    }
    if ((tex = n2d_load_packed("Austria\\austria4.TXI", &nt)) != NULL)
        for (i = 0; i < 256 && 32 * ((size_t)i + 1) <= nt && tex[32 * i]; i++)
            tex[32 * i + 31] = 0, t.g.sort[i] = (int8_t)sort_of((char *)tex + 32 * i);
    free(tex);
    close_round(&p), t.g.p = &p;
    raw = rails(raw, &n, &t.g, (int)i);
    if (!part(&p, raw, n))
        goto bad;
    t.g.sort[i & 255] = -1;
    room = 12 + 16 * (size_t)p.nv + 48 * (size_t)p.nf + 76 * ROAD + 56 * OBJECTS + 2 * 65536 + 2 * ROAD;
    t.object = calloc(OBJECTS, 56), t.shadow = calloc(65536, 2), out = calloc(1, room);
    if (!t.object || !t.shadow || !out || p.no > OBJECTS) {
        free(t.object), free(t.shadow), free(out);
        *size = n;
        return raw;
    }
    t.no = p.no, t.ns = p.ns;
    memcpy(t.object, p.object, 56 * (size_t)p.no), memcpy(t.shadow, p.shadow, 2 * (size_t)p.ns);
    for (i = 0; i < KINDS; i++) {
        char path[64];
        n2d_mesh *m;
        snprintf(path, sizeof path, "Austria\\Objects\\%s.OIF", kind[i] + (kind[i][0] == '&'));
        if ((m = n2d_mesh_load(path)) != NULL)
            t.verts[i] = m->nverts < 60 ? m->nverts : 0;
        n2d_mesh_free(m);
    }
    plants(&t);
    n = (size_t)(p.object - raw);
    memcpy(out, raw, n), put16(out + 6, t.no), put16(out + 8, t.ns);
    memcpy(out + n, t.object, 56 * (size_t)t.no), n += 56 * (size_t)t.no;
    memcpy(out + n, t.shadow, 2 * (size_t)t.ns), n += 2 * (size_t)t.ns;
    if (p.shade)
        memcpy(out + n, p.end, 2 * ROAD), n += 2 * ROAD;
    free(raw), free(t.object), free(t.shadow);
    part(&q, out, n);
    if (back)
        turn_around(&q);
    sort_objects(&q), racing_line(&q, back), hints(&q);
    *size = n;
    return out;
}

/* ---- the small files ---- */
static uint8_t *sounds(int back, size_t *size)           /* SND: the original's is empty. Wind outside, the tunnels' echo, birds and a farm */
{
    enum { POINTS = 14, ZONES = 7 };
    static const short bird[4] = {1, 7, 8, 7};           /* Bauerhof, Voegel1, Voegel2 of Sounds.txt */
    size_t n;
    uint8_t *b = n2d_load_packed("Austria\\austria4.LVL", &n), *out = calloc(1, 8 + 20 * POINTS + 8 * ZONES);
    parts q;
    int i, k, np = 0, nz = 0, from = 0;
    if (!b || !out || !part(&q, b, n)) {
        free(b), free(out);
        return NULL;
    }
    for (i = 0; i < POINTS; i++) {
        int at = 40 + i * (ROAD - 60) / POINTS;
        float p[3];
        short s[4] = {220, 22, 999, bird[i & 3]};
        if (in_tunnel(at, 0, 20))
            continue;
        memcpy(p, point(&q, at), 12), p[0] += i & 1 ? 90.0f : -90.0f, p[1] += 60;
        memcpy(out + 8 + 20 * np, p, 12), memcpy(out + 8 + 20 * np + 12, s, 8), np++;
    }
    for (k = 0; k < ZONES; k++) {                        /* open, tunnel, open ... */
        int in = k & 1, to = k / 2 < 3 ? tunnel[k / 2][in] : ROAD;
        short z[4] = {(short)(back ? (to == ROAD ? 0 : ROAD - to + 1) : from), (short)(back ? ROAD - 1 - from : to - 1), (short)(in ? -1 : 10), 0};
        memcpy(out + 8 + 20 * np + 8 * nz++, z, 8);
        from = to;
    }
    out[0] = (uint8_t)np, out[2] = (uint8_t)nz, *size = 8 + 20 * (size_t)np + 8 * (size_t)nz;
    free(b);
    return out;
}

static uint8_t *texts(int back, size_t *size)            /* TXT: pit lane (the petrol station) and tunnels */
{
    char *b = malloc(256);
    int k, n, w[6];
    if (!b)
        return NULL;
    for (k = 0; k < 6; k++)
        w[k] = (int)(back ? round_way - pit_way[5 - k] : pit_way[k]);
    n = snprintf(b, 256, "#TANK\r\n%d,%d,%d\r\n%d,%d,%d,%d,%d,%d\r\n#TUNN\r\n", (int)(back ? -pit[2] : pit[0]), (int)(back ? -pit[1] : pit[1]), (int)(back ? -pit[0] : pit[2]), w[0], w[1], w[2], w[3], w[4], w[5]);
    for (k = 0; k < 3; k++)
        n += snprintf(b + n, 256 - (size_t)n, "%d,%d\r\n", back ? ROAD - tunnel[2 - k][1] + 1 : tunnel[k][0], back ? ROAD - tunnel[2 - k][0] + 1 : tunnel[k][1]);
    *size = (size_t)n;
    return (uint8_t *)b;
}

uint8_t *alps4_file(const char *name, size_t *size)
{
    int back = (*name | 32) == 'r', i;
    char path[40];
    if (_strnicmp(name + 1, "ustria4.", 8) || (!back && (*name | 32) != 'a'))
        return NULL;
    name += 9;
    if (!_stricmp(name, "lvl"))
        return level(back, size);
    if (!_stricmp(name, "snd"))
        return sounds(back, size);
    if (!_stricmp(name, "txt"))
        return texts(back, size);
    if (!_stricmp(name, "obi")) {
        uint8_t *b = calloc(KINDS + 1, 32);
        for (i = 0; b && i < KINDS; i++)
            memcpy(b + 32 * i, kind[i], 16);
        *size = 32 * (KINDS + 1);
        return b;
    }
    if (!_stricmp(name, "txi")) {                        /* one more picture */
        uint8_t *b = n2d_load_packed("Austria\\austria4.TXI", size), *more = b ? calloc(*size + 64, 1) : NULL;
        if (!more)
            return b;
        memcpy(more, b, *size), free(b);
        for (i = 0; 32 * ((size_t)i + 1) <= *size && more[32 * i]; i++)
            ;
        memset(more + 32 * i, 0, 32), strcpy((char *)more + 32 * i, RAIL);
        *size = 32 * ((size_t)i + 2), memset(more + 32 * (i + 1), 0, 32);
        return more;
    }
    snprintf(path, sizeof path, "Austria\\austria4.%.3s", name);
    return n2d_load_packed(path, size);
}

/* ---- posts of the rails, boards in the curves, the start's arch: only to be seen ---- */
static void quad(n2d_level *l, const float at[4][3], const float uv[4][2], int tex, int flags, float light)        /* from both sides */
{
    n2d_vert *v = realloc(l->vert, sizeof *v * (size_t)(l->nverts + 4));
    n2d_poly *f;
    float a[3], b[3], n[3], d;
    int k, s;
    if (v)
        l->vert = v;
    if ((f = realloc(l->face, sizeof *f * (size_t)(l->nfaces + 2))) != NULL)
        l->face = f;
    if (!v || !f)
        return;
    for (k = 0; k < 3; k++)
        a[k] = at[1][k] - at[0][k], b[k] = at[2][k] - at[0][k];
    n[0] = a[1] * b[2] - a[2] * b[1], n[1] = a[2] * b[0] - a[0] * b[2], n[2] = a[0] * b[1] - a[1] * b[0], d = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (s = 1; s >= -1 && d > 0; s -= 2) {
        n2d_poly *p = &l->face[l->nfaces++];
        memset(p, 0, sizeof *p);
        p->flags = (uint16_t)flags, p->color = 0xffff, p->tex = tex, p->n = 4, p->a = 0.8f;
        for (k = 0; k < 3; k++)
            p->normal[k] = s * n[k] / d;
        for (k = 0; k < 4; k++)
            p->c[k].vert = l->nverts + k, p->c[k].u = uv[k][0], p->c[k].v = uv[k][1];
    }
    for (k = 0; k < 4; k++)
        memcpy(l->vert[l->nverts].pos, at[k], 12), l->vert[l->nverts++].light = light;
}

static int height(const n2d_level *l, int faces, float x, float y, float z, float *out, float *light)            /* of the ground nearest to y */
{
    int i, j, found = 0;
    for (i = 0; i < faces; i++) {
        const n2d_poly *p = &l->face[i];
        for (j = 2; j < p->n && !(p->flags & 0x2000); j++) {
            const n2d_vert *a = &l->vert[p->c[0].vert], *b = &l->vert[p->c[j - 1].vert], *c = &l->vert[p->c[j].vert];
            float d, u, w, h;
            if (fabsf(a->pos[0] - x) + fabsf(a->pos[2] - z) > 700)
                break;
            d = (b->pos[2] - c->pos[2]) * (a->pos[0] - c->pos[0]) + (c->pos[0] - b->pos[0]) * (a->pos[2] - c->pos[2]);
            if (!(fabsf(d) > 0.01f))
                continue;
            u = ((b->pos[2] - c->pos[2]) * (x - c->pos[0]) + (c->pos[0] - b->pos[0]) * (z - c->pos[2])) / d;
            w = ((c->pos[2] - a->pos[2]) * (x - c->pos[0]) + (a->pos[0] - c->pos[0]) * (z - c->pos[2])) / d;
            if (u < 0 || w < 0 || u + w > 1)
                continue;
            h = u * a->pos[1] + w * b->pos[1] + (1 - u - w) * c->pos[1];
            if (!found || fabsf(h - y) < fabsf(*out - y))
                *out = h, *light = u * a->light + w * b->light + (1 - u - w) * c->light, found = 1;
        }
    }
    return found;
}

static void beside(const n2d_road *r, float away, float y, float *out)
{
    out[0] = r->pos[0] + r->mat[0] * away, out[1] = y, out[2] = r->pos[2] + r->mat[6] * away;
}

static void furniture(n2d_level *l, const int tex[3])    /* tex: rail, boards, arch */
{
    int faces = l->nfaces, back = l->swapped != l->mirrored, i, k, n, at, ok[ROAD];
    static float h[ROAD], light[ROAD], bend[ROAD];
    size_t size, nt;
    uint8_t *b, *t;
    parts p;
    for (i = 0; i < ROAD; i++) {
        for (bend[i] = 0, k = -2; k <= 2; k++) {         /* > 0: towards row 0 */
            const n2d_road *q = &l->road[(i + k + ROAD) % ROAD], *s = &l->road[(i + k + 1 + ROAD) % ROAD];
            bend[i] += asinf(clamp(s->mat[2] * q->mat[0] + s->mat[8] * q->mat[6], -1, 1)) * 57.29578f / 5;
        }
    }
    for (i = 0; i < ROAD; i += n + 1) {
        float angle = 0, most = 0, out;
        int sign = bend[i] > 0 ? 1 : -1;
        for (n = 0; n < 120 && i + n < ROAD && bend[i + n] * sign > 0.8f; n++)
            angle += bend[i + n] * sign, most = fmaxf(most, bend[i + n] * sign);
        if (angle < 50 || most < 2.4f)
            continue;
        out = (float)-sign;                              /* the curve's outer side */
        for (k = -3; k <= n + 3; k++) {
            const n2d_road *r = &l->road[at = (i + k + ROAD) % ROAD];
            float q[3];
            beside(r, out * 63, 0, q);
            ok[at] = !in_tunnel(at, back, 3) && height(l, faces, q[0], r->pos[1], q[2], &h[at], &light[at]) && h[at] - r->pos[1] > -5 && h[at] - r->pos[1] < 9
                     && !((back ? ROAD - at : at) > 894 && (back ? ROAD - at : at) < 910);
        }
        for (k = -3; k < n + 3; k++) {
            int a = (i + k + ROAD) % ROAD;
            const n2d_road *r = &l->road[a];
            float g[4][3];
            if (ok[a] && k >= 0 && k < n && k % 2 == 0) {                /* the arrow points to the inner side */
                static const float uv[4][2] = {{0.473f, 0.34f}, {0.629f, 0.34f}, {0.629f, 0.203f}, {0.473f, 0.203f}}, leg[4][2] = {{0.72f, 0.81f}, {0.73f, 0.81f}, {0.73f, 0.82f}, {0.72f, 0.82f}};
                float y = h[a] + 6.4f;
                beside(r, out * 66, y + 7.4f, g[0]), beside(r, out * 75, y + 7.4f, g[1]), beside(r, out * 75, y, g[2]), beside(r, out * 66, y, g[3]);
                quad(l, g, uv, tex[1], 0x20, fmaxf(light[a], 0.5f));
                beside(r, out * 70, y, g[0]), beside(r, out * 71, y, g[1]), beside(r, out * 71, y - 9, g[2]), beside(r, out * 70, y - 9, g[3]);
                quad(l, g, leg, tex[1], 0x20, light[a] * 0.7f);
            }
        }
    }
    for (i = 1; i < faces; i++) {                        /* a post behind each rail's first corner; its two sides follow each other */
        static const float post[4][2] = {{0.1f, 0.02f}, {0.12f, 0.02f}, {0.12f, 0.1f}, {0.1f, 0.1f}};
        const n2d_poly *f = &l->face[i - 1];
        const n2d_vert *a = &l->vert[f->c[0].vert];
        float g[4][3], shade = a->light * 0.6f, s = 1, least = 1e30f;
        if (f->tex != tex[0] || l->face[i].tex != tex[0] || f->c[0].vert != l->face[i].c[3].vert)
            continue;
        for (k = 0; k < ROAD; k++) {                     /* which side the road is on */
            float x = l->road[k].pos[0] - a->pos[0], y = l->road[k].pos[1] - a->pos[1], z = l->road[k].pos[2] - a->pos[2];
            if (x * x + y * y + z * z < least)
                least = x * x + y * y + z * z, s = x * f->normal[0] + z * f->normal[2] > 0 ? -1.0f : 1.0f;
        }
        for (k = 0; k < 4; k++) {
            float away = s * (k == 1 || k == 2 ? 1.4f : 0.2f);
            g[k][0] = a->pos[0] + f->normal[0] * away, g[k][1] = a->pos[1] - (k < 2 ? 1.0f : 10.0f), g[k][2] = a->pos[2] + f->normal[2] * away;
        }
        quad(l, g, post, tex[0], 0x120, shade);
        i++;
    }
    b = n2d_load_packed("Austria\\austria1.LVL", &size), t = n2d_load_packed("Austria\\austria1.TXI", &nt);       /* the arch of the first track */
    if (b && t && size > 12) {
        uint32_t f, arch = 256;
        p.nv = u16(b), p.nf = u16(b + 2), p.vert = b + 12, p.face = p.vert + 16 * p.nv, p.road = p.face + 48 * p.nf;
        for (f = 0; f < 256 && 32 * ((size_t)f + 1) <= nt; f++)
            if (!_strnicmp((char *)t + 32 * f, "START", 6))
                arch = f;
        for (f = 0; f < p.nf && (size_t)(p.road - b) + 76 <= size; f++) {
            const uint8_t *s = p.face + 48 * f;
            float g[4][3], uv[4][2];
            if (u16(s + 2) != arch || u16(s + 20) != 4 || !(u16(s) & 0x20))
                continue;
            for (k = 0; k < 4; k++) {
                const uint8_t *q = p.vert + 16 * (u16(s + 24 + 6 * k) % p.nv);
                for (n = 0; n < 3; n++)
                    g[k][n] = f32(q + 4 + 4 * n) - f32(p.road + 4 * n) + l->road[0].pos[n];
                uv[k][0] = ((int16_t)u16(s + 26 + 6 * k) + 8) / 4096.0f, uv[k][1] = ((int16_t)u16(s + 28 + 6 * k) + 8) / 4096.0f;
            }
            quad(l, g, uv, tex[2], (int)(u16(s) & ~1u), 1);
            l->nfaces--;                                 /* the original has each side of its own */
            n = l->nfaces - 1;
            for (k = 0; k < 3; k++)
                l->face[n].normal[k] = f32(s + 8 + 4 * k);
        }
    }
    free(b), free(t);
}

/* ---- land below and between the roads ---- */
/* The unfinished mesh ends beside the road, so that the mountain road hangs in the air when seen from the valley. A grid lies
 * a little below the mesh where there is one, and stretches like a cloth between those places. */
void alps4_ground(n2d_level *l)
{
    enum { CELL = 64, MARGIN = 1800 };
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f}, *h, *low, *snow;
    uint8_t *known;
    int tex[4] = {-1, -1, -1, -1}, i, k, j, x, z, w, d, round, *id;
    static const char *const name[4] = {"SCHNEE", "GRAS", "BERG2", "FELS1"};
    int8_t sort[256] = {0};
    n2d_vert *v;
    n2d_poly *f;
    n2d_name *more;
    int extra[3];
    for (i = 0; i < l->ntex && i < 256; i++) {
        sort[i] = (int8_t)sort_of(l->tex[i].name);
        for (k = 0; k < 4; k++)
            if (!_stricmp(l->tex[i].name, name[k]))
                tex[k] = i;
    }
    for (i = 0; i < l->nroad; i++)
        for (k = 0; k < 2; k++)
            lo[k] = fminf(lo[k], l->road[i].pos[2 * k]), hi[k] = fmaxf(hi[k], l->road[i].pos[2 * k]);
    if (l->nroad < 2 || hi[0] - lo[0] > 20000 || hi[1] - lo[1] > 20000 || tex[0] < 0 || tex[1] < 0 || tex[2] < 0 || tex[3] < 0)
        return;
    for (k = 0; k < 2; k++)
        lo[k] -= MARGIN;
    w = (int)((hi[0] - lo[0] + MARGIN) / CELL) + 1, d = (int)((hi[1] - lo[1] + MARGIN) / CELL) + 1;
    h = malloc(sizeof *h * (size_t)(w * d)), low = malloc(sizeof *low * (size_t)(w * d)), snow = calloc((size_t)(w * d), sizeof *snow);
    known = calloc((size_t)(w * d), 1), id = malloc(sizeof *id * (size_t)(w * d));
    if (!h || !low || !snow || !known || !id)
        goto done;
    for (i = 0; i < w * d; i++)
        low[i] = 1e9f;
    for (i = 0; i < l->nfaces; i++) {                    /* the lowest the mesh has within a cell round each node */
        const n2d_poly *p = &l->face[i];
        int s = p->tex >= 0 && p->tex < 256 ? sort[p->tex] : 0;
        for (j = 2; j < p->n && s >= 0; j++) {
            const float *a = l->vert[p->c[0].vert].pos, *b = l->vert[p->c[j - 1].vert].pos, *c = l->vert[p->c[j].vert].pos;
            float size = fmaxf(fmaxf(fabsf(a[0] - b[0]) + fabsf(a[2] - b[2]), fabsf(a[0] - c[0]) + fabsf(a[2] - c[2])), fabsf(c[0] - b[0]) + fabsf(c[2] - b[2]));
            int n = (int)(size / 24) + 1, u, t;
            if (!(size < 4000))
                continue;
            for (u = 0; u <= n; u++)
                for (t = 0; t <= n - u; t++) {
                    float m = (float)u / n, q = (float)t / n, r = 1 - m - q, at[3];
                    for (k = 0; k < 3; k++)
                        at[k] = m * a[k] + q * b[k] + r * c[k];
                    x = (int)((at[0] - lo[0]) / CELL), z = (int)((at[2] - lo[1]) / CELL);
                    for (k = 0; k < 4; k++) {
                        int nx = x + (k & 1), nz = z + (k >> 1), e = nz * w + nx;
                        if (nx < 1 || nz < 1 || nx >= w - 1 || nz >= d - 1)
                            continue;
                        if (at[1] - 14 < low[e])
                            low[e] = at[1] - 14;
                        if (s && !(known[e] & 2))
                            known[e] |= 2, snow[e] = s == 1 ? 1.0f : 0.0f;
                        known[e] |= 1;
                    }
                }
        }
    }
    for (i = 0; i < w * d; i++)
        h[i] = known[i] ? low[i] : -300;
    for (z = 0; z < d; z++)
        for (x = 0; x < w; x++)
            if (!x || !z || x == w - 1 || z == d - 1)
                h[z * w + x] = -700, known[z * w + x] |= 4, snow[z * w + x] = 0.4f;
    for (round = 0; round < 700; round++)
        for (z = 1; z < d - 1; z++)
            for (x = 1; x < w - 1; x++) {
                i = z * w + x;
                if (!known[i])
                    h[i] += 1.85f * ((h[i - 1] + h[i + 1] + h[i - w] + h[i + w]) * 0.25f - h[i]);
                if (!(known[i] & 2) && round < 300)
                    snow[i] += 1.7f * ((snow[i - 1] + snow[i + 1] + snow[i - w] + snow[i + w]) * 0.25f - snow[i]);
            }
    g_dice = 9;
    for (i = 0; i < w * d; i++)                          /* not smooth as a cloth */
        if (!known[i])
            h[i] -= 22 * dice();
    if ((more = realloc(l->tex, sizeof *more * (size_t)(l->ntex + 3))) != NULL) {
        static const char *const add[3] = {RAIL, "LEINKRAM", "START"};
        l->tex = more;
        for (k = 0; k < 3; k++)
{
            for (i = 0; i < l->ntex && _stricmp(l->tex[i].name, add[k]); i++)
                ;
            if (i == l->ntex)
                strcpy(l->tex[l->ntex++].name, add[k]);
            extra[k] = i;
        }
    }
    if (more && l->nroad == ROAD)
        furniture(l, extra);
    v = realloc(l->vert, sizeof *v * (size_t)(l->nverts + w * d));
    if (v)
        l->vert = v;
    f = realloc(l->face, sizeof *f * (size_t)(l->nfaces + 2 * w * d));
    if (f)
        l->face = f;
    if (!v || !f)
        goto done;
    for (i = 0; i < w * d; i++) {
        float nx, nz, n;
        x = i % w, z = i / w;
        nx = h[x ? i - 1 : i] - h[x < w - 1 ? i + 1 : i], nz = h[z ? i - w : i] - h[z < d - 1 ? i + w : i], n = sqrtf(nx * nx + nz * nz + 4 * CELL * CELL);
        id[i] = l->nverts, l->vert[l->nverts].pos[0] = lo[0] + (float)(x * CELL), l->vert[l->nverts].pos[1] = h[i], l->vert[l->nverts].pos[2] = lo[1] + (float)(z * CELL);
        l->vert[l->nverts++].light = clamp((160 - 140 * nx / n + 110 * 2 * CELL / n - 70 * nz / n) / 256, 0.2f, 1.3f);      /* measured on the original's faces */
    }
    for (z = 0; z < d - 1; z++)
        for (x = 0; x < w - 1; x++) {
            static const int cx[2][3] = {{0, 0, 1}, {0, 1, 1}}, cz[2][3] = {{0, 1, 1}, {0, 1, 0}};
            int half;
            i = z * w + x;
            for (half = 0; half < 2; half++) {           /* two triangles: a quad over a steep corner faces two ways, and one picture on it got stretched */
                n2d_poly *p = &l->face[l->nfaces];
                const float *a, *b, *c;
                float e1[3], e2[3], nr[3], n, white = snow[i] + (h[i] > 250 ? 0.3f : 0);
                int side;
                memset(p, 0, sizeof *p);
                for (k = 0; k < 3; k++)
                    p->c[k].vert = id[(z + cz[half][k]) * w + x + cx[half][k]];
                a = l->vert[p->c[0].vert].pos, b = l->vert[p->c[1].vert].pos, c = l->vert[p->c[2].vert].pos;
                for (k = 0; k < 3; k++)
                    e1[k] = b[k] - a[k], e2[k] = c[k] - a[k];
                nr[0] = e1[1] * e2[2] - e1[2] * e2[1], nr[1] = e1[2] * e2[0] - e1[0] * e2[2], nr[2] = e1[0] * e2[1] - e1[1] * e2[0];
                n = sqrtf(nr[0] * nr[0] + nr[1] * nr[1] + nr[2] * nr[2]) * (nr[1] < 0 ? -1 : 1);
                for (k = 0; k < 3; k++)
                    p->normal[k] = nr[k] / n;
                p->flags = 0x120, p->color = 0xffff, p->a = 0.8f, p->n = 3;
                p->tex = p->normal[1] < 0.62f ? (white > 0.5f ? tex[2] : tex[3]) : white > 0.5f ? tex[0] : tex[1];
                side = p->normal[1] > 0.62f ? 0 : fabsf(p->normal[0]) > fabsf(p->normal[2]) ? 1 : 2;
                for (k = 0; k < 3; k++) {                /* the picture from above, on a slope from the side it faces */
                    const float *q = l->vert[p->c[k].vert].pos;
                    p->c[k].u = (side == 1 ? q[2] : q[0]) * 0.0068f, p->c[k].v = (side ? q[1] : q[2]) * 0.0068f;
                }
                l->nfaces++;
            }
        }
done:
    free(h), free(low), free(snow), free(known), free(id);
}
