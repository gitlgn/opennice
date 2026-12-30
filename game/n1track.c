/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * The tracks of N.I.C.E. 1 as N.I.C.E. 2 tracks (n1track.h): the twelve of the game and, when the folder is the German
 * "ALL IN ONE", the thirteen of its TRACK PACK and BONUSTRACK (Lvlmaps2, IDLS2). Each scenario is a folder of its own
 * (N1Egypt ...) with two levels (N1Egypt1, N1Egypt2; the bonus track has one). Read from the player's N1 folder and turned into a LVL with its lists while it is
 * read; always the same, so that a race over the network agrees (no angle functions). R1Egypt1 is the reversed twin.
 * Road points, racing line (.idl), curve hints, tunnels, road surface; no objects, sounds, pit lane yet.
 * Formats: docs/formats.md, "N.I.C.E. 1". */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "n1track.h"
#include "steam.h"
#include "log.h"
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCALE (1.0f / 12)                                /* an N1 unit is about 8.3 mm, an N2 unit about 10 cm */
enum { CELL = 4096, PAGES = 7, GROUND_TEX = PAGES, ROAD_TEX = PAGES + 1, MARGIN = 12, GROUND_Y = -16, TILES = 8, MAXV = 65535,
       SUB = 5 /* N2 points per N1 point */, WIN = 3 /* N1 points to each side in a draw range */, REACH = 3500 /* N1 units */, MAXROAD = 4000 };

/* pack: 1 = TRACK PACK (Lvlmaps2, IDLS2, only in the German ALL IN ONE, niceaio.exe); rda: test<n>.rda of the first and
 * second track (0 = none); idl: the racing lines' files; snow: the land is snow */
typedef struct { const char *dir, *page[PAGES], *ground, *sky; int pack, rda[2]; const char *idl[2], *place; int snow; } scenario;
enum { SCENS = 13, N1_PACK = 6 /* first scenario of the TRACK PACK */ };
static const scenario g_scen[SCENS] = {                  /* the exe's lists of pages by day: entries 8 to 14, 2 and 1 */
    {"N1Egypt", {"streetn1", "werbung1", "signs", "Box", "tunegypt", "Egypten", "Wueste"}, "ground_egypt", "Egypten", 0, {1, 7}, {"Aegypten", "Aegypten2"}, "Egypt", 0},
    {"N1Maya", {"streetn2", "werbung2", "signs", "Box", "tunnel", "advpark", "dschu"}, "ground_maya", "advpark", 0, {2, 8}, {"Maya", "Maya2"}, "Maya", 0},
    {"N1Arctic", {"street3", "werbung3", "signs", "Box", "tuarktic", "arktic", "arktic1"}, "ground_ice", "Eis", 0, {3, 9}, {"Arktic", "Arktic2"}, "Arctic", 1},
    {"N1Chicago", {"streetn3", "werbung4", "signs", "Box", "ami", "haus1c", "baum"}, "ground_chic", "Amerika", 0, {4, 10}, {"Chicago", "Chicago2"}, "Chicago", 0},
    {"N1Cactus", {"streetn4", "werbung5", "signs", "Box", "Kaktus2", "Kaktus", "Kaktus1"}, "ground_Kak", "Kaktus", 0, {5, 11}, {"Kaktus", "Kaktus2"}, "Cactus", 0},
    {"N1China", {"streetn", "werbung6", "signs", "Box", "China2", "China", "China1"}, "ground_China", "ChinaBack", 0, {6, 12}, {"China", "China2"}, "China", 0},
    /* niceaio.exe: the lists after China's; page 4 (the tunnel's) is <place>2 */
    {"N1Greece", {"streetgrieche", "werbung1", "signs", "Box", "Griche2", "Griche", "Griche1"}, "ground_grieche", "Griche_", 1, {1, 7}, {"Grieche", "Grieche2"}, "Greece", 0},
    {"N1SciFi", {"streetsifi", "werbung2", "signs", "Box", "sifi2", "sifi", "sifi1"}, "ground_sifi", "sifi_", 1, {2, 8}, {"Sifi", "Sifi2"}, "Sci-Fi", 0},
    {"N1Scotland", {"streetschotte", "werbung4", "signs", "Box", "schotte2", "schotte", "schotte1"}, "ground_schotte", "Schotte_", 1, {3, 9}, {"Schotte", "Schotte2"}, "Scotland", 0},
    {"N1Swiss", {"streetschweiz", "werbung3", "signs", "Box", "schweiz2", "Schweiz", "Schweiz1"}, "ground_schweiz", "Schweiz_", 1, {4, 10}, {"Schweiz", "Schweiz2"}, "Switzerland", 1},
    {"N1Moscow", {"streetmoskau", "werbung5", "signs", "Box", "Moskau2", "Moskau", "Moskau1"}, "ground_Moskau", "Moskau_", 1, {5, 11}, {"Moskau", "Moskau2"}, "Moscow", 0},
    {"N1Malta", {"streetmalta", "werbung6", "signs", "Box", "Malta2", "Malta", "Malta1"}, "ground_Malta", "Malta_", 1, {6, 12}, {"Malta", "Malta2"}, "Malta", 0},
    {"N1Bonus", {"streetbns", "werbung6", "signs", "Box", "Bonus2", "Bonus", "Bonus1"}, "ground_Bonus", "Bonus_", 1, {13, 0}, {"Bonus", NULL}, "Bonus track", 0}};

/* Brightness of N1's light steps 0..31 (face word +2 of textured faces), measured on the palette tables (row 4 x step of
 * 0_0.IPL against 0_0.ACT): a hypothesis, the 8 bit renderer that uses them is not traced. */
static const float g_bright[32] = {.48f, .48f, .49f, .51f, .52f, .54f, .55f, .57f, .60f, .63f, .67f, .71f, .73f, .75f, .77f, .78f,
                                   .80f, .86f, .89f, .91f, .94f, .96f, .97f, .99f, 1.02f, 1.04f, 1.05f, 1.06f, 1.09f, 1.11f, 1.14f, 1.16f};

static char g_dir[260];
static int g_looked, g_chosen, g_plateau;

void n1_set_plateau(int on) { g_plateau = on; }
void n1_set_dir(const char *dir) { snprintf(g_dir, sizeof g_dir, "%s", dir ? dir : ""), g_looked = 0, g_chosen = g_dir[0] != 0; }
int n1_chosen(void) { return g_chosen; }

