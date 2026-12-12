/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * Native track and replay viewer, the start of the renderer.
 *
 * opennice2 <game dir> [--track T --level L | --replay file.rpy] [options]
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
 *   --bench N      with --shot: draw N frames and print the mean time
 * Keys: Space pause, Left/Right 5 s, C next car, V view, +/- render scale, F11 full screen,
 *       free view: W A S D, mouse drag, Shift faster; Esc quit. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "data.h"
#include "draw.h"
#include <windows.h>
#include <windowsx.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- textures by name ---- */
typedef struct { char key[80]; int id; } texent;
static texent *g_tex;
static int g_ntex;

static int texture_as(const char *dir, const char *name, int solid)   /* <dir>\Textures, then Div\Textures */
{
    char path[2][160], key[80];
    texent *t;
    int i, id = -1;
    snprintf(key, sizeof key, "%s|%s%s", dir, name, solid ? "|solid" : "");
    for (i = 0; i < g_ntex; i++)
        if (!_stricmp(g_tex[i].key, key))
            return g_tex[i].id;
    snprintf(path[0], sizeof path[0], "%s\\Textures\\%s.TGA", dir, name);
    snprintf(path[1], sizeof path[1], "Div\\Textures\\%s.TGA", name);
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
    if (id < 0)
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
typedef struct { draw_mesh *body, *wheel; n2d_car info; float wide, front, back; } car_model;
static n2d_level *g_level;
static n2d_replay *g_rep;
static draw_mesh *g_ground, *g_things, *g_sky;
static int g_shadow_tex = -1;
static car_model g_car[16];

enum { MESH_OBJECT, MESH_BILLBOARD, MESH_WHEEL, MESH_BODY };

/* an OIF mesh, placed if pos is given, with one stored light per vertex.
 * Light values and shine follow the loader 0x42cfe0 by day (night: flag 0x800 lights up, no gloss), paint effects on */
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
        float a = p->a, b = type == MESH_BODY ? 0 : p->b;
        if (type == MESH_BODY && smooth)
            shine = painted ? SHINE_REFLECT : SHINE_GLOSS;
        if (glass) {                                     /* not a texture but the mark of window faces */
            shine = SHINE_REFLECT;
            a = type == MESH_BODY ? 0.2f : 1, b = type == MESH_BODY ? 0.3f : 0;
        }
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
            d->kind = (float)(smooth ? DRAW_SMOOTH : DRAW_FLAT_OBJECT);
            if (type == MESH_BILLBOARD) {
                d->kind = DRAW_BILLBOARD, d->a = 1, d->b = 0;
                for (j = 0; j < 3; j++)
                    d->pos[j] = at->pos[j], d->normal[j] = at->scale * s[j];
            }
        }
        t.tex = p->tex < 0 || glass ? -1 : painted ? paint : face_texture(texdir, m->tex[p->tex].name, p->flags);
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

