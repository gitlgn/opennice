/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * The native program: races, replays and track tours.
 *
 * opennice <game dir> [--track T --level L | --replay file.rpy] [options]
 *   --car CODE     put this car on the track (with --track), at road point --frame
 *   --paint N      its paint, 0..7
 *   --size WxH     window size (default 1280x720)
 *   --scale S      render size / window size, 0.25..4 (default 1)
 *   --aa N         samples per pixel (default 4)
 *   --frame N      start at replay frame N (tracks: road point N)
 *   --view N       0 chase, 1 free, 2 from above
 *   --cam x,y,z,r0..r8,fov   one picture from a camera of the original: position, right, up,
 *                  forward axis and the game's field of view value (with --shot)
 *   --shot f.tga   draw one picture without a window and quit
 *   --light N      modern light: shadows 0..2, + 4 dark corners, + 8 glow
 *   --bench N      with --shot: draw N frames and print the mean time
 *   --lead N       with --shot: N pictures 1/60 s apart before it (with --bench: time goes on)
 * Keys in a race: see the menu (Settings, Controls). Replays: Space pause, Left/Right 5 s, C next car, V view, +/- render scale, F11 full screen,
 *       free view: W A S D, mouse drag, Shift faster; Esc quit. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "data.h"
#include "refine.h"
#include "hdmake.h"
#include "draw.h"
#include "menu.h"
#include "career.h"
#include "rollback.h"
#include "lan.h"
#include "video.h"
#include "audio.h"
#include "n1arms.h"
#include "race.h"
#include "cheat.h"
#include "log.h"
#include "demo.h"
#include "record.h"
#include "ghost.h"
#include "nature.h"
#include "films.h"
#include "arcade.h"
#include "keymap.h"
#include "pads.h"
#include "music.h"
#include "n1track.h"
#include "steam.h"
#include "n1car.h"
#include "version.h"
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <xinput.h>
#include <ctype.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- textures by name ---- */
typedef struct { char key[80]; int id; } texent;
static texent *g_tex;
static int g_ntex;

/* the folder "hd" beside the program, if it is there (the HD add-on writes it); empty if not */
static const char *hd_dir(void)
{
    static char d[260];
    static int known;
    if (!known) {
        DWORD at;
        known = 1;
        GetModuleFileNameA(NULL, d, sizeof d - 4);
        if (strrchr(d, '\\'))
            strcpy(strrchr(d, '\\') + 1, "hd");
        at = GetFileAttributesA(d);
        if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY))
            d[0] = 0;
    }
    return d;
}

static int texture_file(const char *path, int solid)    /* a TGA from anywhere on disk, -1 if not there */
{
    FILE *f = fopen(path, "rb");
    long n;
    uint8_t *b;
    int id = -1;
    if (f == NULL)
        return -1;
    fseek(f, 0, SEEK_END), n = ftell(f), fseek(f, 0, SEEK_SET);
    if (n > 0 && (b = malloc((size_t)n)) != NULL) {
        n2d_image im;
        if (fread(b, 1, (size_t)n, f) == (size_t)n && n2d_tga(b, (size_t)n, &im)) {
            id = draw_texture(im.rgba, im.w, im.h, im.keyed && !solid);
            free(im.rgba);
        }
        free(b);
    }
    fclose(f);
    return id;
}

static int texture_as(const char *dir, const char *name, int solid)   /* <dir>\Textures, then Div\Textures */
{
    char path[2][160], key[80];
    texent *t;
    int i, id = -1;
    snprintf(key, sizeof key, "%s|%s%s%s", dir, name, solid ? "|solid" : "", g_set.hdtex && hd_dir()[0] ? "|hd" : "");
    for (i = 0; i < g_ntex; i++)
        if (!_stricmp(g_tex[i].key, key))
            return g_tex[i].id;
    snprintf(path[0], sizeof path[0], "%s\\Textures\\%s.TGA", dir, name);
    snprintf(path[1], sizeof path[1], "Div\\Textures\\%s.TGA", name);
    if (g_set.hdtex && hd_dir()[0]) {                   /* pictures made larger by the HD add-on, beside the program */
        char own[2][320];
        snprintf(own[0], sizeof own[0], "%s\\%s\\%s.TGA", hd_dir(), dir, name);
        snprintf(own[1], sizeof own[1], "%s\\Div\\%s.TGA", hd_dir(), name);
        for (i = 0; i < 2 && id < 0; i++)
            id = texture_file(own[i], solid);
    }
    for (i = 0; i < 2 && id < 0; i++) {
        size_t n;
        uint8_t *b = n2d_load(path[i], &n);
        n2d_image im;
        if (b && n2d_tga(b, n, &im)) {
            id = draw_texture(im.rgba, im.w, im.h, im.keyed && !solid);
            free(im.rgba);
        }
        free(b);
    }
    if (id < 0 && strlen(name) > 8)                      /* the original only knows the last 8 letters (0x455c20): kleinkram is LEINKRAM.TGA */
        id = texture_as(dir, name + strlen(name) - 8, solid);
    else if (id < 0)
        fprintf(stderr, "no texture %s\n", key);
    if ((t = realloc(g_tex, sizeof *t * (size_t)(g_ntex + 1))) != NULL) {
        g_tex = t;
        memcpy(t[g_ntex].key, key, sizeof key);
        t[g_ntex++].id = id;
    }
    return id;
}

/* black texels are holes only in faces with flag 0x2000 (Direct3D colour key state, 0x409d4f) */
static int face_texture(const char *dir, const char *name, int flags) { return texture_as(dir, name, !(flags & 0x2000)); }

/* ---- triangle lists sorted by texture ---- */
typedef struct { draw_vertex v[3]; int tex; } tri;
typedef struct { tri *t; int n, cap; } tris;

static void tri_add(tris *l, const tri *t)
{
    if (l->n == l->cap) {
        int c = l->cap ? l->cap * 2 : 4096;
        tri *p = realloc(l->t, sizeof *p * (size_t)c);
        if (!p) {
            fprintf(stderr, "out of memory\n");
            exit(1);
        }
        l->t = p, l->cap = c;
    }
    l->t[l->n++] = *t;
}

static int by_tex(const void *a, const void *b)
{
    const tri *x = *(const tri *const *)a, *y = *(const tri *const *)b;
    return x->tex != y->tex ? (x->tex > y->tex) - (x->tex < y->tex) : (x > y) - (x < y);   /* stable */
}

static draw_mesh *tris_mesh(tris *l)
{
    const tri **o = malloc(sizeof *o * (size_t)(l->n + 1));
    draw_vertex *v = malloc(sizeof *v * 3 * (size_t)(l->n + 1));
    draw_part *p = malloc(sizeof *p * (size_t)(l->n + 1));
    draw_mesh *m = NULL;
    int i, np = 0;
    if (o && v && p) {
        for (i = 0; i < l->n; i++)
            o[i] = &l->t[i];
        qsort((void *)o, (size_t)l->n, sizeof *o, by_tex);
        for (i = 0; i < l->n; i++) {
            memcpy(v + 3 * i, o[i]->v, sizeof o[i]->v);
            if (!np || p[np - 1].tex != o[i]->tex)
                p[np].tex = o[i]->tex, p[np].first = 3 * i, p[np++].count = 0;
            p[np - 1].count += 3;
        }
        m = draw_mesh_new(v, 3 * l->n, p, np);
    }
    free((void *)o);
    free(v);
    free(p);
    free(l->t);
    memset(l, 0, sizeof *l);
    return m;
}

static void color565(uint16_t c, float *o)
{
    o[0] = (c >> 11) / 31.0f, o[1] = (c >> 5 & 63) / 63.0f, o[2] = (c & 31) / 31.0f;
}

static void cross(const float *a, const float *b, float *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}

static void unit(float *a)
{
    float l = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (l > 1e-9f)
        a[0] /= l, a[1] /= l, a[2] /= l;
}

/* ---- scene ---- */
typedef struct {
    draw_mesh *body, *wheel; n2d_car info; float wide, front, back;
    int fine;                                            /* made with g_set.fine */
    draw_mesh *bent; int bent_as, bent_at;               /* the body with the dents of this entry of the recording */
    n2d_mesh *shape; int *near_to, paint; char dir[64], own[32];         /* to make it: the undented body, its corners in the engine's */
} car_model;
static n2d_level *g_level;
static n2d_replay *g_rep;
static draw_mesh *g_ground, *g_things, *g_sky;
static int g_shadow_tex = -1;
static double g_wind;                                    /* seconds, stands still with the picture */
static double g_since;                                   /* seconds since the last picture, for the motion blur */
static float g_haze[3] = {0.6f, 0.66f, 0.74f};           /* far away, from the sky's picture */
static car_model g_car[16];

enum { VIEW_CHASE, VIEW_FREE, VIEW_TOP, VIEW_TV, VIEW_RIDE, VIEW_SHOW, VIEW_HOOD, VIEW_SEAT /* further back, the own car in sight */ };
#define ON_CAR (g_view == VIEW_HOOD || g_view == VIEW_SEAT)
static int g_view, g_follow;
static int g_w, g_h;
static int g_cast;                                       /* what throws shadows is drawn: 1 sun, 2 + car for its lamps */
static int g_around;                                     /* it is drawn all around the car, for its paint */
static int g_mirror;                                     /* the scene is drawn for the rear-view mirror */
static int g_menu, g_play;                               /* menu open; a replay or ride is running */
static int g_live;                                       /* a race is on: 1 = driving, 2 = the player is through */
static char g_now_track[24], g_now_level[24];
enum { MESH_OBJECT, MESH_BILLBOARD, MESH_WHEEL, MESH_BODY };

static float g_sway;                                     /* of the plant that is added */
/* an OIF mesh, placed if pos is given, with one stored light per vertex.
 * Light values and shine follow the loader 0x42cfe0 (flag 0x800: lit at night), paint effects on */
/* Street lamps (Australia 1): the original never lights them, though their bulb is stored brighter than the rest. Own: in the
 * evening and at night the bulb glows and lights the ground. bulb: right, up, away, as the picture turned to the eye has it */
static struct { float foot[3], bulb[3]; } g_street[64];
static int g_nstreet;
static void street_lamp(const n2d_mesh *m, const n2d_object *at)
{
    int i, j, k;
    for (i = 0; i < m->npolys && g_nstreet < 64; i++) {
        const n2d_poly *p = &m->poly[i];
        if (p->b < 0.5f)
            continue;
        memcpy(g_street[g_nstreet].foot, at->pos, 12);
        for (j = 0; j < 3; j++)
            for (g_street[g_nstreet].bulb[j] = 0, k = 0; k < p->n; k++)
                g_street[g_nstreet].bulb[j] += at->scale * m->pos[p->c[k].vert][j] / p->n;
        g_nstreet++;
    }
}

static void add_mesh(tris *l, const n2d_mesh *m, const char *texdir, const n2d_object *at, const float *shadow,
                     int type, int paint, const char *paint_name)
{
    static const n2d_object origin = {{0, 0, 0}, 1, {1, 0, 0, 0, 1, 0, 0, 0, 1}, 0, 0};
    int i, j, k, q;
    if (!at)
        at = &origin;
    for (i = 0; i < m->npolys; i++) {
        const n2d_poly *p = &m->poly[i];
        draw_vertex c[12];
        tri t;
        int glass = p->tex >= 0 && !_stricmp(m->tex[p->tex].name, "chrome");
        int painted = p->tex >= 0 && paint_name && !_stricmp(m->tex[p->tex].name, paint_name);
        int smooth = glass || (p->flags & 0x100), shine = SHINE_NONE;
        int figure = type == MESH_OBJECT && p->tex >= 0 && (!_strnicmp(m->tex[p->tex].name, "zusch", 5) || (m->npolys == 2 && !_stricmp(m->tex[p->tex].name, "tzaun")));      /* spectators, and Corsica's cows: half of them would be black */
        float a = p->a, b = type == MESH_BODY ? 0 : p->b;
        if (type == MESH_BODY && smooth)
            shine = painted ? SHINE_REFLECT : SHINE_GLOSS;
        if (glass) {                                     /* not a texture but the mark of window faces */
            shine = SHINE_REFLECT;
            a = type == MESH_BODY ? 0.2f : 1, b = type == MESH_BODY ? 0.3f : 0;
        }
        if (p->flags & 0x800)
            shine = SHINE_LAMP;
        t.tex = p->tex < 0 || glass ? -1 : painted ? paint : face_texture(texdir, m->tex[p->tex].name, p->flags);
        for (k = 0; k < p->n; k++) {
            const float *s = m->pos[p->c[k].vert], *n = m->normal[p->c[k].vert], *r = at->rot;
            draw_vertex *d = &c[k];
            for (j = 0; j < 3; j++) {
                d->pos[j] = at->pos[j] + at->scale * (s[0] * r[j] + s[1] * r[3 + j] + s[2] * r[6 + j]);
                d->normal[j] = n[0] * r[j] + n[1] * r[3 + j] + n[2] * r[6 + j];
            }
            d->uv[0] = p->c[k].u, d->uv[1] = p->c[k].v;
            color565(glass ? 0x0987 : p->color, d->color);
            d->a = a, d->b = b, d->shine = (float)shine;
            d->light = shadow ? shadow[p->c[k].vert] : 1.0f;
            d->kind = (float)(figure ? DRAW_FIGURE : smooth ? DRAW_SMOOTH : DRAW_FLAT_OBJECT);
            if (type == MESH_BILLBOARD) {
                d->kind = DRAW_BILLBOARD, d->a = 1, d->b = 0;
                if (t.tex >= 0)                          /* its colour is not used: the wind. Without a picture it is */
                    d->color[0] = g_sway, d->color[1] = fmodf(fabsf(at->pos[0] * 0.37f + at->pos[2] * 0.73f), 6.2832f), d->color[2] = 0;
                for (j = 0; j < 3; j++)
                    d->pos[j] = at->pos[j], d->normal[j] = at->scale * s[j];
            }
        }
        for (q = 2; q < p->n; q++) {
            t.v[0] = c[0], t.v[1] = c[q - 1], t.v[2] = c[q];
            if (!smooth && type != MESH_BILLBOARD) {
                float u[3], v[3], n[3];
                for (j = 0; j < 3; j++)
                    u[j] = t.v[1].pos[j] - t.v[0].pos[j], v[j] = t.v[2].pos[j] - t.v[0].pos[j];
                cross(u, v, n);
                for (k = 0; k < 3; k++)
                    memcpy(t.v[k].normal, n, sizeof n);
            }
            tri_add(l, &t);
        }
    }
}

/* The sky ball has a picture only around the horizon. Above and below it the original paints plain faces when it loads a
 * track (0x4312e0): above like the picture's first pixel, below like its lower edge, so that sea and land seem to go on. One
 * colour for all below there; here each corner takes the edge's colour beside it, and the middle their mean. */
static void add_sky(tris *l, n2d_mesh *m, const char *track)
{
    double far_off[4] = {0};
    float (*edge)[4] = calloc((size_t)m->nverts + 1, sizeof *edge), top[3] = {0}, mean[4] = {0};
    int *cap = calloc((size_t)m->npolys + 1, sizeof *cap), i, k, j, x, first = 1;
    for (i = 0; edge && cap && i < m->npolys; i++) {
        n2d_poly *p = &m->poly[i];
        char path[160];
        n2d_image im;
        size_t n;
        uint8_t *b;
        if (!(p->flags & 0x30) || p->tex < 0) {
            cap[i] = p->n, p->n = 0;                     /* not for add_mesh */
            continue;
        }
        snprintf(path, sizeof path, "%s\\Textures\\%s.TGA", track, m->tex[p->tex].name);
        if ((b = n2d_load(path, &n)) != NULL && n2d_tga(b, n, &im)) {
            for (j = 0; j < 3 && first; j++)
                top[j] = im.rgba[j] / 255.0f;
            first = 0;
            for (x = im.w * (im.h * 2 / 5); x < im.w * (im.h * 7 / 10); x++, far_off[3]++)
                for (j = 0; j < 3; j++)
                    far_off[j] += im.rgba[4 * x + j] / 255.0;
            for (k = 0; k < p->n; k++) {
                const n2d_corner *c = &p->c[k];
                int row = (int)(c->v * im.h) - 1, at = (int)(c->u * im.w);
                if (m->pos[c->vert][1] > 0)              /* the upper edge */
                    continue;
                row = row < 0 ? 0 : row >= im.h ? im.h - 1 : row;
                for (x = max(at - im.w / 16, 0); x < min(at + im.w / 16, im.w); x++, edge[c->vert][3]++)
                    for (j = 0; j < 3; j++)
                        edge[c->vert][j] += im.rgba[4 * (row * im.w + x) + j] / 255.0f;
            }
            free(im.rgba);
        }
        free(b);
    }
    for (j = 0; j < 3 && far_off[3] > 0; j++)            /* half of the horizon's colours, half grey blue */
        g_haze[j] = (float)(0.55 * far_off[j] / far_off[3]) + 0.45f * (0.70f + 0.06f * j);
    add_mesh(l, m, track, NULL, NULL, MESH_OBJECT, -1, NULL);
    for (i = 0; edge && i < m->nverts; i++)
        for (j = 0; j < 4; j++)
            mean[j] += edge[i][j];
    for (i = 0; edge && cap && i < m->npolys; i++) {
        tri t = {0};
        for (k = 2; k < cap[i]; k++) {
            const int corner[3] = {0, k - 1, k};
            int below = 0;
            for (j = 0; j < 3; j++)
                below += m->pos[m->poly[i].c[corner[j]].vert][1] <= 0;
            for (j = 0; j < 3; j++) {
                int v = m->poly[i].c[corner[j]].vert;
                const float *c = edge[v][3] > 0 ? edge[v] : mean;
                memcpy(t.v[j].pos, m->pos[v], 12);
                for (x = 0; x < 3; x++)
                    t.v[j].color[x] = below == 3 && c[3] > 0 ? c[x] / c[3] : top[x];
            }
            t.tex = -1;
            tri_add(l, &t);
        }
    }
    free(edge), free(cap);
}

/* hard ground by the track's table of surfaces (lines name,value,...; the first value is above 0 for asphalt and concrete),
 * and paving stones, which some tracks list with 0 */
static int paved(const char *table, const char *name)
{
    size_t n = strlen(name);
    const char *tail = n > 8 ? name + n - 8 : name, *p = table;
    if (!_strnicmp(tail, "lt_stein", 8) || !_strnicmp(tail, "strasse", 7) || !_strnicmp(tail, "asphalt", 7))
        return 1;
    while (p && *p) {
        size_t w;
        p += strspn(p, "\r\n\" ");
        w = strcspn(p, ",\r\n");
        if (p[w] == ',' && (n = w > 8 ? 8 : w) == strlen(tail) && !_strnicmp(p + w - n, tail, n))
            return atof(p + w + 1) > 0;
        p += strcspn(p, "\r\n");
    }
    return 0;
}

static void flip_mesh(n2d_mesh *m)                       /* left and right exchanged */
{
    int i, k;
    for (i = 0; m && i < m->nverts; i++)
        m->pos[i][0] = -m->pos[i][0], m->normal[i][0] = -m->normal[i][0];
    for (i = 0; m && i < m->npolys; i++)
        for (k = 0; k < m->poly[i].n / 2; k++) {
            n2d_corner c = m->poly[i].c[k], *other = &m->poly[i].c[m->poly[i].n - 1 - k];
            m->poly[i].c[k] = *other, *other = c;
        }
}

static int load_track(const char *track, const char *level)
{
    char path[160], *ground;
    n2d_level *l = n2d_level_load(track, level);
    n2d_mesh **mesh, *sky;
    tris t = {0};
    int i, k, q, j, missing = 0, flipped = 0;
    g_nstreet = 0;
    if (!l)
        return 0;
    g_level = l;
    snprintf(path, sizeof path, "%s\\TXExtra.txt", track);
    ground = (char *)n2d_load(path, NULL);
    for (i = 0; i < l->nfaces; i++) {
        const n2d_poly *p = &l->face[i];
        draw_vertex c[4];
        tri r;
        int bad = 0, shine = p->tex >= 0 && paved(ground, l->tex[p->tex].name) ? SHINE_PAVED : p->tex >= 0 && nature_rock(l->tex[p->tex].name) ? SHINE_ROCK : SHINE_SOIL;
        for (k = 0; k < p->n; k++) {
            const n2d_vert *s = &l->vert[p->c[k].vert];
            memcpy(c[k].pos, s->pos, 12);
            memcpy(c[k].normal, p->normal, 12);
            c[k].uv[0] = p->c[k].u, c[k].uv[1] = p->c[k].v;
            color565(p->color, c[k].color);
            c[k].a = p->a, c[k].b = p->b, c[k].light = s->light, c[k].shine = (float)shine;
            c[k].kind = (float)(p->flags & 0x100 ? DRAW_BAKED : DRAW_FLAT);
            bad |= s->pos[0] != s->pos[0];               /* unused vertex slots are NaN */
        }
        if (bad || p->n < 3)
            continue;
        r.tex = p->tex < 0 ? -1 : face_texture(track, l->tex[p->tex].name, p->flags);
        for (q = 2; q < p->n; q++) {
            float u[3], v[3], d;
            for (j = 0; j < 3; j++)
                u[j] = c[q - 1].pos[j] - c[0].pos[j], v[j] = c[q].pos[j] - c[0].pos[j];
            d = (u[1] * v[2] - u[2] * v[1]) * p->normal[0] + (u[2] * v[0] - u[0] * v[2]) * p->normal[1] + (u[0] * v[1] - u[1] * v[0]) * p->normal[2];
            /* the game culls by the stored normal, not by the winding */
            r.v[0] = c[0], r.v[1] = c[d < 0 ? q : q - 1], r.v[2] = c[d < 0 ? q - 1 : q];
            flipped += d < 0;
            tri_add(&t, &r);
        }
    }
    printf("%s: %d triangles (%d wound against their normal), %d road points\n", level, t.n, flipped, l->nroad);
    free(ground);
    g_ground = tris_mesh(&t);
    nature_load(l, track);
    if (g_set.nature)
        nature_spice(l, track);
    if ((mesh = calloc((size_t)l->nobi + 1, sizeof *mesh)) == NULL)
        return 0;
    for (i = 0; i < l->nobi; i++) {
        snprintf(path, sizeof path, "%s\\Objects\\%s.OIF", track, l->obi[i].name + (l->obi[i].name[0] == '&'));
        mesh[i] = n2d_mesh_load(path);
        if (l->obi[i].name[0] == '&' && l->swapped)      /* plants (0x42d034) */
            flip_mesh(mesh[i]);
    }
    for (i = 0; i < l->nobjects; i++) {
        const n2d_object *o = &l->object[i];
        const n2d_mesh *m = o->obi < l->nobi ? mesh[o->obi] : NULL;
        g_sway = m && l->obi[o->obi].name[0] == '&' ? nature_sways(l->obi[o->obi].name) : 0;
        if (m && strstr(l->obi[o->obi].name, "aterne"))
            street_lamp(m, o);
        if (m)
            add_mesh(&t, m, track, o, o->shadow + m->nverts <= l->nshadow ? l->shadow + o->shadow : NULL,
                     l->obi[o->obi].name[0] == '&' ? MESH_BILLBOARD : MESH_OBJECT, -1, NULL);
        else
            missing += o->obi != 0xffff;
    }
    printf("%d objects, %d triangles, %d without a mesh file\n", l->nobjects, t.n, missing);
    g_things = tris_mesh(&t);
    for (i = 0; i < l->nobi; i++)
        n2d_mesh_free(mesh[i]);
    free(mesh);
    snprintf(path, sizeof path, "%s\\Objects\\SkyBall.OIF", track);
    if ((sky = n2d_mesh_load(path)) != NULL) {
        if (l->mirrored)                                 /* not in the original; keeps the clouds with the sun */
            flip_mesh(sky);
        add_sky(&t, sky, track);
        g_sky = tris_mesh(&t);
        n2d_mesh_free(sky);
    }
    return g_ground != NULL;
}

#define FINE_PARTS (g_set.fine ? 4 : 1)                  /* every edge of a car's body is cut into so many */

static void car_free(car_model *c)
{
    draw_mesh_free(c->body), draw_mesh_free(c->wheel), draw_mesh_free(c->bent);
    if (c->shape)
        n2d_mesh_free(c->shape);
    free(c->near_to);
    memset(c, 0, sizeof *c);
}

/* The original's dents (0x427b80) on the body that is drawn. This may be another mesh than the engine's (looks of the demo), so
 * every corner goes with the engine's nearest one; corners at the same place stay together, where the original tears them. */
static const draw_mesh *car_body(car_model *c, int car, double frame)
{
    const n2d_replay *r = g_rep;
    const n2d_dent *first = NULL, *now = NULL;
    n2d_mesh *m = c->shape;
    tris t = {0};
    float (*pos)[3], (*normal)[3], *light;
    int i, j, k;
    for (i = 0; g_set.dents && m && i < r->ndents && r->dent[i].frame <= frame; i++)
        if (r->dent[i].car == car)
            first = first ? first : &r->dent[i], now = &r->dent[i];
    if (now == first)
        return c->body;
    if (c->bent && c->bent_as == now - r->dent && c->bent_at == now->frame)
        return c->bent;
    if (!c->near_to && (c->near_to = malloc(sizeof(int) * (size_t)(m->nverts + 1))) != NULL)
        for (i = 0; i < m->nverts; i++) {
            float best = 1e9f;
            for (k = 0; k < first->n; k++) {
                const float *a = r->corner[first->first + k];
                float x = a[0] - m->pos[i][0], y = a[1] - m->pos[i][1], z = a[2] - m->pos[i][2], d = x * x + y * y + z * z;
                if (d < best)
                    best = d, c->near_to[i] = k;
            }
        }
    pos = malloc(sizeof *pos * (size_t)(m->nverts + 1)), normal = malloc(sizeof *normal * (size_t)(m->nverts + 1));
    light = malloc(sizeof *light * (size_t)(m->nverts + 1));
    if (c->near_to && pos && normal && light) {
        memcpy(pos, m->pos, sizeof *pos * (size_t)m->nverts), memcpy(normal, m->normal, sizeof *normal * (size_t)m->nverts);
        for (i = 0; i < m->nverts; i++) {
            const float *a = r->corner[first->first + c->near_to[i]], *b = r->corner[now->first + c->near_to[i]];
            for (j = 0; j < 3; j++)
                m->pos[i][j] += b[j] - a[j];
            light[i] = b[3];
        }
        n2d_mesh_normals(m);
        {
            float *lights;
            n2d_mesh *fine = refine_body(m, FINE_PARTS, light, &lights);
            add_mesh(&t, fine ? fine : m, c->dir, NULL, fine ? lights : light, MESH_BODY, c->paint, c->own);
            if (fine)
                n2d_mesh_free(fine);
            free(lights);
        }
        memcpy(m->pos, pos, sizeof *pos * (size_t)m->nverts), memcpy(m->normal, normal, sizeof *normal * (size_t)m->nverts);
        draw_mesh_free(c->bent);
        c->bent = tris_mesh(&t), c->bent_as = (int)(now - r->dent), c->bent_at = now->frame;
    }
    free(pos), free(normal), free(light);
    return c->bent ? c->bent : c->body;
}

static draw_mesh *car_mesh(const char *dir, const char *name, int paint, const char *paint_name, car_model *size)
{
    static const char *const lod[] = {"hidt", "norm"};
    char path[160];
    tris t = {0};
    int i, k;
    for (i = 0; i < 2; i++) {
        n2d_mesh *m;
        snprintf(path, sizeof path, "%s\\Objects\\%s\\%s.OIF", dir, lod[i], name);
        if ((m = n2d_mesh_load(path)) != NULL) {
            n2d_mesh *fine = size ? refine_body(m, FINE_PARTS, NULL, NULL) : g_set.fine ? refine_wheel(m, FINE_PARTS) : NULL;
            add_mesh(&t, fine ? fine : m, dir, NULL, NULL, size ? MESH_BODY : MESH_WHEEL, paint, paint_name);
            if (fine)
                n2d_mesh_free(fine);
            for (k = 0; size && k < m->nverts; k++) {
                size->wide = fmaxf(size->wide, fabsf(m->pos[k][0]));
                size->front = fmaxf(size->front, m->pos[k][2]), size->back = fminf(size->back, m->pos[k][2]);
            }
            if (size) {
                snprintf(size->dir, sizeof size->dir, "%s", dir), snprintf(size->own, sizeof size->own, "%s", paint_name);
                size->shape = m, size->paint = paint;
            } else
                n2d_mesh_free(m);
            return tris_mesh(&t);
        }
    }
    fprintf(stderr, "no mesh %s\\%s\n", dir, name);
    return NULL;
}

static void load_car(const n2d_driver *d, car_model *c)
{
    char dir[64];
    const char *old = d->paint >= OLD_PAINT ? n2d_old_car(d->car) : NULL;
    n2d_car was;
    int paint = -1;
    c->fine = g_set.fine;
    if (!n2d_car_load(d->car, &c->info)) {
        fprintf(stderr, "no car data for %s\n", d->car);
        return;
    }
    if (old && n2d_car_load(old, &was)) {                /* the demo's mesh and paint; all measures stay the final game's */
        int k = d->paint - OLD_PAINT;
        snprintf(dir, sizeof dir, "Autos\\%s", was.dir);
        paint = texture_as(dir, was.paint[k < was.npaints ? k : 0].name, 1);
        c->body = car_mesh(dir, was.dir, paint, was.dir, c);
        c->wheel = car_mesh(dir, was.wheel_mesh, paint, was.dir, NULL);
        memcpy(c->info.title, was.title, sizeof was.title);
        return;
    }
    snprintf(dir, sizeof dir, "Autos\\%s", c->info.dir);
    if (c->info.npaints)
        paint = texture_as(dir, c->info.paint[d->paint < c->info.npaints ? d->paint : 0].name, 1);
    c->body = car_mesh(dir, c->info.dir, paint, c->info.dir, c);
    c->wheel = car_mesh(dir, c->info.wheel_mesh, paint, c->info.dir, NULL);
}

/* pose at a fractional frame; no blending across a jump in the recording */
static n2d_pose pose_of(const n2d_replay *from, int car, double frame)
{
    int i = (int)frame, j, k, q;
    float t;
    n2d_pose a, b;
    if (i >= from->nframes)
        i = from->nframes - 1;
    t = (float)(frame - i);
    j = i + 1 < from->nframes ? i + 1 : i;
    a = from->pose[(size_t)i * from->ncars + car], b = from->pose[(size_t)j * from->ncars + car];
    if (from->tick[j] - from->tick[i] != 1)
        return a;
    for (k = 0; k < 9; k++)
        a.rot[k] += (b.rot[k] - a.rot[k]) * t;
    unit(a.rot);
    cross(a.rot, a.rot + 3, a.rot + 6);
    unit(a.rot + 6);
    cross(a.rot + 6, a.rot, a.rot + 3);
    for (k = 0; k < 3; k++)
        a.pos[k] += (b.pos[k] - a.pos[k]) * t;
    for (q = 0; q < 4; q++) {
        float d = b.wheel[q][0] - a.wheel[q][0];
        d -= 6.2831853f * floorf(d / 6.2831853f + 0.5f);       /* shortest way round */
        a.wheel[q][0] += d * t;
        a.wheel[q][1] += (b.wheel[q][1] - a.wheel[q][1]) * t;
    }
    a.steer += (b.steer - a.steer) * t;
    return a;
}
static n2d_pose pose_at(int car, double frame) { return pose_of(g_rep, car, frame); }