static int has_tracks(const char *dir)
{
    char p[300];
    snprintf(p, sizeof p, "%s\\LvlMaps\\test1.rda", dir);
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

int n1_is_folder(const char *dir) { return dir && dir[0] && has_tracks(dir); }

const char *n1_dir(void)
{
    if (!g_dir[0] && !g_looked) {                        /* "Have a N.I.C.E. day!" of GOG.com, else of Steam */
        char d[260];
        DWORD len = sizeof d;
        int i;
        g_looked = 1;
        if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\GOG.com\\Games\\1575106987", "path", RRF_RT_REG_SZ, NULL, d, &len) == ERROR_SUCCESS && has_tracks(d))
            snprintf(g_dir, sizeof g_dir, "%s", d);
        for (i = 0; !g_dir[0] && steam_folder(STEAM_NICE1, "common", i, d, sizeof d); i++)
            if (has_tracks(d))
                snprintf(g_dir, sizeof g_dir, "%s", d);
        log_line("N.I.C.E. 1: %s", g_dir[0] ? g_dir : "not found");
    }
    return g_dir;
}

static int scenario_of(const char *path, const char **rest)
{
    int s;
    for (s = 0; s < SCENS; s++) {
        size_t n = strlen(g_scen[s].dir);
        if (!_strnicmp(path, g_scen[s].dir, n) && path[n] == '\\') {
            *rest = path + n + 1;
            return s;
        }
    }
    return -1;
}

static int plain_file(const char *path)                  /* N1\<folder>\<file>: sounds for its weapons, clips, title pictures */
{
    static const char *const dir[] = {"sounds\\", "VIDEOS\\", "A\\", "P\\", "Div\\"};
    int i;
    if (_strnicmp(path, "N1\\", 3) || strstr(path, ".."))
        return 0;
    for (i = 0; i < 5; i++)
        if (!_strnicmp(path + 3, dir[i], strlen(dir[i])))
            return 1;
    return 0;
}

int n1_is_track(const char *path)
{
    const char *rest;
    return plain_file(path) || scenario_of(path, &rest) >= 0;
}

static uint8_t *n1_load(const char *sub, size_t *size)  /* a file of the N1 folder */
{
    char p[400];
    if (!n1_dir()[0])
        return NULL;
    snprintf(p, sizeof p, "%s\\%s", g_dir, sub);
    return n2d_load_file(p, size);
}

int n1_object(const char *name, float *out, int max_tris)
{
    char sub[80];
    size_t n, np;
    uint8_t *b, *pg;
    int nv, nf, f, k, count = 0;
    unsigned w, h;
    snprintf(sub, sizeof sub, "Objects\\%s.TBO", name);
    if ((b = n1_load(sub, &n)) == NULL)
        return 0;
    if ((pg = n1_load("TXPAGES\\sprites.tga", &np)) == NULL || np < 18) {
        free(b);
        return 0;
    }
    w = pg[12] | pg[13] << 8, h = pg[14] | pg[15] << 8;
    free(pg);
    nv = n >= 8 ? b[0] | b[1] << 8 : 0, nf = n >= 8 ? b[2] | b[3] << 8 : 0;
    {
        size_t o = 8 + 12 * (size_t)nv;
        for (f = 0; f < nf && w && h && o + 20 <= n; f++) {
            int nc = b[o] | b[o + 1] << 8;
            size_t c0 = o + 20;
            o = c0 + 8 * (size_t)nc;
            if (o > n)
                break;
            for (k = 2; k < nc && count < max_tris; k++, count++) {
                const int pick[3] = {0, k - 1, k};
                int j;
                for (j = 0; j < 3; j++) {
                    const uint8_t *c = b + c0 + 8 * (size_t)pick[j];
                    int vi = c[0] | c[1] << 8, a;
                    float *d = out + 15 * count + 5 * j;
                    if (vi >= nv)
                        vi = 0;
                    for (a = 0; a < 3; a++) {
                        float x;
                        memcpy(&x, b + 8 + 12 * (size_t)vi + 4 * (size_t)a, 4);
                        d[a] = x * SCALE;
                    }
                    d[3] = (float)(c[2] | c[3] << 8) / 16 / (float)w, d[4] = (float)(c[4] | c[5] << 8) / 16 / (float)h;
                }
            }
        }
    }
    free(b);
    return count;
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
typedef struct { float p[4][3], n[3]; } quad;

typedef struct {                                         /* an N1 track as read */
    uint8_t *raw;
    size_t n;
    int nroad, ncell, nv, nf, gx0, gz0, gw, gh, *tile, *order;   /* tile: nearest N1 point of each piece of land; order: tiles by it */
    int nup;                                             /* the land up on the plateaus (highland) */
    quad *up;
    cell *c;
    char *tunnel;                                        /* per N1 point: its road has the tunnel's page */
    char *banked;                                        /* per N1 point: its road leans to the side */
    char *paved;                                         /* per N1 point: road faces nearest to it (none over a TRACK PACK gap) */
    float *idl;
} source;
typedef struct { float pos[3], line, dist, mat[9]; unsigned vis[5]; int curve, land; char tunnel, zone; } point;

static float n1c(const source *t, int i, int k) { return (float)(int32_t)rd32(t->raw + 8 + 16 * (size_t)(((i % t->nroad) + t->nroad) % t->nroad) + 4 * k); }

static int cmp_cell(const void *a, const void *b)
{
    const cell *x = a, *y = b;
    return x->point != y->point ? (x->point < y->point ? -1 : 1) : x->cx != y->cx ? (x->cx < y->cx ? -1 : 1) : (x->cz > y->cz) - (x->cz < y->cz);
}

static const source *g_sort;
static int cmp_tile(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b, p = g_sort->tile[x], q = g_sort->tile[y];
    return p != q ? (p < q ? -1 : 1) : (x > y) - (x < y);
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

/* N1 points from..to, also round the loop; in space, so that a loop's points stay apart from the road below it */
static int nearest(const source *t, int from, int to, float x, float y, float z, float *d2)
{
    int i, best = from;
    float d = 3e38f;
    for (i = from; i <= to; i++) {
        float dx = n1c(t, i, 0) - x, dy = n1c(t, i, 1) - y, dz = n1c(t, i, 2) - z, e = dx * dx + dy * dy + dz * dz;
        if (e < d)
            d = e, best = i;
    }
    if (d2)
        *d2 = d;
    return ((best % t->nroad) + t->nroad) % t->nroad;
}

static int leans(const source *t, int a, const uint8_t *f)  /* a road face near N1 point a: more than some 17 degrees to the side, no wall */
{
    float n[3] = {rdf(f + 8), rdf(f + 12), rdf(f + 16)}, dx = n1c(t, a + 1, 0) - n1c(t, a - 1, 0), dz = n1c(t, a + 1, 2) - n1c(t, a - 1, 2);
    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) * sqrtf(dx * dx + dz * dz), side = fabsf(n[0] * dz - n[2] * dx);
    return l > 0 && side > 0.3f * l && fabsf(n[1]) * sqrtf(dx * dx + dz * dz) > 0.4f * l;
}

static void middle(const source *t, const cell *c, const uint8_t *f, float *x, float *y, float *z)  /* of a face, in N1 units */
{
    int k, n = (int)rd16(f);
    const uint8_t *v = c->mesh + 24;
    *x = *y = *z = 0;
    for (k = 0; k < n; k++) {
        const uint8_t *q = v + 12 * (size_t)rd16(f + 20 + 8 * (size_t)k);
        *x += rdf(q) / (float)n, *y += rdf(q + 4) / (float)n, *z += rdf(q + 8) / (float)n;
    }
    *x += (float)c->cx * CELL, *z += (float)c->cz * CELL;
    (void)t;
}

static int steep(const source *t, int a);

/* N1 has land only at height 0. The villages of the TRACK PACK that stand on a plateau hang in the air above it (N1's flat
 * white hides it). highland() makes the land up there:
 *   seeds   cells whose lowest point is above the land and with something standing on that floor that is not road;
 *   village seeds of the same floor side by side, at least six, one of them without road: no ramp, no bridge, no loop;
 *   flat    the village, the roads through it and the empty cells that its floor reaches into;
 *   trees   at the height of a road close by get a flat cell, and so do the cells between them (gorges: rock down to 0);
 *   slope   empty cells around it fall to the land below, or a wall where something else stands there. */
enum { VILLAGE = 6, SAME = 96 };

static int seed(const cell *c, float *low, int *paved)
{
    int nv = (int)rd16(c->mesh), nfc = (int)rd16(c->mesh + 2), k, j, stands = 0;
    const uint8_t *v = c->mesh + 24, *e = v + 12 * (size_t)nv;
    *low = 1e9f, *paved = 0;
    for (k = 0; k < nv; k++)
        *low = fminf(*low, rdf(v + 12 * (size_t)k + 4));
    for (k = 0; k < nfc; k++, e += 20 + 8 * (size_t)rd16(e)) {
        float a = 1e9f, b = -1e9f;
        if (rd32(e + 4) & 0x8000) {
            *paved = 1;
            continue;
        }
        for (j = 0; j < (int)rd16(e); j++) {
            float y = rdf(v + 12 * (size_t)rd16(e + 20 + 8 * (size_t)j) + 4);
            a = fminf(a, y), b = fmaxf(b, y);
        }
        stands |= a < *low + 16 && b - a >= 300;
    }
    return nv && *low >= 200 && stands;
}

/* Trees: upright leaves that meet in the trunk's edge, at least two directions, each leaf drawn from both sides (walls of
 * houses are not). leaves() lists every leaf once from each of its edges. */
typedef struct { int x, y, z, side; float dx, dz; } leaf;
static int by_trunk(const void *a, const void *b)
{
    const leaf *l = a, *m = b;
    return l->x != m->x ? (l->x < m->x ? -1 : 1) : l->y != m->y ? (l->y < m->y ? -1 : 1) : (l->z > m->z) - (l->z < m->z);
}
static int leaves(const source *t, leaf **out)
{
    int i, j, k, e, n = 0, all = 0;
    for (i = 0; i < t->ncell; i++)
        all += 2 * (int)rd16(t->c[i].mesh + 2);
    if ((*out = malloc(sizeof **out * (size_t)(all + 1))) == NULL)
        return -1;
    for (i = 0; i < t->ncell; i++) {
        const cell *c = &t->c[i];
        const uint8_t *v = c->mesh + 24, *f = v + 12 * (size_t)rd16(c->mesh);
        for (k = 0; k < (int)rd16(c->mesh + 2); k++, f += 20 + 8 * (size_t)rd16(f)) {
            float p[4][3], lo = 1e9f, hi = -1e9f, w;
            int b[2] = {0, 0}, nb = 0, nt = 0;
            if (rd16(f) != 4 || rd32(f + 4) & 0x8000 || fabsf(rdf(f + 12)) > 0.05f)
                continue;
            for (j = 0; j < 4; j++) {
                const uint8_t *q = v + 12 * (size_t)rd16(f + 20 + 8 * (size_t)j);
                p[j][0] = rdf(q) + (float)c->cx * CELL, p[j][1] = rdf(q + 4), p[j][2] = rdf(q + 8) + (float)c->cz * CELL;
                lo = fminf(lo, p[j][1]), hi = fmaxf(hi, p[j][1]);
            }
            for (j = 0; j < 4; j++)
                if (p[j][1] < lo + 4) {
                    if (nb < 2)
                        b[nb] = j;
                    nb++;
                } else
                    nt += p[j][1] > hi - 4;
            if (hi - lo < 300 || nb != 2 || nt != 2)
                continue;
            w = hypotf(p[b[0]][0] - p[b[1]][0], p[b[0]][2] - p[b[1]][2]);
            if (w < 60 || w > 1500)
                continue;
            for (e = 0; e < 2; e++) {
                const float *a = p[b[e]], *o = p[b[!e]];
                leaf *l = *out + n++;
                l->x = (int)lrintf(a[0] / 16), l->y = (int)lrintf(lo / 16), l->z = (int)lrintf(a[2] / 16);
                l->dx = (o[0] - a[0]) / w, l->dz = (o[2] - a[2]) / w;
                l->side = rdf(f + 8) * l->dz - rdf(f + 16) * l->dx > 0 ? 1 : -1;
            }
        }
    }
    qsort(*out, (size_t)n, sizeof **out, by_trunk);
    return n;
}
static int is_tree(const leaf *l, int n)
{
    float dx[16], dz[16];
    int i, j, k = 0;
    for (i = 0; i < n && k < 16; i++)
        for (j = 0; j < n; j++)
            if (l[i].side > 0 && l[j].side < 0 && l[i].dx * l[j].dx + l[i].dz * l[j].dz > 0.98f) {
                dx[k] = l[i].dx, dz[k++] = l[i].dz;
                break;
            }
    for (i = 1; i < k; i++)
        for (j = 0; j < i; j++)
            if (fabsf(dx[i] * dz[j] - dz[i] * dx[j]) > 0.5f)
                return 1;
    return 0;
}

static void road_heights(const cell *c, float *lo, float *hi)        /* of a cell's road faces; lo > hi: none */
{
    int k, j;
    const uint8_t *v = c->mesh + 24, *f = v + 12 * (size_t)rd16(c->mesh);
    for (k = 0; k < (int)rd16(c->mesh + 2); k++, f += 20 + 8 * (size_t)rd16(f))
        for (j = 0; rd32(f + 4) & 0x8000 && j < (int)rd16(f); j++) {
            float y = rdf(v + 12 * (size_t)rd16(f + 20 + 8 * (size_t)j) + 4);
            *lo = fminf(*lo, y), *hi = fmaxf(*hi, y);
        }
}

static void put_quad(source *t, const float p[4][3])     /* its normal from its corners; nothing when it has no area */
{
    float a[3], b[3], n[3], l;
    quad *q;
    int k;
    for (k = 0; k < 3; k++)
        a[k] = p[2][k] - p[0][k], b[k] = p[3][k] - p[1][k];
    n[0] = a[1] * b[2] - a[2] * b[1], n[1] = a[2] * b[0] - a[0] * b[2], n[2] = a[0] * b[1] - a[1] * b[0];
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < CELL)
        return;
    q = t->up + t->nup++;
    memcpy(q->p, p, sizeof q->p);
    for (k = 0; k < 3; k++)
        q->n[k] = n[k] / l;
}

static int highland(source *t)                           /* 0 = no memory */
{
    enum { EMPTY = 1, SEED = 2, PAVED = 4, FLAT = 8, TREE = 16, MORE = 32 };
    static const int side4[4][2] = {{-1, 0}, {0, 1}, {1, 0}, {0, -1}}, at[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
    int w = t->gw, h = t->gh, n = w * h, i, j, k, x, z, ok = 0, nleaf;
    leaf *l = NULL;
    char *is = malloc((size_t)n);
    int *group = calloc((size_t)n, sizeof *group), *todo = malloc((size_t)n * sizeof *todo);
    float *low = malloc((size_t)n * sizeof *low), *top = malloc((size_t)(w + 1) * (size_t)(h + 1) * sizeof *top), p[4][3];
    float *rlo = malloc((size_t)n * sizeof *rlo), *rhi = malloc((size_t)n * sizeof *rhi);
    if (!rlo || !rhi || !is || !group || !todo || !low || !top)
        goto done;
    for (i = 0; i < n; i++)
        is[i] = EMPTY, low[i] = GROUND_Y, rlo[i] = 1e9f, rhi[i] = -1e9f;
    for (i = 0; i < t->ncell; i++) {
        const cell *c = &t->c[i];
        int road, g = (c->cz - t->gz0) * w + c->cx - t->gx0;
        if (!rd16(c->mesh))
            continue;
        is[g] = (char)(seed(c, &low[g], &road) ? SEED : 0);
        is[g] |= road ? PAVED : 0;
        road_heights(c, &rlo[g], &rhi[g]);
    }
    for (i = 0; i < n; i++) {                            /* the villages */
        int head = 0, tail = 0, beside = 0;
        if (!(is[i] & SEED) || group[i])
            continue;
        todo[tail++] = i, group[i] = i + 1;
        while (head < tail) {
            int g = todo[head++];
            beside |= !(is[g] & PAVED);
            for (z = -1; z <= 1; z++)                    /* MARGIN: there is always a neighbour */
                for (x = -1; x <= 1; x++) {
                    int o = g + z * w + x;
                    if (is[o] & SEED && !group[o] && fabsf(low[o] - low[i]) <= SAME)
                        group[o] = i + 1, todo[tail++] = o;
                    if (group[o] == i + 1 && fabsf(low[o] - low[i]) <= 16)
                        low[o] = low[i];                 /* one floor: no hairline between cells that differ by half a unit */
                }
        }
        if (tail >= VILLAGE && beside)
            while (tail > 0)
                is[todo[--tail]] |= FLAT;
    }
    for (i = 0, k = 0; i < n; i++)
        if (is[i] & FLAT)
            todo[k++] = i;
    for (i = 0; i < k; i++)                              /* roads between and beside its houses */
        for (z = -1; z <= 1; z++)
            for (x = -1; x <= 1; x++) {
                int o = todo[i] + z * w + x;
                if (!(is[o] & (EMPTY | FLAT)) && fabsf(low[o] - low[todo[i]]) <= SAME) {
                    is[o] |= FLAT;
                    if (fabsf(low[o] - low[todo[i]]) <= 16)
                        low[o] = low[todo[i]];
                }
            }
    for (i = 0; i < t->ncell; i++) {                     /* what stands in one cell and reaches into an empty one */
        const cell *c = &t->c[i];
        int g = (c->cz - t->gz0) * w + c->cx - t->gx0;
        if (!(is[g] & FLAT))
            continue;
        for (j = 0; j < (int)rd16(c->mesh); j++) {
            const uint8_t *v = c->mesh + 24 + 12 * (size_t)j;
            int cx = (int)floorf((rdf(v) + CELL / 2) / CELL), cz = (int)floorf((rdf(v + 8) + CELL / 2) / CELL), o;
            if (rdf(v + 4) > low[g] + 64 || abs(cx) > 2 || abs(cz) > 2)
                continue;
            o = g + cz * w + cx;
            if (is[o] == EMPTY)
                is[o] = EMPTY | FLAT, low[o] = low[g];
        }
    }
    if ((nleaf = leaves(t, &l)) < 0)
        goto done;
    for (i = 0; i < nleaf; i = j) {                      /* trees */
        float y = (float)l[i].y * 16;
        int g, near_road = 0;
        for (j = i + 1; j < nleaf && !by_trunk(&l[i], &l[j]); j++)
            ;
        if (y < 200 || !is_tree(l + i, j - i))
            continue;
        g = ((int)floorf(((float)l[i].z * 16 + CELL / 2) / CELL) - t->gz0) * w + (int)floorf(((float)l[i].x * 16 + CELL / 2) / CELL) - t->gx0;
        for (z = -1; z <= 1; z++)
            for (x = -1; x <= 1; x++)
                near_road |= y > rlo[g + z * w + x] - SAME && y < rhi[g + z * w + x] + SAME;
        if (!near_road || (is[g] & FLAT && !(is[g] & TREE)))
            continue;
        y = is[g] & PAVED ? fminf(y, rlo[g]) : y;        /* never over the road */
        low[g] = is[g] & TREE ? fminf(low[g], y) : y, is[g] |= FLAT | TREE;
    }
    for (i = 0; i < n; i++)                              /* between them, and between them and the road */
        for (k = 0; k < 4 && is[i] & TREE; k++) {
            int o = i + side4[k][1] * w + side4[k][0], m, with = 0;
            if (is[o] & (FLAT | PAVED) || (!(is[o] & EMPTY) && low[o] >= 200))
                continue;
            for (m = 0; m < 4; m++) {
                int q = o + side4[m][1] * w + side4[m][0];
                with += is[q] & FLAT && !(is[q] & MORE) ? fabsf(low[q] - low[i]) <= SAME : low[i] > rlo[q] - SAME && low[i] < rhi[q] + SAME;
            }
            if (with >= 2)
                low[o] = low[i], is[o] |= FLAT | MORE;
        }
    for (i = 0; i < n; i++)                              /* and below the road beside them, or a gap stays along its wall */
        for (k = 0; k < 4 && is[i] & (TREE | MORE); k++) {
            int o = i + side4[k][1] * w + side4[k][0];
            if (is[o] & PAVED && !(is[o] & FLAT) && rlo[o] >= 200 && rhi[o] - rlo[o] < 700 && low[i] > rlo[o] - SAME && low[i] < rhi[o] + SAME)
                low[o] = rlo[o], is[o] |= FLAT;
        }
    for (z = 0; z <= h; z++)                             /* corners of the slopes: up where they touch the flat only */
        for (x = 0; x <= w; x++) {
            float y = 1e9f;
            for (k = 0; k < 4; k++) {
                int a = x - at[k][0], b = z - at[k][1], g = b * w + a;
                if (a < 0 || b < 0 || a >= w || b >= h)
                    continue;
                if (is[g] & FLAT)
                    y = fminf(y, low[g] - 12);
                else if (!(is[g] & EMPTY) && low[g] < 200)
                    y = GROUND_Y;
            }
            top[z * (w + 1) + x] = y > 1e8f ? GROUND_Y : y;
        }
    if ((t->up = malloc(sizeof *t->up * 5 * (size_t)n)) == NULL)
        goto done;
    for (z = 0; z < h; z++)
        for (x = 0; x < w; x++) {
            int g = z * w + x, flat = is[g] & FLAT, raised = 0;
            if (!flat && !(is[g] & EMPTY))
                continue;
            for (k = 0; k < 4; k++) {
                int a = x + at[k][0], b = z + at[k][1];
                p[k][0] = ((float)(t->gx0 + a) - 0.5f) * CELL, p[k][2] = ((float)(t->gz0 + b) - 0.5f) * CELL;
                p[k][1] = flat ? low[g] - 12 : top[b * (w + 1) + a], raised |= p[k][1] > GROUND_Y + 1;
            }
            if (!raised)
                continue;
            put_quad(t, p);
            if (!flat)
                continue;
            for (k = 0; k < 4; k++) {                    /* walls down to what is beside it */
                int o = g + side4[k][1] * w + side4[k][0], m = (k + 1) & 3, c0 = (z + at[k][1]) * (w + 1) + x + at[k][0], c1 = (z + at[m][1]) * (w + 1) + x + at[m][0];
                float q[4][3], y0 = is[o] & FLAT ? low[o] - 12 : is[o] & EMPTY ? top[c0] : GROUND_Y, y1 = is[o] & FLAT ? low[o] - 12 : is[o] & EMPTY ? top[c1] : GROUND_Y;
                if (y0 >= p[k][1] - 1 && y1 >= p[k][1] - 1)
                    continue;
                memcpy(q[0], p[k], 12), memcpy(q[1], p[k], 12), memcpy(q[2], p[m], 12), memcpy(q[3], p[m], 12);
                q[1][1] = fminf(y0, p[k][1]), q[2][1] = fminf(y1, p[k][1]);
                put_quad(t, (const float (*)[3])q);
            }
        }
    ok = 1;
done:
    free(is), free(group), free(todo), free(low), free(top), free(rlo), free(rhi), free(l);
    return ok;
}

static float side(float px, float pz, float qx, float qz, float x, float z) { return (qx - px) * (z - pz) - (qz - pz) * (x - px); }

/* A see-through face (colour-keyed, not road) that hangs across the road at the height of the cars: the lower part of an
 * arch's banner on test10 of the TRACK PACK. Seen from one side the engine stops the cars there (they stood still before
 * it on the reversed twin); in N.I.C.E. 1 they drive through. Not in a loop (a steep segment near), where the road's
 * line seen from above says nothing. */
static int curtain(const source *t, const cell *c, const uint8_t *f, int a)
{
    int n = (int)rd16(f), i, j, k, bi = 0, bj = 0;
    float best = -1, lo = 1e9f, hi = -1e9f, p[12][3];
    if ((rd32(f + 4) & 0xa000) != 0x2000 || n > 12)
        return 0;
    for (k = -10; k <= 10; k++)
        if (steep(t, a + k))
            return 0;
    for (i = 0; i < n; i++) {
        const uint8_t *q = c->mesh + 24 + 12 * (size_t)rd16(f + 20 + 8 * (size_t)i);
        p[i][0] = rdf(q) + (float)c->cx * CELL, p[i][1] = rdf(q + 4), p[i][2] = rdf(q + 8) + (float)c->cz * CELL;
        lo = fminf(lo, p[i][1]), hi = fmaxf(hi, p[i][1]);
    }
    for (i = 0; i < n; i++)                              /* its line seen from above: the two corners farthest apart */
        for (j = i + 1; j < n; j++) {
            float dx = p[j][0] - p[i][0], dz = p[j][2] - p[i][2];
            if (dx * dx + dz * dz > best)
                best = dx * dx + dz * dz, bi = i, bj = j;
        }
    for (k = -2; k < 2; k++) {                           /* across the road's centre line near its point (or up to it) */
        float ax = n1c(t, a + k, 0), az = n1c(t, a + k, 2), bx = n1c(t, a + k + 1, 0), bz = n1c(t, a + k + 1, 2), y = n1c(t, a + k, 1);
        if (side(p[bi][0], p[bi][2], p[bj][0], p[bj][2], ax, az) * side(p[bi][0], p[bi][2], p[bj][0], p[bj][2], bx, bz) < 0 &&
            side(ax, az, bx, bz, p[bi][0], p[bi][2]) * side(ax, az, bx, bz, p[bj][0], p[bj][2]) <= 0 && lo < y + 400 && hi > y)
            return 1;
    }
    return 0;
}

static int face_point(const source *t, const cell *c, const uint8_t *f)  /* its N1 point; -1: no car can reach it (REACH) */
{
    float x, y, z, d2;
    int a;
    middle(t, c, f, &x, &y, &z);
    a = nearest(t, 0, t->nroad - 1, x, y, z, &d2);
    return d2 < (float)REACH * REACH && !curtain(t, c, f, a) ? a : -1;
}

static void forget(source *t) { free(t->raw), free(t->c), free(t->tile), free(t->order), free(t->up), free(t->tunnel), free(t->paved), free(t->banked), free(t->idl), memset(t, 0, sizeof *t); }

static int read_track(int s, int second, source *t)      /* 0 = not there or broken */
{
    const scenario *c = &g_scen[s];
    char path[40];
    uint32_t p, base, h;
    size_t n;
    int i, k;
    uint8_t *b;
    memset(t, 0, sizeof *t);
    if (!c->rda[second != 0])
        return 0;
    snprintf(path, sizeof path, "%s\\test%d.rda", c->pack ? "Lvlmaps2" : "LvlMaps", c->rda[second != 0]);
    if ((t->raw = n1_load(path, &t->n)) == NULL || t->n < 8)
        goto bad;
    t->nroad = (int)rd32(t->raw), p = 8 + 16 * rd32(t->raw) + rd32(t->raw + 4);
    if (t->nroad < 8 || t->nroad * SUB > MAXROAD || (size_t)p + 2048 + 8 > t->n || (t->c = calloc(4096, sizeof *t->c)) == NULL ||
        (t->tunnel = calloc((size_t)t->nroad, 1)) == NULL || (t->paved = calloc((size_t)t->nroad, 1)) == NULL || (t->banked = calloc((size_t)t->nroad, 1)) == NULL || (t->idl = calloc((size_t)t->nroad, sizeof *t->idl)) == NULL)
        goto bad;
    base = p + 4 * rd32(t->raw + p);
    for (h = 0; h < 256; h++) {                          /* the hash table of the cells (0x40d18c) */
        size_t e = p + 8 * h;
        uint32_t cnt = rd32(t->raw + p + 8 * h + 4);
        for (; cnt--;) {
            if (e + 12 > t->n)
                goto bad;
            e += ((size_t)rd32(t->raw + e + 8) + 2) * 4;
            if (e + 12 > t->n || t->ncell == 4096 || (size_t)base + 2 * (size_t)rd32(t->raw + e + 4) + 24 > t->n)
                goto bad;
            t->c[t->ncell].cx = rd16s(t->raw + e), t->c[t->ncell].cz = rd16s(t->raw + e + 2);
            t->c[t->ncell].mesh = t->raw + base + 2 * (size_t)rd32(t->raw + e + 4);
            t->c[t->ncell].point = nearest(t, 0, t->nroad - 1, (float)t->c[t->ncell].cx * CELL, 0, (float)t->c[t->ncell].cz * CELL, NULL);
            t->ncell++;
        }
    }
    if (!t->ncell)
        goto bad;
    qsort(t->c, (size_t)t->ncell, sizeof *t->c, cmp_cell);
    t->gx0 = t->c[0].cx, t->gz0 = t->c[0].cz;
    {
        int gx1 = t->gx0, gz1 = t->gz0;
        for (i = 0; i < t->ncell; i++) {
            int cv, cf, pieces;
            const uint8_t *e;
            if (!skip_mesh(t->c[i].mesh, t->raw + t->n, 24, &cv, &cf, &pieces))
                goto bad;
            t->nv += cv, t->nf += pieces;
            t->gx0 = min(t->gx0, t->c[i].cx), gx1 = max(gx1, t->c[i].cx), t->gz0 = min(t->gz0, t->c[i].cz), gz1 = max(gz1, t->c[i].cz);
            for (k = 0, e = t->c[i].mesh + 24 + 12 * (size_t)cv; k < cf; k++, e += 20 + 8 * (size_t)rd16(e))
                if ((rd32(e + 4) & 0x8020) == 0x8020) {  /* road: paved there; with the tunnel's page: a tunnel */
                    float x, y, z;
                    int at;
                    middle(t, &t->c[i], e, &x, &y, &z);
                    at = nearest(t, 0, t->nroad - 1, x, y, z, NULL);
                    t->paved[at] = 1;
                    if (leans(t, at, e))
                        t->banked[at] = 1;
                    if ((rd32(e + 4) >> 16 & 0xff) == 4)
                        t->tunnel[at] = 1;
                }
        }
        t->gx0 -= MARGIN, t->gz0 -= MARGIN, t->gw = gx1 + MARGIN - t->gx0 + 1, t->gh = gz1 + MARGIN - t->gz0 + 1;
    }
    t->nv += (t->gw + 1) * (t->gh + 1), t->nf += t->gw * t->gh;
    if (g_plateau) {
        if (!highland(t))
            goto bad;
        t->nv += 4 * t->nup, t->nf += t->nup;
    }
    if (t->nv > MAXV || t->nf > MAXV || (t->tile = malloc(sizeof *t->tile * (size_t)(t->gw * t->gh))) == NULL ||
        (t->order = malloc(sizeof *t->order * (size_t)(t->gw * t->gh))) == NULL)
        goto bad;
    for (i = 0; i < t->gw * t->gh; i++)                  /* land: by the N1 point nearest to its middle; far away = -1 */
    {
        float d2;
        t->tile[i] = nearest(t, 0, t->nroad - 1, (float)(t->gx0 + i % t->gw) * CELL, GROUND_Y, (float)(t->gz0 + i / t->gw) * CELL, &d2);
        if (d2 > (float)(REACH + CELL) * (REACH + CELL))
            t->tile[i] = -1;
        t->order[i] = i;
    }
    g_sort = t, qsort(t->order, (size_t)(t->gw * t->gh), sizeof *t->order, cmp_tile);
    snprintf(path, sizeof path, "%s\\%s.idl", c->pack ? "IDLS2" : "idls", c->idl[second != 0]);
    if ((b = n1_load(path, &n)) != NULL && n == 2 * (size_t)t->nroad)        /* the racing line: N1 units to the right */
        for (i = 0; i < t->nroad; i++)
            t->idl[i] = (float)rd16s(b + 2 * i);
    free(b);
    return 1;
bad:
    forget(t);
    return 0;
}

static float spline(float a, float b, float c, float d, float u)        /* Catmull-Rom between b and c */
{
    return b + 0.5f * u * (c - a + u * (2 * a - 5 * b + 4 * c - d + u * (3 * (b - c) + d - a)));
}

static float slope(float a, float b, float c, float d, float u)
{
    return 0.5f * (c - a + u * (2 * (2 * a - 5 * b + 4 * c - d) + 3 * u * (3 * (b - c) + d - a)));
}

static int steep(const source *t, int a)                 /* segment a climbs or falls more than 1 in 2: in a loop */
{
    float dx = n1c(t, a + 1, 0) - n1c(t, a, 0), dy = n1c(t, a + 1, 1) - n1c(t, a, 1), dz = n1c(t, a + 1, 2) - n1c(t, a, 2);
    return 4 * dy * dy > dx * dx + dz * dz;
}

/* What N1 point a's segment (to a + 1) is: the gap of a jump (above the ground, 8192 long in the game's twelve; in the TRACK
 * PACK the points go on every 2048 over the gap, without road faces), part of a loop (a run of points above the ground that
 * reaches 5000, one point more to each side, and a steep segment at most 5 away: the TRACK PACK has long raised roads, a
 * slow climb to 6145 and loops on them; on the game's twelve the same points as without it), or nothing. */
static int zone_of(const source *t, int a)
{
    float dx = n1c(t, a + 1, 0) - n1c(t, a, 0), dz = n1c(t, a + 1, 2) - n1c(t, a, 2);
    int lo, hi, k;
    float top = 0;
    int b = (a + 1) % t->nroad;
    if (n1c(t, a, 1) > 0 && n1c(t, a + 1, 1) > 0 && (dx * dx + dz * dz > 4096.0f * 4096 || !t->paved[a % t->nroad] || !t->paved[b]))
        return N1_JUMP;
    for (k = a - 1; k <= a + 2 && n1c(t, k, 1) <= 0; k++)
        ;
    if (k > a + 2)
        return 0;
    for (lo = k; lo > k - 40 && n1c(t, lo - 1, 1) > 0; lo--)
        ;
    for (hi = k; hi < k + 40 && n1c(t, hi + 1, 1) > 0; hi++)
        ;
    for (; lo <= hi; lo++)
        top = n1c(t, lo, 1) > top ? n1c(t, lo, 1) : top;
    if (top <= 5000)
        return 0;
    for (k = a - 5; k <= a + 5; k++)
        if (steep(t, k))
            return N1_LOOP;
    return 0;
}

/* Curve hints as alps4.c gives them, without angle functions (the same on every computer): the arrow comes some 22 points
 * before a curve; 1 long, 2 sharp, 3 hairpin. */
static void hints(point *r, int n)
{
    float *bend = malloc(sizeof *bend * (size_t)n), *soft = malloc(sizeof *soft * (size_t)n);
    int i, k;
    for (i = 0; bend && soft && i < n; i++) {
        const point *a = &r[i], *b = &r[(i + 1) % n];    /* sine of the turn, towards column 0 = right: > 0 */
        float s = b->mat[2] * a->mat[0] + b->mat[8] * a->mat[6];
        bend[i] = s * 57.29578f, r[i].curve = 0;
    }
    for (i = 0; bend && soft && i < n; i++)
        for (soft[i] = 0, k = -3; k <= 3; k++)
            soft[i] += bend[(i + k + n) % n] / 7;
    for (i = 0; bend && soft && i < n; i++) {
        int sign = soft[i] > 0 ? 1 : -1, m = 0, kind;
        float angle = 0, most = 0;
        if (fabsf(soft[i]) < 0.7f)
            continue;
        for (; m < 120 && soft[(i + m) % n] * sign >= 0.7f; m++)
            angle += bend[(i + m) % n] * sign, most = soft[(i + m) % n] * sign > most ? soft[(i + m) % n] * sign : most;
        if (angle > 28 && most > 1.6f) {
            kind = angle > 125 ? 3 : angle > 60 || most > 4 ? 2 : 1;
            for (k = -22; k < 6; k++)
                r[(i + k + n) % n].curve = sign * kind;
        }
        i += m;
    }
    free(bend), free(soft);
}

/* The road of N.I.C.E. 2: SUB points per N1 point (34 units apart, as N2's own), on a spline through N1's; the frame
 * from its direction with the right side level, the racing line from the .idl. back: the reversed twin. */
static point *road(const source *t, int back, int *count)
{
    int n = t->nroad * SUB, i, k;
    point *f = calloc((size_t)n, sizeof *f), *r = calloc((size_t)n, sizeof *r);
    if (!f || !r) {
        free(f), free(r);
        return NULL;
    }
    for (i = 0; i < n; i++) {
        int a = i / SUB;
        float u = (float)(i % SUB) / SUB, fw[3], right[3], up[3], l;
        for (k = 0; k < 3; k++) {
            float p0 = n1c(t, a - 1, k), p1 = n1c(t, a, k), p2 = n1c(t, a + 1, k), p3 = n1c(t, a + 2, k);
            f[i].pos[k] = spline(p0, p1, p2, p3, u) * SCALE, fw[k] = slope(p0, p1, p2, p3, u);
        }
        f[i].line = spline(t->idl[(a - 1 + t->nroad) % t->nroad], t->idl[a], t->idl[(a + 1) % t->nroad], t->idl[(a + 2) % t->nroad], u) * SCALE;
        l = sqrtf(fw[0] * fw[0] + fw[1] * fw[1] + fw[2] * fw[2]);
        for (k = 0; k < 3; k++)
            fw[k] /= l > 0 ? l : 1;
        right[0] = fw[2], right[1] = 0, right[2] = -fw[0];          /* (0,1,0) x forward */
        l = sqrtf(right[0] * right[0] + right[2] * right[2]);
        f[i].zone = (char)zone_of(t, a);
        if (!f[i].zone && (t->banked[a] || t->banked[(a + 1) % t->nroad]))
            f[i].zone = N1_BANK;
        if (i && (f[i].zone == N1_LOOP || l < 0.05f)) {  /* in a loop the side is carried along: upside down at the top */
            float d = 0;
            for (k = 0; k < 3; k++)
                right[k] = f[i - 1].mat[3 * k], d += right[k] * fw[k];
            for (k = 0; k < 3; k++)
                right[k] -= d * fw[k];
            l = sqrtf(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
            for (k = 0; k < 3; k++)
                right[k] /= l > 0 ? l : 1;
        } else
            right[0] /= l, right[2] /= l;
        up[0] = fw[1] * right[2] - fw[2] * right[1], up[1] = fw[2] * right[0] - fw[0] * right[2], up[2] = fw[0] * right[1] - fw[1] * right[0];
        for (k = 0; k < 3; k++)
            f[i].mat[3 * k] = right[k], f[i].mat[3 * k + 1] = up[k], f[i].mat[3 * k + 2] = fw[k];
        f[i].tunnel = t->tunnel[((i + SUB / 2) / SUB) % t->nroad];
    }
    for (i = 0; i < n; i++) {                            /* point 0 stays the start, the others the other way round */
        r[i] = f[back ? (n - i) % n : i];
        if (back)
            for (k = 0; k < 9; k += 3)
                r[i].mat[k] = -r[i].mat[k], r[i].mat[k + 2] = -r[i].mat[k + 2];
        if (i) {
            float d[3];
            for (k = 0; k < 3; k++)
                d[k] = r[i].pos[k] - r[i - 1].pos[k];
            r[i].dist = r[i - 1].dist + sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        }
    }
    free(f);
    for (i = 0; i < n; i++)                              /* where a car that fell into a jump's gap is put back: behind it */
        if (r[i].zone == N1_JUMP) {
            for (k = 1; k < n && r[(i + k) % n].zone == N1_JUMP; k++)
                ;
            r[i].land = (i + k + 2) % n;
        }
    hints(r, n);
    *count = n;
    return r;
}

static uint8_t *face(uint8_t *o, unsigned flags, unsigned tex, unsigned color, int light, const float normal[3], int n, const unsigned *v, const int *u, const int *w)
{
    int k;
    w16(&o, flags), w16(&o, tex), w16(&o, color), *o++ = (uint8_t)light, *o++ = 0;
    wf(&o, normal[0]), wf(&o, normal[1]), wf(&o, normal[2]), w16(&o, (unsigned)n), w16(&o, 0);
    for (k = 0; k < 4; k++)
        w16(&o, k < n ? v[k] : 0), w16(&o, k < n ? (unsigned)u[k] & 0xffff : 0), w16(&o, k < n ? (unsigned)w[k] & 0xffff : 0);
    return o;
}

static uint8_t *one_face(uint8_t *o, const uint8_t *e, const int *map, unsigned v0, const int *pw, const int *ph, int *count)
{
    {
        int corners = (int)rd16(e), word = (int)rd16(e + 2), page = (int)(rd32(e + 4) >> 16 & 0xff), from;
        uint32_t fl = rd32(e + 4);
        int tex = (fl & 0x20) && page < PAGES ? page : -1;
        float nrm[3] = {rdf(e + 8), rdf(e + 12), rdf(e + 16)};
        for (from = 1; from + 1 < corners; from += 2) {  /* corner 0 with the next two or three */
            int take = corners - from >= 3 ? 3 : 2, q, u[4], w[4];
            unsigned v[4];
            for (q = 0; q <= take; q++) {
                const uint8_t *cc = e + 20 + 8 * (size_t)(q ? from + q - 1 : 0);
                v[q] = (unsigned)map[v0 + rd16(cc)];
                u[q] = tex >= 0 ? (int)(rd16(cc + 2) * 256u / (unsigned)pw[tex]) - 8 : 0;
                w[q] = tex >= 0 ? (int)(rd16(cc + 4) * 256u / (unsigned)ph[tex]) - 8 : 0;
            }
            o = face(o, (tex >= 0 ? 0x20u : 0) | (fl & 0x2000), tex < 0 ? 0 : (fl & 0x8000) ? (unsigned)(ROAD_TEX + tex) : (unsigned)tex,
                     tex >= 0 ? 0xffffu : (unsigned)word, tex >= 0 ? (int)fminf(204 * g_bright[word & 31], 255) : 204, nrm, take + 1, v, u, w);
            ++*count;
        }
    }
    return o;
}

static uint8_t *land(uint8_t *o, const source *t, int i, const int *map, unsigned v0)
{
    static const int at[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
    static const float up[3] = {0, 1, 0};
    int x = i % t->gw, z = i / t->gw, q, u[4], w[4];
    unsigned v[4];
    for (q = 0; q < 4; q++)
        v[q] = (unsigned)map[v0 + (unsigned)((z + at[q][1]) * (t->gw + 1) + x + at[q][0])], u[q] = at[q][0] * TILES * 4096 - 8, w[q] = at[q][1] * TILES * 4096 - 8;
    return face(o, 0x20, GROUND_TEX, 0xffff, 204, up, 4, v, u, w);
}

typedef struct { int point, order; unsigned v0; const uint8_t *e; } near_face;
static int cmp_near(const void *a, const void *b)       /* by N1 point (far ones first), else as they came */
{
    const near_face *x = a, *y = b;
    return x->point != y->point ? (x->point < y->point ? -1 : 1) : (x->order > y->order) - (x->order < y->order);
}

static const int *g_key;
static int cmp_key(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return g_key[x] != g_key[y] ? (g_key[x] < g_key[y] ? -1 : 1) : (x > y) - (x < y);
}

static int along(const point *r, int nr, int n1, int back, const float *x, int span)   /* the nearest road point around N1 point n1 */
{
    int c = back ? (nr - n1 * SUB) % nr : n1 * SUB, i, best = c;
    float d = 3e38f;
    for (i = c - span * SUB; i <= c + span * SUB; i++) {
        const point *p = &r[(i % nr + nr) % nr];
        float dx = p->pos[0] - x[0], dy = p->pos[1] - x[1], dz = p->pos[2] - x[2], e = dx * dx + dy * dy + dz * dz;
        if (e < d)
            d = e, best = (i % nr + nr) % nr;
    }
    return best;
}

/* The LVL. Faces in groups by N1 point, as the original's are sorted along the road: first those a car can reach (with the
 * land there), then all far ones, outside every draw range (the native renderer draws all faces; the engine's lists of the
 * road's lanes stay short). */
static uint8_t *up_face(uint8_t *o, const quad *q, const int *map, unsigned v0)       /* a piece of the plateaus' land */
{
    const int wall = fabsf(q->n[1]) < 0.1f, along_x = fabsf(q->n[2]) > 0.5f;
    unsigned v[4];
    int k, u[4], w[4], fit = TILES;                      /* 16 bits hold eight repeats */
    if (wall)
        fit = (int)(TILES / ceilf(fmaxf(1, fmaxf(q->p[0][1] - q->p[1][1], q->p[3][1] - q->p[2][1]) / CELL)));
    for (k = 0; k < 4; k++) {                            /* the land's picture goes on; on a wall by its height */
        float a = (wall && !along_x ? q->p[k][2] - q->p[0][2] : q->p[k][0] - q->p[0][0]) / CELL, b = (wall ? q->p[k][1] - q->p[0][1] : q->p[k][2] - q->p[0][2]) / CELL;
        v[k] = (unsigned)map[v0 + (unsigned)k], u[k] = (int)(fabsf(a) * TILES * 4096) - 8, w[k] = (int)(fabsf(b) * (float)fit * 4096) - 8;
    }
    return face(o, 0x20, GROUND_TEX, 0xffff, 204, q->n, 4, v, u, w);
}

static uint8_t *level(int s, int second, int back, size_t *size)
{
    source t;
    point *r = NULL;
    uint8_t *out = NULL, *o, *vo;
    int nr = 0, i, j, k, g, pw[PAGES], ph[PAGES], nf = 0, *ff = NULL, *lf = NULL, *key = NULL, *sorted = NULL, *map = NULL, *upat = NULL, nnear = 0;
    near_face *nfc = NULL;
    float *xyz = NULL;
    unsigned v0 = 0, grid, plat;
    *size = 0;
    if (!read_track(s, second, &t))
        return NULL;
    for (k = 0; k < PAGES; k++)
        page_size(g_scen[s].page[k], &pw[k], &ph[k]);
    ff = malloc(sizeof *ff * (size_t)t.nroad), lf = malloc(sizeof *lf * (size_t)t.nroad), key = malloc(sizeof *key * (size_t)t.nv),
        sorted = malloc(sizeof *sorted * (size_t)t.nv), map = malloc(sizeof *map * (size_t)t.nv), xyz = malloc(sizeof *xyz * 3 * (size_t)t.nv);
    for (i = 0; i < t.ncell; i++)
        nnear += (int)rd16(t.c[i].mesh + 2);
    nfc = malloc(sizeof *nfc * (size_t)(nnear + 1)), nnear = 0;
    if ((upat = malloc(sizeof *upat * (size_t)(t.nup + 1))) == NULL)
        goto done;
    for (i = 0; i < t.nup; i++) {                        /* the engine: floors and slopes that cars reach, by N1 point; else far */
        const quad *q = &t.up[i];
        float d2;
        upat[i] = nearest(&t, 0, t.nroad - 1, (q->p[0][0] + q->p[2][0]) / 2, (q->p[0][1] + q->p[2][1]) / 2, (q->p[0][2] + q->p[2][2]) / 2, &d2);
        if (g_plateau != 2 || q->n[1] < 0.1f || d2 > (float)(REACH + CELL) * (REACH + CELL))
            upat[i] = -1;
    }
    if (!nfc || !ff || !lf || !key || !sorted || !map || !xyz || (r = road(&t, back, &nr)) == NULL || (out = calloc(1, 12 + 16 * (size_t)t.nv + 48 * (size_t)t.nf + 76 * (size_t)nr + 56)) == NULL)
        goto done;
    o = out;
    w16(&o, (unsigned)t.nv), w16(&o, (unsigned)t.nf), w16(&o, (unsigned)nr), w16(&o, 1), w16(&o, 0), w16(&o, 0);
    vo = o, o += 16 * (size_t)t.nv;
    for (g = 0; g < t.nroad; g++)
        ff[g] = lf[g] = -1;
    for (i = 0; i < t.ncell; i++) {                      /* vertices: the cells', then the land's */
        const cell *c = &t.c[i];
        int cv = (int)rd16(c->mesh);
        for (k = 0; k < cv; k++) {
            const uint8_t *q = c->mesh + 24 + 12 * (size_t)k;
            float *x = xyz + 3 * (size_t)(v0 + (unsigned)k);
            x[0] = (rdf(q) + (float)c->cx * CELL) * SCALE, x[1] = rdf(q + 4) * SCALE, x[2] = (rdf(q + 8) + (float)c->cz * CELL) * SCALE;
            key[v0 + (unsigned)k] = along(r, nr, nearest(&t, 0, t.nroad - 1, x[0] / SCALE, x[1] / SCALE, x[2] / SCALE, NULL), back, x, 2);
        }
        v0 += (unsigned)cv;
    }
    grid = v0;
    for (k = 0; k <= t.gh; k++)                          /* the flat land around, as N1 draws it below everything */
        for (i = 0; i <= t.gw; i++, v0++) {
            float *x = xyz + 3 * (size_t)v0;
            x[0] = ((float)(t.gx0 + i) * CELL - CELL / 2) * SCALE, x[1] = GROUND_Y * SCALE, x[2] = ((float)(t.gz0 + k) * CELL - CELL / 2) * SCALE;
            key[v0] = along(r, nr, nearest(&t, 0, t.nroad - 1, x[0] / SCALE, x[1] / SCALE, x[2] / SCALE, NULL), back, x, 2);
        }
    plat = v0;
    for (i = 0; i < t.nup; i++)                          /* the plateaus' land */
        for (k = 0; k < 4; k++, v0++) {
            float *x = xyz + 3 * (size_t)v0;
            for (j = 0; j < 3; j++)
                x[j] = t.up[i].p[k][j] * SCALE;
            key[v0] = along(r, nr, nearest(&t, 0, t.nroad - 1, t.up[i].p[k][0], t.up[i].p[k][1], t.up[i].p[k][2], NULL), back, x, 2);
        }
    /* The engine gives every vertex its road point by walking from the last vertex's (at most 128 points, 0x4169d0):
     * they are written in the order of their nearest point, so that the walk always arrives. */
    for (i = 0; i < t.nv; i++)
        sorted[i] = i;
    g_key = key, qsort(sorted, (size_t)t.nv, sizeof *sorted, cmp_key);
    for (i = 0; i < t.nv; i++) {
        const float *x = xyz + 3 * (size_t)sorted[i];
        map[sorted[i]] = i;
        w16(&vo, 256), w16(&vo, 0), wf(&vo, x[0]), wf(&vo, x[1]), wf(&vo, x[2]);
    }
    for (i = 0, v0 = 0, nnear = 0; i < t.ncell; v0 += rd16(t.c[i].mesh), i++) {   /* each face by its own N1 point */
        const uint8_t *e = t.c[i].mesh + 24 + 12 * (size_t)rd16(t.c[i].mesh);
        for (k = 0; k < (int)rd16(t.c[i].mesh + 2); k++, e += 20 + 8 * (size_t)rd16(e)) {
            nfc[nnear].point = face_point(&t, &t.c[i], e), nfc[nnear].e = e, nfc[nnear].v0 = v0;
            nfc[nnear].order = nnear, nnear++;
        }
    }
    qsort(nfc, (size_t)nnear, sizeof *nfc, cmp_near);
    for (i = 0, k = 0, j = 0, g = 0; g < t.nroad; g++) {          /* near: faces and land of each N1 point */
        int before = nf;
        for (; j < nnear && nfc[j].point < g; j++)
            ;
        for (; j < nnear && nfc[j].point == g; j++)
            o = one_face(o, nfc[j].e, map, nfc[j].v0, pw, ph, &nf);
        for (; k < t.gw * t.gh && t.tile[t.order[k]] < g; k++)
            ;
        for (; k < t.gw * t.gh && t.tile[t.order[k]] == g; k++)
            o = land(o, &t, t.order[k], map, grid), nf++;
        for (i = 0; i < t.nup; i++)
            if (upat[i] == g)
                o = up_face(o, &t.up[i], map, plat + 4 * (unsigned)i), nf++;
        if (nf > before)
            ff[g] = before, lf[g] = nf - 1;
    }
    for (j = 0; j < nnear && nfc[j].point < 0; j++)       /* far */
        o = one_face(o, nfc[j].e, map, nfc[j].v0, pw, ph, &nf);
    for (k = 0; k < t.gw * t.gh; k++)
        if (t.tile[t.order[k]] < 0)
            o = land(o, &t, t.order[k], map, grid), nf++;
    for (i = 0; i < t.nup; i++)                          /* far as well: drawn always, no car stands on them */
        if (upat[i] < 0)
            o = up_face(o, &t.up[i], map, plat + 4 * (unsigned)i), nf++;
    if (nf != t.nf)
        goto done;
    for (i = 0; i < nr; i++) {                           /* draw ranges: the groups of the N1 points around */
        int a = (back ? (nr - i) % nr : i) / SUB, lo = -1, hi = -1;
        for (k = a - WIN; k <= a + WIN + 1; k++) {
            g = (k + t.nroad) % t.nroad;
            if (ff[g] >= 0)
                lo = lo < 0 || ff[g] < lo ? ff[g] : lo, hi = lf[g] > hi ? lf[g] : hi;
        }
        r[i].vis[0] = 0, r[i].vis[1] = (unsigned)t.nv - 1, r[i].vis[2] = (unsigned)max(lo, 0), r[i].vis[3] = (unsigned)max(hi, 0);
        wf(&o, r[i].pos[0]), wf(&o, r[i].pos[1]), wf(&o, r[i].pos[2]), wf(&o, r[i].line), wf(&o, r[i].dist);
        for (k = 0; k < 9; k++)
            wf(&o, r[i].mat[k]);
        for (k = 0; k < 5; k++)
            w16(&o, r[i].vis[k]);
        w16(&o, 0), w16(&o, (unsigned)r[i].curve & 0xffff), w16(&o, 0), wf(&o, 0);
    }
    wf(&o, 0), wf(&o, -10000), wf(&o, 0), wf(&o, 1);      /* one object without a mesh: the engine looks at the first of */
    for (k = 0; k < 9; k++)                              /* each point's range in any case (phys_contact.c) */
        wf(&o, k % 4 ? 0.0f : 1.0f);
    w16(&o, 0), w16(&o, 0xffff);
    *size = (size_t)(o - out);
done:
    if (out && !*size)
        free(out), out = NULL;
    free(r), free(ff), free(lf), free(key), free(sorted), free(map), free(xyz), free(nfc), free(upat);
    forget(&t);
    return out;
}

static uint8_t *texts(int s, int second, int back, size_t *size)       /* TXT: the tunnels */
{
    source t;
    point *r;
    int n = 0, i, from = -1;
    size_t len = 0;
    char *b;
    *size = 0;
    if (!read_track(s, second, &t))
        return NULL;
    r = road(&t, back, &n);
    forget(&t);
    if (!r || (b = calloc(16 + 24 * (size_t)n, 1)) == NULL) {
        free(r);
        return NULL;
    }
    len = (size_t)sprintf(b, "#TUNN\r\n");
    for (i = 0; i <= n; i++)
        if (i < n && r[i].tunnel && from < 0)
            from = i;
        else if ((i == n || !r[i].tunnel) && from >= 0)
            len += (size_t)sprintf(b + len, "%d,%d\r\n", from, i), from = -1;
    free(r);
    *size = len;
    return (uint8_t *)b;
}

static void b16(uint8_t **o, unsigned v) { (*o)[0] = (uint8_t)(v >> 8), (*o)[1] = (uint8_t)v, *o += 2; }
static void b32(uint8_t **o, uint32_t v) { b16(o, v >> 16), b16(o, v & 0xffff); }
static void bf(uint8_t **o, float f) { uint32_t u; memcpy(&u, &f, 4), b32(o, u); }

/* The sky: N1 draws a flat picture (480 x 180, the horizon at its lower edge) behind everything. Here it goes round a
 * ball of sixteen sides as N2's (radius 100, from 10 below to 48.5 above, a top at 62.5), four times round, lit by itself;
 * the faces above and below are filled with colours by the renderer as for N2's balls (main.c, add_sky). */
/* The skies of the TRACK PACK are 512 wide, the picture 480 of it and black to the right (the game's are 480): cut to 480 */
static uint8_t *sky_picture(uint8_t *b, size_t *size)
{
    unsigned w, h, y, off;
    if (!b || *size < 18 || b[2] != 2 || b[16] != 16 || b[1] || (w = rd16(b + 12)) != 512 || !(h = rd16(b + 14)))
        return b;
    off = 18u + b[0];
    if ((size_t)off + (size_t)w * h * 2 > *size)
        return b;
    for (y = 0; y < h; y++)                              /* rows of 480, in place */
        memmove(b + off + (size_t)y * 960, b + off + (size_t)y * 1024, 960);
    b[12] = 480 & 0xff, b[13] = 480 >> 8;
    *size = off + (size_t)h * 960;
    return b;
}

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

static uint8_t *names(int s, size_t *size)               /* TXI: the pages, the land, the pages once more for the road */
{
    uint8_t *b = calloc(ROAD_TEX + PAGES + 1, 32);
    int k;
    if (!b)
        return NULL;
    for (k = 0; k < PAGES; k++)
        snprintf((char *)b + 32 * k, 32, "%s", g_scen[s].page[k]), snprintf((char *)b + 32 * (ROAD_TEX + k), 32, "N1ROAD_%d", k);
    snprintf((char *)b + 32 * GROUND_TEX, 32, "%s", g_scen[s].ground);
    *size = 32 * (ROAD_TEX + PAGES + 1);
    return b;
}

static uint8_t *surfaces(int s, size_t *size)            /* TXExtra: road as N2's asphalt, the land as its grass or snow */
{
    char b[400];
    int k, n = 0;
    for (k = 0; k < PAGES; k++)
        n += snprintf(b + n, sizeof b - (size_t)n, "N1ROAD_%d,80,0,0.4\r\n", k);
    snprintf(b + n, sizeof b - (size_t)n, "%s,%s\r\n", g_scen[s].ground, g_scen[s].snow ? "0,10,3.0,0.1,0.45,0.001" : "0,3,2.0,0.15,0.7,0.3");
    return text(b, size);
}

/* The 256-colour copy the engine reads under the wheels (colour of the dust; 256 x 256, 8 bit, as N2's 256col files): the
 * page stretched to that size, in a fixed palette of 3-3-2 bits. Only whole numbers: the same on every computer. */
static uint8_t *palette_page(const char *file, size_t *size)
{
    size_t n, need;
    uint8_t *b = n1_load(file, &n), *out;
    unsigned w, h, x, y, off, bits;
    int k;
    if (!b || n < 18 || (out = calloc(18 + 768 + 65536 + 1, 1)) == NULL) {
        free(b);
        return NULL;
    }
    w = rd16(b + 12), h = rd16(b + 14), bits = b[16], off = 18u + b[0] + (b[1] ? (unsigned)rd16(b + 5) * ((unsigned)b[7] + 7) / 8 : 0);
    need = (size_t)off + (size_t)w * h * ((bits + 7) / 8);
    out[2] = 1, out[1] = 1, out[5] = 0, out[6] = 1, out[7] = 24, out[12] = 0, out[13] = 1, out[14] = 0, out[15] = 1, out[16] = 8;
    for (k = 0; k < 256; k++)                            /* BGR */
        out[18 + 3 * k] = (uint8_t)((k & 3) * 85), out[19 + 3 * k] = (uint8_t)((k >> 2 & 7) * 255 / 7), out[20 + 3 * k] = (uint8_t)((k >> 5) * 255 / 7);
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {                      /* the engine's row 0 is the file's last; the pages' rows run from the bottom too */
            unsigned sx = x * w / 256, sy = y * h / 256, r = 128, g = 128, bl = 128;
            const uint8_t *q;
            if (w && h && need <= n && (bits == 16 || bits == 8)) {
                q = b + off + ((size_t)sy * w + sx) * (bits / 8);
                if (bits == 16) {
                    unsigned c = rd16(q);
                    r = (c >> 10 & 31) * 255 / 31, g = (c >> 5 & 31) * 255 / 31, bl = (c & 31) * 255 / 31;
                } else if (b[1] == 1 && b[7] == 24 && *q < rd16(b + 5)) {
                    const uint8_t *m = b + 18 + b[0] + 3 * (size_t)*q;
                    bl = m[0], g = m[1], r = m[2];
                }
            }
            out[18 + 768 + y * 256 + x] = (uint8_t)((r >> 5) << 5 | (g >> 5) << 2 | bl >> 6);
        }
    free(b);
    *size = 18 + 768 + 65536;
    return out;
}

static int level_of(int s, const char *name, int *second, int *back)    /* N1Egypt1, R1Egypt2 ...; 0 = another name */
{
    size_t n = strlen(g_scen[s].dir);
    *back = (*name | 32) == 'r';
    if (_strnicmp(name + 1, g_scen[s].dir + 1, n - 1) || (!*back && (*name | 32) != 'n') || (name[n] != '1' && name[n] != '2'))
        return 0;
    *second = name[n] == '2';
    return g_scen[s].rda[*second] != 0;
}

int n1_zones(const char *track, const char *level, int n, signed char *zone, int *land)
{
    char name[32], *m;
    const char *rest;
    int s, second, back, count = 0, i, ok = 0;
    source t;
    point *r;
    snprintf(name, sizeof name, "%s\\", track);
    if ((s = scenario_of(name, &rest)) < 0)
        return 0;
    snprintf(name, sizeof name, "%s", level);
    if ((m = strstr(name, "-m")) != NULL)               /* mirrored: the same points */
        *m = 0;
    if (strlen(name) != strlen(g_scen[s].dir) + 1 || !level_of(s, name, &second, &back) || !read_track(s, second, &t))
        return 0;
    r = road(&t, back, &count);
    forget(&t);
    if (r && count == n) {
        for (i = 0; i < n; i++)
            zone[i] = r[i].zone, land[i] = r[i].land;
        ok = 1;
    }
    free(r);
    return ok;
}

uint8_t *n1_file(const char *path, size_t *size)
{
    const char *rest, *dot;
    char sub[160];
    int s = scenario_of(path, &rest), second, back;
    size_t n = strlen(g_scen[s < 0 ? 0 : s].dir);
    *size = 0;
    if (plain_file(path))
        return n1_load(path + 3, size);
    if (s < 0 || !n1_dir()[0])
        return NULL;
    if (!_strnicmp(rest, "Textures\\256col\\", 16)) {
        const char *name = rest + 16;
        if (!_strnicmp(name, "N1ROAD_", 7) && name[7] >= '0' && name[7] < '0' + PAGES && !_stricmp(name + 8, ".TGA"))
            snprintf(sub, sizeof sub, "TXPAGES\\%s.tga", g_scen[s].page[name[7] - '0']);
        else
            snprintf(sub, sizeof sub, "TXPAGES\\%s", name);
        return palette_page(sub, size);
    }
    if (!_strnicmp(rest, "Textures\\", 9)) {
        if (!_stricmp(rest + 9, "back.TGA")) {           /* the sky ball's picture */
            snprintf(sub, sizeof sub, "BackDrops\\%s.tga", g_scen[s].sky);
            return sky_picture(n1_load(sub, size), size);
        }
        if (!_strnicmp(rest + 9, "N1ROAD_", 7) && rest[16] >= '0' && rest[16] < '0' + PAGES && !_stricmp(rest + 17, ".TGA"))
            snprintf(sub, sizeof sub, "TXPAGES\\%s.tga", g_scen[s].page[rest[16] - '0']);
        else
            snprintf(sub, sizeof sub, "TXPAGES\\%s", rest + 9);
        return n1_load(sub, size);
    }
    if (!_stricmp(rest, "Objects\\SkyBall.OIF"))
        return sky_ball(size);
    if (!_stricmp(rest, "TXExtra.txt"))
        return surfaces(s, size);
    if (!_stricmp(rest, "Sounds.txt"))
        return text("", size);
    back = (*rest | 32) == 'r';                          /* R1Egypt1: the other way round, as N2's R levels */
    if (_strnicmp(rest + 1, g_scen[s].dir + 1, n - 1) || (!back && (*rest | 32) != 'n') || (rest[n] != '1' && rest[n] != '2') ||
        (dot = strchr(rest, '.')) != rest + n + 1)
        return NULL;
    second = rest[n] == '2', dot++;
    if (!g_scen[s].rda[second])
        return NULL;
    if (!_stricmp(dot, "LVL"))
        return level(s, second, back, size);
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
        return texts(s, second, back, size);
    return NULL;
}

static int has_pack(void);

int n1_title(const char *level, int night, char out[64])
{
    static const char *const day[SCENS] = {"EGYPT", "MAYA", "ARCTIC", "CHICAGO", "CACTUS", "CHINA", "greece", "future", "schott", "swiss", "moskau", "malta", "BONUS"};
    int s;
    out[0] = 0;
    if ((*level | 32) != 'n' && (*level | 32) != 'r')
        return 0;
    for (s = 0; s < SCENS; s++) {
        size_t n = strlen(g_scen[s].dir);
        if (_strnicmp(level + 1, g_scen[s].dir + 1, n - 1) || (level[n] != '1' && level[n] != '2'))
            continue;
        if (!g_scen[s].rda[1])
            snprintf(out, 64, "N1\\P\\%s%s.TGA", day[s], night ? "N" : "");
        else
            snprintf(out, 64, "N1\\P\\%.*s%c%s.TGA", night && s == 3 ? 6 : 8, day[s], level[n], night ? "N" : "");
        return 1;
    }
    return 0;
}

int n1_picture(int i, char path[80], char src[80], int *text)
{
    enum { EACH = 2 * PAGES + 2 };                       /* the pages, the land, the sky, the pages once more for the road */
    const scenario *c = &g_scen[i / EACH];
    int k = i % EACH;
    const char *name, *file;
    int scens = has_pack() ? SCENS : N1_PACK;
    if (i == scens * EACH && n1_dir()[0]) {                  /* the sprite page of the ball bearings (main.c), once */
        snprintf(path, 80, "%s\\Textures\\sprites.TGA", g_scen[0].dir), snprintf(src, 80, "TXPAGES\\sprites.tga");
        *text = 0;
        return 1;
    }
    if (i < 0 || i >= scens * EACH || !n1_dir()[0])
        return 0;
    if (k < PAGES)
        name = file = c->page[k];
    else if (k == PAGES)
        name = file = c->ground;
    else if (k == PAGES + 1)
        name = "back", file = c->sky;
    else
        name = NULL, file = c->page[k - PAGES - 2];
    if (name)
        snprintf(path, 80, "%s\\Textures\\%s.TGA", c->dir, name);
    else
        snprintf(path, 80, "%s\\Textures\\N1ROAD_%d.TGA", c->dir, k - PAGES - 2);
    snprintf(src, 80, "%s\\%s.tga", k == PAGES + 1 ? "BackDrops" : "TXPAGES", file);
    *text = !_strnicmp(file, "signs", 5) || !_strnicmp(file, "werbung", 7);
    return 1;
}

static int has_pack(void)                                /* the TRACK PACK of the German ALL IN ONE */
{
    static char seen[260];
    static int has;
    char p[300];
    if (strcmp(seen, n1_dir())) {
        snprintf(seen, sizeof seen, "%s", n1_dir());
        snprintf(p, sizeof p, "%s\\Lvlmaps2\\test1.rda", seen);
        has = seen[0] && GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
    }
    return has;
}

int n1_level(int i, char dir[24], char level[24], char title[64])
{
    int s, k;
    if (i < 0 || !n1_dir()[0])
        return 0;
    for (s = 0; s < SCENS && (s < N1_PACK || has_pack()); s++)
        for (k = 0; k < 2; k++)
            if (g_scen[s].rda[k] && !i--) {
                snprintf(dir, 24, "%s", g_scen[s].dir), snprintf(level, 24, "%s%d", g_scen[s].dir, k + 1);
                snprintf(title, 64, "N.I.C.E. 1: %s%s", g_scen[s].place, !g_scen[s].rda[1] ? "" : k ? " II" : " I");
                return 1;
            }
    return 0;
}
