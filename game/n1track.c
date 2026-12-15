/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * The twelve tracks of N.I.C.E. 1 as N.I.C.E. 2 tracks (n1track.h). Each scenario is a folder of its own (N1Egypt ...)
 * with two levels (N1Egypt1, N1Egypt2). Read from the player's N1 folder and turned into a LVL with its lists while it is
 * read; always the same, so that a race over the network agrees. Package 1: to be seen (road points as N1 has them, no
 * racing line, no surfaces, no sounds yet). Formats: docs/formats.md, "N.I.C.E. 1". */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "n1track.h"
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCALE (1.0f / 12)                                /* an N1 unit is about 8.3 mm, an N2 unit about 10 cm */
enum { CELL = 4096, PAGES = 7, GROUND_TEX = PAGES, MARGIN = 12, GROUND_Y = -16, TILES = 8, MAXV = 65535 };

typedef struct { const char *dir, *page[PAGES], *ground, *sky; } scenario;
static const scenario g_scen[6] = {                      /* the exe's lists of pages by day: entries 8 to 14, 2 and 1 */
    {"N1Egypt", {"streetn1", "werbung1", "signs", "Box", "tunegypt", "Egypten", "Wueste"}, "ground_egypt", "Egypten"},
    {"N1Maya", {"streetn2", "werbung2", "signs", "Box", "tunnel", "advpark", "dschu"}, "ground_maya", "advpark"},
    {"N1Arctic", {"street3", "werbung3", "signs", "Box", "tuarktic", "arktic", "arktic1"}, "ground_ice", "Eis"},
    {"N1Chicago", {"streetn3", "werbung4", "signs", "Box", "ami", "haus1c", "baum"}, "ground_chic", "Amerika"},
    {"N1Cactus", {"streetn4", "werbung5", "signs", "Box", "Kaktus2", "Kaktus", "Kaktus1"}, "ground_Kak", "Kaktus"},
    {"N1China", {"streetn", "werbung6", "signs", "Box", "China2", "China", "China1"}, "ground_China", "ChinaBack"}};

/* Brightness of N1's light steps 0..31 (face word +2 of textured faces), measured on the palette tables (row 4 x step of
 * 0_0.IPL against 0_0.ACT): a hypothesis, the 8 bit renderer that uses them is not traced. */
static const float g_bright[32] = {.48f, .48f, .49f, .51f, .52f, .54f, .55f, .57f, .60f, .63f, .67f, .71f, .73f, .75f, .77f, .78f,
                                   .80f, .86f, .89f, .91f, .94f, .96f, .97f, .99f, 1.02f, 1.04f, 1.05f, 1.06f, 1.09f, 1.11f, 1.14f, 1.16f};

static char g_dir[260];
static int g_looked;

void n1_set_dir(const char *dir) { snprintf(g_dir, sizeof g_dir, "%s", dir ? dir : ""), g_looked = 0; }