/* highest ground under (x, top, z); faces looking down or sideways do not count */
static float ground_y(const int *near_faces, int n, float x, float top, float z, float none)
{
    float best = none;
    int i, q;
    for (i = 0; i < n; i++) {
        const n2d_poly *p = &g_level->face[near_faces[i]];
        const float *a = g_level->vert[p->c[0].vert].pos;
        for (q = 2; q < p->n; q++) {
            const float *b = g_level->vert[p->c[q - 1].vert].pos, *c = g_level->vert[p->c[q].vert].pos;
            float d = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2]), u, v, y;
            if (fabsf(d) < 1e-6f)
                continue;
            u = ((x - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (z - a[2])) / d;
            v = ((b[0] - a[0]) * (z - a[2]) - (x - a[0]) * (b[2] - a[2])) / d;
            if (u < -0.001f || v < -0.001f || u + v > 1.001f)
                continue;
            y = a[1] + u * (b[1] - a[1]) + v * (c[1] - a[1]);
            if (y < top && y > best)
                best = y;
        }
    }
    return best;
}

enum { SH_X = 6, SH_Z = 10 };                            /* shadow grid, follows the ground */
/* the ground faces of the track in squares, so that a car's shadow looks at the few around it, not at all of them */
enum { FLOOR_CELL = 256 };
static struct { const void *face, *vert; int nfaces, nx, nz, *start, *list; float x0, z0, (*box)[4]; } g_floor_grid;
static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static void floor_grid(void)
{
    float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
    int i, k, x, z, n = g_level->nfaces, *count;
    if (g_floor_grid.face == g_level->face && g_floor_grid.vert == g_level->vert && g_floor_grid.nfaces == n)
        return;
    free(g_floor_grid.start), free(g_floor_grid.list), free(g_floor_grid.box);
    memset(&g_floor_grid, 0, sizeof g_floor_grid);
    g_floor_grid.box = malloc(sizeof *g_floor_grid.box * (n ? n : 1));
    for (i = 0; i < n; i++) {
        const n2d_poly *f = &g_level->face[i];
        float *b = g_floor_grid.box[i];
        b[0] = b[2] = 1e9f, b[1] = b[3] = -1e9f;
        for (k = 0; k < f->n; k++) {
            const float *a = g_level->vert[f->c[k].vert].pos;
            b[0] = fminf(b[0], a[0]), b[1] = fmaxf(b[1], a[0]), b[2] = fminf(b[2], a[2]), b[3] = fmaxf(b[3], a[2]);
        }
        if (f->normal[1] >= 0.2f && f->n > 0)
            x0 = fminf(x0, b[0]), x1 = fmaxf(x1, b[1]), z0 = fminf(z0, b[2]), z1 = fmaxf(z1, b[3]);
    }
    if (x0 > x1)
        x0 = x1 = z0 = z1 = 0;
    g_floor_grid.x0 = x0, g_floor_grid.z0 = z0;
    g_floor_grid.nx = (int)((x1 - x0) / FLOOR_CELL) + 1, g_floor_grid.nz = (int)((z1 - z0) / FLOOR_CELL) + 1;
    count = calloc((size_t)g_floor_grid.nx * g_floor_grid.nz + 1, sizeof *count);
    for (k = 0; k < 2; k++) {                            /* count, then fill */
        for (i = 0; i < n; i++) {
            const float *b = g_floor_grid.box[i];
            if (g_level->face[i].normal[1] < 0.2f || !g_level->face[i].n)
                continue;
            for (z = (int)((b[2] - z0) / FLOOR_CELL); z <= (int)((b[3] - z0) / FLOOR_CELL); z++)
                for (x = (int)((b[0] - x0) / FLOOR_CELL); x <= (int)((b[1] - x0) / FLOOR_CELL); x++)
                    if (k == 0)
                        count[z * g_floor_grid.nx + x + 1]++;
                    else
                        g_floor_grid.list[count[z * g_floor_grid.nx + x]++] = i;
        }
        if (k == 0) {
            for (i = 1; i <= g_floor_grid.nx * g_floor_grid.nz; i++)
                count[i] += count[i - 1];
            g_floor_grid.start = malloc(sizeof *count * ((size_t)g_floor_grid.nx * g_floor_grid.nz + 1));
            memcpy(g_floor_grid.start, count, sizeof *count * ((size_t)g_floor_grid.nx * g_floor_grid.nz + 1));
            g_floor_grid.list = malloc(sizeof *count * (count[g_floor_grid.nx * g_floor_grid.nz] + 1));
        }
    }
    free(count);
    g_floor_grid.face = g_level->face, g_floor_grid.vert = g_level->vert, g_floor_grid.nfaces = n;
}

static int near_floor(const float *pos, float reach, int *out, int most)    /* the ground faces near pos, by number as the whole list gave them */
{
    static int *seen, nseen, stamp;
    int x, z, i, n = 0, all = 0, *pick = NULL, cap = 0;
    int xa, xb, za, zb;
    floor_grid();
    if (nseen < g_level->nfaces)
        free(seen), seen = calloc(g_level->nfaces, sizeof *seen), nseen = g_level->nfaces, stamp = 0;
    if (++stamp == 0)
        memset(seen, 0, sizeof *seen * nseen), stamp = 1;
    xa = (int)floorf((pos[0] - reach - g_floor_grid.x0) / FLOOR_CELL), xb = (int)floorf((pos[0] + reach - g_floor_grid.x0) / FLOOR_CELL);
    za = (int)floorf((pos[2] - reach - g_floor_grid.z0) / FLOOR_CELL), zb = (int)floorf((pos[2] + reach - g_floor_grid.z0) / FLOOR_CELL);
    xa = max(xa, 0), za = max(za, 0), xb = min(xb, g_floor_grid.nx - 1), zb = min(zb, g_floor_grid.nz - 1);
    for (z = za; z <= zb; z++)
        for (x = xa; x <= xb; x++)
            for (i = g_floor_grid.start[z * g_floor_grid.nx + x]; i < g_floor_grid.start[z * g_floor_grid.nx + x + 1]; i++) {
                int f = g_floor_grid.list[i];
                const float *b = g_floor_grid.box[f];
                if (seen[f] == stamp)
                    continue;
                seen[f] = stamp;
                if (b[0] < pos[0] + reach && b[1] > pos[0] - reach && b[2] < pos[2] + reach && b[3] > pos[2] - reach) {
                    if (all == cap)
                        cap = cap ? 2 * cap : 256, pick = realloc(pick, sizeof *pick * cap);
                    pick[all++] = f;
                }
            }
    if (all)
        qsort(pick, all, sizeof *pick, cmp_int);         /* the same first ones as a walk through all faces */
    for (n = 0; n < all && n < most; n++)
        out[n] = pick[n];
    free(pick);
    return n;
}

static void draw_car_shadow(const car_model *c, const n2d_pose *p)
{
    static const int corner[6][2] = {{0, 0}, {0, 1}, {1, 1}, {0, 0}, {1, 1}, {1, 0}};
    draw_vertex g[SH_X + 1][SH_Z + 1], v[SH_X * SH_Z * 6];
    float right[3], fwd[3], reach = c->front - c->back + 2 * c->wide;
    int near_faces[512], n = near_floor(p->pos, reach, near_faces, 512), i, j, k, nv = 0;
    memcpy(fwd, p->rot + 6, 12);
    fwd[1] = 0;
    unit(fwd);
    right[0] = fwd[2], right[1] = 0, right[2] = -fwd[0];
    memset(g, 0, sizeof g);
    for (i = 0; i <= SH_X; i++)
        for (j = 0; j <= SH_Z; j++) {
            draw_vertex *d = &g[i][j];
            float s = (float)i / SH_X, t = (float)j / SH_Z, h;
            float x = (2 * s - 1) * c->wide * 1.15f, z = c->front + 1.5f + t * (c->back - c->front - 3);
            for (k = 0; k < 3; k++)
                d->pos[k] = p->pos[k] + x * right[k] + z * fwd[k];
            h = ground_y(near_faces, n, d->pos[0], p->pos[1] + 12, d->pos[2], -1e9f);
            d->b = (g_set.shadows ? 0.55f : 0.8f) * fmaxf(0, 1 - fmaxf(0, p->pos[1] - h - 3) / 60);      /* 0.8 as in car_shdw.OIF, fades in jumps */
            d->pos[1] = h > -1e8f ? h + 0.15f : p->pos[1];
            /* the mesh uses the left 800 / 2032 of 4096 of the picture */
            d->uv[0] = (s * 800 + 8) / 4096, d->uv[1] = (t * 2032 + 8) / 4096;
        }
    for (i = 0; i < SH_X; i++)
        for (j = 0; j < SH_Z; j++)
            for (k = 0; k < 6; k++)
                v[nv++] = g[i + corner[k][0]][j + corner[k][1]];
    draw_shadow(v, nv, g_shadow_tex);
}

static void draw_car(const car_model *c, const draw_mesh *body, const n2d_pose *at)
{
    n2d_pose p = *at;
    const float *r = p.rot;
    float w[12];
    int q, j;
    for (j = 0; j < 3; j++)                              /* the recorded position is on the ground */
        p.pos[j] += c->info.radius * r[3 + j];
    memcpy(w, r, 36);
    memcpy(w + 9, p.pos, 12);
    draw_mesh_draw(body, w);
    for (q = 0; q < 4; q++) {    /* assumed: front left, front right, rear left, rear right */
        float side = q & 1 ? 1.0f : -1.0f, s = sinf(p.wheel[q][0]), k = cosf(p.wheel[q][0]);
        float x = side * (q < 2 ? c->info.track_front : c->info.track_rear), z = q < 2 ? c->info.z_front : c->info.z_rear;
        float y = c->info.wheel_y + p.wheel[q][1], axle[3], roll[3];
        float ts = q < 2 ? sinf(p.steer) : 0, tk = q < 2 ? cosf(p.steer) : 1;
        for (j = 0; j < 3; j++)
            axle[j] = tk * r[j] - ts * r[6 + j], roll[j] = ts * r[j] + tk * r[6 + j];
        for (j = 0; j < 3; j++) {
            w[j] = side * axle[j];
            w[3 + j] = k * r[3 + j] - s * roll[j];
            w[6 + j] = s * r[3 + j] + k * roll[j];
            w[9 + j] = p.pos[j] + x * r[j] + y * r[3 + j] + z * r[6 + j];
        }
        draw_mesh_draw(c->wheel, w);
    }
}

/* ---- the ghost of a training lap or a time attack ---- */
static n2d_replay *g_ghost;
static car_model g_ghost_car;
static int g_ghost_from = -1;                            /* frame of the race in which it starts; -1: not on the road */

static int ghost_pose(double frame, n2d_pose *p)
{
    if (!g_ghost || !g_live || g_ghost_from < 0 || frame < g_ghost_from || frame - g_ghost_from > g_ghost->nframes - 1)
        return 0;
    *p = pose_of(g_ghost, 0, frame - g_ghost_from);
    return 1;
}

static void draw_ghost(double frame)                     /* after the sky, so that all solid things are there */
{
    n2d_pose p;
    if (!ghost_pose(frame, &p))
        return;
    if (g_set.clearghost)                                /* its depth first: then nothing of its inside shows */
        draw_fade(0), draw_car(&g_ghost_car, g_ghost_car.body, &p), draw_fade(0.4f);
    else
        draw_fade(1);
    draw_car(&g_ghost_car, g_ghost_car.body, &p);
    draw_fade(1);
}

/* mud: the clouds a car throws up off the road stick to it (own addition, only for the picture) */
static float g_mud[64], g_mud_col[64][3];
static double g_mud_at = -1;
static int g_mud_next;
static const n2d_replay *g_mud_rep;
static double replay_time(double frame);
static int raining(void);
static double rate(void);

