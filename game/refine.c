/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Finer car bodies and round wheels, computed from the original's meshes when a car is loaded (own addition, only what is drawn).
 * Body: every triangle becomes a curved patch (PN triangles); along creases and open borders the curve follows the line itself,
 * so that both sides of an edge always get the same points. Nothing is invented: all corners of the original stay where they are.
 * With k = 1 the shape stays too and only the normals are new: inner and outer faces share corners in the original's meshes, whose
 * common normals cancel each other out, which left black spots in the paint. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "data.h"
#include "refine.h"

typedef struct { int a, b, f[2], nf, sharp; float c[2][3]; } edge;        /* welded corners a < b; control points near a and b */
typedef struct { int p, c[3], w[3], e[3]; float n[3], cn[3][3]; } face;   /* polygon, its corners, welded, edges; normals */

static void sub(const float *a, const float *b, float *o) { o[0] = a[0] - b[0], o[1] = a[1] - b[1], o[2] = a[2] - b[2]; }
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void crs(const float *a, const float *b, float *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}
static float len1(float *a)
{
    float l = sqrtf(dot(a, a));
    if (l > 1e-9f)
        a[0] /= l, a[1] /= l, a[2] /= l;
    return l;
}

static n2d_mesh *fresh(const n2d_mesh *m, int nv, int np)
{
    n2d_mesh *o = calloc(1, sizeof *o);
    if (!o)
        return NULL;
    o->pos = calloc((size_t)nv + 1, sizeof *o->pos), o->normal = calloc((size_t)nv + 1, sizeof *o->normal);
    o->poly = calloc((size_t)np + 1, sizeof *o->poly), o->tex = calloc((size_t)m->ntex + 1, sizeof *o->tex);
    if (!o->pos || !o->normal || !o->poly || !o->tex) {
        n2d_mesh_free(o);
        return NULL;
    }
    memcpy(o->tex, m->tex, sizeof *o->tex * (size_t)m->ntex), o->ntex = m->ntex;
    return o;
}

/* one triangle of a polygon cut into k * k; at(): position and normal for the weights */
typedef void place(const void *with, const float w[3], float *pos, float *normal);
static void cut(n2d_mesh *o, const n2d_poly *p, const int c[3], int k, place *at, const void *with)
{
    int i, j, q, first = o->nverts;
    float (*uv)[2] = malloc(sizeof *uv * (size_t)((k + 1) * (k + 2) / 2));
    if (!uv)
        return;
    for (i = 0; i <= k; i++)
        for (j = 0; j <= i; j++) {
            float w[3] = {(float)(k - i) / k, (float)(i - j) / k, (float)j / k};
            uv[o->nverts - first][0] = w[0] * p->c[c[0]].u + w[1] * p->c[c[1]].u + w[2] * p->c[c[2]].u;
            uv[o->nverts - first][1] = w[0] * p->c[c[0]].v + w[1] * p->c[c[1]].v + w[2] * p->c[c[2]].v;
            at(with, w, o->pos[o->nverts], o->normal[o->nverts]), o->nverts++;
        }
#define AT(i, j) ((i) * ((i) + 1) / 2 + (j))
    for (i = 0; i < k; i++)
        for (j = 0; j < 2 * i + 1; j++) {
            n2d_poly *n = &o->poly[o->npolys++];
            int up = !(j & 1), h = j / 2, v[3];
            v[0] = up ? AT(i, h) : AT(i, h), v[1] = up ? AT(i + 1, h) : AT(i + 1, h + 1), v[2] = up ? AT(i + 1, h + 1) : AT(i, h + 1);
            *n = *p, n->n = 3;
            for (q = 0; q < 3; q++)
                n->c[q].vert = first + v[q], n->c[q].u = uv[v[q]][0], n->c[q].v = uv[v[q]][1];
        }
    free(uv);
}

static int count_tris(const n2d_mesh *m)
{
    int i, n = 0;
    for (i = 0; i < m->npolys; i++)
        n += m->poly[i].n > 2 ? m->poly[i].n - 2 : 0;
    return n;
}

