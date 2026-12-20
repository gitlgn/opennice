/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Grass beside the road (docs/renderer.md "Nature"): tufts on the faces whose texture is grass, each in the colour the
 * ground has there. Where they stand is computed once per track, always the same. */
#define _CRT_SECURE_NO_WARNINGS
#include "nature.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CELL = 400, TUFTS = 500000 };
typedef struct { float mid[3]; int first, count; } patch;
static draw_field *g_field;
static patch *g_patch;
static int g_npatch, g_atlas = -1, g_grain = -1;

static int has(const char *name, const char *part)
{
    size_t n = strlen(part);
    for (; *name; name++)
        if (!_strnicmp(name, part, n))
            return 1;
    return 0;
}

int nature_rock(const char *t)
{
    static const char *const word[] = {"fels", "oben", "mauer", "berg", "tunnel", "beton", "stone", "hyro", "graben"};
    int i;
    for (i = 0; i < (int)(sizeof word / sizeof *word); i++)
        if (has(t, word[i]))
            return 1;
    return 0;
}

float nature_sways(const char *p) { return has(p, "kaktus") || has(p, "rind") || has(p, "latern") ? 0 : has(p, "palm") || has(p, "bush") ? 1.0f : has(p, "tanne") ? 0.45f : 0.7f; }

void nature_spice(n2d_level *l, const char *track)
{
    static const struct { const char *track, *from, *to; int every; } swap[] = {
        {"Hawaii", "zusch1", "zusch2", 4}, {"Hawaii", "zusch1", "zusch6", 3}, {"Hawaii", "zusch1", "zusch7", 2}, {"Hawaii", "zusch5", "zusch4", 3}, {"Hawaii", "zusch5", "zusch3", 2},
        {"Hawaii", "&bush1", "&bush2", 2}, {"Hawaii", "&bush3", "&bush2", 4}, {"Italien", "&ital_baum5", "&ital_baum6", 2}, {"Italien", "&ital_baum2", "&ital_baum6", 5}, {"Korsika", "tonne", "bake2", 2}};
    int i, k, j, n, at;
    for (k = 0; k < (int)(sizeof swap / sizeof *swap); k++) {
        if (_stricmp(track, swap[k].track) || l->nobi >= 255)
            continue;
        for (at = 0; at < l->nobi && _stricmp(l->obi[at].name, swap[k].from); at++)
            ;
        for (j = 0; j < l->nobi && _stricmp(l->obi[j].name, swap[k].to); j++)
            ;
        if (at == l->nobi)
            continue;
        if (j == l->nobi)                                /* the list has room for 256 */
            strcpy(l->obi[l->nobi++].name, swap[k].to);
        for (i = n = 0; i < l->nobjects; i++)
            if (l->object[i].obi == at && ++n % swap[k].every == 0)
                l->object[i].obi = j;
    }
}

static unsigned g_seed;
static float lot(void)                                   /* 0 .. 1, always the same row */
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return (g_seed >> 8) / 16777216.0f;
}

/* ---- pictures: four tufts beside each other; the grain of surfaces (slope in red and green, height in blue) ---- */
static void blade(float *a, float *c, int w, int h, int x0, float foot, float tip, float high, float wide, float bright)
{
    int i, x, y, steps = (int)(high * h * 2);
    for (i = 0; i <= steps; i++) {
        float t = (float)i / steps, px = foot + (tip - foot) * t * t, py = h - 1 - t * high * h, r = wide * (1 - 0.85f * t * t);
        for (y = (int)(py - 1); y <= (int)(py + 1); y++)
            for (x = (int)(px - r - 1); x <= (int)(px + r + 1); x++) {
                float in = r + 0.5f - fabsf(x - px);
                if (x < 1 || x >= h - 1 || y < 1 || y >= h || in <= 0)
                    continue;
                in = in > 1 ? 1 : in;
                if (in >= a[y * w + x0 + x])
                    c[y * w + x0 + x] = bright * (0.35f + 0.65f * t) * (x > px ? 0.88f : 1);
                a[y * w + x0 + x] = in > a[y * w + x0 + x] ? in : a[y * w + x0 + x];
            }
    }
}