static int load_track(const char *track, const char *level)
{
    char path[160];
    n2d_level *l = n2d_level_load(track, level);
    n2d_mesh **mesh, *sky;
    tris t = {0};
    int i, k, q, j, missing = 0, flipped = 0;
    if (!l)
        return 0;
    g_level = l;
    for (i = 0; i < l->nfaces; i++) {
        const n2d_poly *p = &l->face[i];
        draw_vertex c[4];
        tri r;
        int bad = 0;
        for (k = 0; k < p->n; k++) {
            const n2d_vert *s = &l->vert[p->c[k].vert];
            memcpy(c[k].pos, s->pos, 12);
            memcpy(c[k].normal, p->normal, 12);
            c[k].uv[0] = p->c[k].u, c[k].uv[1] = p->c[k].v;
            color565(p->color, c[k].color);
            c[k].a = p->a, c[k].b = p->b, c[k].light = s->light, c[k].shine = SHINE_NONE;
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
    g_ground = tris_mesh(&t);
    if ((mesh = calloc((size_t)l->nobi + 1, sizeof *mesh)) == NULL)
        return 0;
    for (i = 0; i < l->nobi; i++) {
        snprintf(path, sizeof path, "%s\\Objects\\%s.OIF", track, l->obi[i].name + (l->obi[i].name[0] == '&'));
        mesh[i] = n2d_mesh_load(path);
    }
    for (i = 0; i < l->nobjects; i++) {
        const n2d_object *o = &l->object[i];
        const n2d_mesh *m = o->obi < l->nobi ? mesh[o->obi] : NULL;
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
        add_mesh(&t, sky, track, NULL, NULL, MESH_OBJECT, -1, NULL);
        g_sky = tris_mesh(&t);
        n2d_mesh_free(sky);
    }
    return g_ground != NULL;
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
            add_mesh(&t, m, dir, NULL, NULL, size ? MESH_BODY : MESH_WHEEL, paint, paint_name);
            for (k = 0; size && k < m->nverts; k++) {
                size->wide = fmaxf(size->wide, fabsf(m->pos[k][0]));
                size->front = fmaxf(size->front, m->pos[k][2]), size->back = fminf(size->back, m->pos[k][2]);
            }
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
    int paint = -1;
    if (!n2d_car_load(d->car, &c->info)) {
        fprintf(stderr, "no car data for %s\n", d->car);
        return;
    }
    snprintf(dir, sizeof dir, "Autos\\%s", c->info.dir);
    if (c->info.npaints)
        paint = texture_as(dir, c->info.paint[d->paint < c->info.npaints ? d->paint : 0].name, 1);
    c->body = car_mesh(dir, c->info.dir, paint, c->info.dir, c);
    c->wheel = car_mesh(dir, c->info.wheel_mesh, paint, c->info.dir, NULL);
}

/* pose at a fractional frame; no blending across a jump in the recording */
static n2d_pose pose_at(int car, double frame)
{
    int i = (int)frame, j, k, q;
    float t;
    n2d_pose a, b;
    if (i >= g_rep->nframes)
        i = g_rep->nframes - 1;
    t = (float)(frame - i);
    j = i + 1 < g_rep->nframes ? i + 1 : i;
    a = g_rep->pose[(size_t)i * g_rep->ncars + car], b = g_rep->pose[(size_t)j * g_rep->ncars + car];
    if (g_rep->tick[j] - g_rep->tick[i] != 1)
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
    return a;
}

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
static void draw_car_shadow(const car_model *c, const n2d_pose *p)
{
    static const int corner[6][2] = {{0, 0}, {0, 1}, {1, 1}, {0, 0}, {1, 1}, {1, 0}};
    draw_vertex g[SH_X + 1][SH_Z + 1], v[SH_X * SH_Z * 6];
    float right[3], fwd[3], reach = c->front - c->back + 2 * c->wide;
    int near_faces[512], n = 0, i, j, k, nv = 0;
    for (i = 0; i < g_level->nfaces && n < 512; i++) {
        const n2d_poly *f = &g_level->face[i];
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        if (f->normal[1] < 0.2f)
            continue;
        for (k = 0; k < f->n; k++) {
            const float *a = g_level->vert[f->c[k].vert].pos;
            x0 = fminf(x0, a[0]), x1 = fmaxf(x1, a[0]), z0 = fminf(z0, a[2]), z1 = fmaxf(z1, a[2]);
        }
        if (x0 < p->pos[0] + reach && x1 > p->pos[0] - reach && z0 < p->pos[2] + reach && z1 > p->pos[2] - reach)
            near_faces[n++] = i;
    }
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
            d->b = 0.8f * fmaxf(0, 1 - fmaxf(0, p->pos[1] - h - 3) / 60);      /* 0.8 as in car_shdw.OIF, fades in jumps */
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

static void draw_cars(double frame)
{
    int i, q, j;
    for (i = 0; g_rep && i < g_rep->ncars; i++) {
        const car_model *c = &g_car[i];
        n2d_pose p = pose_at(i, frame);
        const float *r = p.rot;
        float w[12];
        if (!c->body)
            continue;
        draw_car_shadow(c, &p);
        for (j = 0; j < 3; j++)                          /* the recorded position is on the ground */
            p.pos[j] += c->info.radius * r[3 + j];
        memcpy(w, r, 36);
        memcpy(w + 9, p.pos, 12);
        draw_mesh_draw(c->body, w);
        for (q = 0; q < 4; q++) {                        /* assumed: front left, front right, rear left, rear right */
            float side = q & 1 ? 1.0f : -1.0f, s = sinf(p.wheel[q][0]), k = cosf(p.wheel[q][0]);
            float x = side * (q < 2 ? c->info.track_front : c->info.track_rear), z = q < 2 ? c->info.z_front : c->info.z_rear;
            float y = c->info.wheel_y + p.wheel[q][1];
            for (j = 0; j < 3; j++) {
                w[j] = side * r[j];
                w[3 + j] = k * r[3 + j] - s * r[6 + j];
                w[6 + j] = s * r[3 + j] + k * r[6 + j];
                w[9 + j] = p.pos[j] + x * r[j] + y * r[3 + j] + z * r[6 + j];
            }
            draw_mesh_draw(c->wheel, w);
        }
    }
}

/* ---- camera ---- */
static int g_view, g_follow;
static float g_free[3], g_yaw, g_pitch;

static void look(draw_view *v, const float *fwd)
{
    static const float up[3] = {0, 1, 0};
    memcpy(v->fwd, fwd, 12);
    unit(v->fwd);
    cross(up, v->fwd, v->right);
    unit(v->right);
    cross(v->fwd, v->right, v->up);
}

static void camera(draw_view *v, double frame)
{
    float at[3], dir[3], f[3];
    int i;
    if (g_rep) {
        n2d_pose p = pose_at(g_follow, frame);
        memcpy(at, p.pos, 12);
        memcpy(dir, p.rot + 6, 12);
    } else {
        int a = (int)frame % g_level->nroad, b = (a + 3) % g_level->nroad;
        memcpy(at, g_level->road[a].pos, 12);
        for (i = 0; i < 3; i++)
            dir[i] = g_level->road[b].pos[i] - at[i];
    }
    dir[1] *= 0.5f;
    unit(dir);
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
        for (i = 0; i < 3; i++)
            v->eye[i] = at[i] - dir[i] * 65;
        v->eye[1] += 24;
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

static void draw_scene(const draw_view *v, double frame, int vsync)
{
    draw_begin(v);
    draw_mesh_draw(g_ground, NULL);
    draw_mesh_draw(g_things, NULL);
    draw_cars(frame);
    draw_sky(g_sky, 30);
    draw_end(vsync);
}

/* ---- window ---- */
static int g_w = 1280, g_h = 720, g_quit, g_pause, g_drag, g_mx, g_my, g_full;
static float g_scale = 1;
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

static void key(HWND h, WPARAM k)
{
    switch (k) {
    case VK_ESCAPE: g_quit = 1; break;
    case VK_SPACE: g_pause = !g_pause; break;
    case VK_LEFT: g_frame = g_frame > 75 ? g_frame - 75 : 0; break;
    case VK_RIGHT: g_frame += 75; break;
    case 'C': if (g_rep) g_follow = (g_follow + 1) % g_rep->ncars; break;
    case 'V': g_view = (g_view + 1) % 3; break;
    case VK_F11: fullscreen(h); break;
    case VK_OEM_PLUS: case VK_ADD: draw_scale(g_scale = g_scale + 0.25f > 4 ? 4 : g_scale + 0.25f); break;
    case VK_OEM_MINUS: case VK_SUBTRACT: draw_scale(g_scale = g_scale - 0.25f < 0.25f ? 0.25f : g_scale - 0.25f); break;
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_DESTROY: g_quit = 1; return 0;
    case WM_KEYDOWN: key(h, w); return 0;
    case WM_SIZE:
        if (w != SIZE_MINIMIZED)
            g_w = LOWORD(l), g_h = HIWORD(l), draw_resize(g_w, g_h);
        return 0;
    case WM_LBUTTONDOWN: g_drag = 1, g_mx = GET_X_LPARAM(l), g_my = GET_Y_LPARAM(l); SetCapture(h); return 0;
    case WM_LBUTTONUP: g_drag = 0; ReleaseCapture(); return 0;
    case WM_MOUSEMOVE:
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
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    c.lpfnWndProc = wndproc, c.hInstance = GetModuleHandleA(NULL), c.lpszClassName = "opeNice2", c.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&c);
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    return CreateWindowA("opeNice2", "opeNice2", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                         NULL, NULL, c.hInstance, NULL);
}

static void run(HWND h, draw_view *view, const char *level)
{
    LARGE_INTEGER f, a, b;
    double fps_t = 0, end = g_rep ? g_rep->nframes - 1 : g_level->nroad;
    int fps_n = 0, i;
    ShowWindow(h, SW_SHOWDEFAULT);
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    while (!g_quit) {
        MSG m;
        double dt;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        QueryPerformanceCounter(&b);
        dt = (double)(b.QuadPart - a.QuadPart) / f.QuadPart, a = b;
        if (IsIconic(h)) {
            Sleep(50);
            continue;
        }
        if (!g_pause)
            g_frame += dt * (g_rep ? 15 : 8);
        if (g_frame >= end)
            g_frame = 0;
        if (g_view == 1 && GetForegroundWindow() == h) {
            float s = (float)dt * (GetKeyState(VK_SHIFT) < 0 ? 2000 : 400);
            float z = (float)((GetKeyState('W') < 0) - (GetKeyState('S') < 0)), x = (float)((GetKeyState('D') < 0) - (GetKeyState('A') < 0));
            for (i = 0; i < 3; i++)
                g_free[i] += s * (z * view->fwd[i] + x * view->right[i]);
        }
        camera(view, g_frame);
        draw_scene(view, g_frame, 1);
        fps_t += dt, fps_n++;
        if (fps_t > 0.5) {
            char s[128];
            snprintf(s, sizeof s, "opeNice2 - %s - %.0f fps - render scale %.2f", level, fps_n / fps_t, g_scale);
            SetWindowTextA(h, s);
            fps_t = 0, fps_n = 0;
        }
    }
}

/* a one frame replay with one car at road point g_frame */
static n2d_replay *standing_car(const char *code, int paint)
{
    n2d_replay *r = calloc(1, sizeof *r);
    const n2d_road *at = &g_level->road[(int)g_frame % g_level->nroad];
    if (!r || (r->tick = calloc(1, sizeof *r->tick)) == NULL || (r->pose = calloc(1, sizeof *r->pose)) == NULL)
        return NULL;
    r->ncars = r->nframes = 1;
    snprintf(r->driver[0].car, sizeof r->driver[0].car, "%s", code);
    r->driver[0].paint = paint < 0 ? 0 : paint;
    memcpy(r->pose->rot, at->mat, sizeof r->pose->rot);
    memcpy(r->pose->pos, at->pos, sizeof r->pose->pos);
    g_frame = 0;
    return r;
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

int main(int argc, char **argv)
{
    const char *track = "Austria", *level = "austria1", *replay = NULL, *shot = NULL, *car = NULL;
    float cam[13];
    int i, aa = 4, fixed = 0, bench = 0, paint = 0;
    draw_view view;
    HWND h = NULL;
    if (argc < 2) {
        printf("usage: opennice2 <game dir> [--track T --level L [--car CODE --paint N] | --replay file.rpy] [--size WxH] [--scale S]\n"
               "       [--aa N] [--frame N] [--view 0..2] [--cam x,y,z,r0..r8,fov] [--shot f.tga] [--bench N]\n");
        return 2;
    }
    n2d_set_root(argv[1]);
    for (i = 2; i + 1 < argc; i += 2) {
        const char *o = argv[i], *a = argv[i + 1];
        if (!strcmp(o, "--track")) track = a;
        else if (!strcmp(o, "--level")) level = a;
        else if (!strcmp(o, "--replay")) replay = a;
        else if (!strcmp(o, "--scale")) g_scale = (float)atof(a);
        else if (!strcmp(o, "--aa")) aa = atoi(a);
        else if (!strcmp(o, "--frame")) g_frame = atof(a) > 0 ? atof(a) : 0;
        else if (!strcmp(o, "--view")) g_view = atoi(a);
        else if (!strcmp(o, "--shot")) shot = a;
        else if (!strcmp(o, "--car")) car = a;
        else if (!strcmp(o, "--paint")) paint = atoi(a);
        else if (!strcmp(o, "--bench")) bench = atoi(a);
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
    if (replay) {
        size_t n;
        uint8_t *b = n2d_load_file(replay, &n);
        g_rep = b ? n2d_replay_load(b, n) : NULL;
        free(b);
        if (!g_rep) {
            fprintf(stderr, "cannot read the replay\n");
            return 1;
        }
        track = g_rep->track, level = g_rep->level;
        printf("replay: %s, %d cars, %d frames\n", level, g_rep->ncars, g_rep->nframes);
    }
    if (!shot && (h = make_window()) == NULL)
        return 1;
    if (!draw_init(h, g_w, g_h, aa)) {
        fprintf(stderr, "%s\n", draw_error());
        return 1;
    }
    if (g_scale != 1)
        draw_scale(g_scale);
    if (!load_track(track, level)) {
        fprintf(stderr, "cannot load track %s\\%s\n", track, level);
        return 1;
    }
    if (car && !g_rep && (g_rep = standing_car(car, paint)) == NULL)
        return 1;
    for (i = 0; g_rep && i < g_rep->ncars; i++)
        load_car(&g_rep->driver[i], &g_car[i]);
    g_shadow_tex = texture_as("Div", "shadow_", 1);
    draw_reflection(texture_as("Div", "chrome2", 1));
    view_defaults(&view);
    if (shot) {
        uint8_t *p = malloc((size_t)g_w * g_h * 4);
        if (!p)
            return 1;
        camera(&view, g_frame);
        if (fixed) {                                     /* the original's eye is 5 units behind the camera position */
            for (i = 0; i < 3; i++)
                view.right[i] = cam[3 + i], view.up[i] = cam[6 + i], view.fwd[i] = cam[9 + i], view.eye[i] = cam[i] - 5 * cam[9 + i];
            view.tan_y = 60.0f / cam[12];
        }
        draw_scene(&view, g_frame, 0);
        if (bench > 0) {
            LARGE_INTEGER f, a, b;
            draw_read(p, g_w, g_h);                      /* waits for the graphics card */
            QueryPerformanceFrequency(&f);
            QueryPerformanceCounter(&a);
            for (i = 0; i < bench; i++)
                draw_scene(&view, g_frame, 0);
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
    run(h, &view, level);
    draw_quit();
    return 0;
}