/* ---- wheels: rings with few corners around the x axis ---- */
typedef struct { const float *p[3], *n[3]; float step, phase; } wheel;
static void on_wheel(const void *with, const float w[3], float *pos, float *normal)
{
    const wheel *h = with;
    int q, j;
    float r, a, d, f;
    for (j = 0; j < 3; j++)
        for (pos[j] = normal[j] = 0, q = 0; q < 3; q++)
            pos[j] += w[q] * h->p[q][j], normal[j] += w[q] * h->n[q][j];
    len1(normal);
    r = sqrtf(pos[1] * pos[1] + pos[2] * pos[2]);
    if (r < 1e-4f)
        return;
    a = atan2f(pos[2], pos[1]) - h->phase;
    d = a - h->step * floorf(a / h->step) - h->step / 2;
    f = cosf(d) / cosf(h->step / 2);                     /* from the straight side out to the circle */
    pos[1] *= f, pos[2] *= f;
}

n2d_mesh *refine_wheel(const n2d_mesh *m, int k)
{
    float far_off = 0, angle[64];
    int i, j, q, n = 0;
    wheel h;
    n2d_mesh *o;
    for (i = 0; i < m->nverts; i++)
        far_off = fmaxf(far_off, hypotf(m->pos[i][1], m->pos[i][2]));
    for (i = 0; i < m->nverts; i++)
        if (hypotf(m->pos[i][1], m->pos[i][2]) > far_off * 0.93f) {
            float a = atan2f(m->pos[i][2], m->pos[i][1]);
            for (j = 0; j < n && fabsf(remainderf(a - angle[j], 6.2831853f)) > 0.12f; j++)
                ;
            if (j == n && n < 64)
                angle[n++] = a;
        }
    if (n < 5 || n > 24)
        return NULL;
    h.step = 6.2831853f / n, h.phase = angle[0];
    for (j = 0; j < n; j++)                              /* only when its corners lie evenly */
        if (fabsf(remainderf(angle[j] - h.phase, h.step)) > 0.15f)
            return NULL;
    i = count_tris(m);
    if ((o = fresh(m, i * (k + 1) * (k + 2) / 2, i * k * k)) == NULL)
        return NULL;
    for (i = 0; i < m->npolys; i++)
        for (q = 2; q < m->poly[i].n; q++) {
            int c[3] = {0, q - 1, q};
            for (j = 0; j < 3; j++)
                h.p[j] = m->pos[m->poly[i].c[c[j]].vert], h.n[j] = m->normal[m->poly[i].c[c[j]].vert];
            cut(o, &m->poly[i], c, k, on_wheel, &h);
        }
    return o;
}

/* ---- bodies ---- */
typedef struct { float b[10][3], n[3][3]; } patch;       /* 300 030 003 210 120 021 012 102 201 111 */
static void on_patch(const void *with, const float w[3], float *pos, float *normal)
{
    const patch *t = with;
    float u = w[0], v = w[1], s = w[2];
    float f[10] = {u * u * u, v * v * v, s * s * s, 3 * u * u * v, 3 * u * v * v, 3 * v * v * s, 3 * v * s * s, 3 * u * s * s, 3 * u * u * s, 6 * u * v * s};
    int i, j;
    for (j = 0; j < 3; j++) {
        for (pos[j] = 0, i = 0; i < 10; i++)
            pos[j] += f[i] * t->b[i][j];
        normal[j] = u * t->n[0][j] + v * t->n[1][j] + s * t->n[2][j];
    }
    len1(normal);
}

#define CREASE 0.743f                                    /* cosine of 42 degrees: from here on an edge is a line of the body */
#define ROOM 0.4f                                        /* the car is about 45 long: no control point is moved further */