static double frame_at(double t)                         /* the frame of a moment of the recording's clock */
{
    int lo = 0, hi = g_rep->nframes - 1;
    if (hi < 1)
        return 0;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (replay_time(mid) <= t)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

static void gather_mud(double frame)
{
    double now = replay_time(frame);
    int i, k, n = g_rep->ncars < 64 ? g_rep->ncars : 64;
    if (g_mud_rep != g_rep || now < g_mud_at - 0.5)      /* another recording, or wound back: from the start again */
        memset(g_mud, 0, sizeof g_mud), g_mud_rep = g_rep, g_mud_next = 0;
    g_mud_at = now;
    for (; g_mud_next < g_rep->nclouds && g_rep->cloud[g_mud_next].time <= now; g_mud_next++) {
        const n2d_cloud *c = &g_rep->cloud[g_mud_next];
        float col[3], best = 1e30f, hi, lo;
        int who = -1;
        color565(c->color, col);
        hi = col[0] > col[1] ? col[0] : col[1], hi = hi > col[2] ? hi : col[2];
        lo = col[0] < col[1] ? col[0] : col[1], lo = lo < col[2] ? lo : col[2];
        if (hi - lo < 0.06f && hi > 0.5f)                /* white smoke of the tyres on the road, spray of snow: no mud */
            continue;
        for (i = 0; i < n; i++) {
            n2d_pose p = pose_at(i, now - c->time < 1 ? frame : frame_at(c->time));
            float d = 0;
            for (k = 0; k < 3; k++)
                d += (p.pos[k] - c->pos[k]) * (p.pos[k] - c->pos[k]);
            if (d < best)
                best = d, who = i;
        }
        if (who < 0 || best > 4 * g_car[who].info.radius * g_car[who].info.radius + 900)
            continue;
        for (k = 0; k < 3; k++)                          /* the first mud gives the colour, later mud shifts it slowly */
            g_mud_col[who][k] = g_mud[who] > 0 ? g_mud_col[who][k] + (col[k] * 0.8f - g_mud_col[who][k]) * 0.03f : col[k] * 0.8f;
        g_mud[who] = g_mud[who] + 0.0002f < 1 ? g_mud[who] + 0.0002f : 1;
    }
}

static void draw_cars(const draw_view *v, double frame)
{
    int i, j;
    float wet = g_set.grime && raining() ? 1.0f : 0.0f;
    if (g_rep && g_set.grime)
        gather_mud(frame);
    for (i = 0; g_rep && i < g_rep->ncars; i++) {
        car_model *c = &g_car[i];
        int inside = !g_cast && (g_view == VIEW_HOOD || g_mirror) && i == g_follow;
        n2d_pose p = pose_at(i, frame);
        float ahead = 0;
        if (!c->body || g_cast == 2 + i || (g_around && i == g_follow))
            continue;
        for (j = 0; j < 3; j++)                          /* finding the ground takes longer than all the rest */
            ahead += (p.pos[j] - v->eye[j]) * v->fwd[j];
        if (!g_cast && !g_around && ahead > -150 && ahead < 4000 && !(g_mirror && i == g_follow))
            draw_car_shadow(c, &p);
        if (!inside) {
            draw_grime(g_set.grime && i < 64 ? g_mud[i] : 0, wet, c->info.radius, g_mud_col[i < 64 ? i : 0]);
            draw_car(c, car_body(c, i, frame), &p);
        }
    }
    draw_grime(0, 0, 1, NULL);
}

/* ---- race conditions and effects (docs/renderer.md) ---- */
enum { DAY, NIGHT, RAIN, SNOW, FOG, EVENING, MORNING, RAINY_NIGHT, WEATHERS };
static const char *const weather_name[WEATHERS] = {"day", "night", "rain", "snow", "fog", "evening", "morning", "rainynight"};
static int raining(void) { return g_set.weather == RAIN || g_set.weather == RAINY_NIGHT; }
static int g_flare_tex;

static void load_weapons(void);
static void conditions(draw_view *v)                     /* 0x42ec60 and 0x40ee57 */
{
    static const float shade[WEATHERS] = {1, 0.6f, 0.35f, 0.45f, 0.2f, 1, 0.8f, 0.3f};     /* own choice: under clouds they are faint */
    static const float fog[WEATHERS] = {0, 0, 0.00015f, 0.0004f, 0.0008f, 0, 0.0002f, 0.00015f};
    static const float high[3] = {-100, 120, -60}, low[3] = {-100, 60, -60};
    static const float white[3] = {1, 1, 1}, warm[3] = {1, 186 / 255.0f, 128 / 255.0f}, dark[3] = {0.10f, 0.10f, 0.14f};
    int k, dusk = g_set.weather == EVENING || g_set.weather == MORNING;
    v->night = g_set.weather == NIGHT || g_set.weather == RAINY_NIGHT;
    v->shade = shade[g_set.weather];
    v->sun_scale = 1.25f, v->ambient = v->night ? 0.015f : 0.15f;
    memcpy(v->sun, dusk ? low : high, 12);
    if (g_level && g_level->mirrored)                    /* 0x40eede */
        v->sun[0] = -v->sun[0];
    unit(v->sun);
    memcpy(v->tint, dusk ? warm : white, 12);
    memcpy(v->sky, v->night ? dark : v->tint, 12);
    v->fog_density = fog[g_set.weather];
    for (k = 0; k < 3; k++)
        v->fog_color[k] = (v->night ? 0.03f : 0.5f) * v->tint[k];
    {                                                    /* own: how bright the open air looks, measured; not at night (lamps in tunnels) */
        static const float open[WEATHERS] = {0.20f, 0, 0.13f, 0.16f, 0.12f, 0.15f, 0.18f, 0};
        v->eye_open = g_set.eye ? open[g_set.weather] : 0;
    }
    {                                                    /* own choice, see docs/renderer.md "Air" */
        static const float shafts[WEATHERS] = {1.0f, 0, 0.15f, 0.25f, 0.5f, 1.3f, 1.1f, 0}, cones[WEATHERS] = {0, 0.30f, 0, 0, 0, 0, 0, 0.55f};
        static const float haze[WEATHERS] = {1 / 13000.0f, 0, 0, 0, 0, 1 / 9000.0f, 0, 0};
        static const float wind[WEATHERS] = {0.7f, 0.6f, 1.5f, 1.1f, 0.3f, 0.6f, 0.4f, 1.5f};
        v->grain = g_set.nature > 0, v->wind = g_set.nature ? wind[g_set.weather] : 0, v->time = (float)fmod(g_wind, 3600);
        v->air = g_set.air, v->nflashes = 0;
        v->shafts = g_set.shadows ? shafts[g_set.weather] : 0, v->cones = cones[g_set.weather], v->haze = haze[g_set.weather];
        {                                                /* light in the room: more in thick air, none at night (shafts are 0 there) */
            static const float thick[WEATHERS] = {1, 0, 1.6f, 1.3f, 3, 1.2f, 1.7f, 0};
            v->room[0] = g_set.vol ? 7.0f : 0, v->room[1] = 1.25f, v->room[2] = thick[g_set.weather];
        }
        for (k = 0; k < 3; k++)
            v->haze_color[k] = g_haze[k] * v->tint[k];
    }
}

typedef struct { draw_vertex *v; int n, cap; } quads;
static quads g_cover, g_shine, g_spark, g_lines, g_marks; /* smoke and snow; lights; sparks; rain; tyre marks */

/* four corners in order, uv of the corners u0 v0, u1 v0, u1 v1, u0 v1 */
static draw_vertex *quad(quads *q, const float p[4][3], const float uv[4], const float *color, float a, float add)
{
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    int i;
    if (q->n + 6 > q->cap) {
        int c = q->cap ? q->cap * 2 : 6144;
        draw_vertex *v = realloc(q->v, sizeof *v * (size_t)c);
        if (!v)
            return NULL;
        q->v = v, q->cap = c;
    }
    for (i = 0; i < 6; i++) {
        draw_vertex *d = &q->v[q->n++];
        int c = corner[i];
        memset(d, 0, sizeof *d);
        memcpy(d->pos, p[c], 12), memcpy(d->color, color, 12);
        d->uv[0] = uv[c == 1 || c == 2 ? 2 : 0], d->uv[1] = uv[c > 1 ? 3 : 1];
        d->a = a, d->b = add;
    }
    return &q->v[q->n - 6];
}

/* a picture facing the camera, turned by angle */
static void sprite(quads *q, const draw_view *v, const float *at, float half, float angle, const float uv[4], const float *color, float a, float add)
{
    float p[4][3], s = half * sinf(angle), c = half * cosf(angle);
    const float x[4] = {-c - s, c - s, c + s, -c + s}, y[4] = {c - s, c + s, -c + s, -c - s};
    int i, k;
    for (i = 0; i < 4; i++)
        for (k = 0; k < 3; k++)
            p[i][k] = at[k] + x[i] * v->right[k] + y[i] * v->up[k];
    quad(q, p, uv, color, a, add);
}

static float depth_of(const draw_view *v, const float *p)
{
    return (p[0] - v->eye[0]) * v->fwd[0] + (p[1] - v->eye[1]) * v->fwd[1] + (p[2] - v->eye[2]) * v->fwd[2];
}

/* a glow with a fixed size on the screen (half size in 1/1024 of the picture's width at 4:3), drawn `nearer` times
 * as far away, so that the lamp's own car does not hide it */
static void glow(const draw_view *v, const float *at, float size, const float *color, float a, float nearer)
{
    static const float uv[4] = {0.5f, 0.75f, 0.75f, 0.996f};
    float p[3], z = depth_of(v, at) * nearer;
    int k;
    for (k = 0; k < 3; k++)
        p[k] = v->eye[k] + (at[k] - v->eye[k]) * nearer;
    if (z > v->znear && a > 0)
        sprite(&g_shine, v, p, size * z * (v->tan_y / 0.75f) / 512, 0, uv, color, a > 1 ? 1 : a, 1);
}

static void car_point(const n2d_pose *p, float x, float y, float z, float *out)
{
    int k;
    for (k = 0; k < 3; k++)
        out[k] = p->pos[k] + x * p->rot[k] + y * p->rot[3 + k] + z * p->rot[6 + k];
}

static void lamps(draw_view *v, double frame)            /* headlights on the road, 0x421e00 and 0x417dc0 */
{
    int i;
    v->nlamps = 0;
    for (i = 0; v->night && g_rep && i < g_rep->ncars && v->nlamps < DRAW_LAMPS; i++) {
        n2d_pose p = pose_at(i, frame);
        if (g_car[i].info.lights[3] == 0)
            continue;
        car_point(&p, 0, g_car[i].info.radius, 0, v->lamp[v->nlamps].pos);
        memcpy(v->lamp[v->nlamps].right, p.rot, 12), memcpy(v->lamp[v->nlamps].up, p.rot + 3, 12);
        memcpy(v->lamp[v->nlamps++].fwd, p.rot + 6, 12);
    }
}

/* what shines on all around for a moment: the strongest few for this eye */
static float g_clear;                                   /* for flash: how much of it the air does not show */
static void flash(draw_view *v, const float *at, float reach, float r, float g, float b, float k)
{
    float score[DRAW_FLASHES + 1], mine, d = 0;
    int i, worst = 0;
    for (i = 0; i <= v->nflashes; i++) {
        const float *p = i < v->nflashes ? v->flash[i].pos : at, *c = v->flash[i < v->nflashes ? i : 0].color;
        d = sqrtf((p[0] - v->eye[0]) * (p[0] - v->eye[0]) + (p[1] - v->eye[1]) * (p[1] - v->eye[1]) + (p[2] - v->eye[2]) * (p[2] - v->eye[2]));
        score[i] = i < v->nflashes ? (c[0] + c[1] + c[2]) * v->flash[i].reach / (d + 100) : (r + g + b) * k * reach / (d + 100);
        worst = score[i] < score[worst] ? i : worst;
    }
    mine = score[v->nflashes];
    if (k <= 0.01f || d > 5000)
        return;
    i = v->nflashes < DRAW_FLASHES ? v->nflashes++ : worst;
    if (i == DRAW_FLASHES || (v->nflashes == DRAW_FLASHES && score[i] > mine))
        return;
    memcpy(v->flash[i].pos, at, 12), v->flash[i].reach = reach;
    v->flash[i].color[0] = r * k, v->flash[i].color[1] = g * k, v->flash[i].color[2] = b * k, v->flash[i].clear = g_clear;
}

static void flashes(draw_view *v, double frame)
{
    int f = (int)frame, i, k;
    float at[3];
    v->nflashes = 0;
    if (!v->air || !g_rep)
        return;
    for (i = 0; v->night && i < g_rep->ncars; i++) {     /* tail lights, brighter when braking */
        n2d_pose p = pose_at(i, frame);
        const float *l = g_car[i].info.lights;
        car_point(&p, 0, l[1] + g_car[i].info.radius, l[2] - 5, at);
        flash(v, at, 55, 1, 0.07f, 0.04f, p.brake >= 0.2f ? 0.8f : 0.10f);
    }
    for (i = g_rep->shot_at && f < g_rep->nframes ? g_rep->shot_at[f] : 0; g_rep->shot_at && f < g_rep->nframes && i < g_rep->shot_at[f + 1]; i++) {
        const n2d_shot *s = &g_rep->shot[i];
        const float noise = 0.75f + 0.25f * sinf((float)frame * 9 + i * 2);
        memcpy(at, s->pos, 12);
        if (s->kind == SHOT_BOOM)                        /* size: which of the 16 pictures */
            at[1] += 12, flash(v, at, 200, 1, 0.55f, 0.22f, (v->night ? 1.3f : 0.9f) * min(1, (s->size + 1) / 3) * max(0, 1 - s->size / 15));
        else if (s->kind == SHOT_ROCKET)
            flash(v, at, 90, 1, 0.6f, 0.3f, 1.1f * noise);
        else if (s->kind == SHOT_TRACER)
            flash(v, at, 45, 1, 0.8f, 0.4f, 0.6f);
        else if ((s->kind == SHOT_LIGHTNING || s->kind == SHOT_BEAM) && s->car >= 0 && s->car < g_rep->ncars) {
            n2d_pose q = pose_at(s->car, frame);
            for (k = 0; k < 3; k++)
                at[k] = q.pos[k] + 14 * q.rot[3 + k];
            if (s->kind == SHOT_LIGHTNING)
                flash(v, at, 130, 0.55f, 0.65f, 1, 1.5f * noise * (v->night ? 0.8f : 0.5f) * (s->size > 1.5f ? max(2 - s->size, 0) : min(s->size, 1)));
            else
                flash(v, at, 110, 0.5f, 0.6f, 1, 0.8f * max(min(min(2 * s->size, (10 - s->size) / 3), 1), 0));
        }
    }
}

static void street_lamps(draw_view *v, int shine)        /* shine: the glow of the bulbs; else their light on all around */
{
    static const float warm[3] = {1, 0.80f, 0.42f};
    const float k = v->night ? 1 : g_set.weather == EVENING ? 0.45f : 0;
    int i;
    for (i = 0; g_set.streetlamps && k > 0 && i < g_nstreet; i++) {
        const float *f = g_street[i].foot, *b = g_street[i].bulb;
        float x = f[0] - v->eye[0], z = f[2] - v->eye[2], d = sqrtf(x * x + z * z) + 0.001f, at[3];
        x /= d, z /= d;
        at[0] = f[0] + z * b[0] + x * b[2], at[1] = f[1] + b[1], at[2] = f[2] + z * b[2] - x * b[0];
        if (shine && d < 6000)
            glow(v, at, 6 + 6000 / (d + 150), warm, k * 0.7f, 0.985f);
        else if (!shine)
            at[1] -= 4, g_clear = 0.93f, flash(v, at, 210, warm[0], warm[1], warm[2], k * 0.75f), g_clear = 0;
    }
}

static void car_glows(const draw_view *v, double frame)
{
    static const float red[3] = {1, 0, 0}, white[3] = {1, 1, 1};
    int i, side;
    for (i = 0; g_rep && i < g_rep->ncars; i++) {
        n2d_pose p = pose_at(i, frame);
        const float *l = g_car[i].info.lights, r = g_car[i].info.radius;
        float at[3], z, t;
        for (side = -1; side < 2; side += 2) {
            if (v->night || p.brake >= 0.2f) {           /* 0x4122a0 */
                car_point(&p, side * l[0], l[1] + r, l[2], at);
                z = depth_of(v, at);
                if (z > 0 && z < 1200 && (at[0] - v->eye[0]) * p.rot[6] + (at[1] - v->eye[1]) * p.rot[7] + (at[2] - v->eye[2]) * p.rot[8] > 0)
                    glow(v, at, 32, red, (p.brake >= 0.2f ? 2.0f : 0.8f) * 50 / (z + 50), 0.97f);
            }
            if (v->night && l[3] != 0) {                 /* 0x412610 */
                car_point(&p, side * l[3], l[4] + r, l[5], at);
                z = depth_of(v, at);
                t = 1 - 0.5f * (1 + p.rot[6] * v->fwd[0] + p.rot[7] * v->fwd[1] + p.rot[8] * v->fwd[2]);
                t = (t * t * t * 0.8f + 0.2f) * 100 / (z + 100);
                if (z > 0 && z < 2400)
                    glow(v, at, 160, white, t, 1 / 1.2f), glow(v, at, 64, white, 2 * t, 1 / 1.1f);
            }
        }
    }
}

static void tyre_marks(const draw_view *v, double now)
{
    static const float uv[4] = {0.28f, 0.004f, 0.28f, 0.004f}, black[3] = {0};
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    int i, k;
    for (i = 0; g_rep && i < g_rep->nskids && g_rep->skid[i].time <= now; i++) {
        const n2d_skid *s = &g_rep->skid[i];
        float p[4][3], d = 0;
        draw_vertex *q;
        for (k = 0; k < 3; k++)
            d += (s->p[0][k] - v->eye[k]) * (s->p[0][k] - v->eye[k]);
        if (d > 3000.0f * 3000.0f)
            continue;
        memcpy(p, s->p, sizeof p);
        for (k = 0; k < 4; k++)
            p[k][1] += 0.06f + 0.0004f * sqrtf(d);       /* keeps clear of the road far away */
        if ((q = quad(&g_marks, p, uv, black, 0, 0)) != NULL)
            for (k = 0; k < 6; k++)
                q[k].b = 0.75f * s->dark[corner[k]];
    }
}

static const draw_view *g_sort_view;
static int far_first(const void *a, const void *b)
{
    const n2d_cloud *const *x = a, *const *y = b;
    float p = depth_of(g_sort_view, (*x)->pos), q = depth_of(g_sort_view, (*y)->pos);
    return (p < q) - (p > q);
}

/* spray behind the wheels on a wet road (own addition): puffs left every SPRAY_STEP seconds where the tyre touched
 * the road, rising and growing; nothing is kept, every picture finds them again from the recorded way */
enum { SPRAY_PUFFS = 20, SPRAY_MAX = 64 * 4 * SPRAY_PUFFS };
#define SPRAY_STEP 0.05
static n2d_cloud g_spray[SPRAY_MAX];
static float g_spray_a[SPRAY_MAX];

/* which wheels touch a wet road at that step: not in the air, not under a roof (tunnels); kept for the steps still seen */
static int wet_wheels(int car, long step, const n2d_pose *b, float W)
{
    static struct { long step; int car, wheels; } seen[64 * SPRAY_PUFFS * 2];
    unsigned h = (unsigned)(step * 64 + car) % (unsigned)(sizeof seen / sizeof *seen);
    const car_model *c = &g_car[car];
    int faces[512], n = 0, i, k, q, wheels = 0;
    float reach = c->front - c->back + 2 * W;
    if (seen[h].step == step + 1 && seen[h].car == car)  /* step + 1: 0 means empty */
        return seen[h].wheels;
    for (i = 0; i < g_level->nfaces && n < 512; i++) {
        const n2d_poly *f = &g_level->face[i];
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f, y0 = 1e9f;
        if (fabsf(f->normal[1]) < 0.2f)
            continue;
        for (k = 0; k < f->n; k++) {
            const float *a = g_level->vert[f->c[k].vert].pos;
            x0 = fminf(x0, a[0]), x1 = fmaxf(x1, a[0]), z0 = fminf(z0, a[2]), z1 = fmaxf(z1, a[2]), y0 = fminf(y0, a[1]);
        }
        if (x0 < b->pos[0] + reach && x1 > b->pos[0] - reach && z0 < b->pos[2] + reach && z1 > b->pos[2] - reach && y0 < b->pos[1] + 400)
            faces[n++] = i;
    }
    for (q = 0; q < 4; q++) {
        float side = q & 1 ? 1.0f : -1.0f, x = side * (q < 2 ? c->info.track_front : c->info.track_rear), z = q < 2 ? c->info.z_front : c->info.z_rear, at[3], under, over = 1e30f;
        for (k = 0; k < 3; k++)
            at[k] = b->pos[k] + x * b->rot[k] + z * b->rot[6 + k];
        under = ground_y(faces, n, at[0], at[1] + 0.5f * W, at[2], -1e30f);
        for (i = 0; i < n; i++) {                        /* a roof: faces that look down, above the wheel */
            const n2d_poly *p = &g_level->face[faces[i]];
            const float *a = g_level->vert[p->c[0].vert].pos;
            int t;
            if (p->normal[1] > -0.2f)
                continue;
            for (t = 2; t < p->n; t++) {
                const float *e = g_level->vert[p->c[t - 1].vert].pos, *g = g_level->vert[p->c[t].vert].pos;
                float d = (e[0] - a[0]) * (g[2] - a[2]) - (g[0] - a[0]) * (e[2] - a[2]), u, w2, y;
                if (fabsf(d) < 1e-6f)
                    continue;
                u = ((at[0] - a[0]) * (g[2] - a[2]) - (g[0] - a[0]) * (at[2] - a[2])) / d;
                w2 = ((e[0] - a[0]) * (at[2] - a[2]) - (at[0] - a[0]) * (e[2] - a[2])) / d;
                if (u < 0 || w2 < 0 || u + w2 > 1)
                    continue;
                y = a[1] + u * (e[1] - a[1]) + w2 * (g[1] - a[1]);
                if (y > at[1] && y < over)
                    over = y;
            }
        }
        if (at[1] - under < 0.4f * W && over > at[1] + 400)
            wheels |= 1 << q;
    }
    seen[h].step = step + 1, seen[h].car = car, seen[h].wheels = wheels;
    return wheels;
}

static int make_spray(const draw_view *v, double frame, double now)
{
    int i, q, k, j, n = 0;
    double first = floor(now / SPRAY_STEP);
    if (!g_set.spray || !raining() || !g_rep)
        return 0;
    for (i = 0; i < g_rep->ncars && i < 64; i++) {
        const car_model *c = &g_car[i];
        float W = c->wide > 1 ? c->wide : 8, ahead = 0;          /* half the car's width */
        n2d_pose now_p = pose_at(i, frame);
        if (!c->body)
            continue;
        for (j = 0; j < 3; j++)
            ahead += (now_p.pos[j] - v->eye[j]) * v->fwd[j];
        if (ahead < -10 * W || ahead > 3000)
            continue;
        for (k = 0; k < SPRAY_PUFFS; k++) {
            double born = (first - k) * SPRAY_STEP, age = now - born, at = frame - age * rate();
            n2d_pose a, b;
            float vel[3], speed = 0, strong;
            int touch;
            if (at < 1)
                break;
            a = pose_at(i, at - 1), b = pose_at(i, at);
            for (j = 0; j < 3; j++)
                vel[j] = (b.pos[j] - a.pos[j]) * (float)rate(), speed += vel[j] * vel[j];
            speed = sqrtf(speed);
            strong = (speed - 80) / 420;
            if (speed > 2500 || strong <= 0)
                continue;
            strong = strong > 1 ? 1 : strong;
            touch = wet_wheels(i, (long)(first - k), &b, W);
            for (q = 0; q < 4; q++) {
                n2d_cloud *s = &g_spray[n];
                if (!(touch >> q & 1))
                    continue;
                float side = q & 1 ? 1.0f : -1.0f, x = side * (q < 2 ? c->info.track_front : c->info.track_rear), z = q < 2 ? c->info.z_front : c->info.z_rear;
                float life = 0.5f + 0.5f * strong;
                if (age >= life)
                    continue;
                for (j = 0; j < 3; j++) {                /* where the tyre touched; the water keeps a fifth of the car's speed and goes up and out */
                    s->pos[j] = b.pos[j] + x * b.rot[j] + z * b.rot[6 + j] + 0.15f * W * b.rot[3 + j];
                    s->vel[j] = 0.25f * vel[j] + side * 2.0f * W * b.rot[j] + 5.0f * W * b.rot[3 + j];
                }
                s->time = (float)born, s->life = life, s->angle = (float)(born * 7.3 + q * 1.7), s->spin = 0.6f;
                s->size = W * (q < 2 ? 0.35f : 0.5f) * (0.5f + 0.5f * strong);
                s->color = 0xc638;                       /* light grey */
                g_spray_a[n++] = (q < 2 ? 0.25f : 0.4f) * strong;
            }
        }
    }
    return n;
}

static void clouds_and_sparks(const draw_view *v, double frame, double now)
{
    static const float puff[4] = {0.0f, 0.5f, 0.1836f, 0.6836f}, star[4] = {0.0469f, 0.75f, 0.1875f, 0.8906f};
    static const n2d_cloud *live[1024 + SPRAY_MAX];
    int i, k, f, n = 0, wet = make_spray(v, frame, now);
    float dim = v->night ? 0.12f : 1;
    for (i = 0; i < g_rep->nclouds && n < 1024 && g_rep->cloud[i].time <= now; i++)
        if (g_rep->cloud[i].time + g_rep->cloud[i].life > now)
            live[n++] = &g_rep->cloud[i];
    for (i = 0; i < wet; i++)
        live[n++] = &g_spray[i];
    g_sort_view = v;
    qsort((void *)live, (size_t)n, sizeof *live, far_first);
    for (i = 0; i < n; i++) {                            /* path 0x4413b0, look 0x4115e0 */
        const n2d_cloud *c = live[i];
        float age = (float)(now - c->time), left = 1 - age / c->life, s = 0.5f * logf(age + 1), p[3], col[3];
        for (k = 0; k < 3; k++)
            p[k] = c->pos[k] + s * (c->vel[k] + (k == 1 ? 3 * age : 0));
        color565(c->color, col);
        for (k = 0; k < 3; k++)
            col[k] *= dim;
        if (c >= g_spray && c < g_spray + SPRAY_MAX)    /* spray: faint, and only in its first moments fully */
            left = g_spray_a[c - g_spray] * sqrtf(1 - age / c->life);
        if (depth_of(v, p) > v->znear)
            sprite(&g_cover, v, p, c->size / (0.2f + 0.8f * (c >= g_spray && c < g_spray + SPRAY_MAX ? 1 - age / c->life : left)), c->angle + age * c->spin, puff, col, left, 0);
    }
    for (i = 0; i < g_cover.n; i++)                      /* smoke: soft edges on the ground */
        g_cover.v[i].light = 2;
    f = (int)frame < g_rep->nframes ? (int)frame : g_rep->nframes - 1;
    for (i = g_rep->spark_at[f]; i < g_rep->spark_at[f + 1]; i++) {         /* 0x4111c0: a star with a tail */
        const n2d_spark *s = &g_rep->spark[i];
        static const float white[3] = {1, 1, 1};
        float p[3], size = s->size, a = s->alpha;
        int t;
        for (t = 0; t < 8; t++, a *= 0.9f) {
            for (k = 0; k < 3; k++)
                p[k] = s->pos[k] + (s->prev[k] - s->pos[k]) * t * 0.125f;
            if (depth_of(v, p) > v->znear)
                sprite(&g_spark, v, p, t ? size * 0.4f : size, 0, star, white, a, 1);
        }
    }
}

/* ---- weapons: 0x411a10 .. 0x411bd0, 0x411680, 0x4116e0, 0x4117f0 ---- */
static quads g_floor, g_bolt, g_fire;                    /* nails; lightning; explosions */
static int g_bolt_tex = -1, g_fire_tex = -1, g_icon_tex = -1;
static n2d_mesh *g_shape[SHOTS];                         /* what is drawn as light or as a stain */
static draw_mesh *g_solid[SHOTS];

/* N1's ball bearings as steel balls lying still: where they lie and how big they are is read from N1's flat patch
 * (Objects\kucheln.TBO, its picture on TXPAGES\sprites.tga): each bright spot of the picture is a ball, a larger spot
 * several. Rows of the mesh: x across the way it was dropped, y up, z along. NULL = no N1 folder. */
#define BALL_MAX 400
static draw_mesh *n1_balls(void)
{
    enum { RING = 8, BANDS = 5 };                        /* a ball: 8 around, 5 from bottom to top */
    float t[15 * 16], m[6], ball[BALL_MAX][3];
    int n = n1_object("kucheln", t, 16), nb = 0, x, y, k, j, x0, x1, y0, y1, *stack = NULL, *pix = NULL;
    char path[300];
    uint8_t *b, *seen = NULL;
    size_t size;
    n2d_image im;
    draw_mesh *mesh = NULL;
    snprintf(path, sizeof path, "%s\\TXPAGES\\sprites.tga", n1_dir());
    if (n <= 0 || (b = n2d_load_file(path, &size)) == NULL)
        return NULL;
    if (!n2d_tga(b, size, &im)) {
        free(b);
        return NULL;
    }
    free(b);
    {                                                    /* picture to patch: x and z linear in u and v (one triangle) */
        double u[3], v[3], det;
        for (j = 0; j < 3; j++)
            u[j] = t[5 * j + 3] * im.w, v[j] = t[5 * j + 4] * im.h;
        det = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
        if (fabs(det) < 1e-6) {
            free(im.rgba);
            return NULL;
        }
        for (k = 0; k < 2; k++) {                        /* k 0: x, 1: z */
            double q0 = t[k * 2], q1 = t[5 + k * 2], q2 = t[10 + k * 2];
            m[3 * k] = (float)(((q1 - q0) * (v[2] - v[0]) - (q2 - q0) * (v[1] - v[0])) / det);
            m[3 * k + 1] = (float)(((u[1] - u[0]) * (q2 - q0) - (u[2] - u[0]) * (q1 - q0)) / det);
            m[3 * k + 2] = (float)(q0 - m[3 * k] * u[0] - m[3 * k + 1] * v[0]);
        }
    }
    x0 = y0 = 1 << 20, x1 = y1 = -1;
    for (j = 0; j < 3 * n; j++) {
        int u = (int)(t[5 * j + 3] * im.w), v = (int)(t[5 * j + 4] * im.h);
        x0 = min(x0, u), x1 = max(x1, u), y0 = min(y0, v), y1 = max(y1, v);
    }
    x0 = max(x0, 0), y0 = max(y0, 0), x1 = min(x1, im.w - 1), y1 = min(y1, im.h - 1);
    if (x1 > x0 && y1 > y0)
        seen = calloc((size_t)im.w * im.h, 1), stack = malloc(sizeof *stack * (size_t)im.w * im.h), pix = malloc(sizeof *pix * (size_t)im.w * im.h);
#define BRIGHT(px, py) (im.rgba[((size_t)(py) * im.w + (px)) * 4] + im.rgba[((size_t)(py) * im.w + (px)) * 4 + 1] + im.rgba[((size_t)(py) * im.w + (px)) * 4 + 2] > 90)
    for (y = y0; seen && stack && pix && y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            int top = 0, np = 0, parts, i;
            if (seen[(size_t)y * im.w + x] || !BRIGHT(x, y))
                continue;
            seen[(size_t)y * im.w + x] = 1, stack[top++] = y * im.w + x;
            while (top) {                                /* the spot */
                int at = stack[--top], ax = at % im.w, ay = at / im.w, d;
                pix[np++] = at;
                for (d = 0; d < 4; d++) {
                    int cx = ax + (d == 0) - (d == 1), cy = ay + (d == 2) - (d == 3);
                    if (cx >= x0 && cx <= x1 && cy >= y0 && cy <= y1 && !seen[(size_t)cy * im.w + cx] && BRIGHT(cx, cy))
                        seen[(size_t)cy * im.w + cx] = 1, stack[top++] = cy * im.w + cx;
                }
            }
            if (np < 2)
                continue;
            parts = max(1, (np + 5) / 10);               /* a ball is 5 to 12 pixels */
            {                                            /* several: along the spot's longer side, in equal shares */
                int sx0 = 1 << 20, sx1 = -1, sy0 = 1 << 20, sy1 = -1, wide, a2, b2;
                for (i = 0; i < np; i++)
                    sx0 = min(sx0, pix[i] % im.w), sx1 = max(sx1, pix[i] % im.w), sy0 = min(sy0, pix[i] / im.w), sy1 = max(sy1, pix[i] / im.w);
                wide = sx1 - sx0 >= sy1 - sy0;
                for (a2 = 1; a2 < np; a2++)              /* sorted along that side */
                    for (b2 = a2; b2 > 0 && (wide ? pix[b2 - 1] % im.w > pix[b2] % im.w : pix[b2 - 1] / im.w > pix[b2] / im.w); b2--) {
                        int sw = pix[b2]; pix[b2] = pix[b2 - 1], pix[b2 - 1] = sw;
                    }
                for (k = 0; k < parts && nb < BALL_MAX; k++) {
                    double su = 0, sv = 0;
                    int from = np * k / parts, to = np * (k + 1) / parts;
                    for (i = from; i < to; i++)
                        su += pix[i] % im.w + 0.5, sv += pix[i] / im.w + 0.5;
                    su /= to - from, sv /= to - from;
                    ball[nb][0] = (float)(m[0] * su + m[1] * sv + m[2]), ball[nb][1] = (float)(m[3] * su + m[4] * sv + m[5]);
                    ball[nb++][2] = 0.5f * sqrtf((float)(to - from) / 3.1416f) * sqrtf(m[0] * m[0] + m[1] * m[1]) * 2;      /* radius */
                }
            }
        }
#undef BRIGHT
    free(seen), free(stack), free(pix), free(im.rgba);
    if (nb > 0) {
        int per = RING * (BANDS - 1) * 6, i;
        draw_vertex *dv = calloc((size_t)nb * per, sizeof *dv), *o = dv;
        draw_part part;
        for (i = 0; dv && i < nb; i++)
            for (y = 0; y < BANDS - 1; y++)
                for (x = 0; x < RING; x++) {
                    static const int quad[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
                    for (k = 0; k < 6; k++, o++) {
                        float lat = 3.1416f * ((float)(y + quad[k][1]) / (BANDS - 1) - 0.5f), lon = 6.2832f * (float)(x + quad[k][0]) / RING;
                        float nx = cosf(lat) * cosf(lon), ny = sinf(lat), nz = cosf(lat) * sinf(lon), r = 0.7f * ball[i][2];      /* the spot has its shade around */
                        o->pos[0] = ball[i][0] + r * nx, o->pos[1] = r + r * ny, o->pos[2] = ball[i][1] + r * nz;
                        o->normal[0] = nx, o->normal[1] = ny, o->normal[2] = nz;
                        o->color[0] = 0.82f, o->color[1] = 0.84f, o->color[2] = 0.88f;
                        o->a = 0.7f, o->b = 0.3f, o->light = 1;
                        o->kind = (float)DRAW_SMOOTH, o->shine = (float)SHINE_GLOSS;
                    }
                }
        part.tex = -1, part.first = 0, part.count = nb * per;
        if (dv)
            mesh = draw_mesh_new(dv, nb * per, &part, 1);
        free(dv);
    }
    return mesh;
}

static void load_weapons(void)
{
    static const char *const name[SHOTS] = {"oelfleck", "nagfleck", "shot", "rakete1", "mine1", "granate1", NULL, "brutz", "bcoll", NULL};
    int i;
    for (i = 0; i < SHOTS; i++) {
        char path[60];
        tris t = {0};
        if (!name[i])
            continue;
        snprintf(path, sizeof path, "Div\\Objects\\%s.OIF", name[i]);
        if ((g_shape[i] = n2d_mesh_load(path)) == NULL || i < SHOT_ROCKET || i > SHOT_GRENADE)
            continue;
        add_mesh(&t, g_shape[i], "Div", NULL, NULL, MESH_OBJECT, -1, NULL);
        g_solid[i] = tris_mesh(&t);
    }
    if (n1_dir()[0])
        g_solid[SHOT_BALLS] = n1_balls();
    g_bolt_tex = texture_as("Div", "brutz_", 1), g_fire_tex = texture_as("Div", "xplani1", 1), g_icon_tex = texture_as("Div", "tuni", 1);
}

/* a mesh as see-through triangles */
static void ghost(quads *q, const n2d_mesh *m, const float *at, const float *rot, float scale, const float *color, float a, float add)
{
    static const float none[4][3], uv[4];
    int i, k, j, c;
    for (i = 0; m && i < m->npolys; i++) {
        const n2d_poly *p = &m->poly[i];
        for (c = 2; c < p->n; c += 2) {
            const int corner[6] = {0, c - 1, c, 0, c, c + 1 < p->n ? c + 1 : c};
            draw_vertex *d = quad(q, none, uv, color, a, add);
            for (k = 0; d && k < 6; k++, d++) {
                const n2d_corner *w = &p->c[corner[k]];
                const float *s = m->pos[w->vert];
                for (j = 0; j < 3; j++)
                    d->pos[j] = at[j] + scale * (s[0] * rot[j] + s[1] * rot[3 + j] + s[2] * rot[6 + j]);
                d->uv[0] = w->u, d->uv[1] = w->v;
            }
        }
    }
}

/* N1's weapons sound as in N1 (an own addition, like the weapons): NAGEL.WAV where ball bearings fall (seen in the recorded
 * shots, so replays have it too), LPMODUL.WAV where the deflector turns a car (only while driving: not recorded) */
static void n1_noises(double frame, int live)
{
    static int last = -1, left[16], drop = -2, glance = -2;
    static const float still[3];
    int f = (int)frame, i, j, c, v;
    if (!n1_dir()[0] || !g_rep || !g_rep->shot_at || f >= g_rep->nframes || f == last)
        return;
    if (drop == -2)
        drop = audio_load("N1\\sounds\\NAGEL.WAV"), glance = audio_load("N1\\sounds\\LPMODUL.WAV");
    for (i = g_rep->shot_at[f]; drop >= 0 && last >= 0 && last < f && f - last < 30 && i < g_rep->shot_at[f + 1]; i++) {
        const n2d_shot *s = &g_rep->shot[i];
        int was = 0;
        for (j = g_rep->shot_at[last]; s->kind == SHOT_BALLS && j < g_rep->shot_at[last + 1] && !was; j++)
            was = g_rep->shot[j].kind == SHOT_BALLS && g_rep->shot[j].slot == s->slot;
        if (s->kind == SHOT_BALLS && !was && (v = audio_play(drop, 0, AUDIO_PLACED, 1)) >= 0)
            audio_place(v, s->pos, still), audio_range(v, 30);
    }
    for (c = 0; c < g_rep->ncars && c < 16; c++) {
        int n = live ? n1arms_deflector(c) : 0;
        if (live && last >= 0 && last < f && n < left[c] && glance >= 0 && (v = audio_play(glance, 0, AUDIO_PLACED, 1)) >= 0)
            audio_place(v, g_rep->pose[(size_t)f * g_rep->ncars + c].pos, still), audio_range(v, 30);
        left[c] = n;
    }
    last = f;
}

static void shots(const draw_view *v, double frame, int solid)       /* the solid ones with the cars, the others later */
{
    static const float white[3] = {1, 1, 1}, yellow[3] = {1, 0.88f, 0.2f}, blue[3] = {0.25f, 0.45f, 1}, black[3];
    int f = (int)frame, i, j, k;
    float t = (float)(frame - f), dim = v->night ? 0.12f : 1;
    if (!g_rep || !g_rep->shot_at || f >= g_rep->nframes)
        return;
    for (i = g_rep->shot_at[f]; i < g_rep->shot_at[f + 1]; i++) {
        const n2d_shot *s = &g_rep->shot[i], *n = NULL;
        float p[3], w[12], d2 = 0, grow;
        if ((s->kind >= SHOT_ROCKET && s->kind <= SHOT_GRENADE || (s->kind == SHOT_BALLS && g_solid[SHOT_BALLS])) != solid)
            continue;
        memcpy(p, s->pos, 12);
        for (j = g_rep->shot_at[f + 1]; f + 1 < g_rep->nframes && j < g_rep->shot_at[f + 2] && !n; j++)
            n = g_rep->shot[j].kind == s->kind && g_rep->shot[j].slot == s->slot ? &g_rep->shot[j] : NULL;
        for (k = 0; k < 3; k++)
            d2 += n ? (n->pos[k] - s->pos[k]) * (n->pos[k] - s->pos[k]) : 0;
        for (k = 0; n && d2 < 50 * 50 && k < 3; k++)     /* else the place was used again */
            p[k] += (n->pos[k] - s->pos[k]) * t;
        if (solid && g_solid[s->kind]) {
            memcpy(w, s->rot, 36), memcpy(w + 9, p, 12);
            if (s->kind == SHOT_BALLS && g_cast)          /* flat on the road: no shadow */
                continue;
            if (s->kind == SHOT_BALLS)                   /* smaller at the end */
                for (k = 0; k < 9; k++)
                    w[k] *= s->size;
            draw_mesh_draw(g_solid[s->kind], w);
        }
        switch (s->kind) {
        case SHOT_OIL: case SHOT_NAILS:                  /* lies a little above the road */
            for (d2 = 0, k = 0; k < 3; k++)
                d2 += (p[k] - v->eye[k]) * (p[k] - v->eye[k]);
            p[1] += 0.1f + 0.0004f * sqrtf(d2), grow = min(s->size + 0.2f, 1);
            if (s->kind == SHOT_NAILS) {
                const float grey[3] = {dim, dim, dim};
                ghost(&g_floor, g_shape[SHOT_NAILS], p, s->rot, grow, grey, 1, 0);
            } else {
                ghost(&g_marks, g_shape[SHOT_OIL], p, s->rot, grow, black, 0, 0.85f);
            }
            break;
        case SHOT_TRACER: ghost(&g_shine, g_shape[SHOT_TRACER], p, s->rot, 1, white, 1, 1); break;
        case SHOT_BALLS: {                               /* without N1's own patch: the nails' patch twice, turned, steel */
            if (g_solid[SHOT_BALLS])
                break;
            const float steel[3] = {0.45f * dim, 0.5f * dim, 0.58f * dim}, turn[9] = {0, 0, 1, 0, 1, 0, -1, 0, 0};
            p[1] += 0.12f;
            ghost(&g_floor, g_shape[SHOT_NAILS], p, s->rot, s->size * 1.4f, steel, 1, 0.12f);
            ghost(&g_floor, g_shape[SHOT_NAILS], p, turn, s->size * 1.1f, steel, 1, 0.12f);
            break;
        }
        case SHOT_BOOM: {                                /* 16 pictures, blended; half size 50 */
            int a, c;
            float z = depth_of(v, p), nearer = z > 90 ? 1 - 45 / z : 0.5f;       /* nearer and smaller: the ground does not cut it */
            for (k = 0; k < 3; k++)
                p[k] = v->eye[k] + (p[k] - v->eye[k]) * nearer;
            for (a = 0; a < 2; a++) {
                float uv[4], part = s->size - floorf(s->size);
                c = (int)s->size + a;
                if (c > 15)
                    break;
                uv[0] = (c & 3) / 4.0f + 0.002f, uv[1] = (c >> 2) / 4.0f + 0.002f, uv[2] = uv[0] + 0.246f, uv[3] = uv[1] + 0.246f;
                if (z > v->znear)
                    sprite(&g_fire, v, p, 50 * nearer, 0, uv, white, a ? part : 1 - part, 1);
            }
            break;
        }
        case SHOT_LIGHTNING:
            if (s->car >= 0 && s->car < g_rep->ncars && !(s->car == g_follow && g_view == VIEW_HOOD)) {
                const car_model *c = &g_car[s->car];
                n2d_pose q = pose_at(s->car, frame);
                car_point(&q, 0, c->info.radius, 0, p);
                ghost(&g_bolt, g_shape[SHOT_LIGHTNING], p, s->rot, max(c->front, -c->back) * 1.05f / 64, white, s->size > 1.5f ? 2 - s->size : min(s->size, 1), 1);
            }
            break;
        case SHOT_BEAM: {                                /* two of them, turning against each other */
            float fade = min(min(2 * s->size, (10 - s->size) / 3), 1);
            if (s->car >= 0 && s->car < g_rep->ncars) {
                n2d_pose q = pose_at(s->car, frame);
                for (k = 0; k < 3; k++)
                    p[k] += q.pos[k];
            }
            for (j = 0; j < 2 && fade > 0; j++) {
                float a = s->size * (j ? -0.03f : 0.04f), r[9] = {cosf(a), 0, -sinf(a), 0, 1, 0, sinf(a), 0, cosf(a)};
                ghost(&g_lines, g_shape[SHOT_BEAM], p, r, s->size * 16 / 45.5f, j ? blue : yellow, 0.39f * fade * (j ? 0.9f : 0.6f), 1);
            }
            break;
        }
        }
    }
}

/* rain 0x412f20: streaks of 8 units along the way the drops move past the camera; snow 0x413120: flakes.
 * Own drops in a box that moves with the eye, more of them than the original's 256 */
static void fall(const draw_view *v, double now, const float *speed)
{
    static const float flake[2][4] = {{0.1914f, 0.5f, 0.375f, 0.6836f}, {0.3828f, 0.5078f, 0.5664f, 0.6914f}}, plain[4] = {0};
    static const float grey[3] = {0.75f, 0.78f, 0.82f}, white[3] = {1, 1, 1};
    const int rain = raining(), count = rain ? 2500 : 4000;
    const float box = rain ? 240.0f : 300.0f, down = rain ? 220.0f : 22.0f, dim = v->night ? 0.2f : 1;
    float dir[3] = {-speed[0], -speed[1] - down, -speed[2]};
    uint32_t seed = 12345;
    const int lines = g_lines.n, flakes = g_cover.n;
    int i, k;
    unit(dir);
    for (i = 0; i < count; i++) {
        float p[3], d, t = (float)fmod(now, 1000), side[3], q[4][3], to[3];
        for (k = 0; k < 3; k++) {
            float r;
            seed = seed * 1664525u + 1013904223u;
            r = (seed >> 8) / 16777216.0f * box;
            r += k == 1 ? -down * t : rain ? 0 : 5 * sinf(t * 1.3f + i + 2 * k);
            r -= v->eye[k] + v->fwd[k] * box * 0.4f;
            p[k] = v->eye[k] + v->fwd[k] * box * 0.4f + (r - box * floorf(r / box)) - box / 2;
        }
        d = depth_of(v, p);
        if (d < 6)
            continue;
        if (!rain) {
            sprite(&g_cover, v, p, 0.8f, t + i, flake[i & 1], white, 0.8f * dim * fminf(1, 2 - 2 * d / box), 0);
            continue;
        }
        for (k = 0; k < 3; k++)
            to[k] = p[k] - v->eye[k];
        cross(dir, to, side);
        unit(side);
        for (k = 0; k < 3; k++) {
            float w = side[k] * (0.05f + 0.0006f * d);
            q[0][k] = p[k] - w, q[1][k] = p[k] + w, q[2][k] = q[1][k] + 8 * dir[k], q[3][k] = q[0][k] + 8 * dir[k];
        }
        quad(&g_lines, q, plain, grey, 0.35f * dim * fminf(1, 2 - 2 * d / box), 0);
    }
    for (i = lines; i < g_lines.n; i++)                  /* none of it under a roof */
        g_lines.v[i].light = 1;
    for (i = flakes; i < g_cover.n; i++)
        g_cover.v[i].light = 1;
}

static void sun_star(const draw_view *v)                 /* 0x411e60, only the star; hidden by the depth test */
{
    static const float uv[4] = {0, 0.5f, 0.498f, 0.998f};
    float p[3];
    int k;
    if (v->night || v->fog_density > 0)
        return;
    for (k = 0; k < 3; k++)
        p[k] = v->eye[k] + v->sun[k] * 30000;
    if (depth_of(v, p) > 0)
        sprite(&g_shine, v, p, 7000, 0, uv, v->tint, 0.8f, 1);
}

/* reflections in the lens between the sun and the middle of the picture, table 0x46c020: place (0 = sun, 1 = middle), strength,
 * half size in 1/1024 of the width at 4:3, part of the picture, colour; the first one is the star above */
static void lens(const draw_view *v)
{
    static const struct { float at, k, size; int part; float color[3]; } ring[9] = {
        {2.9f, 1, 336, 1, {1, 1, 1}}, {-0.4f, 0.12f, 160, 3, {1, 1, 1}}, {1.9f, 0.15f, 48, 4, {1, 0.5f, 0}}, {0.45f, 0.1f, 48, 3, {0, 0, 1}},
        {0.4f, 0.15f, 30, 3, {0, 0.1f, 1}}, {1.2f, 0.3f, 42, 2, {0, 1, 0.5f}}, {0.7f, 1, 8, 5, {0, 1, 0.7f}}, {0.3f, 1, 6, 5, {1, 1, 1}},
        {1.6f, 1, 10, 5, {1, 0.9f, 0.2f}}};
    static const float part[6][4] = {{0, 0.5f, 0.4961f, 0.9961f}, {0.5f, 0, 0.9961f, 0.4961f}, {0.75f, 0.75f, 0.9961f, 0.9961f},
        {0.5f, 0.5f, 0.7461f, 0.7461f}, {0.75f, 0.5f, 0.9961f, 0.7461f}, {0.5f, 0.75f, 0.75f, 0.9961f}};
    static const int corner[6] = {0, 1, 2, 0, 2, 3};
    draw_vertex q[54];
    float p[3], x = 0, y = 0, z, wide = (float)g_w / g_h;
    int i, k, n = 0;
    if (!g_set.flares || g_mirror || v->night || v->fog_density > 0)
        return;
    for (k = 0; k < 3; k++)
        p[k] = v->eye[k] + v->sun[k] * 30000, x += v->sun[k] * v->right[k], y += v->sun[k] * v->up[k];
    if ((z = depth_of(v, p) / 30000) < 0.05f)
        return;
    x /= z * v->tan_y * wide, y /= z * v->tan_y;
    if (fabsf(x) > 1 || fabsf(y) > 1)
        return;
    memset(q, 0, sizeof q);
    for (i = 0; i < 9; i++) {
        const float h = ring[i].size * 8 / 3 / 1024, *u = part[ring[i].part];
        for (k = 0; k < 6; k++, n++) {
            int c = corner[k], r = c == 1 || c == 2, low = c > 1;
            q[n].pos[0] = x * (1 - ring[i].at) + (r ? h : -h) / wide, q[n].pos[1] = y * (1 - ring[i].at) + (low ? -h : h);
            q[n].uv[0] = u[r ? 2 : 0], q[n].uv[1] = u[low ? 3 : 1], q[n].a = ring[i].k;
            memcpy(q[n].color, ring[i].color, 12);
        }
    }
    draw_lens(v, p, q, n, g_flare_tex);
}

/* ---- camera ---- */
static double g_ride;                                    /* road point of the camera ride */
static const int start_point = 8;                        /* where the shown car stands */
static float g_free[3], g_yaw, g_pitch;
static float g_behind[3];                                /* direction the camera looks along in a race, follows the car softly */

static double rate(void) { return g_rep && g_rep->rate ? g_rep->rate : 15; }
static double replay_time(double frame)                  /* seconds on the recording's clock */
{
    int i = (int)frame;
    if (!g_rep || !g_rep->nskids + !g_rep->nclouds + !g_rep->ncuts == 3)
        return frame / rate();
    i = i < g_rep->nframes ? i : g_rep->nframes - 1;
    return (g_rep->tick[i] + (frame - i)) / rate();
}

static void look(draw_view *v, const float *fwd)
{
    static const float up[3] = {0, 1, 0};
    memcpy(v->fwd, fwd, 12);
    unit(v->fwd);
    cross(up, v->fwd, v->right);
    unit(v->right);
    cross(v->fwd, v->right, v->up);
}

static void road_at(double t, float *out)
{
    int a = (int)t % g_level->nroad, b = (a + 1) % g_level->nroad, k;
    float w = (float)(t - floor(t));
    for (k = 0; k < 3; k++)
        out[k] = g_level->road[a].pos[k] + (g_level->road[b].pos[k] - g_level->road[a].pos[k]) * w;
}

static int g_kept;                                       /* the face that held the eye last, -1 = none */

static float through(const float *from, const float *d, const float *a, const float *b, const float *c)     /* 0..1 along d, 2 = past the triangle */
{
    float e[3], f[3], p[3], q[3], s[3], det, u, w, t;
    int k;
    for (k = 0; k < 3; k++)
        e[k] = b[k] - a[k], f[k] = c[k] - a[k], s[k] = from[k] - a[k];
    cross(d, f, p), cross(s, e, q);
    det = e[0] * p[0] + e[1] * p[1] + e[2] * p[2];
    if (fabsf(det) < 1e-6f)
        return 2;
    u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) / det, w = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
    t = (f[0] * q[0] + f[1] * q[1] + f[2] * q[2]) / det;
    return u >= 0 && w >= 0 && u + w <= 1 && t > 0 && t < 1 ? t : 2;
}

/* N.I.C.E. 1 leaves rock standing across the road where a tunnel ends, unseen from inside; its cars drive through. Does the
 * way the car has come along the road lead through this triangle? */
static int in_the_way(const float *at, const float *a, const float *b, const float *c)
{
    int i, k, m, high, near_by = 0, n = g_level->nroad;
    float least = 1e30f, side = 0, up = 0;
    for (i = 0; i < n; i++) {
        const float *r = g_level->road[i].pos;
        float l = (r[0] - at[0]) * (r[0] - at[0]) + (r[1] - at[1]) * (r[1] - at[1]) + (r[2] - at[2]) * (r[2] - at[2]);
        if (l < least)
            least = l, near_by = i;
    }
    for (k = 0; k < 3; k++)
        side += (at[k] - g_level->road[near_by].pos[k]) * g_level->road[near_by].mat[k], up += (at[k] - g_level->road[near_by].pos[k]) * g_level->road[near_by].mat[3 + k];
    if (fabsf(side) > 90 || up < -10 || up > 60)         /* beside the road, or in the air */
        return 0;
    for (high = 12; high <= 28; high += 16) {
        float from[3], d[3];
        for (k = 0; k < 3; k++)
            from[k] = at[k] + (k == 1 ? high : 0);
        for (m = 0; m < 5; m++) {                        /* points are about 30 units apart */
            const n2d_road *r = &g_level->road[((near_by - m) % n + n) % n];
            for (k = 0; k < 3; k++)
                d[k] = r->pos[k] + r->mat[k] * side + r->mat[3 + k] * (up + high) - from[k];
            if (through(from, d, a, b, c) <= 1)
                return 1;
            for (k = 0; k < 3; k++)
                from[k] += d[k];
        }
    }
    return 0;
}

/* the eye stays on this side of hills and rocks: shortens the way from the car to the eye */
static void keep_in(float *eye, const float *at)
{
    float from[3] = {at[0], at[1] + 12, at[2]}, d[3], best = 1, t;
    int i, k, n, of_n1 = !strncmp(g_now_track, "N1", 2);
    g_kept = -1;
    for (k = 0; k < 3; k++)
        d[k] = eye[k] - from[k];
    for (i = n = 0; i < g_level->nfaces; n + 3 < g_level->face[i].n ? n++ : (i++, n = 0)) {
        const n2d_corner *v = g_level->face[i].c;            /* triangle n of the face */
        const float *a = g_level->vert[v[0].vert].pos, *b = g_level->vert[v[n + 1].vert].pos, *c = g_level->vert[v[n + 2].vert].pos;
        if (fabsf(a[0] - from[0]) > 400 || fabsf(a[2] - from[2]) > 400)
            continue;
        if ((t = through(from, d, a, b, c)) < best && !(of_n1 && in_the_way(at, a, b, c)))
            best = t, g_kept = i;
    }
    if (best < 1)
        for (k = 0; k < 3; k++)
            eye[k] = from[k] + d[k] * fmaxf(best - 0.08f, 0.1f);
}

static int check_camera(const char *track, const char *level)          /* where does a car on the road lose the view from behind? */
{
    int i, k, side, n = 0, last = -1;
    snprintf(g_now_track, sizeof g_now_track, "%s", track);
    if ((g_level = n2d_level_load(track, level)) == NULL)
        return printf("%s: cannot load\n", level), 1;
    for (i = 0; i < g_level->nroad; i++)
        for (side = -2; side <= 2; side++) {
            const n2d_road *r = &g_level->road[i];
            float at[3], eye[3], dir[3];                 /* as in camera() */
            for (k = 0; k < 3; k++)
                dir[k] = g_level->road[(i + 1) % g_level->nroad].pos[k] - r->pos[k];
            unit(dir), dir[1] *= 0.5f, unit(dir);
            for (k = 0; k < 3; k++)
                at[k] = r->pos[k] + r->mat[k] * side * 35 + r->mat[3 + k] * 4, eye[k] = at[k] - dir[k] * 65 + (k == 1 ? 24 : 0);
            keep_in(eye, at);
            if (g_kept < 0)
                continue;
            n++;
            if (g_kept != last) {
                const n2d_poly *f = &g_level->face[last = g_kept];
                const float *a = g_level->vert[f->c[0].vert].pos, *b = g_level->vert[f->c[1].vert].pos, *c = g_level->vert[f->c[2].vert].pos;
                printf("  point %d side %d at %.0f %.0f %.0f: face %d  %.0f %.0f %.0f  %.0f %.0f %.0f  %.0f %.0f %.0f\n", i, side, at[0], at[1], at[2], g_kept,
                       a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2]);
            }
        }
    printf("%s: %d of %d places\n", level, n, 5 * g_level->nroad);
    return n != 0;
}