static int atlas(void)
{
    enum { H = 128, W = 4 * H };
    float *a = calloc(W * H, sizeof *a), *c = calloc(W * H, sizeof *c);
    uint8_t *px = malloc(W * H * 4);
    int i, k, id = -1;
    g_seed = 4711;
    if (a && c && px) {
        for (k = 0; k < 4; k++) {
            int n = k == 3 ? 13 : k == 2 ? 20 : 44;      /* broad leaves, a few stalks, grass */
            for (i = 0; i < n; i++) {
                float foot = H * (0.5f + (lot() - 0.5f) * (k == 3 ? 0.2f : 0.62f)), lean = (foot - H * 0.5f) * 0.9f + H * (lot() - 0.5f) * (k == 3 ? 0.9f : 0.34f);
                blade(a, c, W, H, k * H, foot, foot + lean, (k == 2 ? 0.55f : 0.45f) + (k == 3 ? 0.25f : 0.45f) * lot(), k == 3 ? 6.0f : k == 2 ? 1.3f : 2.2f, 0.75f + 0.5f * lot());
            }
        }
        for (i = 0; i < W * H; i++) {
            float v = c[i] > 0 ? c[i] * 190 : 120;
            px[4 * i] = px[4 * i + 1] = px[4 * i + 2] = (uint8_t)(v > 255 ? 255 : v), px[4 * i + 3] = (uint8_t)(255 * a[i]);
        }
        id = draw_texture(px, W, H, 1);
    }
    free(a), free(c), free(px);
    return id;
}

static int grain(void)
{
    enum { N = 512 };
    float *h = calloc(N * N, sizeof *h), g[65][65], k = 0.5f, sum = 0, dev = 0;
    uint8_t *px = malloc(N * N * 4);
    int i, j, x, y, size, id = -1;
    g_seed = 1998;
    for (size = 8; h && px && size <= 64; size *= 2, k *= 0.72f) {       /* waves of chance that repeat at the edges */
        for (i = 0; i < size; i++)
            for (j = 0; j < size; j++)
                g[i][j] = lot() - 0.5f;
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++) {
                float u = (float)x * size / N, v = (float)y * size / N, a, b;
                int p = (int)u, q = (int)v;
                u -= p, v -= q, u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
                a = g[q][p] + (g[q][(p + 1) % size] - g[q][p]) * u, b = g[(q + 1) % size][p] + (g[(q + 1) % size][(p + 1) % size] - g[(q + 1) % size][p]) * u;
                h[y * N + x] += k * (a + (b - a) * v);
            }
    }
    for (i = 0; h && px && i < 9000; i++) {              /* grains: little round bumps and holes */
        float cx = lot() * N, cy = lot() * N, r = 2 + 5 * lot() * lot(), up = (lot() - 0.42f) * 0.5f;
        for (y = (int)-r - 1; y <= r + 1; y++)
            for (x = (int)-r - 1; x <= r + 1; x++) {
                float d = (x * x + y * y) / (r * r);
                if (d < 1)
                    h[(((int)cy + y) & (N - 1)) * N + (((int)cx + x) & (N - 1))] += up * (1 - d);
            }
    }
    if (h && px) {
        for (i = 0; i < N * N; i++)
            sum += h[i] / (N * N);
        for (i = 0; i < N * N; i++)
            h[i] -= sum, dev += h[i] * h[i] / (N * N);
        dev = sqrtf(dev) + 1e-6f;
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++) {
                float v[3] = {(h[y * N + ((x + 1) & (N - 1))] - h[y * N + ((x - 1) & (N - 1))]) / dev * 0.5f, (h[((y + 1) & (N - 1)) * N + x] - h[((y - 1) & (N - 1)) * N + x]) / dev * 0.5f, h[y * N + x] / dev / 3};
                for (i = 0; i < 3; i++)
                    px[4 * (y * N + x) + i] = (uint8_t)(127.5f + 127 * (v[i] < -1 ? -1 : v[i] > 1 ? 1 : v[i]));
                px[4 * (y * N + x) + 3] = 255;
            }
        id = draw_texture(px, N, N, 0);
    }
    free(h), free(px);
    return id;
}

/* ---- where it grows ---- */
static int grass(const char *t) { return (has(t, "gras") || has(t, "rand") || has(t, "laub")) && !has(t, "alt_") && !has(t, "graben"); }