n2d_mesh *refine_body(const n2d_mesh *m, int k, const float *light, float **lights)
{
    int nt = count_tris(m), i, j, q, n = 0, ne = 0;
    int *weld = malloc(sizeof *weld * (size_t)(m->nverts + 1)), *lines = calloc((size_t)m->nverts + 1, sizeof *lines);
    int (*line)[2] = calloc((size_t)m->nverts + 1, sizeof *line);
    face *f = calloc((size_t)nt + 1, sizeof *f);
    edge *e = calloc(3 * (size_t)nt + 1, sizeof *e);
    n2d_mesh *o = fresh(m, nt * (k + 1) * (k + 2) / 2, nt * k * k);
    if (lights)
        *lights = NULL;
    if (o && light && lights && (*lights = malloc(sizeof **lights * (size_t)(nt * (k + 1) * (k + 2) / 2 + 1))) == NULL)
        n2d_mesh_free(o), o = NULL;
    if (!weld || !lines || !line || !f || !e || !o) {
        if (o)
            n2d_mesh_free(o), o = NULL;
        goto done;
    }
    for (i = 0; i < m->nverts; i++) {
        for (j = 0; j < i; j++)
            if (fabsf(m->pos[i][0] - m->pos[j][0]) + fabsf(m->pos[i][1] - m->pos[j][1]) + fabsf(m->pos[i][2] - m->pos[j][2]) < 0.02f)
                break;
        weld[i] = j < i ? weld[j] : i;
    }
    for (i = 0; i < m->npolys; i++)
        for (q = 2; q < m->poly[i].n; q++) {
            face *t = &f[n];
            float a[3], b[3];
            t->p = i, t->c[0] = 0, t->c[1] = q - 1, t->c[2] = q;
            for (j = 0; j < 3; j++)
                t->w[j] = weld[m->poly[i].c[t->c[j]].vert];
            sub(m->pos[t->w[1]], m->pos[t->w[0]], a), sub(m->pos[t->w[2]], m->pos[t->w[0]], b), crs(a, b, t->n);
            if (t->w[0] == t->w[1] || t->w[1] == t->w[2] || t->w[0] == t->w[2] || len1(t->n) < 1e-5f)
                continue;
            for (j = 0; j < 3; j++) {
                int x = t->w[j], y = t->w[(j + 1) % 3], g;
                if (x > y)
                    g = x, x = y, y = g;
                for (g = 0; g < ne && (e[g].a != x || e[g].b != y); g++)
                    ;
                if (g == ne)
                    e[g].a = x, e[g].b = y, ne++;
                if (e[g].nf < 2)
                    e[g].f[e[g].nf] = n;
                e[g].nf++, t->e[j] = g;
            }
            n++;
        }
    for (i = 0; i < ne; i++) {                           /* which edges are lines of the body? */
        e[i].sharp = e[i].nf != 2 || dot(f[e[i].f[0]].n, f[e[i].f[1]].n) < CREASE;
        if (e[i].sharp)
            for (j = 0; j < 2; j++) {
                int v = j ? e[i].b : e[i].a;
                if (lines[v] < 2)
                    line[v][lines[v]] = j ? e[i].a : e[i].b;
                lines[v]++;
            }
    }
    for (i = 0; i < n; i++)                              /* a corner's normal: of the faces around it up to the next line */
        for (j = 0; j < 3; j++) {
            int todo[64], nd = 1, d;
            todo[0] = i;
            for (d = 0; d < nd; d++) {
                const face *t = &f[todo[d]];
                int at, g;
                float a[3], b[3], ang;
                for (at = 0; t->w[at] != f[i].w[j]; at++)
                    ;
                sub(m->pos[t->w[(at + 1) % 3]], m->pos[t->w[at]], a), sub(m->pos[t->w[(at + 2) % 3]], m->pos[t->w[at]], b);
                len1(a), len1(b), ang = acosf(fmaxf(-1, fminf(1, dot(a, b))));
                for (q = 0; q < 3; q++)
                    f[i].cn[j][q] += ang * t->n[q];
                for (q = 0; q < 2; q++) {
                    const edge *x = &e[t->e[q ? (at + 2) % 3 : at]];
                    int to;
                    if (x->sharp)
                        continue;
                    to = x->f[0] == todo[d] ? x->f[1] : x->f[0];
                    for (g = 0; g < nd && todo[g] != to; g++)
                        ;
                    if (g == nd && nd < 64)
                        todo[nd++] = to;
                }
            }
            len1(f[i].cn[j]);
        }
    for (i = 0; i < ne; i++)                             /* the curve of every edge */
        for (j = 0; j < 2; j++) {
            int v = j ? e[i].b : e[i].a, to = j ? e[i].a : e[i].b;
            float way[3], dir[3], l, off[3], most, room = 1e9f;
            sub(m->pos[to], m->pos[v], way), l = sqrtf(dot(way, way));
            memcpy(dir, way, 12);
            if (e[i].sharp) {
                if (lines[v] == 2) {
                    int from = line[v][0] == to ? line[v][1] : line[v][0];
                    float in[3], a[3], b[3];
                    sub(m->pos[v], m->pos[from], in);
                    memcpy(a, in, 12), memcpy(b, way, 12);
                    {
                        float la = len1(a), lb = len1(b);
                        room = 1.5f * la;
                        if (dot(a, b) > 0.6f) {          /* goes on: the tangent of the circle through the three points */
                            for (q = 0; q < 3; q++)
                                dir[q] = a[q] * lb + b[q] * la;
                            len1(dir);
                            for (q = 0; q < 3; q++)
                                dir[q] *= l;
                        }
                    }
                }
            } else {
                const face *t = &f[e[i].f[0]];
                int at;
                float s;
                for (at = 0; t->w[at] != v; at++)
                    ;
                s = dot(way, t->cn[at]);
                for (q = 0; q < 3; q++)
                    dir[q] = way[q] - s * t->cn[at][q];
            }
            for (q = 0; q < 3; q++)
                off[q] = (dir[q] - way[q]) / 3;
            room = fminf(fminf(room, l) * 0.14f, ROOM);     /* long edges are meant to be straight */
            most = sqrtf(dot(off, off)) / (room + 1e-6f);
            for (q = 0; q < 3; q++)
                e[i].c[j][q] = m->pos[v][q] + way[q] / 3 + (most > 1 ? off[q] / most : off[q]);
        }
    for (i = 0; i < n; i++) {
        static const int mid[3][2] = {{3, 4}, {5, 6}, {7, 8}};
        patch t;
        float mean[3] = {0}, flat[3] = {0};
        for (j = 0; j < 3; j++) {
            const edge *x = &e[f[i].e[j]];
            int back = x->a != f[i].w[j];
            memcpy(t.b[j], m->pos[f[i].w[j]], 12), memcpy(t.n[j], f[i].cn[j], 12);
            memcpy(t.b[mid[j][0]], x->c[back], 12), memcpy(t.b[mid[j][1]], x->c[!back], 12);
        }
        for (q = 0; q < 3; q++) {
            for (j = 0; j < 3; j++)
                flat[q] += t.b[j][q] / 3, mean[q] += (t.b[mid[j][0]][q] + t.b[mid[j][1]][q]) / 6;
            t.b[9][q] = mean[q] + (mean[q] - flat[q]) / 2;
        }
        q = o->nverts;
        cut(o, &m->poly[f[i].p], f[i].c, k, on_patch, &t);
        if (lights && *lights)
            for (; q < o->nverts; q++) {
                int g = q - (o->nverts - (k + 1) * (k + 2) / 2), row = 0;
                while ((row + 1) * (row + 2) / 2 <= g)
                    row++;
                g -= row * (row + 1) / 2;
                (*lights)[q] = ((k - row) * light[f[i].w[0]] + (row - g) * light[f[i].w[1]] + g * light[f[i].w[2]]) / k;
            }
    }
done:
    free(weld), free(lines), free(line), free(f), free(e);
    return o;
}