static void camera(draw_view *v, double frame)
{
    float at[3], dir[3], f[3];
    int i;
    if (g_view == VIEW_RIDE) {
        road_at(g_ride, at), road_at(g_ride + 5, f);
        memcpy(v->eye, at, 12);
        v->eye[1] += 28;
        for (i = 0; i < 3; i++)
            f[i] -= at[i];
        unit(f);
        f[1] -= 0.08f;
        look(v, f);
        return;
    }
    if (g_view == VIEW_SHOW) {                           /* the car turns on the spot right of the menu; the eye stays over the road */
        const float *road = g_level->road[start_point % g_level->nroad].mat;
        float side[3];
        float far_off = 24 + 2.6f * fmaxf(g_car[0].front - g_car[0].back, 4 * g_car[0].wide) / 2;   /* so that a bus fits too */
        if (far_off < 60)
            far_off = 60;
        memcpy(at, g_level->road[start_point % g_level->nroad].pos, 12);
        for (i = 0; i < 3; i++)
            v->eye[i] = at[i] + far_off * road[6 + i] + (i == 1 ? far_off * 0.32f : 0);
        for (i = 0; i < 3; i++)
            f[i] = at[i] - v->eye[i];
        f[1] += far_off * 0.09f;
        look(v, f);
        memcpy(side, v->right, 12);
        for (i = 0; i < 3; i++)
            f[i] = v->fwd[i] - side[i] * 0.60f;
        look(v, f);
        return;
    }
    if (g_rep) {
        n2d_pose p = pose_at(g_follow, frame);
        memcpy(at, p.pos, 12);
        memcpy(dir, p.rot + 6, 12);
        if (ON_CAR) {                                    /* the original's camera on the bonnet */
            float up, ahead;
            race_eye(g_view == VIEW_SEAT, g_follow, &up, &ahead);
            for (i = 0; i < 3; i++)
                v->eye[i] = p.pos[i] + (g_car[g_follow].info.radius + up) * p.rot[3 + i] + ahead * dir[i];
            memcpy(v->right, p.rot, 12), memcpy(v->up, p.rot + 3, 12), memcpy(v->fwd, dir, 12);
            return;
        }
        if (g_behind[0] || g_behind[2])
            memcpy(dir, g_behind, 12);
    } else {
        int a = (int)frame % g_level->nroad, b = (a + 3) % g_level->nroad;
        memcpy(at, g_level->road[a].pos, 12);
        for (i = 0; i < 3; i++)
            dir[i] = g_level->road[b].pos[i] - at[i];
    }
    dir[1] *= 0.5f;
    unit(dir);
    if (g_view == 3 && g_rep && g_rep->ncuts) {          /* the replay's TV cameras */
        double now = replay_time(frame);
        for (i = 0; i < g_rep->ncuts; i++) {
            const n2d_cut *c = &g_rep->cut[i];
            float t = (float)(now - c->t0) / fmaxf(c->t1 - c->t0, 0.001f);
            int k;
            if (now < c->t0 || now > c->t1)
                continue;
            for (k = 0; k < 3; k++) {
                v->eye[k] = c->p0[k] + (c->p1[k] - c->p0[k]) * t;
                v->up[k] = c->r0[3 + k] + (c->r1[3 + k] - c->r0[3 + k]) * t;
                f[k] = c->r0[6 + k] + (c->r1[6 + k] - c->r0[6 + k]) * t;
            }
            memcpy(v->fwd, f, 12);
            unit(v->fwd);
            cross(v->up, v->fwd, v->right);
            unit(v->right);
            cross(v->fwd, v->right, v->up);
            return;
        }
    }
    if (g_view == 1) {
        f[0] = sinf(g_yaw) * cosf(g_pitch), f[1] = sinf(g_pitch), f[2] = cosf(g_yaw) * cosf(g_pitch);
        memcpy(v->eye, g_free, 12);
        look(v, f);
        return;
    }
    if (g_view == 2) {
        f[0] = dir[0] * 0.3f, f[1] = -1, f[2] = dir[2] * 0.3f;
        for (i = 0; i < 3; i++)
            v->eye[i] = at[i] - f[i] * 500;
    } else {
        float more = g_rep ? fmaxf(g_car[g_follow].front - g_car[g_follow].back - 50, 0) : 0;      /* trucks and buses */
        for (i = 0; i < 3; i++)
            v->eye[i] = at[i] - dir[i] * (65 + 1.2f * more);
        v->eye[1] += 24 + 0.6f * more;
        if (g_rep)
            keep_in(v->eye, at);
        for (i = 0; i < 3; i++)
            f[i] = at[i] + dir[i] * 30 - v->eye[i];
        f[1] += 10;
    }
    look(v, f);
    memcpy(g_free, v->eye, 12);                          /* the free view starts from here */
    g_yaw = atan2f(v->fwd[0], v->fwd[2]), g_pitch = asinf(v->fwd[1]);
}

static void view_defaults(draw_view *v)                  /* day values of the original */
{
    static const float sun[3] = {-0.59761f, 0.71714f, -0.35857f};      /* 0x4990b0, b8, b4 */
    memset(v, 0, sizeof *v);
    memcpy(v->sun, sun, 12);
    v->sun_scale = 1.25f, v->ambient = 0.15f;            /* 0x4990d0, 0x485728 */
    v->tan_y = 0.75f;                                    /* 90 degrees wide at 4:3 (field of view value 80) */
    v->znear = 2, v->zfar = 60000;
    v->fog_color[0] = 0.55f, v->fog_color[1] = 0.65f, v->fog_color[2] = 0.75f;
}

static void cast(const draw_view *v, double frame, int who)
{
    g_cast = who;
    draw_mesh_draw(g_ground, NULL);
    draw_mesh_draw(g_things, NULL);
    draw_cars(v, frame);
    shots(v, frame, 1);
    g_cast = 0;
}

static void shadows(draw_view *v, double frame)          /* once per picture, also for the mirror */
{
    int i, k;
    conditions(v);
    lamps(v, frame);
    flashes(v, frame);
    for (k = 0; k < DRAW_SUNS && draw_cast_sun(v, k); k++)
        cast(v, frame, 1);
    for (i = k = 0; v->night && g_rep && i < g_rep->ncars && k < v->nlamps; i++)
        if (g_car[i].info.lights[3] != 0 && draw_cast_lamp(v, k++))
            cast(v, frame, 2 + i);
    if ((raining() || g_set.weather == SNOW) && draw_cast_roof(v)) {
        draw_mesh_draw(g_ground, NULL);
        draw_mesh_draw(g_things, NULL);
    }
    draw_cast_end();
}

static void surroundings(draw_view *v, double frame)     /* after shadows(), once per picture */
{
    float at[3];
    int i, k;
    if (!g_rep) {
        draw_around(v, NULL, 0);
        return;
    }
    n2d_pose p = pose_at(g_follow, frame);
    for (i = 0; i < 3; i++)
        at[i] = p.pos[i] + 4 * p.rot[3 + i];
    for (k = 0; k < 6 && draw_around(v, at, k); k++) {
        draw_view a = *v;                                /* pictures of trees and the cars' shadows ask for the eye */
        memcpy(a.eye, at, 12);
        g_around = 1;
        draw_mesh_draw(g_ground, NULL);
        draw_mesh_draw(g_things, NULL);
        draw_cars(&a, frame);
        draw_sky(g_sky, 30);
        g_around = 0;
    }
    draw_around_end();
}

/* hot air (own addition): over the far road of hot tracks by day, and behind the cars */
static float track_heat(void)
{
    static const struct { const char *track; float heat; } hot[] = {{"Arizona", 1}, {"Austral", 1}, {"EGYPT", 1}, {"Hawaii", 0.6f}, {"Korsika", 0.6f}, {"Italien", 0.6f}};
    const char *t = g_rep ? g_rep->track : g_levels[g_set.track].dir;
    float day = g_set.weather == DAY ? 1 : g_set.weather == EVENING ? 0.5f : g_set.weather == MORNING ? 0.3f : 0, k = 0.3f;
    size_t i;
    for (i = 0; t && i < sizeof hot / sizeof *hot; i++)
        if (!_strnicmp(t, hot[i].track, strlen(hot[i].track)))
            k = hot[i].heat;
    return g_set.heat ? day * k : 0;
}

static void exhaust_heat(double frame)
{
    int i, j;
    for (i = 0; g_set.heat && !g_mirror && g_rep && i < g_rep->ncars; i++) {
        const car_model *c = &g_car[i];
        n2d_pose p = pose_at(i, frame), b = pose_at(i, frame > 1 ? frame - 1 : 0);
        float at[3], W = c->wide > 1 ? c->wide : 8, speed = 0, d;
        if (!c->body || (g_live && race_out(i)))
            continue;
        for (j = 0; j < 3; j++)
            d = (p.pos[j] - b.pos[j]) * (float)rate(), speed += d * d;
        speed = sqrtf(speed);
        if (speed > 2500)
            speed = 0;
        for (j = 0; j < 3; j++)                          /* low behind the car, rising */
            at[j] = p.pos[j] + (c->back - 0.2f * W) * p.rot[6 + j] + (c->info.radius + 0.5f * W) * p.rot[3 + j];
        draw_hot(at, 1.6f * W, (0.3f + 0.7f * (p.throttle < 0 ? 0 : p.throttle > 1 ? 1 : p.throttle)) / (1 + speed / 250));
    }
}

/* film look (own addition) for the TV cameras of replays and the car in the menus: sharp at the car, a lens blur before
 * and behind it, a colour of the weather and darker corners */
static void film_look(const draw_view *v, double frame)
{
    static const float tint[WEATHERS][3] = {{1.04f, 1.0f, 0.94f}, {0.92f, 0.97f, 1.08f}, {0.95f, 0.99f, 1.05f}, {0.97f, 1.0f, 1.05f},
                                            {1.0f, 1.0f, 1.0f}, {1.08f, 0.98f, 0.88f}, {1.03f, 1.0f, 0.97f}, {0.92f, 0.97f, 1.08f}};
    n2d_pose p;
    float z = 0;
    int k;
    if (!g_set.film || g_mirror || !g_rep || g_live || !(g_view == VIEW_TV || g_view == VIEW_SHOW) || g_follow < 0 || g_follow >= g_rep->ncars)
        return;
    p = pose_at(g_follow, frame);
    for (k = 0; k < 3; k++)
        z += (p.pos[k] - v->eye[k]) * v->fwd[k];
    if (z < 5)
        return;
    draw_cinema(z, 1, tint[g_set.weather], 0.35f);
}

static void draw_scene(draw_view *v, double frame)
{
    double now = replay_time(frame);
    float speed[3] = {0};
    int k, wet = raining() && g_set.wet && !g_mirror;
    conditions(v);
    lamps(v, frame);
    flashes(v, frame);
    street_lamps(v, 0);
    if (v->night && g_view == VIEW_RIDE && v->nlamps < DRAW_LAMPS) {        /* the camera has headlights of its own */
        memcpy(v->lamp[v->nlamps].pos, v->eye, 12), memcpy(v->lamp[v->nlamps].right, v->right, 12);
        memcpy(v->lamp[v->nlamps].up, v->up, 12), memcpy(v->lamp[v->nlamps++].fwd, v->fwd, 12);
    }
    g_cover.n = g_shine.n = g_spark.n = g_lines.n = g_marks.n = g_floor.n = g_bolt.n = g_fire.n = 0;
    tyre_marks(v, now);
    shots(v, frame, 0);
    draw_begin(v);
    draw_mesh_draw(g_ground, NULL);
    draw_shadow(g_marks.v, g_marks.n, g_shadow_tex);
    if (g_set.nature && !g_mirror)
        nature_draw(v, g_set.nature > 1);
    draw_mesh_draw(g_things, NULL);
    draw_cars(v, frame);
    exhaust_heat(frame);
    draw_heat(g_mirror ? 0 : track_heat(), (float)fmod(now, 1000));
    shots(v, frame, 1);
    draw_corners();
    draw_sky(g_sky, 30);
    draw_ghost(frame);
    sun_star(v);
    if (g_rep) {
        n2d_pose a = pose_at(g_follow, frame > 1 ? frame - 1 : 0), b = pose_at(g_follow, frame);
        for (k = 0; k < 3 && g_view != 1; k++)
            speed[k] = (b.pos[k] - a.pos[k]) * (float)rate();
        if (fabsf(speed[0]) + fabsf(speed[1]) + fabsf(speed[2]) > 2500)
            speed[0] = speed[1] = speed[2] = 0;          /* a jump in the recording */
        clouds_and_sparks(v, frame, now);
        car_glows(v, frame);
    }
    street_lamps(v, 1);
    if (wet) {                                           /* the lamps first: the road shows them too */
        draw_glow(g_shine.v, g_shine.n, g_flare_tex);
        draw_wet(g_ground, 1, (float)fmod(g_rep ? now : frame / 8, 1000));
    }
    draw_air();
    if (raining() || g_set.weather == SNOW)
        fall(v, g_rep ? now : frame / 8, speed);
    draw_glow(g_floor.v, g_floor.n, g_shadow_tex);
    draw_glow(g_cover.v, g_cover.n, g_shadow_tex);
    draw_rain(g_lines.v, g_lines.n);
    draw_glow(g_spark.v, g_spark.n, g_shadow_tex);
    draw_glow(g_fire.v, g_fire.n, g_fire_tex);
    draw_glow(g_bolt.v, g_bolt.n, g_bolt_tex);
    if (!wet)
        draw_glow(g_shine.v, g_shine.n, g_flare_tex);
    lens(v);
    film_look(v, frame);
    draw_finish();
}

/* ---- map, mirror, names, arrows (docs/renderer.md "Displays") ---- */
static int g_map = -1, g_display_tex = -1, g_arrow_tex = -1;
static float g_map_mid[2], g_map_scale;                  /* world x, z of its middle; picture widths per unit */
static int g_arrow;
static float g_arrow_over, g_arrow_shown;

static void map_line(float *d, int size, const float *a, const float *b)     /* d: distance to the nearest line */
{
    const float reach = 16;
    int x, y, x0 = (int)(min(a[0], b[0]) - reach), x1 = (int)(max(a[0], b[0]) + reach), y0 = (int)(min(a[1], b[1]) - reach), y1 = (int)(max(a[1], b[1]) + reach);
    float dx = b[0] - a[0], dy = b[1] - a[1], l = dx * dx + dy * dy;
    for (y = max(y0, 0); y <= min(y1, size - 1); y++)
        for (x = max(x0, 0); x <= min(x1, size - 1); x++) {
            float px = x + 0.5f - a[0], py = y + 0.5f - a[1], t = l > 0 ? (px * dx + py * dy) / l : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            px -= t * dx, py -= t * dy;
            d[y * size + x] = min(d[y * size + x], sqrtf(px * px + py * py));
        }
}

static void make_map(void)                               /* 0x410000: the road as a line, north up; finer than the original's 128 x 128 */
{
    enum { SIZE = 512 };
    char key[80];
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f}, p[2][2], *d, *s;
    uint8_t *px;
    texent *t;
    int i, k, n = g_level->nroad;
    for (i = 0; i < n; i++)
        for (k = 0; k < 2; k++) {
            float v = g_level->road[i].pos[2 * k];
            lo[k] = min(lo[k], v), hi[k] = max(hi[k], v);
        }
    g_map_mid[0] = (lo[0] + hi[0]) / 2, g_map_mid[1] = (lo[1] + hi[1]) / 2;
    g_map_scale = 112.0f / 128 / max(max(hi[0] - lo[0], hi[1] - lo[1]), 1);
    snprintf(key, sizeof key, "map|%s|%s", g_now_track, g_now_level);
    for (i = 0; i < g_ntex; i++)
        if (!strcmp(g_tex[i].key, key)) {
            g_map = g_tex[i].id;
            return;
        }
    g_map = -1;
    d = malloc(sizeof *d * SIZE * SIZE), s = malloc(sizeof *s * SIZE * SIZE), px = malloc(SIZE * SIZE * 4);
    if (d && s && px) {
        const n2d_road *r = g_level->road;
        float at[2];
        for (i = 0; i < SIZE * SIZE; i++)
            d[i] = s[i] = 1e9f;
        for (i = 0; i < n; i++) {
            for (k = 0; k < 2; k++) {
                const float *w = g_level->road[(i + k) % n].pos;
                p[k][0] = SIZE * (0.5f + (w[0] - g_map_mid[0]) * g_map_scale), p[k][1] = SIZE * (0.5f - (w[2] - g_map_mid[1]) * g_map_scale);
            }
            map_line(d, SIZE, p[0], p[1]);
        }
        at[0] = SIZE * (0.5f + (r->pos[0] - g_map_mid[0]) * g_map_scale), at[1] = SIZE * (0.5f - (r->pos[2] - g_map_mid[1]) * g_map_scale);
        for (k = 0; k < 2; k++)                          /* the start line, across the road */
            p[k][0] = at[0] + (k ? 13 : -13) * r->mat[0], p[k][1] = at[1] - (k ? 13 : -13) * r->mat[2];
        map_line(s, SIZE, p[0], p[1]);
        for (i = 0; i < SIZE * SIZE; i++) {
            float line = 6.5f - d[i], edge = 1 - (d[i] - 6) / 7, start = 4 - s[i], rim = 1 - (s[i] - 3.5f) / 3;
            line = line < 0 ? 0 : line > 1 ? 1 : line, start = start < 0 ? 0 : start > 1 ? 1 : start;
            edge = max(edge, rim), edge = edge < 0 ? 0 : edge > 1 ? 1 : edge;
            px[4 * i] = (uint8_t)(255 * max(line, start)), px[4 * i + 1] = px[4 * i + 2] = (uint8_t)(255 * line * (1 - start) + 40 * start);
            px[4 * i + 3] = (uint8_t)(255 * max(edge * 0.75f, max(line, start)));
        }
        g_map = draw_texture(px, SIZE, SIZE, 0);
        if ((t = realloc(g_tex, sizeof *t * (size_t)(g_ntex + 1))) != NULL) {
            g_tex = t;
            memcpy(t[g_ntex].key, key, sizeof key);
            t[g_ntex++].id = g_map;
        }
    }
    free(d), free(s), free(px);
}

static int with_car(void) { return g_rep && g_play && (g_view == VIEW_CHASE || ON_CAR); }

static void mirror_picture(const draw_view *v, double frame)     /* 0x4218fb, 0x40edac */
{
    draw_view m = *v;
    n2d_pose p = pose_at(g_follow, frame);
    float up = g_car[g_follow].info.radius + 9.25f;
    int i, w, h;
    menu_mirror_size(g_w, g_h, &w, &h);
    if (!draw_mirror(w, h))
        return;
    for (i = 0; i < 3; i++) {
        m.eye[i] = p.pos[i] + up * p.rot[3 + i] + 4 * p.rot[6 + i];
        m.right[i] = -p.rot[i], m.up[i] = p.rot[3 + i], m.fwd[i] = -p.rot[6 + i];
    }
    m.tan_y = 29 / 204.0f;
    g_mirror = 1;
    draw_scene(&m, frame);
    g_mirror = 0;
}

static void names(const draw_view *v, double frame)
{
    char sign[40];
    float lost, wait;
    int i, k, fox = g_live && g_hunt ? race_hunt(&lost, &wait) : -1;
    for (i = 0; i < g_rep->ncars; i++) {
        n2d_pose p = pose_at(i, frame);
        float d[3], x = 0, y = 0, z = 0, dist;
        const char *name = g_rep->driver[i].name[0] ? g_rep->driver[i].name : g_set.german ? "Du" : "You";
        if (i == g_follow && with_car())
            continue;
        if (i == fox)
            snprintf(sign, sizeof sign, g_set.german ? "%s (Fuchs)" : "%s (fox)", name), name = sign;
        for (k = 0; k < 3; k++)
            d[k] = p.pos[k] + g_car[i].info.radius * p.rot[3 + k] - v->eye[k];
        for (k = 0; k < 3; k++)
            x += d[k] * v->right[k], y += d[k] * v->up[k], z += d[k] * v->fwd[k];
        dist = z;
        if (z < 2 || dist > 700)
            continue;
        menu_name(g_w, g_h, x / (z * v->tan_y * g_w / g_h), y / (z * v->tan_y), name, min(1, (700 - dist) / 150));
    }
}

static void map(const draw_view *v, double frame)
{
    menu_dot dot[16];
    float lost, wait;
    int i, n = 0, fox = g_live && g_hunt ? race_hunt(&lost, &wait) : -1;
    for (i = 0; i < (g_rep ? g_rep->ncars : 1) && i < 16; i++) {
        n2d_pose p;
        const float *at = v->eye;
        if (g_rep)
            p = pose_at(i, frame), at = p.pos;
        dot[n].x = 0.5f + (at[0] - g_map_mid[0]) * g_map_scale, dot[n].y = 0.5f - (at[2] - g_map_mid[1]) * g_map_scale;
        dot[n].kind = i == g_follow ? 2 : g_live && race_out(i) ? 1 : g_live && i == fox ? 3 : 0;
        n++;
    }
    if (g_rep && n < 16) {
        n2d_pose p;
        if (ghost_pose(frame, &p))
            dot[n].x = 0.5f + (p.pos[0] - g_map_mid[0]) * g_map_scale, dot[n].y = 0.5f - (p.pos[2] - g_map_mid[1]) * g_map_scale, dot[n++].kind = 0;
    }
    menu_map(g_w, g_h, g_map, dot, n);
}

static void arrow_time(double dt)                        /* 0x40c1d2: comes quickly, goes slowly */
{
    float over;
    int sign = race_arrow(0, &over);
    if (sign)
        g_arrow = sign, g_arrow_over = over, g_arrow_shown = min(g_arrow_shown + 3 * (float)dt, 1);
    else
        g_arrow_shown = max(g_arrow_shown - (float)dt, 0);
}

static void weapon(const draw_view *v)
{
    int slot[3], active, how, k;
    float left, at[3], x = 0, y = 0, z = 0;
    if (!race_items(0, slot, &left, &active))
        return;
    menu_weapon(g_w, g_h, slot, left, active, g_icon_tex, g_display_tex);
    if ((how = race_aim(at)) == 2) {
        for (k = 0; k < 3; k++)
            x += (at[k] - v->eye[k]) * v->right[k], y += (at[k] - v->eye[k]) * v->up[k], z += (at[k] - v->eye[k]) * v->fwd[k];
        if (z > 2)
            menu_cross(g_w, g_h, x / (z * v->tan_y * g_w / g_h), y / (z * v->tan_y), 1, g_display_tex);
    } else if (how == 1 && ON_CAR)
        menu_cross(g_w, g_h, 0, 0, 0, g_display_tex);
}

/* N.I.C.E. 1's "Let's try again! Get back on the track!" out of the player's Div\monitor.tga (x 67, y 649, 475 x 84; at
 * 83, 70 of its 640 x 480), black clear; -1 if there is none */
static int retry_texture(void)
{
    static int tex = -2;
    char path[300];
    uint8_t *b;
    size_t n;
    n2d_image im;
    if (tex != -2)
        return tex;
    tex = -1;
    snprintf(path, sizeof path, "%s\\Div\\monitor.tga", n1_dir());
    if (!n1_dir()[0] || (b = n2d_load_file(path, &n)) == NULL)
        return tex;
    if (n2d_tga(b, n, &im)) {
        if (im.w >= 542 && im.h >= 733) {
            uint8_t *cut = malloc(475 * 84 * 4);
            int x, y;
            for (y = 0; cut && y < 84; y++)
                for (x = 0; x < 475; x++) {
                    uint8_t *d = cut + (y * 475 + x) * 4, *f = im.rgba + ((size_t)(649 + y) * im.w + 67 + x) * 4;
                    d[0] = f[0], d[1] = f[1], d[2] = f[2], d[3] = f[0] | f[1] | f[2] ? 255 : 0;
                }
            if (cut)
                tex = draw_texture(cut, 475, 84, 1);
            free(cut);
        }
        free(im.rgba);
    }
    free(b);
    return tex;
}

static void displays(const draw_view *v, double frame)
{
    if (!g_set.display || !g_play || g_menu)
        return;
    if (g_set.names && g_rep)
        names(v, frame);
    if (g_set.map && g_map >= 0)
        map(v, frame);
    if (g_set.arrows && g_live && g_arrow_shown > 0)
        menu_arrow(g_w, g_h, g_arrow_tex, g_arrow, g_arrow_over, g_arrow_shown);
    if (g_set.wear && g_live && g_set.damage) {
        float d[9];
        int i;
        for (i = 0; i < 9; i++)
            d[i] = race_damage(0, i);
        menu_damage(g_w, g_h, g_shadow_tex, g_display_tex, d, race_flat(0), (float)fmod(frame / rate(), 1));
    }
    if (g_live)
        weapon(v);
    if (g_live && race_n1_retry(0) > 0 && retry_texture() >= 0)
        menu_picture(g_w, g_h, 105, 712.5f, 126, retry_texture(), 1);
    if (g_set.mirror && with_car())
        menu_mirror(g_w, g_h, g_display_tex);
}

/* ---- window ---- */
static int g_w = 1280, g_h = 720, g_quit, g_pause, g_drag, g_mx, g_my, g_full;
static HWND g_window;
static double g_frame;
static WINDOWPLACEMENT g_place = {sizeof g_place};