static int has_tracks(const char *dir)
{
    char p[300];
    snprintf(p, sizeof p, "%s\\LvlMaps\\test1.rda", dir);
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

const char *n1_dir(void)
{
    if (!g_dir[0] && !g_looked) {                        /* the game of GOG.com, "Have a N.I.C.E. day!" */
        char d[260];
        DWORD len = sizeof d;
        g_looked = 1;
        if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\GOG.com\\Games\\1575106987", "path", RRF_RT_REG_SZ, NULL, d, &len) == ERROR_SUCCESS && has_tracks(d))
            snprintf(g_dir, sizeof g_dir, "%s", d);
    }
    return g_dir;
}

static int scenario_of(const char *path, const char **rest)
{
    int s;
    for (s = 0; s < 6; s++) {
        size_t n = strlen(g_scen[s].dir);
        if (!_strnicmp(path, g_scen[s].dir, n) && path[n] == '\\') {
            *rest = path + n + 1;
            return s;
        }
    }
    return -1;
}

int n1_is_track(const char *path)
{
    const char *rest;
    return scenario_of(path, &rest) >= 0;
}

static uint8_t *n1_load(const char *sub, size_t *size)  /* a file of the N1 folder */
{
    char p[400];
    if (!n1_dir()[0])
        return NULL;
    snprintf(p, sizeof p, "%s\\%s", g_dir, sub);
    return n2d_load_file(p, size);
}

static uint8_t *text(const char *s, size_t *size)       /* with the zero byte behind, as n2d_load gives it */
{
    size_t n = strlen(s);
    uint8_t *b = calloc(n + 1, 1);
    if (b)
        memcpy(b, s, n), *size = n;
    return b;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int rd16s(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
static unsigned rd16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static float rdf(const uint8_t *p) { uint32_t u = rd32(p); float f; memcpy(&f, &u, 4); return f; }
static void w16(uint8_t **o, unsigned v) { (*o)[0] = (uint8_t)v, (*o)[1] = (uint8_t)(v >> 8), *o += 2; }
static void wf(uint8_t **o, float f) { memcpy(*o, &f, 4), *o += 4; }

typedef struct { int cx, cz, point; const uint8_t *mesh; } cell;
typedef struct { const uint8_t *b; size_t n; uint32_t nroad, pvs; } rda;

static int cmp_cell(const void *a, const void *b)
{
    const cell *x = a, *y = b;
    return x->point != y->point ? (x->point < y->point ? -1 : 1) : x->cx != y->cx ? (x->cx < y->cx ? -1 : 1) : (x->cz > y->cz) - (x->cz < y->cz);
}

static const uint8_t *skip_mesh(const uint8_t *m, const uint8_t *end, int head, int *nv, int *nf, int *pieces)
{
    int i, n;
    const uint8_t *e;
    if (m + head > end)
        return NULL;
    *nv = (int)rd16(m), *nf = (int)rd16(m + 2), *pieces = 0;
    e = m + head + 12 * (size_t)*nv;
    for (i = 0; i < *nf; i++) {
        if (e + 20 > end || (n = (int)rd16(e)) < 3 || e + 20 + 8 * (size_t)n > end)
            return NULL;
        *pieces += (n - 1) / 2;                          /* a face of n corners in fans of four */
        e += 20 + 8 * (size_t)n;
    }
    return e;
}

static void page_size(const char *name, int *w, int *h)
{
    char p[120];
    size_t n;
    uint8_t *b;
    snprintf(p, sizeof p, "TXPAGES\\%s.tga", name);
    *w = *h = 512;
    if ((b = n1_load(p, &n)) != NULL && n >= 18)
        *w = (int)rd16(b + 12), *h = (int)rd16(b + 14);
    free(b);
}

static int nearest(const rda *r, float x, float z)
{
    int i, best = 0;
    float d = 3e38f;
    for (i = 0; i < (int)r->nroad; i++) {
        const uint8_t *p = r->b + 8 + 16 * (size_t)i;
        float dx = (float)(int32_t)rd32(p) - x, dz = (float)(int32_t)rd32(p + 8) - z, e = dx * dx + dz * dz;
        if (e < d)
            d = e, best = i;
    }
    return best;
}

static uint8_t *level(int s, int second, size_t *size)
{
    char path[40];
    size_t n;
    uint8_t *raw, *out = NULL, *o;
    rda r;
    cell *c = NULL;
    int ncell = 0, i, k, j, nv = 0, nf = 0, gx0, gx1, gz0, gz1, gw, gh, ground_v, pw[PAGES], ph[PAGES];
    int *fv = NULL, *lv = NULL, *ff = NULL, *lf = NULL;
    uint32_t p, base, h;
    snprintf(path, sizeof path, "LvlMaps\\test%d.rda", s + 1 + (second ? 6 : 0));
    if ((raw = n1_load(path, &n)) == NULL || n < 8)
        goto done;
    r.b = raw, r.n = n, r.nroad = rd32(raw), r.pvs = rd32(raw + 4);
    p = 8 + 16 * r.nroad + r.pvs;
    if (r.nroad < 8 || r.nroad > 4000 || (size_t)p + 2048 + 8 > n || (c = calloc(4096, sizeof *c)) == NULL)
        goto done;
    base = p + 4 * rd32(raw + p);
    for (h = 0; h < 256; h++) {                          /* the hash table of the cells (0x40d18c) */
        size_t e = p + 8 * h;
        uint32_t cnt = rd32(raw + p + 8 * h + 4);
        for (; cnt--; ) {
            if (e + 12 > n)
                goto done;
            e += ((size_t)rd32(raw + e + 8) + 2) * 4;
            if (e + 12 > n || ncell == 4096 || (size_t)base + 2 * (size_t)rd32(raw + e + 4) + 24 > n)
                goto done;
            c[ncell].cx = rd16s(raw + e), c[ncell].cz = rd16s(raw + e + 2);
            c[ncell].mesh = raw + base + 2 * (size_t)rd32(raw + e + 4);
            c[ncell].point = nearest(&r, (float)c[ncell].cx * CELL, (float)c[ncell].cz * CELL);
            ncell++;
        }
    }
    qsort(c, (size_t)ncell, sizeof *c, cmp_cell);
    gx0 = gx1 = c[0].cx, gz0 = gz1 = c[0].cz;
    for (i = 0; i < ncell; i++) {
        int cv, cf, pieces;
        if (!skip_mesh(c[i].mesh, raw + n, 24, &cv, &cf, &pieces))
            goto done;
        nv += cv, nf += pieces;
        gx0 = min(gx0, c[i].cx), gx1 = max(gx1, c[i].cx), gz0 = min(gz0, c[i].cz), gz1 = max(gz1, c[i].cz);
    }
    gx0 -= MARGIN, gx1 += MARGIN, gz0 -= MARGIN, gz1 += MARGIN;
    gw = gx1 - gx0 + 1, gh = gz1 - gz0 + 1;
    ground_v = nv;
    nv += (gw + 1) * (gh + 1), nf += gw * gh;
    if (nv > MAXV || nf > MAXV)
        goto done;
    for (k = 0; k < PAGES; k++)
        page_size(g_scen[s].page[k], &pw[k], &ph[k]);
    fv = malloc(sizeof *fv * r.nroad), lv = malloc(sizeof *lv * r.nroad), ff = malloc(sizeof *ff * r.nroad), lf = malloc(sizeof *lf * r.nroad);
    if (!fv || !lv || !ff || !lf || (out = calloc(1, 12 + 16 * (size_t)nv + 48 * (size_t)nf + 76 * (size_t)r.nroad)) == NULL)
        goto done;
    for (i = 0; i < (int)r.nroad; i++)
        fv[i] = ff[i] = -1, lv[i] = lf[i] = -1;
    o = out;
    w16(&o, (unsigned)nv), w16(&o, (unsigned)nf), w16(&o, r.nroad), w16(&o, 0), w16(&o, 0), w16(&o, 0);
    {
        uint8_t *vo = o, *fo = o + 16 * (size_t)nv;
        int v0 = 0, f0 = 0;
        for (i = 0; i < ncell; i++) {                    /* the cells along the road, as the original's meshes are stored */
            const uint8_t *m = c[i].mesh, *e;
            int cv = (int)rd16(m), cf = (int)rd16(m + 2), pt = c[i].point;
            if (fv[pt] < 0)
                fv[pt] = v0, ff[pt] = f0;
            for (k = 0; k < cv; k++) {
                const uint8_t *q = m + 24 + 12 * (size_t)k;
                w16(&vo, 256), w16(&vo, 0);
                wf(&vo, (rdf(q) + (float)c[i].cx * CELL) * SCALE), wf(&vo, rdf(q + 4) * SCALE), wf(&vo, (rdf(q + 8) + (float)c[i].cz * CELL) * SCALE);
            }
            e = m + 24 + 12 * (size_t)cv;
            for (k = 0; k < cf; k++) {
                int corners = (int)rd16(e), word = (int)rd16(e + 2), page = (int)(rd32(e + 4) >> 16);
                uint32_t fl = rd32(e + 4);
                int tex = (fl & 0x20) && page < PAGES ? page : -1, from;
                for (from = 1; from + 1 < corners; from += 2) {      /* corner 0 with the next two or three */
                    int take = corners - from >= 3 ? 3 : 2, q;
                    uint8_t *f = fo;
                    w16(&f, (tex >= 0 ? 0x20u : 0) | (fl & 0x2000)), w16(&f, tex >= 0 ? (unsigned)tex : 0), w16(&f, tex >= 0 ? 0xffffu : (unsigned)word);
                    *f++ = (uint8_t)(tex >= 0 ? fminf(204 * g_bright[word & 31], 255) : 204), *f++ = 0;
                    wf(&f, rdf(e + 8)), wf(&f, rdf(e + 12)), wf(&f, rdf(e + 16));
                    w16(&f, (unsigned)take + 1), w16(&f, 0);
                    for (q = 0; q <= take; q++) {
                        const uint8_t *cc = e + 20 + 8 * (size_t)(q ? from + q - 1 : 0);
                        int u = tex >= 0 ? (int)(rd16(cc + 2) * 256u / (unsigned)pw[tex]) - 8 : 0;
                        int v = tex >= 0 ? (int)(rd16(cc + 4) * 256u / (unsigned)ph[tex]) - 8 : 0;
                        w16(&f, (unsigned)v0 + rd16(cc)), w16(&f, (unsigned)u & 0xffff), w16(&f, (unsigned)v & 0xffff);
                    }
                    fo += 48, f0++;
                }
                e += 20 + 8 * (size_t)corners;
            }
            v0 += cv;
            lv[pt] = v0 - 1, lf[pt] = f0 - 1;
        }
        for (j = 0; j <= gh; j++)                        /* the flat land around, as N1 draws it below everything */
            for (k = 0; k <= gw; k++)
                w16(&vo, 256), w16(&vo, 0), wf(&vo, (float)(gx0 + k) * CELL * SCALE - CELL / 2 * SCALE), wf(&vo, GROUND_Y * SCALE),
                    wf(&vo, (float)(gz0 + j) * CELL * SCALE - CELL / 2 * SCALE);
        for (j = 0; j < gh; j++)
            for (k = 0; k < gw; k++) {
                static const int at[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
                uint8_t *f = fo;
                int q;
                w16(&f, 0x20), w16(&f, GROUND_TEX), w16(&f, 0xffff), *f++ = 204, *f++ = 0;
                wf(&f, 0), wf(&f, 1), wf(&f, 0), w16(&f, 4), w16(&f, 0);
                for (q = 0; q < 4; q++)
                    w16(&f, (unsigned)(ground_v + (j + at[q][1]) * (gw + 1) + k + at[q][0])), w16(&f, (unsigned)(at[q][0] * TILES * 4096 - 8) & 0xffff),
                        w16(&f, (unsigned)(at[q][1] * TILES * 4096 - 8) & 0xffff);
                fo += 48;
            }
        o = fo;
    }
    {
        float dist = 0;
        for (i = 0; i < (int)r.nroad; i++) {
            const uint8_t *a = raw + 8 + 16 * (size_t)i, *pv = raw + 8 + 16 * (size_t)((i + r.nroad - 1) % r.nroad), *nx = raw + 8 + 16 * (size_t)((i + 1) % r.nroad);
            float pos[3], fwd[3], right[3], up[3], l;
            int lo = -1, hi = -1, d;
            for (k = 0; k < 3; k++)
                pos[k] = (float)(int32_t)rd32(a + 4 * k) * SCALE, fwd[k] = (float)((int32_t)rd32(nx + 4 * k) - (int32_t)rd32(pv + 4 * k));
            if (i) {
                float dx = pos[0] - (float)(int32_t)rd32(pv) * SCALE, dy = pos[1] - (float)(int32_t)rd32(pv + 4) * SCALE, dz = pos[2] - (float)(int32_t)rd32(pv + 8) * SCALE;
                dist += sqrtf(dx * dx + dy * dy + dz * dz);
            }
            l = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
            for (k = 0; k < 3; k++)
                fwd[k] /= l > 0 ? l : 1;
            right[0] = fwd[2], right[1] = 0, right[2] = -fwd[0];          /* (0,1,0) x forward */
            l = sqrtf(right[0] * right[0] + right[2] * right[2]);
            right[0] /= l > 0 ? l : 1, right[2] /= l > 0 ? l : 1;
            up[0] = fwd[1] * right[2] - fwd[2] * right[1], up[1] = fwd[2] * right[0] - fwd[0] * right[2], up[2] = fwd[0] * right[1] - fwd[1] * right[0];
            wf(&o, pos[0]), wf(&o, pos[1]), wf(&o, pos[2]), wf(&o, 0), wf(&o, dist);
            for (k = 0; k < 3; k++)
                wf(&o, right[k]), wf(&o, up[k]), wf(&o, fwd[k]);
            for (d = 1; lo < 0 && d < (int)r.nroad; d++)         /* draw ranges: the cells of this point and its neighbours */
                for (k = -d; k <= d; k++) {
                    int q = (i + k + (int)r.nroad) % (int)r.nroad;
                    if (fv[q] >= 0)
                        lo = lo < 0 || fv[q] < lo ? fv[q] : lo, hi = lv[q] > hi ? lv[q] : hi;
                }
            w16(&o, (unsigned)(lo < 0 ? 0 : lo)), w16(&o, (unsigned)(hi < 0 ? 0 : hi));
            lo = hi = -1;
            for (d = 1; lo < 0 && d < (int)r.nroad; d++)
                for (k = -d; k <= d; k++) {
                    int q = (i + k + (int)r.nroad) % (int)r.nroad;
                    if (ff[q] >= 0 && fv[q] >= 0)
                        lo = lo < 0 || ff[q] < lo ? ff[q] : lo, hi = lf[q] > hi ? lf[q] : hi;
                }
            w16(&o, (unsigned)(lo < 0 ? 0 : lo)), w16(&o, (unsigned)(hi < 0 ? 0 : hi)), w16(&o, 0);
            w16(&o, 0), w16(&o, 0), w16(&o, 0), wf(&o, 0);
        }
    }
    *size = (size_t)(o - out);
done:
    if (out && !*size)
        free(out), out = NULL;
    free(fv), free(lv), free(ff), free(lf), free(c), free(raw);
    return out;
}

static void b16(uint8_t **o, unsigned v) { (*o)[0] = (uint8_t)(v >> 8), (*o)[1] = (uint8_t)v, *o += 2; }
static void b32(uint8_t **o, uint32_t v) { b16(o, v >> 16), b16(o, v & 0xffff); }
static void bf(uint8_t **o, float f) { uint32_t u; memcpy(&u, &f, 4), b32(o, u); }

/* The sky: N1 draws a flat picture (480 x 180, the horizon at its lower edge) behind everything. Here it goes round a
 * ball of sixteen sides as N2's (radius 100, from 10 below to 48.5 above, a top at 62.5), four times round, lit by itself;
 * the faces above and below are filled with colours by the renderer as for N2's balls (main.c, add_sky). */
static uint8_t *sky_ball(size_t *size)
{
    enum { SIDES = 16, NV = 2 * SIDES + 2, NP = 3 * SIDES };
    size_t n = 12 + 16 + 8 + 16 * NV + 8 + 88 * NP + 8 + 32;
    uint8_t *b = calloc(n + 1, 1), *o = b;
    int k, q;
    if (!b)
        return NULL;
    memcpy(o, "FORM", 4), o += 4, w16(&o, (unsigned)(n - 8) & 0xffff), w16(&o, (unsigned)((n - 8) >> 16)), memcpy(o, "3DOB", 4), o += 4;
    memcpy(o, "HEAD", 4), o += 4, b32(&o, 8), b16(&o, 3), b16(&o, NV), b16(&o, NP), b16(&o, 1);
    memcpy(o, "VRTX", 4), o += 4, b32(&o, 16 * NV);
    for (q = 0; q < 2; q++)                              /* the upper ring, then the lower */
        for (k = 0; k < SIDES; k++) {
            double a = 3.14159265358979 * (1 - k / 8.0);
            b32(&o, 0), bf(&o, (float)(100 * cos(a))), bf(&o, q ? -10.0f : 48.5f), bf(&o, (float)(100 * sin(a)));
        }
    b32(&o, 0), bf(&o, 0), bf(&o, 62.5f), bf(&o, 0);     /* top */
    b32(&o, 0), bf(&o, 0), bf(&o, -10), bf(&o, 0);       /* the middle below */
    memcpy(o, "POLY", 4), o += 4, b32(&o, 96 * NP);
    for (k = 0; k < SIDES; k++) {
        int c[4] = {k, (k + 1) % SIDES, SIDES + (k + 1) % SIDES, SIDES + k}, u[4] = {k % 4, k % 4 + 1, k % 4 + 1, k % 4};
        uint8_t *p = o;
        b16(&p, 0x20), b16(&p, 4), b16(&p, 0xffff), b16(&p, 0), b16(&p, 255), b16(&p, 0), p += 4;
        for (q = 0; q < 4; q++)
            b16(&p, (unsigned)c[q]), b16(&p, (unsigned)(u[q] * 1024 - 8)), b16(&p, (unsigned)(q < 2 ? -8 : 4080) & 0xffff);
        o += 88;
    }
    for (q = 0; q < 2; q++)
        for (k = 0; k < SIDES; k++) {
            int c[3] = {2 * SIDES + q, q ? SIDES + k : (k + 1) % SIDES, q ? SIDES + (k + 1) % SIDES : k};
            uint8_t *p = o;
            int j;
            b16(&p, 0), b16(&p, 3), b16(&p, 0xffff), b16(&p, 0), b16(&p, 255), b16(&p, 0), p += 4;
            for (j = 0; j < 3; j++)
                b16(&p, (unsigned)c[j]), b16(&p, 0), b16(&p, 0);
            o += 88;
        }
    memcpy(o, "TXPG", 4), o += 4, b32(&o, 32), memcpy(o, "back", 4);
    *size = n;
    return b;
}

static uint8_t *names(int s, size_t *size)               /* TXI: the pages, the land */
{
    uint8_t *b = calloc(PAGES + 2, 32);
    int k;
    if (!b)
        return NULL;
    for (k = 0; k < PAGES; k++)
        snprintf((char *)b + 32 * k, 32, "%s", g_scen[s].page[k]);
    snprintf((char *)b + 32 * PAGES, 32, "%s", g_scen[s].ground);
    *size = 32 * (PAGES + 2);
    return b;
}

uint8_t *n1_file(const char *path, size_t *size)
{
    const char *rest, *dot;
    char sub[160];
    int s = scenario_of(path, &rest), second;
    size_t n = strlen(g_scen[s < 0 ? 0 : s].dir);
    *size = 0;
    if (s < 0 || !n1_dir()[0])
        return NULL;
    if (!_strnicmp(rest, "Textures\\256col\\", 16))
        return NULL;                                     /* the engine goes without them */
    if (!_strnicmp(rest, "Textures\\", 9)) {
        if (!_stricmp(rest + 9, "back.TGA")) {           /* the sky ball's picture */
            snprintf(sub, sizeof sub, "BackDrops\\%s.tga", g_scen[s].sky);
            return n1_load(sub, size);
        }
        snprintf(sub, sizeof sub, "TXPAGES\\%s", rest + 9);
        return n1_load(sub, size);
    }
    if (!_stricmp(rest, "Objects\\SkyBall.OIF"))
        return sky_ball(size);
    if (!_stricmp(rest, "TXExtra.txt") || !_stricmp(rest, "Sounds.txt"))
        return text("", size);
    if (_strnicmp(rest, g_scen[s].dir, n) || (rest[n] != '1' && rest[n] != '2') || (dot = strchr(rest, '.')) != rest + n + 1)
        return NULL;
    second = rest[n] == '2', dot++;
    if (!_stricmp(dot, "LVL"))
        return level(s, second, size);
    if (!_stricmp(dot, "TXI"))
        return names(s, size);
    if (!_stricmp(dot, "OBI")) {
        *size = 32;
        return calloc(33, 1);
    }
    if (!_stricmp(dot, "SND")) {
        *size = 8;
        return calloc(9, 1);
    }
    if (!_stricmp(dot, "TXT"))
        return text("", size);
    return NULL;
}