typedef struct { draw_tuft t; int cell; } seedling;
static int by_cell(const void *a, const void *b)
{
    const seedling *x = a, *y = b;
    return x->cell != y->cell ? (x->cell > y->cell) - (x->cell < y->cell) : (x->t.turn > y->t.turn) - (x->t.turn < y->t.turn);    /* by lot: the first half is as even as all */
}

static float road_gap(const n2d_level *l, const float *p, int from, int to, int *at)      /* level distance to the road's middle */
{
    float best = 1e18f;
    int i;
    for (i = from; i < to; i++) {
        const float *r = l->road[(i % l->nroad + l->nroad) % l->nroad].pos;
        float x = p[0] - r[0], z = p[2] - r[2], y = p[1] - r[1], d = x * x + z * z + (fabsf(y) > 150 ? 1e6f : 0);
        if (d < best)
            best = d, *at = i;
    }
    return sqrtf(best);
}

void nature_free(void)
{
    draw_field_free(g_field), free(g_patch);
    g_field = NULL, g_patch = NULL, g_npatch = 0;
}

void nature_load(const n2d_level *l, const char *track)
{
    n2d_image *im = calloc((size_t)l->ntex + 1, sizeof *im);
    seedling *s = malloc(sizeof *s * TUFTS);
    draw_tuft *out = NULL;
    float density = 1 / 28.0f;
    int i, j, k, q, n = 0, pass;
    nature_free();
    if (g_atlas < 0)
        g_atlas = atlas(), g_grain = grain(), draw_grain(g_grain);
    for (i = 0; im && i < l->ntex; i++)
        if (grass(l->tex[i].name)) {
            char path[160];
            size_t size;
            uint8_t *b;
            snprintf(path, sizeof path, "%s\\Textures\\%s.TGA", track, l->tex[i].name);
            if ((b = n2d_load(path, &size)) != NULL && !n2d_tga(b, size, &im[i]))
                im[i].rgba = NULL;
            free(b);
        }
    for (pass = 0; im && s && pass < 2; pass++) {         /* should there be too much, all of it gets thinner */
        for (i = n = 0, g_seed = 2; i < l->nfaces; i++) {
            const n2d_poly *p = &l->face[i];
            const n2d_image *t = p->tex >= 0 && p->tex < l->ntex ? &im[p->tex] : NULL;
            if (!t || !t->rgba || p->normal[1] < 0.75f)
                continue;
            for (q = 2; q < p->n; q++) {
                const n2d_corner *c[3] = {&p->c[0], &p->c[q - 1], &p->c[q]};
                const n2d_vert *v[3] = {&l->vert[c[0]->vert], &l->vert[c[1]->vert], &l->vert[c[2]->vert]};
                float e[3], f[3], mid[3], area, reach = 0, gap;
                int near_road = 0, many;
                for (k = 0; k < 3; k++)
                    e[k] = v[1]->pos[k] - v[0]->pos[k], f[k] = v[2]->pos[k] - v[0]->pos[k], mid[k] = (v[0]->pos[k] + v[1]->pos[k] + v[2]->pos[k]) / 3;
                if (mid[0] != mid[0])
                    continue;
                area = 0.5f * sqrtf((e[1] * f[2] - e[2] * f[1]) * (e[1] * f[2] - e[2] * f[1]) + (e[2] * f[0] - e[0] * f[2]) * (e[2] * f[0] - e[0] * f[2]) + (e[0] * f[1] - e[1] * f[0]) * (e[0] * f[1] - e[1] * f[0]));
                for (j = 0; j < 3; j++) {
                    float x = v[j]->pos[0] - mid[0], z = v[j]->pos[2] - mid[2], d = sqrtf(x * x + z * z);
                    reach = d > reach ? d : reach;
                }
                gap = road_gap(l, mid, 0, l->nroad, &near_road);
                if (gap - reach > 300)
                    continue;
                many = (int)(area * density * (pass ? 1 : 0.1f) + lot());
                for (j = 0; j < many && n < TUFTS; j++) {
                    float a = lot(), b = lot(), w[3], u, r, col[3] = {0}, shade, chance = lot();
                    seedling *o = &s[n];
                    int x, y, at = near_road, xx, yy, kind;
                    memset(o, 0, sizeof *o);
                    if (a + b > 1)
                        a = 1 - a, b = 1 - b;
                    w[0] = 1 - a - b, w[1] = a, w[2] = b;
                    for (k = 0; k < 3; k++)
                        o->t.pos[k] = w[0] * v[0]->pos[k] + w[1] * v[1]->pos[k] + w[2] * v[2]->pos[k];
                    gap = road_gap(l, o->t.pos, near_road - 12, near_road + 13, &at);
                    if (gap < 44 || gap > 280 || chance > (gap < 120 ? 1 : 1 - 0.8f * (gap - 120) / 160))     /* thinner further away */
                        continue;
                    u = w[0] * c[0]->u + w[1] * c[1]->u + w[2] * c[2]->u, r = w[0] * c[0]->v + w[1] * c[1]->v + w[2] * c[2]->v;
                    x = (int)((u - floorf(u)) * t->w), y = (int)((r - floorf(r)) * t->h);
                    for (yy = -2; yy < 3; yy++)
                        for (xx = -2; xx < 3; xx++)
                            for (k = 0; k < 3; k++)
                                col[k] += t->rgba[4 * (((y + yy + t->h) % t->h) * t->w + (x + xx + t->w) % t->w) + k] / (25 * 255.0f);
                    /* only where the picture itself is green or yellow, not on its stones and edges of the road */
                    if (col[1] < 0.74f * col[0] || (col[0] + col[1]) < 2 * 1.45f * col[2] || col[0] > 0.72f)
                        continue;
                    kind = lot() < 0.06f ? 3 : lot() < 0.2f ? 2 : lot() < 0.5f;
                    shade = 1.15f + 0.35f * lot();
                    for (k = 0; k < 3; k++)
                        o->t.color[k] = col[k] * shade;
                    o->t.color[1] *= 1.04f, o->t.kind = (float)kind;
                    o->t.size = (3.2f + 3.4f * lot() * lot()) * (kind == 2 ? 1.35f : 1);
                    memcpy(o->t.normal, p->normal, 12);
                    o->t.turn = lot() * 6.2832f, o->t.light = w[0] * v[0]->light + w[1] * v[1]->light + w[2] * v[2]->light;
                    o->t.a = p->a, o->t.b = p->b, o->t.baked = p->flags & 0x100 ? 1.0f : 0.0f;
                    o->cell = ((int)floorf(o->t.pos[0] / CELL) + 2048) * 4096 + (int)floorf(o->t.pos[2] / CELL) + 2048;
                    n++;
                }
            }
        }
        if (!pass && n * 10.5f > TUFTS)
            density *= TUFTS / (n * 10.5f);
    }
    if (n) {
        qsort(s, (size_t)n, sizeof *s, by_cell);
        for (i = g_npatch = 0; i < n; i++)
            g_npatch += !i || s[i].cell != s[i - 1].cell;
        g_patch = calloc((size_t)g_npatch, sizeof *g_patch), out = malloc(sizeof *out * (size_t)n);
        for (i = 0, j = -1; g_patch && out && i < n; i++) {
            if (!i || s[i].cell != s[i - 1].cell)
                g_patch[++j].first = i;
            for (k = 0; k < 3; k++)
                g_patch[j].mid[k] += (s[i].t.pos[k] - g_patch[j].mid[k]) / (float)(g_patch[j].count + 1);
            g_patch[j].count++, out[i] = s[i].t;
        }
        g_field = g_patch && out ? draw_field_new(out, n) : NULL;
    }
    for (i = 0; im && i < l->ntex; i++)
        free(im[i].rgba);
    free(im), free(s), free(out);
    printf("%d tufts of grass in %d patches\n", n, g_npatch);
}

void nature_draw(const draw_view *v, int dense)
{
    const float far_off = dense ? 1500.0f : 800.0f;
    int i, k;
    for (i = 0; g_field && i < g_npatch; i++) {
        const patch *p = &g_patch[i];
        float d = 0, z = 0;
        for (k = 0; k < 3; k++)
            d += (p->mid[k] - v->eye[k]) * (p->mid[k] - v->eye[k]), z += (p->mid[k] - v->eye[k]) * v->fwd[k];
        if (z > -CELL && d < (far_off + CELL) * (far_off + CELL))
            draw_field_draw(g_field, p->first, dense ? p->count : (p->count + 1) / 2, g_atlas, far_off);
    }
}