static void fullscreen(HWND h)
{
    LONG style = GetWindowLongA(h, GWL_STYLE);
    MONITORINFO mi = {sizeof mi};
    g_full = !g_full;
    if (g_full && GetWindowPlacement(h, &g_place) && GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
        SetWindowLongA(h, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongA(h, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(h, &g_place);
        SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

static int g_raced;                                      /* g_rep is the race just driven */
static void results(void);
static int g_mark;                                       /* write place and picture into the log */

static int display_key(WPARAM k)                         /* the original's keys */
{
    int *v = k == VK_F2 ? &g_set.map : k == VK_F3 ? &g_set.mirror : k == VK_F4 ? &g_set.names : k == VK_F7 ? &g_set.arrows
             : k == VK_F8 ? &g_set.display : NULL;
    if (v)
        *v = !*v;
    return v != NULL;
}

#define ALONE (g_event == 1 || g_event == 2 || g_event == 7)
static char g_hint[80];                                  /* a line for the driver */
static double g_hint_left;
static int g_warm, g_direct;                             /* the warm-up is on; the next race without one */
static void warm_end(void);
static rollback *g_roll;                                 /* a race of several computers is on */
static double g_after;                                   /* seconds since the player is through */
static int film_skip(void), film_key(void);
static int g_films;

static void key(HWND h, WPARAM k)
{
    if (k == VK_F6) {                                    /* the player saw something odd */
        g_mark = 1;
        return;
    }
    if (g_live && k != VK_F11 && k != VK_OEM_PLUS && k != VK_ADD && k != VK_OEM_MINUS && k != VK_SUBTRACT) {
        if (g_live == 1 && !g_roll && cheat_race_key((int)k))
            return;
        if (k == VK_ESCAPE && g_warm)
            warm_end();
        else if (k == VK_ESCAPE)
            g_menu = 1, menu_open(SCREEN_HALT);
        else if (display_key(k))
            return;
        else if (bind_has(BIND_KEYS, CTL_VIEW, (int)k))
            g_view = g_view == VIEW_CHASE ? VIEW_SEAT : g_view == VIEW_SEAT ? VIEW_HOOD : VIEW_CHASE;
        else if (k == VK_F12 && g_live == 1) {
            if (ALONE || g_warm || race_in_pit())
                g_menu = 1, menu_open(SCREEN_TUNE);
            else
                snprintf(g_hint, sizeof g_hint, "%s", g_set.german ? "Abstimmung nur im Training oder an der Box" : "Set-up only in training or at the pit"), g_hint_left = 3;
        } else if (k == VK_RETURN && g_live == 2) {
            if (!g_roll || g_after > 3)                  /* in the heat of the race a button is pressed easily */
                results();
        } else if (k == 'C' && g_live == 2 && g_roll)
            g_follow = (g_follow + 1) % g_rep->ncars;
        return;
    }
    if (display_key(k))
        return;
    switch (k) {
    case VK_ESCAPE: g_menu = 1, menu_open(g_raced ? SCREEN_RESULT : SCREEN_PAUSE); break;
    case VK_SPACE: g_pause = !g_pause; break;
    case VK_LEFT: g_frame = max(g_frame - 5 * rate(), 0), g_ride = max(g_ride - 40, 0); break;
    case VK_RIGHT: g_frame += 5 * rate(), g_ride += 40; break;
    case 'C': if (g_rep && g_view != VIEW_RIDE) g_follow = (g_follow + 1) % g_rep->ncars; break;
    case 'V': case VK_F1: if (g_view != VIEW_RIDE) g_view = (g_view + 1) % (g_rep && g_rep->ncuts ? 4 : 3); break;
    case 'T': g_set.weather = (g_set.weather + 1) % WEATHERS; break;
    case VK_F11: g_set.full = !g_full; fullscreen(h); break;
    case VK_OEM_PLUS: case VK_ADD: draw_scale((g_set.scale = min(g_set.scale + 1, 16)) / 4.0f); break;
    case VK_OEM_MINUS: case VK_SUBTRACT: draw_scale((g_set.scale = max(g_set.scale - 1, 2)) / 4.0f); break;
    }
}

/* a one frame replay with one car at a road point */
static n2d_replay *standing_car(const char *code, int paint, int point)
{
    n2d_replay *r = calloc(1, sizeof *r);
    const n2d_road *at = &g_level->road[point % g_level->nroad];
    if (!r || (r->tick = calloc(1, sizeof *r->tick)) == NULL || (r->pose = calloc(1, sizeof *r->pose)) == NULL
        || (r->spark_at = calloc(2, sizeof *r->spark_at)) == NULL)
        return NULL;
    r->ncars = r->nframes = 1;
    snprintf(r->driver[0].car, sizeof r->driver[0].car, "%s", code);
    r->driver[0].paint = paint < 0 ? 0 : paint;
    memcpy(r->pose->rot, at->mat, sizeof r->pose->rot);
    memcpy(r->pose->pos, at->pos, sizeof r->pose->pos);
    return r;
}

/* ---- what is on the screen ---- */

static int g_stage;                                      /* the engine is set up for the sounds of g_rep */

static void leave_replay(void)
{
    int i;
    g_stage = 0;                                         /* its sounds stay: a race has started its engines already */
    for (i = 0; i < 16; i++)
        car_free(&g_car[i]);
    n2d_replay_free(g_rep);
    g_rep = NULL, g_follow = 0, g_frame = 0, g_live = g_raced = 0;
    memset(g_behind, 0, sizeof g_behind);
}

static int show_track(const char *track, const char *level)
{
    int i;
    static int land;                                     /* as it was loaded */
    if (g_level && !_stricmp(track, g_now_track) && !_stricmp(level, g_now_level) && land == g_set.n1land)
        return 1;
    draw_mesh_free(g_ground), draw_mesh_free(g_things), draw_mesh_free(g_sky);
    g_ground = g_things = g_sky = NULL;
    nature_free();
    n2d_level_free(g_level);
    g_level = NULL;
    snprintf(g_now_track, sizeof g_now_track, "%s", track), snprintf(g_now_level, sizeof g_now_level, "%s", level);
    n1_set_plateau(land = g_set.n1land);                 /* for the picture only: the race reads the track as it is (LAN) */
    i = load_track(track, level);
    n1_set_plateau(0);
    if (i && g_level->nroad > 0) {
        int k, n = g_level->nroad;
        double way = 0;
        for (i = 0; i < n; i++) {
            double d = 0;
            for (k = 0; k < 3; k++) {
                double e = g_level->road[(i + 1) % n].pos[k] - g_level->road[i].pos[k];
                d += e * e;
            }
            way += sqrt(d);
        }
        g_lap_km = (float)(way / 10000);                 /* ten units are a metre */
        make_map();
        return 1;
    }
    fprintf(stderr, "cannot load track %s\\%s\n", track, level);
    return 0;
}

static int show_replay(n2d_replay *r)                    /* its cars on the track that is loaded */
{
    int i;
    leave_replay();
    if ((g_rep = r) == NULL)
        return 0;
    for (i = 0; i < r->ncars; i++)
        load_car(&r->driver[i], &g_car[i]);
    return 1;
}

static int open_replay(const char *file)
{
    size_t n;
    uint8_t *b = n2d_load_file(file, &n);
    n2d_replay *r = b ? n2d_replay_load(b, n) : NULL;
    free(b);
    if (!r || !show_track(r->track, r->level)) {
        n2d_replay_free(r);
        fprintf(stderr, "cannot read the replay\n");
        return 0;
    }
    printf("replay: %s, %d cars, %d frames, %d sounds\n", r->level, r->ncars, r->nframes, r->nnoises);
    if (!show_replay(r))
        return 0;
    if (r->sky)
        g_set.weather = r->sky - 1;
    g_stage = r->ncars <= RACE_CARS && !race_stage(g_game_dir, r);       /* without it the replay is silent */
    return 1;
}

static const char *chosen_level(void)                   /* driven the other way round or mirrored it is a level of its own (data.h) */
{
    static char name[24];
    snprintf(name, sizeof name, "%s", g_levels[g_set.track].level);
    if (g_set.reverse & 1)
        name[0] = 'R';
    if (g_set.reverse & 2)
        strcat(name, "-m");
    return name;
}

/* behind the menus: the chosen track with the chosen car standing on it */
static int menu_scene(void)
{
    const menu_level *l = &g_levels[g_set.track];
    g_play = 0, g_pause = 0;
    audio_silence(), audio_music(NULL, 0);
    leave_replay();
    return show_track(l->dir, chosen_level()) && show_replay(standing_car(g_cars[g_set.car].dir, menu_paint(g_set.car, g_set.paint), start_point));
}

/* ---- the live race ---- */
static uint8_t g_down[256];                              /* keys held, from the window's messages */
static double g_pulse;                                   /* > 0: the menu shows the strength just chosen */
static int g_nitro;                                      /* 0 no such race, 1 ready, 2 at work */
static race_input g_pad;                                 /* what the gamepad adds */
static int g_pad_turn;                                   /* -1, 0, 1: buttons of the gamepad that steer, as gradual as keys */
static double g_left;                                    /* time not simulated yet, in steps */
static float g_wheel;
static int g_demo;                                       /* the computer drives the player's car too (--race) */

static void volumes(void)
{
    audio_levels(g_set.effects, g_set.music);
    race_volumes(100, g_set.others, g_set.track_sounds, g_set.speaker);
}

static int g_laps, g_race_sky, g_back, g_counts, g_check;              /* of the race that runs; counts: its laps can be records */
static float g_best;                                     /* the player's best lap of this race */
static char g_raced_level[24], g_new[80];
static double g_news;                                    /* seconds that the news of a record stays */

static void lap_news(float best)
{
    int was = record_best(g_raced_level, g_back), how;
    if (best <= 0 || (g_best > 0 && best >= g_best))
        return;
    g_best = best;
    if (!g_counts || cheat_used() || (how = record_add(g_raced_level, g_back, g_rep->driver[0].car, (int)(best * 1000 + 0.5f), g_race_sky)) == 0)
        return;
    log_line("best lap %.3f s, %s", best, how > 1 ? "record of the track" : "record of this car");
    snprintf(g_new, sizeof g_new, "%s", how > 1 ? (g_set.german ? "Neuer Streckenrekord!" : "New track record!")
                                                : (g_set.german ? "Neue Bestzeit mit diesem Auto!" : "New best time with this car!"));
    g_news = was || how == 1 ? 4 : 0;                    /* the very first time is no news */
}

/* ---- training and time attack: what the ghosts need ---- */
static int g_lap_from, g_near;                           /* frame in which the lap (or the race) began; the ghost's frame beside the car */
static float g_clock;                                    /* lap time at the last step */
static int g_against;
static float g_delta;                                    /* seconds behind the ghost */
static n2d_replay *g_new_ghost;                          /* the last best lap, runs from the next lap on */

static void drop_ghost(void)
{
    n2d_replay_free(g_ghost), n2d_replay_free(g_new_ghost);
    car_free(&g_ghost_car);
    g_ghost = g_new_ghost = NULL, g_ghost_from = -1, g_lap_from = -1, g_clock = 0, g_against = 0;
}

static void use_ghost(n2d_replay *g)
{
    if (g == NULL || g->ncars != 1 || g->rate != RACE_RATE) {
        n2d_replay_free(g);
        return;
    }
    if (!g_ghost || _stricmp(g_ghost->driver[0].car, g->driver[0].car) || g_ghost->driver[0].paint != g->driver[0].paint || !g_ghost_car.body) {
        car_free(&g_ghost_car);
        load_car(&g->driver[0], &g_ghost_car);
    }
    n2d_replay_free(g_ghost);
    g_ghost = g;
}

static void find_ghost(void)
{
    char path[300];
    drop_ghost();
    if (ALONE && g_event != 7 && g_set.ghost && ghost_find(g_home, g_rep->level, g_event == 2 ? g_laps : 0, g_set.ghost == 1 ? g_rep->driver[0].car : NULL, path))
        use_ghost(ghost_load(path));
    if (ALONE)
        log_line("ghost: %s", g_ghost ? g_ghost->driver[0].name : "none");
}

static void keep_ghost(float time)                       /* the drive from g_lap_from to now, if it is the best of this car */
{
    int ms = (int)(time * 1000 + 0.5f), laps = g_event == 2 ? g_laps : 0;
    int old = ghost_find(g_home, g_rep->level, laps, g_rep->driver[0].car, NULL), first;
    n2d_replay *g;
    if (g_lap_from < 0 || ms <= 0 || cheat_used() || (old && ms >= old) || (g = ghost_cut(g_rep, g_lap_from, g_rep->nframes - 1, ms)) == NULL)
        return;
    log_line("new ghost %s: %s", g->driver[0].name, ghost_save(g_home, laps, g) ? "saved" : "not saved");
    first = !g_ghost;
    if (g_event == 2)
        snprintf(g_new, sizeof g_new, "%s", g_set.german ? "Neues bestes Rennen!" : "New best race!");
    if (g_event == 1 && (g_set.ghost == 1 || (g_set.ghost == 2 && (first || ms < ghost_find(g_home, g_rep->level, 0, NULL, NULL) + 1))))
        n2d_replay_free(g_new_ghost), g_new_ghost = g;
    else
        n2d_replay_free(g);
}

static void ghost_step(void)                             /* after each step of the race */
{
    race_standing s;
    int now = g_rep->nframes - 1, i, k, best;
    float least = 1e30f;
    const float *me;
    race_stand(0, &s);
    if (g_event == 1 && s.lap > 0 && s.lap_time < g_clock) {             /* over the line */
        if (g_lap_from >= 0)
            keep_ghost(s.last_lap);
        g_lap_from = now;
    } else if (g_event == 1 && s.lap > 0 && g_lap_from < 0)
        g_lap_from = now;
    else if (g_event == 2 && g_lap_from < 0 && race_clock_left() <= 0)
        g_lap_from = now;
    g_clock = s.lap_time;
    if (g_lap_from == now) {
        if (g_new_ghost)
            use_ghost(g_new_ghost), g_new_ghost = NULL;
        g_ghost_from = now, g_near = 0;
    }
    g_against = 0;
    if (!g_ghost || g_ghost_from < 0)
        return;
    me = g_rep->pose[now].pos, best = g_near;            /* one car: a pose is a frame */
    for (i = max(g_near - 30, 0); i < g_ghost->nframes && i <= g_near + 60; i++) {
        float d = 0;
        for (k = 0; k < 3; k += 2)
            d += (g_ghost->pose[i].pos[k] - me[k]) * (g_ghost->pose[i].pos[k] - me[k]);
        if (d < least)
            least = d, best = i;
    }
    g_near = best;
    g_against = now > g_ghost_from + RACE_RATE / 2;
    g_delta = (float)(now - g_ghost_from - g_near) / RACE_RATE;
}

static int g_driver_of[8];                               /* career: the driver of each car */
static int g_lap_points, g_lap_seen;                     /* career: points of the player's laps so far, the lap that runs */

static void count_laps(void)                             /* every lap pays by the place at its end */
{
    race_standing s;
    race_stand(0, &s);
    if (g_lap_seen >= 0 && (s.lap > g_lap_seen || s.finished)) {
        if (g_lap_seen >= 1)
            g_lap_points += g_rep->ncars + 1 - s.place;
        g_lap_seen = s.finished ? -1 : s.lap;
    }
}

static int g_armed;                                      /* with the career's weapons */
static int g_hunt_end;                                   /* 1 the fox has won, 2 it is caught */

static int by_survival(const void *a, const void *b)     /* who still drives, then who lasted longest */
{
    const race_standing *x = a, *y = b;
    float d = race_survived(y->lap) - race_survived(x->lap);
    return x->wrecked != y->wrecked ? x->wrecked - y->wrecked : x->wrecked && d != 0 ? d > 0 ? 1 : -1 : x->place - y->place;
}

static int still_driving(void)
{
    race_standing s;
    int i, n = 0;
    for (i = 0; i < g_rep->ncars; i++)
        race_stand(i, &s), n += !s.wrecked;
    return n;
}

static int hunt_over(void)                               /* has to finish as the first; out of the race = caught */
{
    race_standing fox, me, s;
    float lost, wait;
    int i, c = race_hunt(&lost, &wait);
    if (c < 0)
        return 0;
    race_stand(c, &fox), race_stand(0, &me);
    if (g_roll)                                          /* several hunters: each of them could be the first */
        for (i = 0; i < g_rep->ncars; i++)
            if (i != c)
                race_stand(i, &s), me.finished |= s.finished;
    return lost >= 30 || fox.wrecked ? 2 : fox.finished ? fox.place == 1 ? 1 : 2 : me.finished ? 2 : 0;
}

/* ---- races between computers ---- */
static void act(int what);
static int g_fox_turn = -1;                              /* the seat that was the fox last */
static int g_lan_round;                                  /* the last one that was loaded */
static int g_lan_test;                                   /* 1 opens a game by itself, 2 joins one (--lan) */

static double seconds(void)
{
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f), QueryPerformanceCounter(&t);
    return (double)t.QuadPart / f.QuadPart;
}

static void lan_end_race(void) { roll_close(g_roll), g_roll = NULL; }

static void chosen_arms(short load[22], const int arms[8])     /* own: the weapons a player chose, full */
{
    career_item t;
    int i;
    for (i = 0; i < 22; i++)
        load[i] = -1;
    for (i = 0; i < 8; i++)
        if (arms[i] > 0 && arms[i] <= 22 && career_goods(arms[i] - 1, &t))
            load[arms[i] - 1] = (short)t.full;
}

static void lan_seats(race_options *o, int klass, int same)        /* host: seats become cars, the computer gets the free ones */
{
    int c, i, n = 0, last = 0, human = 0, place[RACE_CARS], tries;
    for (c = 0; c < RACE_CARS; c++)
        if (g_lan.seat[c].here)
            human++, last = c;
    o->ncars = max(last + 1, human + g_set.opponents), o->ncars = min(o->ncars, RACE_CARS);
    for (c = 0; c < o->ncars; c++) {
        const lan_seat *s = &g_lan.seat[c];
        if (s->here) {
            snprintf(o->car[c].car, sizeof o->car[c].car, "%s", s->car), o->car[c].paint = s->paint;
            for (i = 0; cheat_is_car(o->car[c].car) && !g_lan.choice.funny && i < g_ncars; i++)      /* not allowed by the host */
                snprintf(o->car[c].car, sizeof o->car[c].car, "%s", g_cars[i].dir), o->car[c].paint = 0;
            o->gears_by_hand[c] = s->gears, o->pedals_apart[c] = s->pedals, snprintf(o->name[c], sizeof o->name[c], "%.15s", s->name);
            continue;
        }
        for (i = 0, tries = 0; tries < 10000; tries++) {     /* cars that everybody has: not the two of the demo */
            i = g_set.field == 2 && !cheat_is_car(g_cars[g_set.car].dir) ? g_set.car : rand() % g_ncars;
            if (cheat_is_car(g_cars[i].dir))             /* the Funny Car is only for people */
                continue;
            if (g_set.field == 2 || (_stricmp(g_cars[i].dir, "ford") && _stricmp(g_cars[i].dir, "vw") && (g_set.field == 1 || same < 2 || g_cars[i].klass == klass)))
                break;
        }
        snprintf(o->car[c].car, sizeof o->car[c].car, "%s", g_cars[i].dir), o->car[c].paint = rand() % g_cars[i].paints;
    }
    for (c = 0; c < o->ncars; c++)                       /* the computer in front, the people behind it by lot */
        if (!g_lan.seat[c].here)
            o->grid[c] = ++n;
    for (i = 0, c = 0; c < o->ncars; c++)
        if (g_lan.seat[c].here) {
            int k = rand() % (i + 1);
            place[i] = place[k], place[k] = c, i++;
        }
    for (c = 0; c < i; c++)
        o->grid[place[c]] = ++n;
    if (o->hunt) {                                       /* the fox starts from the first place */
        int kind, fox, races, at;
        menu_lan_rules(&kind, &fox, &races), fox--;
        if (fox < 0 || !g_lan.seat[fox].here) {
            if (g_fox_turn < 0)
                g_fox_turn = rand() % RACE_CARS;
            do
                g_fox_turn = (g_fox_turn + 1) % RACE_CARS;
            while (!g_lan.seat[g_fox_turn].here);
            fox = g_fox_turn;
        }
        for (at = 0; o->grid[at] != 1; at++)
            ;
        o->grid[at] = o->grid[fox], o->grid[fox] = 1;
    }
}

static int run_race(race_options o, const menu_level *l);

static void lan_load(void)                               /* everybody: the race the host has described */
{
    race_options o = *lan_race();
    int i, ok;
    const menu_level *l = &g_levels[g_set.track];
    g_lan_round = g_lan.round, g_event = 0, g_armed = g_hunt_end = 0, g_death = o.death;
    g_hunt = !o.hunt ? 0 : o.grid[o.seat] == 1 ? 1 : 2;
    for (int seat = 0; o.hunt && seat < o.ncars; seat++)
        g_fox_turn = o.grid[seat] == 1 ? seat : g_fox_turn;
    leave_replay();
    if (!g_lan.host)
        menu_lan_borrow();
    for (i = 0; i < g_nlevels; i++)
        if (!_stricmp(g_levels[i].dir, o.track) && !_stricmp(g_levels[i].level, o.level))
            l = &g_levels[i], g_set.track = i;
    ok = !_stricmp(l->dir, o.track) && !_stricmp(l->level, o.level);
    for (i = 0; i < o.ncars; i++) {                      /* only cars that are there: the names came over the net */
        int k, there = 0;
        for (k = 0; k < g_ncars; k++)
            there |= !_stricmp(g_cars[k].dir, o.car[i].car);
        ok &= there;
    }
    o.sound = 1;
    if (ok)
        ok = run_race(o, l);
    if (ok && (g_roll = roll_open(g_lan.host, o.seat, o.people, 15)) == NULL)
        ok = 0;
    lan_loaded(ok ? NULL : "no");
    log_line("lan: race %d %s, seat %d of %d cars, people %x", g_lan.round, ok ? "loaded" : "not loaded", o.seat, o.ncars, o.people);
    if (!ok)
        g_live = 0, menu_scene(), g_menu = 1, menu_open(SCREEN_LOBBY);
}

static void lan_test(void)                               /* --lan open / join: one race without hands, then the end */
{
    static double at, began;
    int c, n = 0, ready = 1, want = getenv("N2_LAN") ? atoi(getenv("N2_LAN")) : 2;
    static int raced, told, shown, calm;
    lan_game g;
    if (g_roll) {                                        /* a check sum every 10 s, a picture, the end after a minute */
        roll_state st;
        unsigned sum;
        int played;
        roll_look(g_roll, &st);
        if (st.sure / 600 > told && roll_sum(g_roll, st.sure / 600 * 600, &sum))
            told = st.sure / 600, c = audio_busy(&played), log_line("lan: sum %08x after %d, apart %x, again %d, behind %d, people %x, %d voices of %d", sum, told * 600, st.apart, st.again, st.behind, st.people, c, played);
        if ((st.now > 1200 && shown < 2) || (shown < 3 && (g_lan.broken > 4 || st.back > 20)))
            shown = shown < 2 && st.now > 1200 ? 2 : 3, g_mark = 1;
        if (!raced)
            began = seconds(), roll_dump = getenv("N2_DUMP") ? atoi(getenv("N2_DUMP")) : 0;
        if (getenv("N2_CUT")) {                          /* from,for: seconds without a line */
            int from = 0, len = 0;
            sscanf(getenv("N2_CUT"), "%d,%d", &from, &len);
            if (lan_cut != (seconds() - began > from && seconds() - began < from + len))
                lan_cut ^= 1, log_line("lan: test: line %s", lan_cut ? "cut" : "whole again");
        }
        if (seconds() - began > (getenv("N2_GIVEUP") && (!g_lan.host || atoi(getenv("N2_GIVEUP")) == 3) ? 20 : getenv("N2_RACES") ? 1500 : 65) && (g_lan.host || getenv("N2_GIVEUP"))) {
            if (getenv("N2_GIVEUP") && atoi(getenv("N2_GIVEUP")) == 3)
                g_quit = 1;                              /* as if the window was closed */
            else
                act(MENU_GIVEUP);
        }
    }
    if (seconds() < at)
        return;
    at = seconds() + 1.5;
    raced |= g_roll != NULL;
    if (raced && !g_roll) {
        static int wait;
        if (g_lan.phase == LAN_LOBBY && g_lan.done < g_lan.choice.races) {        /* the next one of the series */
            g_mark = 1, raced = told = 0, shown = 1;
            act(MENU_LEAVE);
            return;
        }
        if (getenv("N2_GIVEUP") && atoi(getenv("N2_GIVEUP")) == 2) {     /* one more round */
            if (++wait == 1)
                act(MENU_LEAVE);
            else
                g_mark = 1, raced = told = 0;
            return;
        }
        g_quit = ++wait > 2;
        return;
    }
    if (getenv("N2_KIND") && g_lan.host)
        menu_lan_set_rules(atoi(getenv("N2_KIND")), getenv("N2_RACES") ? atoi(getenv("N2_RACES")) : 1);
    if (getenv("N2_WORD") && !menu_lan_word()[0])
        menu_lan_set_word(getenv("N2_WORD"));
    if (g_lan.host && g_lan.phase == LAN_LOBBY && getenv("N2_REMOVE") && g_lan.seat[1].here && !g_roll && ++calm > 4)
        lan_remove(1);
    if (g_lan.phase == LAN_OFF)
        act(g_lan_test == 1 ? MENU_LANOPEN : MENU_LAN);
    else if (g_lan.phase == LAN_LOOKING && lan_games(&g, 1)) {
        if (++calm == 1)
            g_mark = 1;
        else
            calm = 0, act(MENU_LANJOIN);
    }
    else if (g_lan.phase == LAN_LOBBY && !g_roll) {
        for (c = 0; c < RACE_CARS; c++)
            n += g_lan.seat[c].here, ready &= c == g_lan.boss || !g_lan.seat[c].here || g_lan.seat[c].ready;
        if (g_lan.host && n >= want && ready)
            act(MENU_LANRACE);
        else if (!g_lan.host)
            g_lan.seat[g_lan.me].ready = 1;
        if (getenv("N2_ROW") && !shown && !calm && n >= want) {          /* the lobby's picture with another row chosen */
            int k;
            for (k = atoi(getenv("N2_ROW")); k > 0; k--)
                menu_key(KEY_DOWN);
        }
        if (shown < 1 && n >= want && ++calm > 2)
            shown = 1, g_mark = 1;
        for (c = 0; c < g_ncars && !g_lan.host && getenv("N2_CAR"); c++)
            if (!_stricmp(g_cars[c].dir, getenv("N2_CAR")) && g_set.car != c)
                g_set.car = c, act(MENU_CAR);
    }
}

static void lan_step(void)                               /* every picture */
{
    static int was;
    if (g_lan_test)
        lan_test();
    if (g_lan.phase == LAN_OFF && !was)
        return;
    if (g_lan.phase >= LAN_LOBBY)
        menu_lan_step();
    lan_pump(seconds(), g_roll);
    if (g_lan.phase == LAN_OFF && was > LAN_LOOKING) {   /* the host is gone */
        const char *bad = g_lan.bad;
        menu_lan_return();
        if (g_roll)
            results();
        else {
            lan_look(), g_lan.bad = bad;
            menu_scene(), g_menu = 1, menu_open(SCREEN_LAN);
        }
    }
    if (g_lan.phase == LAN_LOBBY && was == LAN_JOINING)
        menu_open(SCREEN_LOBBY);
    if (g_lan.phase == LAN_LOBBY && !g_lan.host && !g_roll && menu_lan_borrow() && !g_live)
        act(MENU_TRACK);
    if (g_lan.phase == LAN_LOADING && g_lan.round != g_lan_round) {
        if (g_roll)
            lan_end_race();
        lan_load();
    }
    if (g_lan.phase == LAN_LOBBY && g_roll)              /* the host has ended it */
        results();
    was = g_lan.phase;
}

#ifdef N2_MOVIE
static void mv_field(race_options *o);
#endif
/* Warm-up: "laps alone directly before the race; Esc ends it and leads straight to the start" (readme of the update 1.0.2) */
static struct { race_options o; const menu_level *level; int hunt, death, armed; } g_held;

static int warm_up(const race_options *o, const menu_level *l)
{
    race_options w = *o;
    g_held.o = *o, g_held.level = l, g_held.hunt = g_hunt, g_held.death = g_death, g_held.armed = g_armed;
    w.ncars = 1, w.endless = 1, w.grid[0] = 1;
    w.damage = w.items = w.hunt = w.death = w.armed = 0;
    g_hunt = g_death = g_armed = 0, g_warm = 1;
    if (!run_race(w, l))
        return g_warm = 0;
    snprintf(g_hint, sizeof g_hint, "%s", g_set.german ? "Warm-up:  F12 Abstimmung,  Esc startet das Rennen" : "Warm-up:  F12 set-up,  Esc starts the race"), g_hint_left = 8;
    return 1;
}

static void warm_end(void)
{
    race_options o = g_held.o;
    o.spring = g_set.spring, o.gears = g_set.gears, o.tyres = g_set.tyres;
    g_hunt = g_held.hunt, g_death = g_held.death, g_armed = g_held.armed, g_warm = 0, g_hint_left = 0;
    run_race(o, g_held.level);
}

static int start_race(void)
{
    static const int weather[WEATHERS] = {0, 1, 2, 3, 0, 1, 0, 2};     /* fog, evening, morning are only light */
    const menu_level *l = &g_levels[g_set.track];
    race_options o = {0};
    int i, k, klass = g_cars[g_set.car].klass, same = 0, tries;
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    srand((unsigned)t.QuadPart);
    leave_replay();
    g_warm = 0;
    if (g_event == 4) {
        menu_career(), l = &g_levels[g_set.track], klass = g_cars[g_set.car].klass;
        if (!career_mine())
            return 0;
    }
    g_death = (g_event == 0 && g_set.hunt == 3) || (g_event == 5 && career_death());
    g_hunt = g_death ? 0 : g_event == 0 ? g_set.hunt : g_event == 5 && career_hunt() ? menu_hunter() : 0;
    if (g_event == 5 && g_hunt) {                        /* with the own car */
        menu_career(), menu_special(), l = &g_levels[g_set.track], klass = g_cars[g_set.car].klass;
        if (!career_mine())
            return 0;
    } else if (g_event == 5 && career_death() && career_weapon_car() && menu_car_index(career_weapon_car()->car) >= 0) {   /* the own weapon car */
        klass = menu_special(), l = &g_levels[g_set.track];
        g_set.car = menu_car_index(career_weapon_car()->car), g_set.paint = career_weapon_car()->paint, g_set.old = 0;
    } else if (g_event == 5) {                           /* any car of the class, lent */
        klass = menu_special(), l = &g_levels[g_set.track];
        for (i = k = 0; i < g_ncars; i++)
            if (klass && g_cars[i].klass == klass && !cheat_is_car(g_cars[i].dir) && rand() % ++k == 0)
                g_set.car = i, g_set.paint = 0;
        if (!k)
            return 0;
    }
    if (g_event == 6) {                                  /* race series: own car, chosen track */
        menu_series(), l = &g_levels[g_set.track], klass = g_cars[g_set.car].klass;
        if (!career_mine())
            return 0;
    }
    if (g_event == 7)                                    /* test drive: the dealer's car on a track by lot, 0x52e0d9 */
        g_set.track = rand() % (g_nlevels - g_nhidden), g_set.weather = g_set.reverse = 0, l = &g_levels[g_set.track];
    if (g_event == 3)
        menu_arcade(), l = &g_levels[g_set.track], klass = g_cars[g_set.car].klass;
    if (g_set.random && (g_event < 3 || g_event == 6))
        g_set.weather = rand() % WEATHERS;
    snprintf(o.track, sizeof o.track, "%s", l->dir), snprintf(o.level, sizeof o.level, "%s", l->level);
    o.weather = weather[g_set.weather], o.strength = g_set.strength, o.damage = g_set.damage, o.items = g_set.items != 0;
    o.sound = 1, o.autopilot = g_demo, o.manual_gears = g_set.manual, o.seed = (unsigned)t.QuadPart, o.ncars = 1 + g_set.opponents;
    o.reversed = g_set.reverse & 1, o.mirrored = g_set.reverse >> 1, o.nitro = g_set.nitro, o.trees = g_set.trees, o.realistic = g_set.realistic, o.alone = !g_set.wait;
    o.pedals = !g_set.brakeback, o.gravity = g_set.gravity, o.grip = g_set.grip, o.n1plain = g_set.n1plain, o.n1arms_off = g_set.n1arms_off;
    o.spring = g_set.spring, o.gears = g_set.gears, o.tyres = g_set.tyres;
    if (ALONE) {                                         /* alone, and always comparable */
        o.ncars = 1, o.endless = g_event != 2;
        o.damage = o.items = o.nitro = o.realistic = 0, o.gravity = 180, o.grip = 100;
    }
    if ((g_hunt || g_death) && o.ncars < 2)
        o.ncars = 2;
    for (i = 0; i < g_ncars; i++)
        same += g_cars[i].klass == klass;
    for (k = 0; k < o.ncars; k++) {
        i = g_set.car;
        for (tries = 0; k && (g_set.field < 2 || cheat_is_car(g_cars[g_set.car].dir)) && tries < 10000; tries++) {
            i = rand() % g_ncars;
            if (cheat_is_car(g_cars[i].dir))             /* the Funny Car is only for the player */
                continue;
            if (g_ncars < 2 || (i != g_set.car && (g_set.field == 1 || same < 2 || g_cars[i].klass == klass)))
                break;
        }
        snprintf(o.car[k].car, sizeof o.car[k].car, "%s", g_cars[i].dir);
        o.car[k].paint = k ? menu_paint_lot(i, rand()) : menu_paint(i, g_set.paint);
        o.grid[k] = k ? k : o.ncars;
    }
#ifdef N2_MOVIE
    mv_field(&o);
#endif
    if (g_event == 3) {
        int cars[8], paints[8];
        arcade_field(g_set.car, g_set.paint, cars, paints);
        for (k = 0, o.ncars = 8; k < 8; k++) {
            snprintf(o.car[k].car, sizeof o.car[k].car, "%s", g_cars[cars[k]].dir);
            o.car[k].paint = k ? menu_paint_lot(cars[k], paints[k]) : menu_paint(cars[k], paints[k]), o.grid[k] = g_arc.driver[k].grid;       /* as the last race ended */
        }
        o.items = klass == 9;                            /* 0x405d92: the class with weapons */
        o.strength = arcade_strength(g_set.strength);
        log_line("arcade: race %d of %d, level %d, score %d", g_arc.next + 1, g_arc.nplan, g_arc.level, g_arc.score);
    }
    if (g_event == 4 || g_event == 6 || (g_event == 5 && g_hunt)) {
        const career_class *c = &g_car_game.c[g_class];
        const career_car *m = career_mine();
        int d;
        for (d = 1, o.ncars = 1, g_driver_of[0] = 0; d < 8; d++) {
            if (g_event == 4 && c->out[d])               /* knocked out */
                continue;
            k = o.ncars++, g_driver_of[k] = d;
            for (i = 0; i < g_ncars; i++)
                if (!_stricmp(g_cars[i].dir, c->rival[d]))
                    snprintf(o.car[k].car, sizeof o.car[k].car, "%s", g_cars[i].dir), o.car[k].paint = menu_paint_lot(i, rand());
            snprintf(o.name[k], sizeof o.name[k], "%.17s", strcmp(c->name[d], "-") ? c->name[d] : "");
        }
        for (k = 0; k < o.ncars; k++)                    /* as the last race ended, without gaps */
            for (d = 0, o.grid[k] = 1; d < o.ncars; d++)
                o.grid[k] += c->grid[g_driver_of[d]] < c->grid[g_driver_of[k]];
        memcpy(o.part, m->part, sizeof o.part), memcpy(o.wear, m->wear, sizeof o.wear);
        o.items = g_event == 4 && c->ko & 2, o.realistic = 0, o.damage = 1, o.nitro = m->nitro, o.gravity = 180, o.grip = 100, o.strength = career_strength(g_event == 5 && career_death() ? 3 : g_class);
        g_lap_points = g_lap_seen = 0;
        log_line("career: class %d, league %d, race %d of %d, money %d, parts %d %d %d %d %d", g_class, c->league, c->next + 1, career_races(c), g_car_game.money, m->part[0], m->part[1], m->part[2], m->part[3], m->part[4]);
    }
    if (g_event == 6) {
        for (k = 0; k < 8; k++)
            o.grid[k] = k ? k : 8;
        o.items = menu_series();
    } else if (g_event == 5 && g_hunt) {
        for (k = 0; k < 8; k++)
            o.grid[k] = k ? k : 8;
        o.items = career_hunt() > 1;
    } else if (g_event == 5) {
        for (k = 0, o.ncars = 8; k < 8; k++) {
            do
                i = k ? rand() % g_ncars : g_set.car;
            while (g_cars[i].klass != klass || (k && cheat_is_car(g_cars[i].dir)));
            snprintf(o.car[k].car, sizeof o.car[k].car, "%s", g_cars[i].dir);
            o.car[k].paint = k ? menu_paint_lot(i, rand()) : menu_paint(i, 0), o.grid[k] = k ? k : 8;
        }
        o.items = o.realistic = o.nitro = 0, o.damage = 1, o.gravity = 180, o.grip = 100, o.strength = career_strength(3);
        g_lap_points = g_lap_seen = 0;
        log_line("career: special race of class %d", klass);
    }
    if (g_event == 0 && g_set.items == 2 && o.items) {   /* own: the eight chosen, the computer as in the career (0x4a0a60) */
        for (k = 1, o.armed = 1; k < RACE_CARS; k++)
            career_rival_arms(o.load[k]);
        chosen_arms(o.load[0], g_set.arms);
    }
    if (o.items && g_event >= 4) {                       /* what was bought, not everything */
        for (k = 1, o.armed = 1; k < o.ncars; k++)
            career_rival_arms(o.load[k]);
        for (i = 0; i < 22; i++)
            o.load[0][i] = -1;
        for (i = 0; i < 8; i++)                          /* the set for the races (player +0x1b0) */
            if (g_car_game.set[g_car_game.active][i])
                k = g_car_game.set[g_car_game.active][i] - 1, o.load[0][k] = (short)(g_car_game.item[k] - 1);
        log_line("weapons of the player: set %d", g_car_game.active + 1);
    }
    g_armed = o.armed;
    if ((o.death = g_death) != 0) {
        o.alone = o.damage = o.items = 1;
        for (k = 0, o.armed = g_event == 5; k < o.ncars && o.armed; k++)    /* the lent car comes armed, too */
            career_rival_arms(o.load[k]);
        log_line("death match");
    }
    if ((o.hunt = g_hunt != 0) != 0) {
        for (k = 0; k < o.ncars && g_hunt == 1; k++)     /* the fox is in front */
            o.grid[k] = k + 1;
        for (k = 0; k < o.ncars && g_hunt == 2; k++)     /* a hunter right behind it, as the original since 1.0.1 */
            o.grid[k] = k == 1 ? 1 : k ? k + 1 : 2;
        o.alone = 1, g_hunt_end = 0;
        log_line("fox hunting, the player is %s", g_hunt == 1 ? "the fox" : "a hunter");
    }
    if (g_event >= 4 && (o.hunt || o.death))             /* career: as n2_std, the engine drives these modes at 100 % (0x46d254) */
        o.strength = 100;
    o.laps = ALONE ? g_set.triallaps : menu_laps();
    if (g_lan.phase == LAN_LOBBY && g_lan.host) {        /* goes to everybody; lan_load brings it back */
        int kind, fox, races;
        menu_lan_rules(&kind, &fox, &races);
        o.hunt = kind == 1, o.death = kind == 2;
        if (o.death)
            o.damage = o.items = 1;
        o.alone |= kind != 0;
        lan_seats(&o, klass, same);
        for (k = 0, o.armed = !o.death && g_set.items == 2 && o.items; k < o.ncars && o.armed; k++)
            if (g_lan.seat[k].here)
                chosen_arms(o.load[k], g_lan.seat[k].arms);
            else
                career_rival_arms(o.load[k]);
        g_lan.choice.weather = g_set.weather;
        return lan_start(&o);
    }
    if (g_set.warmup && !ALONE && !g_direct && !o.people)
        return warm_up(&o, l);
    return run_race(o, l);
}

static int run_race(race_options o, const menu_level *l)
{
    n2d_replay *r;
    const char *bad;
    if ((r = calloc(1, sizeof *r)) == NULL)
        return 0;
    if (!show_track(l->dir, chosen_level()))
        bad = "the track cannot be loaded";
    else {
        g_laps = o.laps;
        bad = race_start(g_game_dir, &o, r);
    }
    log_line("race: %s %s, car %s, weather %d, %d laps, %d opponents of %d %%, damage %d, weapons %d, seed %u", l->dir, l->level, o.car[0].car,
             g_set.weather, o.laps, o.ncars - 1, o.strength, o.damage, o.items, o.seed);
    {
        char line[400] = "";
        int c;
        for (c = 0; c < o.ncars; c++)                    /* paint from OLD_PAINT on: the look of the demo */
            snprintf(line + strlen(line), sizeof line - strlen(line), " %s/%d", o.car[c].car, o.car[c].paint);
        log_line("cars:%s", line);
    }
    log_line("picture: full screen %d, scale %d %%, smooth edges %d, shadows %d, corners %d, glow %d, hdr %d, paint %d, air %d, nature %d, blur %d, calm %d, vsync %d, vibration %d %%", g_set.full,
             g_set.scale * 25, 1 << g_set.aa, g_set.shadows, g_set.corners, g_set.glow, g_set.hdr, g_set.gloss, g_set.air, g_set.nature, g_set.blur, g_set.calm, g_set.vsync, g_set.rumble), log_line("picture: eye adaptation %d", g_set.eye);
    log_line("event %d, springs %d, gears %d, tyres %d, tuning (engine, tyres, brakes, suspension, body) %d %d %d %d %d", g_event, o.spring, o.gears, o.tyres, o.part[0], o.part[1], o.part[2], o.part[3], o.part[4]);
    career_track(o.level, o.reversed | o.mirrored << 1);         /* for the prize money by the track (0x489740) */
    if (g_event == 4)
        log_line("career: prize pot %d", (int)career_pot(o.laps, 0));
    log_line("options: reversed %d, mirrored %d, nitro %d, solid trees %d, realistic %d, opponents wait %d, field %d, gravity %d, grip %d", o.reversed, o.mirrored, o.nitro, o.trees,
             o.realistic, g_set.wait, g_set.field, o.gravity, o.grip);
    if (bad || !show_replay(r)) {
        log_line("race did not start: %s", bad ? bad : "not enough memory");
        if (bad)
            n2d_replay_free(r);
        menu_results(NULL, 0, bad ? bad : "not enough memory");
        menu_scene(), g_menu = 1, menu_open(SCREEN_FAILED);
        return 0;
    }
    r->sky = g_set.weather + 1;
    g_race_sky = g_set.weather, g_back = g_set.reverse, g_best = 0, g_news = 0, g_new[0] = 0;
    g_nitro = o.nitro;
    g_counts = (!g_demo || g_check) && !g_warm && g_event < 4 && !g_hunt && !o.people && !o.items && !o.nitro && !o.realistic && o.gravity == 180 && o.grip == 100;
    snprintf(g_raced_level, sizeof g_raced_level, "%s", l->level);
    find_ghost();
    memset(g_down, 0, sizeof g_down);
    music_play();
    g_stage = g_live = 1, g_raced = 1, g_play = 1, g_menu = g_pause = 0, g_left = g_after = 0, g_wheel = 0, g_arrow_shown = 0;
    if (!ON_CAR)
        g_view = VIEW_CHASE;
    return 1;
}

static int by_place(const void *a, const void *b) { return ((const race_standing *)a)->place - ((const race_standing *)b)->place; }

static int g_given_up;
static void arcade_result(race_standing *s)              /* sorted by place; lap: which car */
{
    const char *name[8];
    int place[8], fresh[64], n, i, what;
    if (g_given_up) {                                    /* behind all others */
        race_standing me = s[0];
        for (i = n = 0; i < 8; i++)
            if (s[i].lap == 0)
                me = s[i];
            else
                s[n++] = s[i];
        s[7] = me, s[7].finished = 0, s[7].wrecked = 1;
    }
    for (i = 0; i < 8; i++)
        place[s[i].lap] = i + 1, name[s[i].lap] = s[i].name;
    what = arcade_done(g_arc_race, place, name, fresh, &n);
    log_line("arcade: place %d, points %d, score %d, standing %d, %s%d new cars", place[0], g_table_after[0].points, g_arc.score, g_table_after[0].standing,
             what & ARCADE_OVER ? "game over, " : what & ARCADE_WON ? "won, " : what & ARCADE_UP ? "next level, " : "", n);
    menu_after(what, fresh, n);
    if (what & ARCADE_OVER)
        eddi_say("DivAVIs\\gameover");
    else
        eddi_place(place[0], 0);
}

static void keep_wear(void)
{
    career_car *m = career_mine();
    int i;
    for (i = 0; m && i < 12; i++) {
        int w = (int)(race_damage(0, i) * 100.0);       /* cut, as the race end 0x41a7f8 writes it to driver +0x62 (std) */
        m->wear[i] = w < 0 ? 0 : w > 100 ? 100 : w;
    }
    for (i = 0; g_armed && i < 22; i++)
        if (g_car_game.item[i] > 1)
            g_car_game.item[i] = 1 + max(race_ammo(i), 0);
}

static void career_result(const race_standing *s, int n)        /* sorted by place; lap: which car */
{
    int place[8] = {0}, i, out = 0;
    const char *name[8] = {0};
    for (i = 0; i < n; i++)
        place[g_driver_of[s[i].lap]] = i + 1, name[g_driver_of[s[i].lap]] = s[i].name, out = s[i].lap ? out : s[i].wrecked;
    if (g_given_up) {                                    /* the last one */
        for (i = 1; i < 8; i++)
            place[i] -= place[i] > place[0];
        place[0] = n, out = 2;
    }
    keep_wear();
    i = g_car_game.money;
    career_done(place, name, g_lap_points, g_laps, out, (int)(g_laps * g_lap_km + 0.5f));
    menu_after_career();
    log_line("career: place %d, out %d, lap points %d of %d, money %d -> %d, strength %d %d %d %d", place[0], out, g_lap_points, g_laps * n, i, g_car_game.money, g_car_game.str[0], g_car_game.str[1], g_car_game.str[2], g_car_game.str[3]);
}

static int g_time_up;                                    /* and over for all, not only left by this player */
static void lan_points(const race_standing *s, int n, int fox, int points[RACE_CARS])         /* sorted by place; lap: which car. points by seat */
{
    static const int by[RACE_CARS] = {10, 6, 4, 3, 2, 1, 0, 0};          /* the arcade game's */
    int i;
    for (i = 0; i < n && i < RACE_CARS; i++) {
        int c = s[i].lap, seat = !c ? g_lan.me : c == g_lan.me ? 0 : c;
        points[seat] = !g_hunt ? by[i] : g_hunt_end == 1 ? c == fox ? 9 : 1 : c == fox ? 1 : 5;
    }
}

static void results(void)
{
    int together = g_roll != NULL, points[RACE_CARS] = {0};
    race_boost(0, 1), race_crickets(NULL, 0, 1);
    log_line("race ends");
    race_standing s[RACE_CARS], me;
    char hunt[64] = "";
    menu_result r[RACE_CARS];
    int i, n = g_rep->ncars, fox = -1;
    memset(r, 0, sizeof r);
    for (i = 0; i < n; i++)
        race_stand(i, &s[i]), s[i].lap = i;              /* lap: which car it is */
    qsort(s, (size_t)n, sizeof *s, by_place);
    if (g_death)
        qsort(s, (size_t)n, sizeof *s, by_survival);
    if (g_event == 3 && n == 8)
        arcade_result(s);
    if (g_event == 4)
        career_result(s, n);
    if (g_hunt) {
        float lost, wait;
        int won;
        fox = race_hunt(&lost, &wait);
        if (!g_hunt_end) {                               /* the player is out: who is ahead now? */
            race_stand(fox, &s[0]), g_hunt_end = s[0].place == 1 && fox ? 1 : 2;
            for (i = 0; i < n; i++)
                race_stand(i, &s[i]), s[i].lap = i;
            qsort(s, (size_t)n, sizeof *s, by_place);
        }
        won = !g_given_up && (g_hunt == 1) == (g_hunt_end == 1);
        log_line("hunt: fox is car %d, %s, lost %.1f s, the player %s", fox, g_hunt_end == 1 ? "escaped" : "caught", lost, won ? "wins" : "loses");
        if (g_event == 5) {
            race_stand(0, &me), keep_wear();
            career_hunt_done(g_hunt == 1, won, g_laps, g_given_up ? 2 : me.wrecked, (int)(g_laps * g_lap_km + 0.5f)), menu_after_career();
        }
        snprintf(hunt, sizeof hunt, g_set.german ? "%s: %s" : "%s: %s", won ? (g_set.german ? "Gewonnen" : "You win") : (g_set.german ? "Verloren" : "You lose"),
                 g_hunt_end == 1 ? (g_set.german ? "Der Fuchs ist entkommen" : "The fox has escaped") : (g_set.german ? "Der Fuchs ist gefangen" : "The fox is caught"));
        if (g_check)
            printf("%s (player %s), frame %d, lost %.1f, fox wrecked %d\n", hunt, g_hunt == 1 ? "fox" : "hunter", g_rep->nframes, lost, race_out(fox));
    }
    if (g_event == 6)
        keep_wear();
    for (i = 0; g_event == 6 && i < n; i++)
        if (s[i].lap == 0)
            career_series_done(g_given_up ? n : i + 1, g_lap_points, g_laps, g_given_up ? 2 : s[i].wrecked, (int)(g_laps * g_lap_km + 0.5f)), menu_after_career();
    for (i = 0; g_event == 5 && !g_hunt && i < n; i++)
        if (s[i].lap == 0) {
            career_special_done(g_given_up ? n : i + 1, g_lap_points, g_laps, g_given_up ? 2 : s[i].wrecked), menu_after_career();
            log_line("career: special race, place %d, money %d", i + 1, g_car_game.money);
        }
    g_given_up = 0;
    for (i = 0; i < n; i++) {
        n2d_car *c = &g_car[s[i].lap].info;
        snprintf(r[i].name, sizeof r[i].name, "%s", s[i].name), snprintf(r[i].car, sizeof r[i].car, "%s", c->title);
        r[i].time = s[i].finished && !s[i].wrecked ? s[i].total : 0, r[i].best = s[i].best_lap;
        r[i].mine = s[i].lap == 0, r[i].out = s[i].wrecked;
        if (g_hunt && g_hunt_end == 2 && s[i].lap == fox)
            r[i].time = 0, r[i].out = r[i].out ? 1 : 2;
        if (g_death)
            r[i].time = s[i].wrecked ? race_survived(s[i].lap) : 0, r[i].out = s[i].wrecked ? 1 : 3, r[i].best = 0;
        if (g_check)
            printf("%d. %s%s %.2f s, best lap %.2f%s\n", i + 1, r[i].car, r[i].mine ? " (player)" : "", r[i].time, r[i].best, r[i].out ? ", out" : "");
    }
    menu_results(r, n, NULL);
    if (!g_event && !together && !g_hunt && !g_death && n > 1)           /* as in the original after every race */
        for (i = 0; i < n; i++)
            if (s[i].lap == 0)
                eddi_place(n < 8 && i == n - 1 ? 8 : i + 1, s[i].wrecked ? 1 : !s[i].finished ? 2 : 0);
    if (g_new[0] && !together && strstr(g_new, g_set.german ? "Strecken" : "track"))
        eddi_once(6, "willis07");
    if (hunt[0])
        menu_note(hunt);
    if (together && g_lan.choice.races > 1) {
        char text[80];
        lan_points(s, n, fox, points);
        snprintf(text, sizeof text, g_set.german ? "Rennen %d von %d:  %d Punkte f\xfcr dich" : "Race %d of %d:  %d points for you",
                 g_lan.done + (g_lan.phase == LAN_RACING), g_lan.choice.races, points[g_lan.me]);
        menu_note(text);
    }
    if (g_new[0])
        menu_note(g_new);
    g_new[0] = 0;
    for (i = 0; i < n; i++)
        if (g_set.adapt && !g_hunt && !g_death && g_event < 4 && n > 1 && s[i].lap == 0 && s[i].finished && !s[i].wrecked) {
            char text[80];
            int now = race_adapt(g_set.strength);
            snprintf(text, sizeof text, now == g_set.strength ? (g_set.german ? "Gegnerst\xe4rke bleibt %d %%" : "Opponents stay at %d %%")
                     : (g_set.german ? "Gegnerst\xe4rke jetzt %d %%" : "Opponents now at %d %%"), now);
            log_line("strength of the opponents %d -> %d %%", g_set.strength, now);
            g_set.strength = now < 20 ? 20 : now;
            menu_note(text);
        }
    if (together) {
        roll_state st;
        roll_look(g_roll, &st);
        unsigned sum = 0;
        roll_sum(g_roll, st.sure / ROLL_RATE * ROLL_RATE, &sum);
        log_line("lan: %d steps, %d decided, apart %x, sum %08x after %d", st.now, st.sure, st.apart, sum, st.sure / ROLL_RATE * ROLL_RATE);
        race_stand(0, &me);
        if (g_lan.host && !g_time_up && race_people_left() > !(me.finished || me.wrecked))
            lan_yield();                                 /* the others go on */
        else
            lan_score(points);
        log_line("lan: race over, hunt %d end %d, death %d; points of this one %d %d %d %d, together %d %d %d %d after %d", g_hunt, g_hunt_end, g_death, points[0], points[1], points[2], points[3],
                 g_lan.points[0], g_lan.points[1], g_lan.points[2], g_lan.points[3], g_lan.done);
        g_time_up = 0;
        lan_end_race(), lan_over();
    }
    race_quiet();
    g_live = 0, g_frame = 0, g_view = VIEW_CHASE;
    memset(g_behind, 0, sizeof g_behind);
    g_menu = 1, menu_open(SCREEN_RESULT);
}

#define HELD(what) (g_down[g_bind[BIND_KEYS][what][0]] || g_down[g_bind[BIND_KEYS][what][1]])     /* g_down[0] stays 0 */
static race_input driver_input(double dt)                /* keys move the steering wheel gradually */
{
    static const int flag[CTLS] = {0, 0, 0, 0, RACE_HANDBRAKE, RACE_GEAR_UP, RACE_GEAR_DOWN, RACE_LAUNCH, RACE_FIRE, RACE_NEXT_ITEM, RACE_LAST_ITEM, RACE_RESET, RACE_HORN, 0};
    race_input in = g_pad;
    int i, left = HELD(CTL_LEFT) || g_pad_turn < 0, right = HELD(CTL_RIGHT) || g_pad_turn > 0;
    float want = (float)(right - left), way = want - g_wheel, most = (float)dt * (want == 0 || want * g_wheel < 0 ? 6.0f : 3.0f);
    g_wheel += way > most ? most : way < -most ? -most : way;
    if (g_wheel != 0)
        in.steer = g_wheel;
    if (HELD(CTL_GAS))
        in.pedal = 1;
    if (HELD(CTL_BRAKE))
        in.pedal = -1;
    for (i = 0; i < CTLS; i++)
        in.keys |= HELD(i) ? flag[i] : 0;
    return in;
}

static race_input lan_test_input(void)                   /* --lan: somebody who drives badly */
{
    race_input in = {0};
    float x = g_rep->nframes / 60.0f + 5 * g_lan.me;
    in.pedal = 1, in.steer = 0.4f * sinf(x * 1.3f) * sinf(x * 0.31f);
    if (g_rep->nframes % 500 > 460)
        in.keys = RACE_RESET;
    if (g_rep->nframes % 90 < 10)
        in.keys |= RACE_FIRE;
    return in;
}

static int lan_decided(void)                             /* by the race's own clock, so that it is the same moment for all of them */
{
    static int round, over, alone, first, any;           /* since which step: decided, nobody left, a player through, a car through; 0 = not yet */
    roll_state st;
    race_standing s;
    int i, now, end, people = race_people_left(), player = 0, car = 0;
    roll_look(g_roll, &st), now = max(st.now, 1);
    if (round != g_lan_round || now < over || now < first)
        round = g_lan_round, over = alone = first = any = 0;
    for (i = 0; i < g_rep->ncars; i++) {
        race_stand(i, &s);
        if (s.finished && !s.wrecked)
            car = 1, player |= g_lan.seat[!i ? g_lan.me : i == g_lan.me ? 0 : i].here;
    }
    over = !(g_hunt ? hunt_over() : g_death ? still_driving() < 2 : !people) ? 0 : over ? over : now;
    alone = people ? 0 : alone ? alone : now;
    first = !player ? 0 : first ? first : now, any = !car ? 0 : any ? any : now;
    if (over)
        return now > over + 6 * ROLL_RATE;
    if (g_death)
        return alone && now > alone + 20 * ROLL_RATE;
    if (g_hunt)
        return 0;
    end = first ? first + 60 * ROLL_RATE : 0;            /* a minute for the others; three after a computer driver */
    end = any && (!end || any + 180 * ROLL_RATE < end) ? any + 180 * ROLL_RATE : end;
    if (end && g_live == 1 && end - now < 30 * ROLL_RATE)
        snprintf(g_hint, sizeof g_hint, g_set.german ? "Das Rennen endet in %d s" : "The race ends in %d s", max(end - now, 0) / ROLL_RATE), g_hint_left = 1;
    return end && now > end;
}

static void race_time(double dt)
{
    n2d_pose p;
    int n, i, going = 1;
    static int boost;
    float t = 1 - expf(-(float)dt * 7);
    g_left += dt * RACE_RATE;
    n = (int)g_left, g_left -= n;
    for (; n > 0 && going; n--) {
        race_input in = driver_input(1.0 / RACE_RATE);
        if (g_roll) {                                    /* together: begins when all have loaded, stops for nobody */
            roll_state st;
            if (g_menu)
                memset(&in, 0, sizeof in);
            if (g_lan_test)
                in = lan_test_input();
            if (g_lan.phase != LAN_RACING)
                continue;
            going = roll_tick(g_roll, &in), roll_look(g_roll, &st);
            if (!st.back)                            /* not in fast motion */
                race_listen();
            lan_post(g_roll);
        } else
            going = race_step(&in);
        if (ALONE && g_live == 1 && !race_error())
            ghost_step();
        g_nitro = g_nitro ? 1 + ((in.keys & RACE_LAUNCH) != 0) : 0;
        boost = g_nitro > 1 && in.pedal > 0 && g_live == 1;
    }
    race_boost(boost, dt);
    if (g_rep && g_rep->nframes > 0)
        n1_noises(g_rep->nframes - 1, 1);
    race_crickets(g_set.nature && (g_set.weather == 1 || g_set.weather == 5) ? g_levels[g_set.track].dir : NULL, g_set.track_sounds * 0.001f, dt);
    if (g_event >= 4 && g_event != 7 && g_live == 1 && !g_warm)
        count_laps();
    arrow_time(dt);
    g_frame = max(g_rep->nframes - 2 + g_left, 0);
    p = pose_at(g_follow, g_frame);
    for (i = 0; i < 3; i++)
        g_behind[i] = g_behind[i] == 0 ? p.rot[6 + i] : g_behind[i] + (p.rot[6 + i] - g_behind[i]) * t;
    if (race_error()) {
        log_line("race broke off: %s", race_error());
        if (g_roll)
            lan_end_race(), lan_yield();
        menu_results(NULL, 0, race_error());
        menu_scene(), g_menu = 1, menu_open(SCREEN_FAILED);
        return;
    }
    if (g_live == 1) {
        race_standing s;
        race_stand(0, &s);
        g_news = max(g_news - dt, 0), g_hint_left = max(g_hint_left - dt, 0);
        lap_news(s.best_lap);
        if (g_event == 2 && s.finished && !s.wrecked)
            keep_ghost(s.total);
        if (g_hunt)
            g_hunt_end = hunt_over();
        if (g_roll ? s.finished || s.wrecked || g_hunt_end || (g_death && still_driving() < 2) : s.finished || s.wrecked || race_over() || g_hunt_end || (g_death && still_driving() < 2))
            g_live = 2, g_after = 0;
        if (g_live == 2 && s.finished && !s.wrecked && s.rank >= 1 && s.rank <= 3 && n1_dir()[0] && !_strnicmp(g_levels[g_set.track].dir, "N1", 2)) {
            int organ = audio_load("N1\\sounds\\ORGEL.WAV");    /* N1 plays its organ for the first three (its lap count) */
            if (organ >= 0)
                audio_play(organ, 0, 0, 1);
        }
    } else if (g_roll) {                                 /* until it is decided for all */
        g_after += dt;
        if (g_hunt)
            g_hunt_end = hunt_over();
    } else if ((g_after += dt) > 6)
        going = 0;
    if (g_roll && lan_decided())
        going = 0, g_time_up = 1;
    if (!going)
        results();
}

static void dashboard(void)
{
    char text[80];
    race_standing s;
    menu_dash d = {0};
    roll_state way;
    race_stand(0, &s);
    d.place = s.place, d.cars = g_rep->ncars, d.lap = s.lap, d.laps = g_laps;
    d.record = record_best(g_raced_level, g_back) / 1000.0f;
    d.event = g_event == 7 || g_warm ? 1 : ALONE ? g_event : 0, d.against = g_against && g_live == 1, d.delta = g_delta;
    d.parts = g_display_tex, d.temp = s.heat;
    d.heat = g_nitro ? s.heat : -1, d.nitro = g_nitro > 1;
    d.speed = fabsf(s.speed), d.gear = s.gear, d.rpm = s.rpm_max > 0 ? s.rpm / s.rpm_max : 0;
    d.left = race_clock_left(), d.time = s.lap_time, d.last = s.last_lap, d.best = s.best_lap;
    if (g_death)
        d.alive = still_driving(), d.wait = g_live == 1 ? race_safe() : 0;
    if (g_hunt && g_live == 1)
        race_hunt(&d.lost, &d.wait), d.hunt = g_hunt;
    if (g_live == 2 && g_hunt_end && g_hunt && !s.wrecked)
        snprintf(text, sizeof text, "%s", g_hunt_end == 1 ? (g_set.german ? "Der Fuchs ist entkommen!" : "The fox has escaped!") : (g_set.german ? "Der Fuchs ist gefangen!" : "The fox is caught!"));
    else if (g_live == 2 && g_death)
        snprintf(text, sizeof text, "%s", s.wrecked ? (g_set.german ? "Ausgeschaltet!" : "You are out!") : (g_set.german ? "Du hast \xfc" "berlebt!" : "You have survived!"));
    else if (g_roll && g_lan.phase != LAN_RACING)
        snprintf(text, sizeof text, "%s", g_set.german ? "Warte auf die anderen ..." : "Waiting for the others ...");
    else if (g_roll && g_lan.broken)
        snprintf(text, sizeof text, "%s", g_set.german ? "Verbindung unterbrochen ..." : "Connection lost ...");
    else if (g_roll && (roll_look(g_roll, &way), way.back))
        snprintf(text, sizeof text, g_set.german ? "Zur\xfc" "ck ins Rennen ...  %d %%" : "Back into the race ...  %d %%", way.back);
    else if (g_live == 2)
        snprintf(text, sizeof text, s.wrecked ? (g_set.german ? "Ausgefallen" : "Out of the race") : ALONE ? (g_set.german ? "Ziel!" : "Finish!") : (g_set.german ? "Ziel!  Platz %d" : "Finish!  Place %d"), s.place);
    else
        race_message(text, sizeof text);
    if (g_news > 0 || g_hint_left > 0)
        snprintf(text, sizeof text, "%s", g_news > 0 ? g_new : g_hint);
    d.message = text;
    menu_race(g_w, g_h, &d);
}

static char g_demo_dir[300];                             /* beside the program: where the demo's cars go */

static int ask_demo(void)                                /* lets the player choose the disc image; 1 if the cars are there now */
{
    char file[520] = "", text[400], title[] = N2_NAME;
    OPENFILENAMEA o = {0};
    const char *bad, *cut;
    HCURSOR before;
    o.lStructSize = sizeof o, o.hwndOwner = g_window, o.lpstrFile = file, o.nMaxFile = sizeof file;
    o.lpstrFilter = "Demo (*.iso, *.zip, *.bin, *.img, DATA1.CAB)\0*.iso;*.zip;*.bin;*.img;*.cab\0";
    o.lpstrTitle = g_set.german ? "Demo von N.I.C.E. 2 (1998) ausw\xe4hlen" : "Choose the N.I.C.E. 2 demo of 1998";
    o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameA(&o))
        return 0;
    before = SetCursor(LoadCursorA(NULL, IDC_WAIT));
    bad = demo_import(file, g_demo_dir);
    SetCursor(before);
    log_line("demo import: %s", bad ? bad : "done");
    if (bad) {
        cut = strchr(bad, '|');
        if (g_set.german)
            snprintf(text, sizeof text, "Die Demo-Autos wurden nicht geladen: %s.", cut + 1);
        else
            snprintf(text, sizeof text, "The demo cars were not added: %.*s.", (int)(cut - bad), bad);
        MessageBoxA(g_window, text, title, MB_ICONWARNING);
        return 0;
    }
    n2d_set_extra(g_demo_dir), g_set.demo = 1;
    return 1;
}

static void ask_music(void)                              /* the player's own music folder */
{
    char dir[MAX_PATH] = "";
    BROWSEINFOA b = {0};
    PIDLIST_ABSOLUTE id;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    b.hwndOwner = g_window, b.pszDisplayName = dir, b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    b.lpszTitle = g_set.german ? "Ordner mit eigener Musik (WAV, MP3, WMA, M4A, FLAC)" : "Folder of your own music (WAV, MP3, WMA, M4A, FLAC)";
    if ((id = SHBrowseForFolderA(&b)) == NULL)
        return;
    if (SHGetPathFromIDListA(id, dir) && strlen(dir) < sizeof g_music_dir)
        snprintf(g_music_dir, sizeof g_music_dir, "%s", dir), g_set.ownmusic = 1;
    CoTaskMemFree(id);
    log_line("music folder: %d titles", music_find(g_game_dir));
    settings_save();
}

static void ask_n1(void)                                 /* the folder of N.I.C.E. 1, for its tracks and cars */
{
    char dir[MAX_PATH] = "";
    BROWSEINFOA b = {0};
    PIDLIST_ABSOLUTE id;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    b.hwndOwner = g_window, b.pszDisplayName = dir, b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    b.lpszTitle = g_set.german ? "Ordner von N.I.C.E. 1 (\"Have a N.I.C.E. day!\", mit LvlMaps)" : "Folder of N.I.C.E. 1 (\"Have a N.I.C.E. day!\", with LvlMaps)";
    if ((id = SHBrowseForFolderA(&b)) == NULL)
        return;
    if (SHGetPathFromIDListA(id, dir) && n1_is_folder(dir))
        menu_n1_folder(dir), log_line("N.I.C.E. 1 folder: %s", dir);
    else
        MessageBoxA(g_window, g_set.german ? "Dort ist kein N.I.C.E. 1 (es fehlt LvlMaps\\test1.rda)." : "No N.I.C.E. 1 there (LvlMaps\\test1.rda is missing).", N2_NAME, MB_OK | MB_ICONINFORMATION);
    CoTaskMemFree(id);
}

static int save_replay(void)
{
    char path[300], level[24] = "";
    SYSTEMTIME t;
    int i, ok;
    GetLocalTime(&t);
    for (i = 0; i < 23 && isalnum((unsigned char)g_rep->level[i]); i++)
        level[i] = g_rep->level[i], level[i + 1] = 0;
    snprintf(path, sizeof path, "%s\\replays", g_home);
    CreateDirectoryA(path, NULL);
    snprintf(path, sizeof path, "%s\\replays\\%04d-%02d-%02d %02d.%02d.%02d.n2r", g_home, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    ok = n2d_replay_save(path, g_rep);
    log_line("replay of %s %s: %s", level, ok ? "saved" : "not saved", path);
    return ok;
}

static double g_reload;                                  /* seconds until a newly chosen track is loaded */
static int g_stale;

/* ---- clips, one after the other; any key ends the one that runs ---- */
static char g_film[4][64];
static int g_films;

const char *g_film_now = "";
static void film_next(void)
{
    video_close();
    while (g_films && !video_open(g_film[0]))
        log_line("clip %s cannot be played", g_film[0]), memmove(g_film[0], g_film[1], sizeof g_film - sizeof g_film[0]), g_films--;
    g_film_now = g_films ? g_film[0] : "";
    if (g_films)
        log_line("clip %s", g_film[0]);
}

static void film(const char *path)
{
    if (g_films == 4)
        return;
    snprintf(g_film[g_films++], sizeof g_film[0], "%s", path);
    if (g_films == 1)
        film_next();
}

static double g_untouched;                               /* s without a key or click in the menus */
static double g_film_gone;                               /* s: a second press that was meant for the clip must not reach the menu behind it */
static int film_key(void)                                /* a key, button or click: 1 = it was for a clip */
{
    eddi_idle(g_untouched = 0);
    if (!film_skip())
        return g_film_gone > 0;
    g_film_gone = 0.4;
    return 1;
}

static int film_skip(void)                               /* 1 = a clip was running */
{
    if (!g_films)
        return 0;
    memmove(g_film[0], g_film[1], sizeof g_film - sizeof g_film[0]), g_films--;
    film_next();
    return 1;
}

static int g_then, g_now;                                /* what is done after a clip; it is being done */
static int clip_first(int what)                          /* 1 = wait */
{
    char next[64];
    if (g_now || !career_next_clip(next, sizeof next))
        return 0;
    film(next), g_then = what;
    return g_films > 0;
}

/* N.I.C.E. 1's title picture: of the track, or of its car on another track; 1 = wait for it */
static int title_first(int what)
{
    char path[64] = "";
    int i;
    if (g_now || !g_set.n1titles || g_lan.phase != LAN_OFF || !n1_dir()[0])
        return 0;
    if (!n1_title(g_levels[g_set.track].level, !g_set.random && (g_set.weather == NIGHT || g_set.weather == RAINY_NIGHT), path))
        for (i = 0; i < n1_cars(); i++)
            if (!_stricmp(n1_car(i), g_cars[g_set.car].dir))
                snprintf(path, sizeof path, "N1\\Div\\LOADING%d.TGA", i + 1);
    if (!path[0])
        return 0;
    film(path);
    if (g_films)
        g_then = what;
    return g_films > 0;
}

static void act(int what)                                /* what a menu entry asks for */
{
    if (what != MENU_NOTHING && what != MENU_TRACK && what != MENU_LOOK && what != MENU_PICTURE && what != MENU_SOUND && g_stale)
        g_stale = 0, menu_scene();
    switch (what) {
    case MENU_TRACK: g_stale = 1, g_reload = 0.35, g_ride = 14; break;
    case MENU_CAR: show_replay(standing_car(g_cars[g_set.car].dir, menu_paint(g_set.car, g_set.paint), start_point)); break;
    case MENU_SAVE: menu_saved(save_replay() ? 1 : -1); break;
    case MENU_MUSICDIR: ask_music(); break;
    case MENU_N1DIR: ask_n1(); break;
    case MENU_N1GOG: menu_n1_folder(""); break;
    case MENU_OPEN:
        if (menu_open_what()[0])
            ShellExecuteA(g_window, "open", menu_open_what(), NULL, NULL, SW_SHOWNORMAL);
        break;
    case MENU_IMPORT:
        if (!ask_demo())
            break;                                       /* else as if switched on */
    case MENU_CARS:
        menu_cars();
        if (!g_play)
            menu_scene();
        break;
    case MENU_PICTURE:
        draw_light(g_set.shadows, g_set.corners, g_set.glow), draw_paint(g_set.hdr, g_set.gloss), draw_motion(g_set.blur, g_set.calm), draw_heat_set(g_set.heat), draw_relief(g_set.relief ? 1.0f : 0.0f);
        draw_scale(g_set.scale / 4.0f);
        draw_samples(1 << g_set.aa);
        for (int i = 0; g_rep && i < g_rep->ncars; i++)
            if (g_car[i].body && g_car[i].fine != g_set.fine)
                car_free(&g_car[i]), load_car(&g_rep->driver[i], &g_car[i]);
        if (g_ghost && g_ghost_car.body && g_ghost_car.fine != g_set.fine)
            car_free(&g_ghost_car), load_car(&g_ghost->driver[0], &g_ghost_car);
        if (g_window && g_set.full != g_full)
            fullscreen(g_window);
        break;
    case MENU_HDMAKE: hd_toggle(); break;
    case MENU_RUMBLE: g_pulse = 0.35; break;
    case MENU_SOUND: volumes(); break;
    case MENU_RIDE: g_view = VIEW_RIDE, g_ride = 0, g_play = 1, g_menu = g_pause = 0; break;
    case MENU_REPLAY:
        if (open_replay(menu_replay()))
            g_view = g_rep->ncuts ? VIEW_TV : VIEW_CHASE, g_play = 1, g_menu = g_pause = 0;
        else
            menu_scene();
        break;
    case MENU_RESUME: g_menu = 0; break;
    case MENU_RACE:
        if (!title_first(what))
            g_event = 0, start_race();
        break;
    case MENU_TRIAL:
        if (!title_first(what))
            g_event = 1 + g_set.goal, start_race();
        break;
    case MENU_START:
        if (g_lan.phase >= LAN_LOBBY)
            act(MENU_LEAVE);
        else
            g_direct = 1, start_race(), g_direct = 0;    /* once more: without another warm-up */
        break;
    case MENU_TUNE:
        if (g_live)
            race_tune(g_set.spring, g_set.gears, g_set.tyres);
        break;
    case MENU_FINISH: results(); break;
    case MENU_GIVEUP: g_given_up = 1, results(); break;
    case MENU_ARCNEW: {
        const char *bad = menu_new_arcade();
        if (bad)
            menu_results(NULL, 0, bad), menu_open(SCREEN_FAILED);
        else
            menu_open(SCREEN_ARCADE), menu_scene();
        break;
    }
    case MENU_ARCRACE: g_event = 3, start_race(); break;
    case MENU_PLACES:
        if (g_event == 7) {
            act(MENU_DEALER);
            break;
        }
        menu_open(g_event >= 4 ? SCREEN_SEASON : SCREEN_PLACES); break;
    case MENU_CARNEW: menu_new_career(); menu_open(SCREEN_CAREER), menu_scene(); break;
    case MENU_SPECIAL: g_event = 5, start_race(); break;
    case MENU_SERIES: g_event = 6, start_race(); break;
    case MENU_TEST:
        if (!clip_first(MENU_TEST))
            g_event = 7, start_race();
        break;
    case MENU_DEALER: menu_scene(), menu_dealer(), act(MENU_CAR); break;
    case MENU_CARRACE: g_event = 4, start_race(); break;
    case MENU_CAREER: menu_open(SCREEN_CAREER), menu_scene(); break;
    case MENU_SEASONEND: career_season_end(), menu_open(SCREEN_SEASON), menu_after_career(); break;
    case MENU_ARCADE: menu_open(SCREEN_ARCADE), menu_scene(); break;
    case MENU_WATCH: g_menu = g_pause = 0, g_play = 1, g_frame = 0, g_view = VIEW_CHASE; break;
    case MENU_LEAVE: menu_scene(), menu_open(g_lan.phase >= LAN_LOBBY ? SCREEN_LOBBY : SCREEN_MAIN); break;
    case MENU_LAN:
        if (lan_look())
            menu_open(SCREEN_LAN);
        else
            menu_results(NULL, 0, g_set.german ? "Kein Netzwerk gefunden" : "No network found"), menu_open(SCREEN_FAILED);
        break;
    case MENU_LANOPEN:
        arcade_keep();
        if (lan_open(menu_lan_name(), menu_lan_word()))
            g_event = 0, g_set.hunt = 0, menu_open(SCREEN_LOBBY);
        else
            menu_results(NULL, 0, g_set.german ? "Es laufen schon vier Spiele auf diesem Computer" : "Four games are open on this computer already"), menu_open(SCREEN_FAILED);
        break;
    case MENU_LANJOIN: arcade_keep(), lan_join(menu_lan_game(), menu_lan_name(), menu_lan_word()); break;
    case MENU_REMOVE: lan_remove(menu_lan_seat()); break;
    case MENU_READY: g_lan.seat[g_lan.me].ready ^= 1; break;
    case MENU_LANRACE: start_race(); break;
    case MENU_LANLEAVE: {
        int lobby = g_lan.phase >= LAN_LOBBY;
        lan_leave(), menu_lan_return();
        if (lobby)
            act(MENU_LAN);
        else
            menu_open(SCREEN_MAIN);
        menu_scene();
        break;
    }
    case MENU_QUIT:
        if (!g_now)
            eddi_say("beend_2|beend_3|beend_4|beend_5|beend_6|allgem04|allgem06");
        if (!clip_first(MENU_QUIT))
            g_quit = 1;
        break;
    }
}

static void turn_shown_car(void)
{
    const float *road = g_level->road[start_point % g_level->nroad].mat;
    float t = (float)(g_ride * 0.08 - 0.5), *rot = g_rep->pose->rot;
    int k;
    for (k = 0; k < 3; k++) {
        rot[k] = road[k] * cosf(t) - road[6 + k] * sinf(t);
        rot[6 + k] = road[k] * sinf(t) + road[6 + k] * cosf(t);
    }
}

static void step(double dt)                              /* time passes */
{
    g_since += dt;
    g_wind += g_pause ? 0 : dt;
    lan_step();
    g_film_gone -= dt;
    if (g_films && !video_step(dt))
        film_skip();
    if (g_menu && !g_films) {
        char next[64];
        if (career_next_clip(next, sizeof next))
            film(next);
        else if (g_then) {
            int what = g_then;
            g_then = 0, g_now = 1, act(what), g_now = 0;
        } else if (!g_live && g_lan.phase == LAN_OFF && g_window && GetForegroundWindow() == g_window)
            eddi_idle(g_untouched += dt);
    }
    if (g_menu && !g_play) {
        g_view = menu_shows_car() ? VIEW_SHOW : VIEW_RIDE;
        if (g_stale && (g_reload -= dt) <= 0)
            g_stale = 0, menu_scene();
        g_ride += dt * 5;
        if (g_level && g_rep)
            turn_shown_car();
    } else if (g_live) {
        if (!g_menu || g_roll)
            race_time(dt);
        return;
    } else if ((!g_menu && !g_pause) || (g_menu && g_raced))      /* behind the result the race runs again */
        g_frame += dt * rate(), g_ride += dt * 8;
    if (g_stage && g_play && !g_menu && !g_pause)
        race_hear(g_rep, min(g_frame, g_rep->nframes - 1), g_follow, g_view == VIEW_CHASE || ON_CAR, (float)dt), n1_noises(min(g_frame, g_rep->nframes - 1), 0);
    if (g_frame >= (g_rep ? g_rep->nframes - 1 : 0))
        g_frame = 0;
    if (g_level && g_ride >= g_level->nroad)
        g_ride -= g_level->nroad;
}

static void picture(draw_view *v, const char *note)
{
    if (!g_level)
        return;
    v->since = (float)g_since, g_since = 0;
    camera(v, g_frame);
    race_ears(v->eye, v->right, v->up, v->fwd);
    shadows(v, g_frame);
    surroundings(v, g_frame);
    if (g_set.mirror && g_set.display && with_car() && !g_menu)
        mirror_picture(v, g_frame);
    draw_scene(v, g_frame);
    displays(v, g_frame);
    if (g_live && g_set.display)
        dashboard();
    if (g_menu)
        menu_track_map(g_level ? g_map : -1), menu_draw(g_w, g_h);
    if (g_films) {
        float u = 0, v2 = 0;
        int fw, fh, tex = video_picture(&u, &v2);
        video_size(&fw, &fh);
        menu_film(g_w, g_h, tex, u, v2, fw, fh);
    }
    if (note)
        menu_hud(g_w, g_h, note);
}

/* ---- input ---- */
static void key_menu(WPARAM k)
{
    if (film_key())
        return;
    static const struct { WPARAM vk; int key; } map[] = {{VK_UP, KEY_UP}, {VK_DOWN, KEY_DOWN}, {VK_LEFT, KEY_LEFT}, {VK_RIGHT, KEY_RIGHT},
        {VK_RETURN, KEY_OK}, {VK_SPACE, KEY_OK}, {VK_ESCAPE, KEY_BACK}, {VK_BACK, KEY_BACK}};
    int i;
    if (menu_catching()) {                               /* the key for an action */
        if (k == VK_ESCAPE || menu_catching() == 1)
            menu_caught(k == VK_ESCAPE ? 0 : (int)k);
        return;
    }
    if (menu_typing() && (k == VK_SPACE || k == VK_BACK))
        return;                                          /* WM_CHAR brings it */
    for (i = 0; i < 8; i++)
        if (map[i].vk == k) {
            act(menu_key(map[i].key));
            return;
        }
}

int g_pads, g_pad_now = -1;
static void shake(int on)                                /* the motors; off whenever nobody drives */
{
    typedef DWORD (WINAPI *set_state)(DWORD, XINPUT_VIBRATION *);
    static set_state set;
    static int tried;
    static XINPUT_VIBRATION last;
    XINPUT_VIBRATION now = {0, 0};
    float m[2] = {0, 0};
    int i;
    if (!tried++) {
        HMODULE d = LoadLibraryA("xinput1_4.dll");
        set = d ? (set_state)(void *)GetProcAddress(d, "XInputSetState") : NULL;
    }
    if (on && g_live && !g_menu)
        race_shake(&m[0], &m[1]);
    else if (on && g_menu && g_pulse > 0)
        m[0] = m[1] = 0.6f;
    for (i = 0; i < 2; i++) {
        float s = m[i] * g_set.rumble / 100.0f;
        s = s < 0.02f ? 0 : 0.06f + 0.94f * s;           /* below that a motor does not start */
        (i ? &now.wRightMotorSpeed : &now.wLeftMotorSpeed)[0] = (WORD)(s * 64) * 1023;
    }
    if (set && (now.wLeftMotorSpeed != last.wLeftMotorSpeed || now.wRightMotorSpeed != last.wRightMotorSpeed))
        set((DWORD)(g_pad_now < 0 ? 0 : g_pad_now), &now), last = now;
}

/* Two questions: which controller drives (the one chosen; without a choice, or when that one is not there, the one used last)
 * and whose buttons count now (free: in the menus and after the race the one used last, whatever was chosen). Asking for one
 * that is not there is slow, so the missing ones are asked in turn, one each half second. */
typedef DWORD (WINAPI *pad_read)(DWORD, XINPUT_STATE *);
static int pad_used(const XINPUT_GAMEPAD *a)
{
    return a->wButtons || a->bLeftTrigger > 100 || a->bRightTrigger > 100 || abs(a->sThumbLX) > 16000 || abs(a->sThumbLY) > 16000;
}
static int pad_pick(pad_read get, double dt, int free, XINPUT_STATE *s)    /* 0 = none */
{
    static double wait;
    static int turn, first = 1, last = -1;
    XINPUT_STATE all[4];
    int i, look = -1, pads = g_pads, before = g_pad_now, now, want;
    if ((wait -= dt) <= 0)
        wait = 0.5, look = turn = (turn + 1) & 3;
    for (i = 0; i < 4; i++)
        if (pads >> i & 1 || i == look || first) {
            int ok = get((DWORD)i, &all[i]) == ERROR_SUCCESS;
            g_pads = ok ? g_pads | 1 << i : g_pads & ~(1 << i);
            if (ok && !(pads >> i & 1))
                pad_found(i);
            else if (!ok && pads >> i & 1)
                log_line("controller %d gone", i + 1);
        }
    first = 0;
    if (last >= 0 && !(g_pads >> last & 1))
        last = -1;
    if (last < 0 || !pad_used(&all[last].Gamepad))       /* held buttons keep it */
        for (i = 3; i >= 0; i--)
            if (g_pads >> i & 1 && (last < 0 || pad_used(&all[i].Gamepad)))
                last = i;
    want = pad_chosen();
    now = want >= 0 ? want : last;
    if (now != g_pad_now) {
        shake(0);                                        /* the one before must not go on shaking */
        g_pad_now = now;
        if (now >= 0)
            log_line("controller %d drives", now + 1);
    }
    if (g_pads != pads || now != before)
        menu_pads();
    i = free ? last : now;
    if (i >= 0)
        *s = all[i];
    return i >= 0;
}

static void gamepad(HWND h, double dt)                   /* cross or left stick, A, B, Start */
{
    static pad_read get;
    static int tried, held = -1, was;
    static double wait;
    XINPUT_STATE s;
    int now = -1, b, fresh;
    if (!tried++) {
        HMODULE m = LoadLibraryA("xinput1_4.dll");
        get = m ? (pad_read)(void *)GetProcAddress(m, "XInputGetState") : NULL;
    }
    static XINPUT_GAMEPAD last;
    memset(&g_pad, 0, sizeof g_pad), g_pad_turn = 0;
    g_pulse -= dt;
    if (!get || GetForegroundWindow() != h) {
        shake(0);
        return;
    }
    if (!pad_pick(get, dt, g_menu || g_live != 1, &s)) {
        held = -1;
        return;
    }
    shake(1);
    b = s.Gamepad.wButtons, fresh = b & ~was, was = b;
    if (g_menu && menu_catching() == 2) {                /* the first input pressed now and not before */
        int code, found = 0;
        for (code = 1; code < PAD_INPUTS && !found; code++)
            found = bind_pad(&s.Gamepad, code) > 0.5f && bind_pad(&last, code) <= 0.5f ? code : 0;
        last = s.Gamepad, held = -1;
        if (found)
            menu_caught(found == 5 ? 0 : found);         /* Start cancels */
        return;
    }
    last = s.Gamepad;
    if (g_menu && g_films) {                             /* any button ends the clip; none reaches the menu behind it */
        if (fresh)
            film_key();
        held = b & XINPUT_GAMEPAD_A ? KEY_OK : b & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_START) ? KEY_BACK : -1;
        return;
    }
    if (g_live && !g_menu) {
        static const int flag[CTLS] = {0, 0, 0, 0, RACE_HANDBRAKE, RACE_GEAR_UP, RACE_GEAR_DOWN, RACE_LAUNCH, RACE_FIRE, RACE_NEXT_ITEM, RACE_LAST_ITEM, RACE_RESET, RACE_HORN, 0};
        static int before, view_was;
        float v[CTLS], turn[2] = {0, 0};
        int i, j, view;
        for (i = 0; i < CTLS; i++)
            for (v[i] = 0, j = 0; j < 2; j++) {
                int code = g_bind[BIND_PAD][i][j];
                float x = bind_pad(&s.Gamepad, code);
                v[i] = x > v[i] ? x : v[i];
                if (i <= CTL_RIGHT && code && !bind_analog(code) && x > 0)
                    turn[i] = 1;                         /* a button steers like a key */
            }
        g_pad_turn = (int)(turn[1] - turn[0]);
        g_pad.steer = (turn[1] ? 0 : v[CTL_RIGHT]) - (turn[0] ? 0 : v[CTL_LEFT]);
        g_pad.pedal = v[CTL_GAS] - v[CTL_BRAKE];
        for (i = 0; i < CTLS; i++)
            g_pad.keys |= v[i] > 0.5f ? flag[i] : 0;
        view = v[CTL_VIEW] > 0.5f;
        if (view && !view_was)
            g_view = g_view == VIEW_CHASE ? VIEW_SEAT : g_view == VIEW_SEAT ? VIEW_HOOD : VIEW_CHASE;
        view_was = view;
        if (b & ~before & XINPUT_GAMEPAD_A && g_live == 2)
            key(h, VK_RETURN);
        if (b & ~before & XINPUT_GAMEPAD_X && g_live == 2)
            key(h, 'C');
        if (b & ~before & XINPUT_GAMEPAD_RIGHT_THUMB)
            g_mark = 1;
        if (b & ~before & XINPUT_GAMEPAD_START)
            key(h, VK_ESCAPE);
        before = b, held = b & XINPUT_GAMEPAD_START ? KEY_BACK : b & XINPUT_GAMEPAD_A ? KEY_OK : -1;
        return;
    }
    if (b & XINPUT_GAMEPAD_DPAD_UP || s.Gamepad.sThumbLY > 16000) now = KEY_UP;
    else if (b & XINPUT_GAMEPAD_DPAD_DOWN || s.Gamepad.sThumbLY < -16000) now = KEY_DOWN;
    else if (b & XINPUT_GAMEPAD_DPAD_LEFT || s.Gamepad.sThumbLX < -16000) now = KEY_LEFT;
    else if (b & XINPUT_GAMEPAD_DPAD_RIGHT || s.Gamepad.sThumbLX > 16000) now = KEY_RIGHT;
    else if (b & XINPUT_GAMEPAD_A) now = KEY_OK;
    else if (b & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_START)) now = KEY_BACK;
    wait -= dt;
    if (now < 0 || (now == held && (now >= KEY_OK || wait > 0))) {
        held = now;
        return;
    }
    wait = now == held ? 0.11 : 0.4, held = now;
    if (g_menu && now >= KEY_OK && film_key())
        return;
    if (g_menu)
        act(menu_key(now));
    else if (now == KEY_BACK)
        key(h, VK_ESCAPE);
    else if (now == KEY_LEFT || now == KEY_RIGHT)
        key(h, now == KEY_LEFT ? VK_LEFT : VK_RIGHT);
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_DESTROY: g_quit = 1; return 0;
    case WM_KEYUP: if (w < 256) g_down[w] = 0; return 0;
    case WM_KILLFOCUS: memset(g_down, 0, sizeof g_down); return 0;
    case WM_KEYDOWN:
        if (!(l & 1 << 30) && !(g_menu && (menu_typing() || menu_catching())))
        {
            cheat_key((int)w);                           /* the original's cheats: words typed anywhere */
            if (g_menu && !g_lan.phase)                  /* and those of the career, each on its screen */
                menu_career_cheat(cheat_career_key((int)w, menu_screen()));
        }
        if (g_live && !g_menu && w < 256)
            g_down[w] = 1;
        if (g_live && !g_menu && l & 1 << 30)            /* key repeat */
            return 0;
        if (g_menu && l & 1 << 30 && (g_films || (w != VK_UP && w != VK_DOWN && w != VK_LEFT && w != VK_RIGHT)))
            return 0;                                    /* held down: only the arrows repeat */
        if (w == VK_F6 || (w == 'I' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) < 0)) {
            g_mark = 1;                                  /* picture and place into the log, the menu with it */
            return 0;
        }
        if (g_menu && w != VK_F11)
            key_menu(w);
        else
            key(h, w);
        return 0;
    case WM_CHAR: if (g_menu) menu_char((int)w); return 0;
    case WM_MOUSEWHEEL: if (g_menu) menu_wheel(GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA); return 0;
    case WM_RBUTTONDOWN: if (g_menu) act(menu_key(KEY_BACK)); return 0;
    case WM_SIZE:
        if (w != SIZE_MINIMIZED)
            g_w = LOWORD(l), g_h = HIWORD(l), draw_resize(g_w, g_h);
        return 0;
    case WM_LBUTTONDOWN:
        if (film_key())
            return 0;
        if (g_menu) {
            act(menu_mouse(GET_X_LPARAM(l), GET_Y_LPARAM(l), g_w, g_h, 1));
            return 0;
        }
        if (g_live)
            return 0;
        g_drag = 1, g_mx = GET_X_LPARAM(l), g_my = GET_Y_LPARAM(l); SetCapture(h); return 0;
    case WM_LBUTTONUP: g_drag = 0; ReleaseCapture(); return 0;
    case WM_MOUSEMOVE:
        if (g_menu)
            menu_mouse(GET_X_LPARAM(l), GET_Y_LPARAM(l), g_w, g_h, 0);
        else
        if (g_drag) {
            g_yaw += (GET_X_LPARAM(l) - g_mx) * 0.004f, g_pitch -= (GET_Y_LPARAM(l) - g_my) * 0.004f;
            g_pitch = g_pitch > 1.5f ? 1.5f : g_pitch < -1.5f ? -1.5f : g_pitch;
            g_mx = GET_X_LPARAM(l), g_my = GET_Y_LPARAM(l);
        }
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static HWND make_window(void)
{
    WNDCLASSA c = {0};
    RECT r = {0, 0, g_w, g_h};
    c.lpfnWndProc = wndproc, c.hInstance = GetModuleHandleA(NULL), c.lpszClassName = N2_NAME, c.hCursor = LoadCursor(NULL, IDC_ARROW);
    c.hIcon = LoadIconA(c.hInstance, MAKEINTRESOURCEA(1));
    RegisterClassA(&c);
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    return CreateWindowA(N2_NAME, N2_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                         NULL, NULL, c.hInstance, NULL);
}

static void where(const char *what, const char *more)    /* one line about the player's car */
{
    const n2d_pose *p;
    race_standing s;
    float heavy, fine;
    if (!g_rep || g_rep->nframes < 1) {
        log_line("%s%s", what, more);
        return;
    }
    if (!g_live) {
        n2d_pose q = pose_at(g_follow, g_frame);
        log_line("%s in a replay at %.1f s, car %d at %.0f %.0f %.0f, view %d%s", what, g_frame / rate(), g_follow, q.pos[0], q.pos[1], q.pos[2], g_view, more);
        return;
    }
    p = &g_rep->pose[(size_t)(g_rep->nframes - 1) * g_rep->ncars];
    race_stand(0, &s), race_shake(&heavy, &fine);
    log_line("%s at %.0f %.0f %.0f, lap %d %.1f s, place %d, %.0f km/h, gear %d, steer %.2f, pedal %.2f, shake %.2f %.2f, view %d%s", what, p->pos[0], p->pos[1], p->pos[2],
             s.lap, s.lap_time, s.place, s.speed, s.gear, g_wheel != 0 ? g_wheel : g_pad.steer, g_pad.pedal, heavy, fine, g_view, more);
}

static void mark(void)                                   /* the picture as a .bmp beside the log */
{
    static int n;
    char name[320], more[40];
    uint8_t *p = malloc((size_t)g_w * g_h * 4);
    BITMAPFILEHEADER f = {0x4d42};
    BITMAPINFOHEADER b = {sizeof b};
    FILE *o;
    int i;
    g_mark = 0;
    snprintf(more, sizeof more, ", picture mark%d.bmp", ++n);
    where("MARK", more);
    GetModuleFileNameA(NULL, name, 260);
    if (strrchr(name, '\\'))
        snprintf(strrchr(name, '\\'), 20, "\\mark%d.bmp", n);
    if (p && draw_read(p, g_w, g_h) && (o = fopen(name, "wb")) != NULL) {
        for (i = 0; i < g_w * g_h; i++) {
            uint8_t r = p[4 * i];
            p[4 * i] = p[4 * i + 2], p[4 * i + 2] = r;
        }
        b.biWidth = g_w, b.biHeight = -g_h, b.biPlanes = 1, b.biBitCount = 32;
        f.bfOffBits = sizeof f + sizeof b, f.bfSize = f.bfOffBits + (DWORD)(g_w * g_h * 4);
        fwrite(&f, sizeof f, 1, o), fwrite(&b, sizeof b, 1, o), fwrite(p, 4, (size_t)g_w * g_h, o);
        fclose(o);
    } else
        log_line("picture not written");
    free(p);
}

enum { T_INPUT, T_STEP, T_PICTURE, T_SHOW, T_PARTS };       /* where a picture's time goes */
static double g_part[T_PARTS];
static void pace(double dt)                              /* every 10 s of a race: how evenly the pictures come, and where the time goes */
{
    static double sum, most, part[T_PARTS], gpu, gpu_most;
    static int n, slow, gpus;
    char more[260];
    int k;
    float g = draw_gpu_ms();
    if (!g_live || g_menu) {
        sum = most = n = slow = gpus = 0, gpu = gpu_most = 0, memset(part, 0, sizeof part);
        return;
    }
    if (n++ || sum > 0) {                                /* the first one waited for the track */
        sum += dt, most = dt > most ? dt : most, slow += dt > 0.033;
        for (k = 0; k < T_PARTS; k++)
            part[k] += g_part[k];
        if (g >= 0)
            gpu += g, gpus++, gpu_most = g > gpu_most ? g : gpu_most;
    } else
        sum = 1e-9;
    if (sum >= 10) {
        double m = 1000.0 / (n - 1);
        snprintf(more, sizeof more, ", %.0f fps, slowest %.0f ms, %d over 33 ms; ms per picture: input %.1f, race %.1f, drawing %.1f, showing %.1f, card %.1f (most %.1f), screen %d Hz",
                 (n - 1) / sum, most * 1000, slow, part[T_INPUT] * m, part[T_STEP] * m, part[T_PICTURE] * m, part[T_SHOW] * m, gpus ? gpu / gpus : -1, gpu_most, draw_refresh());
        where("drives", more);
        sum = most = n = slow = gpus = 0, gpu = gpu_most = 0, memset(part, 0, sizeof part);
    }
}
static double since(LARGE_INTEGER *t, LARGE_INTEGER f)  /* seconds since t, and t = now */
{
    LARGE_INTEGER now;
    double s;
    QueryPerformanceCounter(&now);
    s = (double)(now.QuadPart - t->QuadPart) / f.QuadPart, *t = now;
    return s;
}

static void run(HWND h, draw_view *view)
{
    LARGE_INTEGER f, a, b, c;
    double fps_t = 0;
    char note[32] = "";
    int fps_n = 0, i;
    ShowWindow(h, SW_SHOWDEFAULT);
    act(MENU_PICTURE);
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    while (!g_quit) {
        MSG m;
        double dt;
        QueryPerformanceCounter(&c);
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        QueryPerformanceCounter(&b);
        dt = (double)(b.QuadPart - a.QuadPart) / f.QuadPart, a = b;
        pace(dt);
        memset(g_part, 0, sizeof g_part);
        dt = dt > 0.1 ? 0.1 : dt;                        /* loading a track is no driving time */
        audio_pause(IsIconic(h) || g_menu || !g_play || (g_pause && !g_live));
        audio_music_step();
        if (IsIconic(h)) {
            shake(0);
            if (g_lan.phase != LAN_OFF) {                /* the others go on */
                step(dt);
                Sleep(5);
                continue;
            }
            Sleep(50);
            continue;
        }
        gamepad(h, dt);
        g_part[T_INPUT] += since(&c, f);
        step(dt);
        g_part[T_STEP] += since(&c, f);
        if (g_view == VIEW_FREE && !g_menu && GetForegroundWindow() == h) {
            float s = (float)dt * (GetKeyState(VK_SHIFT) < 0 ? 2000 : 400);
            float z = (float)((GetKeyState('W') < 0) - (GetKeyState('S') < 0)), x = (float)((GetKeyState('D') < 0) - (GetKeyState('A') < 0));
            for (i = 0; i < 3; i++)
                g_free[i] += s * (z * view->fwd[i] + x * view->right[i]);
        }
        if (!g_level) {                                  /* a track that cannot be read */
            Sleep(20);
            continue;
        }
        draw_frame_start();
        picture(view, cheat_note() ? cheat_note() : g_set.fps && note[0] ? note : NULL);
        if (g_mark)
            mark();
        g_part[T_PICTURE] += since(&c, f);
        draw_present(g_set.vsync);
        g_part[T_SHOW] += since(&c, f);
        fps_t += dt, fps_n++;
        if (fps_t > 0.5) {
            snprintf(note, sizeof note, "%.0f fps", fps_n / fps_t);
            fps_t = 0, fps_n = 0;
        }
    }
    lan_leave(), menu_lan_return();
    settings_save();
    hd_stop();
    audio_quit();
}

static int is_game(const char *dir)
{
    char p[300];
    snprintf(p, sizeof p, "%s\\Strecken.txt", dir);
    if (!dir[0] || GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES)
        return 0;
    snprintf(p, sizeof p, "%s\\Autos", dir);
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

static int start_fails(const char *both)                 /* "English|Deutsch": a window, as nobody sees the console */
{
    char text[700];
    const char *cut = strchr(both, '|');
    log_line("start: %s", both);
    if (!cut)
        snprintf(text, sizeof text, "%s", both);
    else if (g_set.german)
        snprintf(text, sizeof text, N2_NAME " kann nicht starten: %s.", cut + 1);
    else
        snprintf(text, sizeof text, N2_NAME " cannot start: %.*s.", (int)(cut - both), both);
    MessageBoxA(NULL, text, N2_NAME, MB_ICONERROR);
    return 1;
}

static int ask_game(char *dir)                           /* first start: where is the original game? */
{
    int first = !is_game(dir), i;
    DWORD len = MAX_PATH;
    char d[MAX_PATH];
    if (first && RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\GOG.com\\Games\\1238184378", "path", RRF_RT_REG_SZ, NULL, dir, &len) == ERROR_SUCCESS
        && is_game(dir))                                 /* own: the game of GOG.com is found without asking */
        log_line("start: the game of GOG.com in %s", dir);
    for (i = 0; !is_game(dir) && steam_folder(STEAM_NICE2, "common", i, d, sizeof d); i++)
        if (!is_game(d) || race_check_program(d))        /* not the version we know: better ask than fail at every start */
            log_line("start: Steam's folder %s is not usable", d);
        else {
            snprintf(dir, MAX_PATH, "%s", d);            /* own: so is the game of Steam */
            log_line("start: the game of Steam in %s", dir);
        }
    while (!is_game(dir)) {
        BROWSEINFOA b = {0};
        LPITEMIDLIST id;
        b.lpszTitle = "Please choose the folder of your N.I.C.E. 2 (BreakNeck) installation.";
        b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        if ((id = SHBrowseForFolderA(&b)) == NULL)
            return 0;
        if (!SHGetPathFromIDListA(id, dir))
            dir[0] = 0;
        CoTaskMemFree(id);
        if (!is_game(dir))
            MessageBoxA(NULL, "This folder does not contain the game (Strecken.txt and Autos are missing).", N2_NAME, MB_ICONWARNING);
    }
    if (first && !n2d_extra()[0]
        && MessageBoxA(NULL, g_set.german ? "Hast du auch die freie Demo von N.I.C.E. 2 (April 1998) als ISO oder ZIP?\n\n" N2_NAME " kann daraus zwei Autos \xfc" "bernehmen, die im fertigen Spiel fehlen, "
                                            "und f\xfcr 19 weitere die Originalnamen und -texturen.\n\nDas geht auch sp\xe4ter in den Einstellungen."
                                          : "Do you also have the free demo of N.I.C.E. 2 (April 1998) as ISO or ZIP?\n\n" N2_NAME " can take two cars from it that the final game lacks, "
                                            "and the original names and paints of 19 others.\n\nYou can also do this later in the settings.",
                       N2_NAME, MB_YESNO | MB_ICONQUESTION) == IDYES)
        ask_demo();
    return 1;
}

/* for tools/native_check.py: a race of computer drivers without a window. The engine's memory goes to <file>.0 (before
 * the first step) and <file>.1 (at the end) */
static int check_race(const char *dir, const char *track, const char *level, char *cars, int steps, const char *file, long long word)
{
    race_options o = {0};
    race_files sums;
    n2d_replay rec;
    char name[300], *c;
    const char *bad;
    LARGE_INTEGER f, a, b;
    int i;
    snprintf(o.track, sizeof o.track, "%s", track), snprintf(o.level, sizeof o.level, "%s", level);
    o.word = (int)(word & 0xffffffffu), o.sound = word & 0x8000 ? 2 : 0;
    o.laps = 3, o.strength = 100, o.autopilot = 2, o.seed = 0x12345;
    if (o.level[0] == '!')                               /* !Austria1: the other way round, with the option set */
        memmove(o.level, o.level + 1, strlen(o.level)), o.reversed = 1;
    for (c = strtok(cars, ","); c && o.ncars < RACE_CARS; c = strtok(NULL, ","), o.ncars++)
        snprintf(o.car[o.ncars].car, sizeof o.car[0].car, "%s", c), o.grid[o.ncars] = o.ncars + 1;
    QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a);
    bad = race_start(dir, &o, &rec);
    QueryPerformanceCounter(&b);
    if (bad) {
        fprintf(stderr, "%s\n", bad);
        return 1;
    }
    race_loaded(&sums);
    printf("set up in %.0f ms, program %08x\n", 1e3 * (double)(b.QuadPart - a.QuadPart) / f.QuadPart, sums.program);
    snprintf(name, sizeof name, "%s.0", file);
    race_dump(name);
    QueryPerformanceCounter(&a);
    for (i = 0; i < steps && race_step(NULL); i++)
        ;
    QueryPerformanceCounter(&b);
    printf("%d steps, %.3f ms each; %d skids, %d clouds, %d sparks\n", i, 1e3 * (double)(b.QuadPart - a.QuadPart) / f.QuadPart / (i ? i : 1),
           rec.nskids, rec.nclouds, rec.nsparks);
    for (i = 0; i < o.ncars; i++) {
        race_standing s;
        race_stand(i, &s);
        printf("%d. %s lap %d, %.2f s, best %.2f, finished %d (%d)\n", s.place, o.car[i].car, s.lap, s.total, s.best_lap, s.finished, s.rank);
    }
    if (race_error())
        fprintf(stderr, "%s\n", race_error());
    snprintf(name, sizeof name, "%s.1", file);
    return !race_dump(name) || race_error() != NULL;
}

static int check_arcade(int games)                       /* whole arcade games by lot: every rule without a race */
{
    static const char *const name[8] = {"", "b", "c", "d", "e", "f", "g", "h"};
    int won = 0, over = 0, most = 0, g, i, k;
    for (g = 0; g < games; g++) {
        int good = g % 4, what = 0, fresh[64], n = 0, all = 0, tops = 0, per = 3 + g % 22, skies[7] = {0};
        srand((unsigned)g + 1), memset(&g_arc, 0, sizeof g_arc);
        snprintf(g_arc.name, sizeof g_arc.name, "Test %d", g);
        g_arc.per = per, g_arc.kind = g & 1;
        if (arcade_new())
            return 1;
        for (i = 0; i < g_arc.nplan; i++)
            skies[g_arc.plan[i].weather]++;
        for (i = 0; i < g_arc.ncars; i++)
            all += g_arc.car[i].open;
        if (g < 2) {
            printf("%d races, conditions", g_arc.nplan);
            for (i = 0; i < 7; i++)
                printf(" %d", skies[i]);
            printf(", %d of %d cars at the start\n", all, g_arc.ncars);
            for (i = 0; i < g_arc.ncars; i++)
                printf("%s class %d after %d%s", g_arc.car[i].car, g_arc.car[i].klass, g_arc.car[i].need, i % 5 == 4 ? "\n" : ", ");
            printf("\n");
        }
        while (g_arc.on) {
            int place[8], open[3], cars[8], paints[8], m = arcade_open(open);
            menu_arcade();
            arcade_field(g_set.car, g_set.paint, cars, paints);
            for (i = 0; i < 8; i++)
                if (cars[i] < 0 || cars[i] >= g_ncars || paints[i] < 0 || paints[i] >= menu_paints(cars[i]) || g_cars[cars[i]].klass != g_cars[cars[0]].klass)
                    return printf("bad field\n"), 1;
            for (i = 0; i < 8; i++)
                place[i] = i + 1;
            for (i = 7; i > 0; i--)
                k = rand() % (i + 1), m = place[i], place[i] = place[k], place[k] = m;
            for (i = 1; i < 8 && good; i++)              /* a good driver often wins */
                if (place[i] < place[0] && rand() % 4 < good + 1)
                    m = place[0], place[0] = place[i], place[i] = m;
            tops += place[0] < 4;
            what = arcade_done(open[rand() % arcade_open(open)], place, name, fresh, &n), all += n;
            if (g % 37 == 0 && g_home[0]) {              /* stop and go on from the file */
                static arcade_game was;
                char file[300];
                was = g_arc;
                snprintf(file, sizeof file, "%s\\opennice.arc", g_home);
                memset(&g_arc, 0, sizeof g_arc);
                arcade_load(file, g_game_dir);
                if (was.on && memcmp(&was, &g_arc, sizeof was))
                    return printf("the file differs\n"), 1;
                g_arc = was;
            }
        }
        won += what == ARCADE_WON, over += what == ARCADE_OVER;
        most = what == ARCADE_WON && all > most ? all : most;
        if (g_arc.next > g_arc.nplan || (what == ARCADE_WON && g_arc.next != g_arc.nplan) || (what == ARCADE_OVER && g_arc.next % per))
            return printf("ended at a wrong race\n"), 1;
    }
    printf("%d games: %d won, %d over; at most %d cars won\n", games, won, over, most);
    for (i = 0; i < 10; i++)
        printf("%s %d\n", g_fame[i].name, g_fame[i].score);
    return 0;
}

static int write_tga(const char *path, const uint8_t *rgba, int w, int h)
{
    uint8_t hd[18] = {0, 0, 2}, p[3];
    FILE *f = fopen(path, "wb");
    int i;
    if (!f)
        return 0;
    hd[12] = (uint8_t)w, hd[13] = (uint8_t)(w >> 8), hd[14] = (uint8_t)h, hd[15] = (uint8_t)(h >> 8), hd[16] = 24, hd[17] = 0x20;
    fwrite(hd, 1, 18, f);
    for (i = 0; i < w * h; i++) {
        p[0] = rgba[4 * i + 2], p[1] = rgba[4 * i + 1], p[2] = rgba[4 * i];
        fwrite(p, 1, 3, f);
    }
    return !fclose(f);
}

static int record_sound(draw_view *v, const char *how)   /* for checks: what would be heard, into a WAV, nothing on the speakers */
{
    int channels, seconds, i, k, n = 0, bits = 16, rate = 48000;
    const int part = 800;                                /* 1/60 s */
    static float x[800 * 8];
    int16_t y[800 * 8];
    uint32_t head[11] = {0x46464952, 0, 0x45564157, 0x20746d66, 16, 1, (uint32_t)rate, 0, 0, 0x61746164, 0};
    float most = 0;
    FILE *f;
    if (sscanf(how, "%d,%d,%n", &channels, &seconds, &n) != 2 || !n || channels < 2 || channels > 8 || (f = fopen(how + n, "wb")) == NULL)
        return 0;
    audio_format(channels, rate);
    head[10] = (uint32_t)(seconds * 60 * part * channels * 2), head[1] = head[10] + 36;
    head[5] = 1 | (uint32_t)channels << 16, head[7] = (uint32_t)(rate * channels * 2), head[8] = (uint32_t)(channels * 2 | bits << 16);
    fwrite(head, 4, 11, f);
    for (i = 0; i < seconds * 60; i++) {
        camera(v, g_frame);
        race_ears(v->eye, v->right, v->up, v->fwd);
        step(1.0 / 60);
        audio_pause(g_menu || !g_play);
        audio_music_step();
        audio_render(x, part);
        for (k = 0; k < part * channels; k++)
            most = fmaxf(most, fabsf(x[k])), y[k] = (int16_t)(x[k] * 32767);
        fwrite(y, 2, (size_t)(part * channels), f);
    }
    printf("%d s of sound, loudest %.2f\n", seconds, most);
    return !fclose(f);
}

#ifdef N2_MOVIE
#include "../movie/movie.c"
#endif

/* Until December 2026 the program was called opennice2: copies its settings, career and best laps once; the old files stay. */
static void take_over(const char *ini)
{
    static const char *end[] = {"ini", "arc", "car", "rec"};
    const char *slash = strrchr(ini, '\\');
    char from[300], to[300];
    struct _stat64 st;
    int i, n = slash ? (int)(slash - ini) : 0;
    if (!slash || !_stat64(ini, &st))
        return;
    for (i = 0; i < 4; i++) {
        snprintf(from, sizeof from, "%.*s\\opennice2.%s", n, ini, end[i]);
        snprintf(to, sizeof to, "%.*s\\opennice.%s", n, ini, end[i]);
        CopyFileA(from, to, TRUE);
    }
}

/* A program with a window brings no console. Started from one it writes there; a file or pipe the caller gives works by itself. */
static void console(void)
{
    HANDLE o = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((o && o != INVALID_HANDLE_VALUE && GetFileType(o) != FILE_TYPE_UNKNOWN) || !AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    freopen("CONOUT$", "w", stdout), freopen("CONOUT$", "w", stderr);
}

int main(int argc, char **argv)
{
    struct _stat64 before;                               /* when the settings were written last */
    int away = 0;
    const char *track = "Austria", *level = "austria1", *replay = NULL, *shot = NULL, *car = NULL, *keys = NULL, *tape = NULL, *clip = NULL, *movie = NULL;
    char dir[260] = "", ini[300];
    float cam[13];
    int i, aa = 4, fixed = 0, bench = 0, lead = 0, paint = 0, first = 1, direct = 0, race = 0, arcade = 0;
    draw_view view;
    HWND h = NULL;
    console();
    if (argc > 1 && !strcmp(argv[1], "--help")) {
        printf("usage: opennice [<game dir>] [--track T --level L [--car CODE --paint N] | --replay file.rpy] [--size WxH]\n"
               "       [--scale S] [--aa N] [--frame N] [--view 0..3] [--weather W] [--cam x,y,z,r0..r8,fov] [--shot f.tga]\n"
               "       [--bench N] [--sound channels,seconds,file.wav] [--race S (seconds, computer drivers)] [--event 1 (training) or 2 (time attack)] [--set name=number (as in opennice.ini)] [--menu keys (u d l r, e = enter, b = back)], with --shot\n"
               "       --import-demo file folder    --demo folder, --home folder, in this order before all others\n"
               "       <game dir> --check-race track level car,car,... steps file [options word]\n");
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--import-demo")) {
        const char *bad = demo_import(argv[2], argv[3]);
        printf("%s\n", bad ? bad : "done");
        return bad != NULL;
    }
    if (argc > 3 && !strcmp(argv[1], "--demo"))          /* for checks: an imported demo */
        n2d_set_extra(argv[2]), argv += 2, argc -= 2;
    if (argc > 3 && !strcmp(argv[1], "--home"))          /* for checks: best laps and replays of this folder */
        snprintf(g_home, sizeof g_home, "%s", argv[2]), g_check = 1, argv += 2, argc -= 2;
    if (argc > 3 && !strcmp(argv[2], "--check-clips")) { /* all pictures of these clips */
        int frames, bad, all = 0, wrong = 0;
        n2d_set_root(argv[1]);
        for (i = 3; i < argc; i++)
            if (!video_check(argv[i], &frames, &bad))
                printf("%s: not readable\n", argv[i]), wrong++;
            else if (all += frames, bad)
                printf("%s: %d of %d pictures damaged\n", argv[i], bad, frames), wrong++;
        printf("%d clips, %d pictures, %d clips with faults\n", argc - 3, all, wrong);
        return wrong != 0;
    }
    if (argc > 4 && !strcmp(argv[2], "--check-camera")) {          /* track level */
        n2d_set_root(argv[1]);
        return check_camera(argv[3], argv[4]);
    }
    if (argc > 7 && !strcmp(argv[2], "--check-race")) {  /* track level cars steps file */
        n2d_set_root(argv[1]);
        return check_race(argv[1], argv[3], argv[4], argv[5], atoi(argv[6]), argv[7], argc > 8 ? _strtoi64(argv[8], NULL, 16) : 0);
    }
    if (argc > 7 && !strcmp(argv[2], "--check-net")) {
        n2d_set_root(argv[1]);
        return net_check(argv[1], argc - 3, argv + 3);
    }
    if (argc > 1 && strncmp(argv[1], "--", 2))
        snprintf(dir, sizeof dir, "%s", argv[1]), first = 2;
    for (i = first; i + 1 < argc; i += 2)
        shot = !strcmp(argv[i], "--shot") || !strcmp(argv[i], "--movie") ? argv[i + 1] : shot;
    if (!shot) {
        GetModuleFileNameA(NULL, ini, sizeof ini - 4);
        if (strrchr(ini, '.'))
            strcpy(strrchr(ini, '.'), ".ini");
        take_over(ini);
        if (!_stat64(ini, &before))
            away = (int)((_time64(NULL) - before.st_mtime) / 86400);
        settings_load(ini);
        strcpy(strrchr(ini, '.') ? strrchr(ini, '.') : ini, ".log");
        log_open(ini);
        log_line(N2_NAME " " N2_VERSION);
        aa = 1 << g_set.aa;
        if (!dir[0])
            snprintf(dir, sizeof dir, "%s", g_game_dir);
        snprintf(g_home, sizeof g_home, "%.*s", (int)(strrchr(ini, '\\') ? strrchr(ini, '\\') - ini : 0), ini);
        snprintf(g_demo_dir, sizeof g_demo_dir, "%s\\demo1998", g_home);
        if (demo_there(g_demo_dir))
            n2d_set_extra(g_demo_dir);
        OleInitialize(NULL);
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (!ask_game(dir))
            return 1;
        if (!LoadLibraryA("d3dcompiler_47.dll"))
            return start_fails("d3dcompiler_47.dll is missing; it belongs to Windows 10 and 11 (on older Windows: install the Windows update for it)"
                               "|d3dcompiler_47.dll fehlt; sie geh\xf6rt zu Windows 10 und 11 (auf \xe4lterem Windows: das Windows-Update daf\xfcr installieren)");
        if (race_check_program(dir))
            return start_fails(race_check_program(dir));
        log_line("media foundation: %s", audio_media() ? "there" : "missing (N edition of Windows): music only as WAV");
    }
    n2d_set_root(dir);
    for (i = first; i + 1 < argc; i += 2)
        if (!strcmp(argv[i], "--hdmake")) {             /* the HD add-on without a window: makes what is missing, then ends */
            hd_state h;
            int last = -1;
            int j;
            if (!hd_tool_there())
                return fprintf(stderr, "no HD add-on (folder hdtool beside the program)\n"), 1;
            for (j = first; j + 1 < argc; j += 2)        /* the N1 tracks' pictures too, from that folder */
                if (!strcmp(argv[j], "--set") && !strncmp(argv[j + 1], "nice1dir=", 9))
                    n1_set_dir(argv[j + 1] + 9);
            hd_toggle();
            do {
                Sleep(500);
                hd_progress(&h);
                if (h.done + h.failed != last && (h.done + h.failed) % 20 == 0)
                    printf("%d / %d, %d failed\n", h.done + h.failed, h.total, h.failed), fflush(stdout), last = h.done + h.failed;
            } while (h.running);
            printf("%s %d / %d, %d failed %s\n", h.finished ? "finished" : "stopped", h.done, h.total, h.failed, h.why);
            return h.finished && !h.failed ? 0 : 1;
        }
    if (g_home[0]) {
        snprintf(ini, sizeof ini, "%s\\opennice.rec", g_home);
        record_load(ini);
    }
    for (i = first; i + 1 < argc; i += 2) {
        const char *o = argv[i], *a = argv[i + 1];
        if (!strcmp(o, "--lan")) g_lan_test = strcmp(a, "open") ? 2 : 1;
        else if (!strcmp(o, "--track")) track = a, direct = 1;
        else if (!strcmp(o, "--level")) level = a, direct = 1;
        else if (!strcmp(o, "--replay")) replay = a, direct = 1;
        else if (!strcmp(o, "--scale")) g_set.scale = (int)(atof(a) * 4 + 0.5);
        else if (!strcmp(o, "--aa")) {
            aa = atoi(a);
            g_set.aa = aa >= 8 ? 3 : aa >= 4 ? 2 : aa >= 2 ? 1 : 0;
        } else if (!strcmp(o, "--light")) g_set.shadows = atoi(a) & 3, g_set.corners = atoi(a) >> 2 & 1, g_set.glow = atoi(a) >> 3 & 1;
        else if (!strcmp(o, "--menu")) keys = a;
        else if (!strcmp(o, "--race")) race = atoi(a);
        else if (!strcmp(o, "--arcade")) arcade = atoi(a);
        else if (!strcmp(o, "--event")) g_event = atoi(a) % 8;
        else if (!strcmp(o, "--clip")) clip = a;
        else if (!strcmp(o, "--sound")) tape = a;
        else if (!strcmp(o, "--frame")) g_frame = atof(a) > 0 ? atof(a) : 0;
        else if (!strcmp(o, "--weather")) {
            for (g_set.weather = 0; g_set.weather < WEATHERS && strcmp(a, weather_name[g_set.weather]); g_set.weather++)
                ;
            if (g_set.weather == WEATHERS) {
                fprintf(stderr, "--weather: day, night, rain, snow, fog, evening, morning or rainynight\n");
                return 2;
            }
        } else if (!strcmp(o, "--view")) g_view = atoi(a);
        else if (!strcmp(o, "--set")) {                  /* name=number as in the settings file */
            char name[40];
            int n;
            if (!strncmp(a, "musicdir=", 9))
                snprintf(g_music_dir, sizeof g_music_dir, "%s", a + 9);
            else if (!strncmp(a, "nice1dir=", 9))     /* the folder of N.I.C.E. 1, n1track.c */
                n1_set_dir(a + 9);
            else if (sscanf(a, "%39[^=]=%d", name, &n) != 2 || !settings_put(name, n))
                return 2;
        } else if (!strcmp(o, "--shot")) shot = a;
#ifdef N2_MOVIE
        else if (!strcmp(o, "--movie")) movie = a;
#endif
        else if (!strcmp(o, "--car")) car = a;
        else if (!strcmp(o, "--paint")) paint = atoi(a);
        else if (!strcmp(o, "--bench")) bench = atoi(a);
        else if (!strcmp(o, "--lead")) lead = atoi(a);
        else if (!strcmp(o, "--size")) {
            if (sscanf(a, "%dx%d", &g_w, &g_h) != 2 || g_w < 16 || g_h < 16 || g_w > 16384 || g_h > 16384)
                return 2;
        } else if (!strcmp(o, "--cam")) {
            const char *s = a;
            for (fixed = 0; fixed < 13 && s; fixed++) {
                cam[fixed] = (float)atof(s);
                s = strchr(s, ',');
                s = s ? s + 1 : NULL;
            }
            if (fixed != 13 || cam[12] <= 0) {
                fprintf(stderr, "--cam needs 13 numbers\n");
                return 2;
            }
        } else {
            fprintf(stderr, "unknown option %s\n", o);
            return 2;
        }
    }
#ifdef N2_MOVIE
    if (movie && !movie_load(movie, &aa))
        return 2;
#endif
    if (!shot && (g_window = h = make_window()) == NULL)
        return 1;
    if (!draw_init(h, g_w, g_h, aa)) {
        char t[600];
        fprintf(stderr, "%s\n", draw_error());
        if (shot)
            return 1;
        snprintf(t, sizeof t, "the graphics did not start (%s). " N2_NAME " needs a graphics card with Direct3D 11; often a new driver "
                 "from the maker of the card helps|die Grafik startete nicht (%s). " N2_NAME " braucht eine Grafikkarte mit Direct3D 11; oft hilft ein "
                 "neuer Treiber vom Hersteller der Karte", draw_error(), draw_error());
        return start_fails(t);
    }
    if (g_set.scale != 4)
        draw_scale(g_set.scale / 4.0f);
    draw_paint(g_set.hdr, g_set.gloss);
    draw_light(g_set.shadows, g_set.corners, g_set.glow);
    draw_motion(g_set.blur, g_set.calm), draw_heat_set(g_set.heat), draw_relief(g_set.relief ? 1.0f : 0.0f);
    g_shadow_tex = texture_as("Div", "shadow_", 1);
    g_flare_tex = texture_as("Div", "flare", 1);
    load_weapons();
    g_display_tex = texture_as("Div", "Display", 0), g_arrow_tex = texture_as("Div", "pfeile", 0);
    draw_reflection(texture_as("Div", "chrome2", 1));
    view_defaults(&view);
    volumes();
    if (!menu_init(dir))
        fprintf(stderr, "the menus cannot be built: lists or fonts are missing\n");
    snprintf(ini, sizeof ini, "%s%s", g_home, g_home[0] ? "\\opennice.arc" : "");
    arcade_load(ini, dir);
    snprintf(ini, sizeof ini, "%s%s", g_home, g_home[0] ? "\\opennice.car" : "");
    career_load(ini, dir);
    g_films_quiet = g_check && !getenv("N2_EDDI");
    if (direct) {
        double frame = g_frame;
        if (replay ? !open_replay(replay) : !show_track(track, level))
            return 1;
        g_play = 1;
        if (car && !replay && !show_replay(standing_car(car, paint, (int)frame)))
            return 1;
        g_ride = frame;
        if (!g_rep)
            g_view = VIEW_RIDE;
        g_frame = car ? 0 : frame;
    } else {
        if (!g_nlevels || !g_ncars || !menu_scene())
            return 1;
        g_menu = 1, g_ride = 14, menu_open(SCREEN_MAIN), eddi_hello(away), step(0);
    }
#ifdef N2_MOVIE
    if (movie)
        return movie_run(&view);
#endif
    if (arcade)
        return check_arcade(arcade);
    if (race) {                                          /* for checks: some seconds of a race of computer drivers */
        int seen = g_view;
        for (i = 0; i < g_nlevels; i++)
            g_set.track = _stricmp(g_levels[i].level, level) ? g_set.track : i;
        for (i = 0; i < g_ncars && car; i++)
            g_set.car = _stricmp(g_cars[i].dir, car) ? g_set.car : i;
        g_demo = 1, g_set.paint = paint;
        if (g_event == 3 && !g_arc.on && menu_new_arcade())
            return 1;
        if (g_event == 4 && !g_car_game.on)
            career_new(4, 0, getenv("N2_KO") != NULL, 0), career_buy(car ? car : "CAT", 0);
        if (!start_race())
            return 1;
        g_view = seen;
        for (i = 0; i < race * 10 && !g_menu; i++)
            step(0.1);
    }
    if (clip) {                                          /* file,seconds */
        char name[64];
        snprintf(name, sizeof name, "%.*s", (int)strcspn(clip, ","), clip);
        film(name);
        for (i = strchr(clip, ',') ? (int)(atof(strchr(clip, ',') + 1) * 15) : 0; i >= 0; i--)
            step(1 / 15.0);
    }
    for (; keys && *keys; keys++) {                      /* for checks */
        const char *all = "udlreb", *k = strchr(all, *keys);
        if (g_live && !g_menu && *keys >= 'A' && *keys <= 'Z')
            g_down[(uint8_t)*keys] ^= 1;                 /* press or let go */
        else if (g_menu && *keys >= 'A' && *keys <= 'Z')
            cheat_key(*keys), menu_career_cheat(cheat_career_key(*keys, menu_screen()));     /* cheat words typed in the menu */
        else if (!g_menu && k)
            key(NULL, VK_ESCAPE);
        else if (k)
            act(menu_key((int)(k - all)));
        if (*keys == '*')                                /* no clips */
            for (step(0); film_skip(); step(0))
                ;
        if (*keys == ',')
            step(0.3);
        if (*keys == '.' || g_stale)
            step(3);
        step(0);
    }
    if (tape && !record_sound(&view, tape))
        return 1;
    if (shot) {
        uint8_t *p = malloc((size_t)g_w * g_h * 4);
        if (!p)
            return 1;
        for (i = 0; i < lead && !fixed; i++)          /* pictures before it, 1/60 s apart: for the motion blur and calm edges */
            picture(&view, NULL), draw_present(0), step(1 / 60.0);
        camera(&view, g_frame);
        if (fixed) {                                     /* the original's eye is 5 units behind the camera position */
            for (i = 0; i < 3; i++)
                view.right[i] = cam[3 + i], view.up[i] = cam[6 + i], view.fwd[i] = cam[9 + i], view.eye[i] = cam[i] - 5 * cam[9 + i];
            view.tan_y = 60.0f / cam[12];
        }
        if (fixed)
            shadows(&view, g_frame), surroundings(&view, g_frame), draw_scene(&view, g_frame);
        else
            picture(&view, NULL);
        draw_present(0);
        if (bench > 0) {
            LARGE_INTEGER f, a, b;
            draw_read(p, g_w, g_h);                      /* waits for the graphics card */
            QueryPerformanceFrequency(&f);
            QueryPerformanceCounter(&a);
            for (i = 0; i < bench; i++) {
                if (lead)
                    step(1 / 60.0);
                if (fixed)
                    shadows(&view, g_frame), surroundings(&view, g_frame), draw_scene(&view, g_frame);
                else
                    picture(&view, NULL);
                draw_present(0);
            }
            draw_read(p, g_w, g_h);
            QueryPerformanceCounter(&b);
            printf("%.2f ms per frame\n", 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart / bench);
        }
        i = draw_read(p, g_w, g_h) && write_tga(shot, p, g_w, g_h);
        free(p);
        puts(i ? "wrote the picture" : "picture failed");
        draw_quit();
        return !i;
    }
    audio_start();
    run(h, &view);
    shake(0);
    log_line("closed");
    draw_quit();
    return 0;
}
