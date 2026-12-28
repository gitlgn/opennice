/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * The cars of N.I.C.E. 1 as N.I.C.E. 2 cars (n1car.h). Each is a folder below Autos, served while it is read:
 *   <car>.txt          the template N2 car's text out of the player's N2 data, scaled to the N1 car (owner's rule,
 *                      docs/formats.md "N1 cars on N2 physics"): torque, gears, mass, grip, brakes, class, wheels, lights
 *   Objects\hidt|norm  the high detail mesh (N1 dt1), ldt1 = dt2, ldt2 = dt3; scaled by 1/12, the painted wheels' centre
 *                      where N2 puts the wheel's centre
 *   R_<code>.OIF       a wheel: N1 has none (the wheels are painted on the sides and drawn as sprites out of reifen.tga),
 *                      so a disc of ten sides is made here with the sprite's first picture on its sides
 *   colli.OIF          the box around the body
 *   Textures           all paints of TXPAGES\<car> (the engine keeps the first ten of #TEXT, the game all), the wheel picture
 *   *.wav              the template car's sounds
 * Always the same for the same files, so that a race over the network agrees. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "n1car.h"
#include "n1track.h"
#include <windows.h>
#include <io.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCALE (1.0 / 12)                                 /* an N1 unit is about 8.3 mm, an N2 unit about 10 cm */
enum { SIDES = 10, MAXPAINT = 32, MAXTOK = 32, MAXSEC = 16, MAXCORNER = 10 };      /* paints: n2d_car holds 32 */

typedef struct {
    const char *dir, *code, *title;                      /* folder below Autos, the text's code and name */
    const char *mesh, *pages, *wheel, *tmpl;             /* N1: Objects\<mesh>_dt1.TBO, TXPAGES\<pages>, wheel sprites; N2 template car */
    double torque, ratio, mass, grip, brake[2];          /* docs/formats.md, the table "N1 cars on N2 physics" */
    int klass;
    double r, y, zf, zr;                                 /* N1 units, measured on the painted wheels: radius, centre height, front and rear axle */
} n1car;

static const n1car g_n1[3] = {
    {"N1Impala", "N1IMPALA", "N1 IMPALA", "impala", "impala", "reifen", "phant", 1.007, 1.178, 1700, 46, {19, 50}, 2, 29, -48, 197.5, -147.5},
    {"N1Mustang", "N1MUSTANG", "N1 MUSTANG", "mustang", "Mustang", "reifen", "phant", 1.122, 1.031, 1550, 52, {21, 50}, 2, 34, -44, 167.5, -167.5},
    /* front wheels 43, rear wheels 55 (REIFENV, REIFENH): N2 has one wheel for all four, so the mean */
    {"N1Hellcat", "N1HELLCAT", "N1 HELLCAT", "hellcat", "Hellcat", "REIFENH", "sgtt", 1.149, 0.943, 1400, 60, {29, 100}, 1, 49, -29, 262, -223}};

/* ---- files of the N1 folder ---- */
static uint8_t *n1_read(const char *sub, size_t *size)
{
    char p[400];
    size_t dummy;
    if (!n1_dir()[0])
        return NULL;
    snprintf(p, sizeof p, "%s\\%s", n1_dir(), sub);
    return n2d_load_file(p, size ? size : &dummy);
}

int n1_cars(void)
{
    static char seen[260] = "?";
    static int n;
    int i;
    if (strcmp(seen, n1_dir())) {
        snprintf(seen, sizeof seen, "%s", n1_dir());
        for (n = 3, i = 0; seen[0] && i < 3; i++) {
            char p[400];
            snprintf(p, sizeof p, "%s\\Objects\\%s_dt1.TBO", seen, g_n1[i].mesh);
            if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES)
                n = 0;
        }
        n = seen[0] ? n : 0;
    }
    return n;
}

const char *n1_car(int i) { return i >= 0 && i < n1_cars() ? g_n1[i].dir : ""; }

static const n1car *car_of(const char *path, const char **rest)
{
    int i;
    if (_strnicmp(path, "Autos\\", 6) || !n1_cars())
        return NULL;
    for (i = 0; i < 3; i++) {
        size_t n = strlen(g_n1[i].dir);
        if (!_strnicmp(path + 6, g_n1[i].dir, n) && path[6 + n] == '\\') {
            *rest = path + 7 + n;
            return &g_n1[i];
        }
    }
    return NULL;
}

int n1_is_car(const char *path)
{
    const char *rest;
    return car_of(path, &rest) != NULL;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static unsigned rd16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static double rdf(const uint8_t *p) { uint32_t u = rd32(p); float f; memcpy(&f, &u, 4); return f; }
static void b16(uint8_t **o, unsigned v) { (*o)[0] = (uint8_t)(v >> 8), (*o)[1] = (uint8_t)v, *o += 2; }
static void b32(uint8_t **o, uint32_t v) { b16(o, v >> 16), b16(o, v & 0xffff); }
static void bf(uint8_t **o, double d) { float f = (float)d; uint32_t u; memcpy(&u, &f, 4), b32(o, u); }

/* ---- N1 meshes (.TBO): u16 vertices, u16 faces, u32 0, f32 x y z each, faces of 20 bytes + 8 per corner ---- */
typedef struct { uint8_t *b; size_t n; int nv, nf; const uint8_t *vert, *face; } tbo;

static int tbo_read(const n1car *c, int lod, tbo *t)
{
    char sub[120];
    const uint8_t *e;
    int i, k;
    memset(t, 0, sizeof *t);
    snprintf(sub, sizeof sub, "Objects\\%s_dt%d.TBO", c->mesh, lod);
    if ((t->b = n1_read(sub, &t->n)) == NULL || t->n < 8)
        return 0;
    t->nv = (int)rd16(t->b), t->nf = (int)rd16(t->b + 2), t->vert = t->b + 8, t->face = e = t->vert + 12 * (size_t)t->nv;
    if (e > t->b + t->n)
        return 0;
    for (i = 0; i < t->nf; i++) {
        if (e + 20 > t->b + t->n || (k = (int)rd16(e)) < 3 || e + 20 + 8 * (size_t)k > t->b + t->n)
            return 0;
        for (; k-- > 0;)
            if ((int)rd16(e + 20 + 8 * (size_t)k) >= t->nv)
                return 0;
        e += 20 + 8 * (size_t)rd16(e);
    }
    return 1;
}

/* ---- the template car's text: sections of one line each ---- */
typedef struct { char key[8]; int n; char tok[MAXTOK][24]; } section;
typedef struct { int n; section s[MAXSEC]; } carfile;

static void parse(const char *t, carfile *f)
{
    section *cur = NULL;
    memset(f, 0, sizeof *f);
    while (*t) {
        char line[512], *q, *o;
        size_t w = strcspn(t, "\r\n");
        snprintf(line, sizeof line, "%.*s", (int)(w < sizeof line - 1 ? w : sizeof line - 1), t);
        t += w, t += strspn(t, "\r\n");
        for (q = o = line; *q; q++)                      /* some copies quote every field */
            if (*q != '"')
                *o++ = *q;
        *o = 0;
        q = line + strspn(line, " \t");
        if (!*q || *q == '!')
            continue;
        if (*q == '#') {
            cur = f->n < MAXSEC ? &f->s[f->n++] : NULL;
            if (cur)
                snprintf(cur->key, sizeof cur->key, "%.4s", q + 1);
            continue;
        }
        if (!cur || cur->n)
            continue;
        while (q && cur->n < MAXTOK) {
            char *e = strchr(q, ',');
            if (e)
                *e++ = 0;
            q += strspn(q, " \t");
            q[strcspn(q, " \t")] = 0;
            snprintf(cur->tok[cur->n++], sizeof cur->tok[0], "%s", q);
            q = e;
        }
    }
}

static section *find(carfile *f, const char *key, int least)
{
    int i;
    for (i = 0; i < f->n; i++)
        if (!_stricmp(f->s[i].key, key))
            return f->s[i].n >= least ? &f->s[i] : NULL;
    return NULL;
}

static int template_of(const n1car *c, carfile *f)
{
    char p[80];
    char *t;
    snprintf(p, sizeof p, "Autos\\%s\\%s.txt", c->tmpl, c->tmpl);
    if ((t = (char *)n2d_load(p, NULL)) == NULL)
        return 0;
    parse(t, f);
    free(t);
    return find(f, "REIF", 7) && find(f, "NMKU", 1) && find(f, "GETR", 3) && find(f, "GRIP", 6) && find(f, "BREM", 2) && find(f, "LITS", 6) && find(f, "KLAS", 1);
}

static void put(section *s, int i, double v) { snprintf(s->tok[i], sizeof s->tok[i], "%.6g", v); }

/* ---- measures in N2 units: the body's box, the wheels ---- */
typedef struct { double rT, r, wy, hw, out /* how much further than the wheel the body beside it reaches */, track[2], lo[3], hi[3]; } geometry;

static void to_n2(const n1car *c, const geometry *g, const uint8_t *v, double *p)
{
    (void)g;                                             /* the painted wheels' centre at the body's origin: there N2's wheel stands at rest */
    p[0] = rdf(v) * SCALE, p[1] = (rdf(v + 4) - c->y) * SCALE, p[2] = rdf(v + 8) * SCALE;
}

/* the body's outer side at a place seen from beside it, N1 units; 0 = there is none */
static double side_at(const tbo *t, double y, double z)
{
    const uint8_t *e = t->face;
    double best = 0;
    int i, j, k;
    for (i = 0; i < t->nf; i++, e += 20 + 8 * (size_t)rd16(e))
        for (k = 2; k < (int)rd16(e); k++) {             /* the triangles of its fan */
            double p[3][3], d, a, b, x;
            for (j = 0; j < 9; j++)
                p[j / 3][j % 3] = rdf(t->vert + 12 * (size_t)rd16(e + 20 + 8 * (size_t)(j / 3 ? k - 2 + j / 3 : 0)) + 4 * (j % 3));
            d = (p[1][1] - p[0][1]) * (p[2][2] - p[0][2]) - (p[2][1] - p[0][1]) * (p[1][2] - p[0][2]);
            if (fabs(d) < 1e-6)
                continue;
            a = ((y - p[0][1]) * (p[2][2] - p[0][2]) - (p[2][1] - p[0][1]) * (z - p[0][2])) / d;
            b = ((p[1][1] - p[0][1]) * (z - p[0][2]) - (y - p[0][1]) * (p[1][2] - p[0][2])) / d;
            x = fabs(p[0][0] + a * (p[1][0] - p[0][0]) + b * (p[2][0] - p[0][0]));
            if (a >= 0 && b >= 0 && a + b <= 1 && x > best)
                best = x;
        }
    return best;
}

static int measure(const n1car *c, carfile *f, geometry *g)
{
    section *reif = find(f, "REIF", 7);
    tbo t;
    int i, k, a;
    memset(g, 0, sizeof *g), memset(&t, 0, sizeof t);
    g->rT = atof(reif->tok[4]);
    if (g->rT <= 0 || !tbo_read(c, 1, &t)) {
        free(t.b);
        return 0;
    }
    g->r = c->r * SCALE, g->wy = atof(reif->tok[6]) * g->r / g->rT, g->hw = 0.4 * g->r;
    for (i = 0; i < t.nv; i++) {
        double p[3];
        to_n2(c, g, t.vert + 12 * (size_t)i, p);
        for (k = 0; k < 3; k++)
            g->lo[k] = !i || p[k] < g->lo[k] ? p[k] : g->lo[k], g->hi[k] = !i || p[k] > g->hi[k] ? p[k] : g->hi[k];
    }
    for (a = 0; a < 2; a++) {                            /* the outer side of the wheel just outside the body beside it */
        double z = a ? c->zr : c->zf, side = 0;
        for (i = 0; i < t.nv; i++) {
            const uint8_t *v = t.vert + 12 * (size_t)i;
            if (fabs(rdf(v + 8) - z) <= c->r && rdf(v + 4) <= c->y + c->r && fabs(rdf(v)) > side)
                side = fabs(rdf(v));
        }
        g->track[a] = (side > 0 ? side * SCALE : g->hi[0]) + 0.1 - g->hw;
        for (i = 0; side > 0 && i < 21 * 21; i++) {      /* not only its corners: the Impala's side bulges over its wheels */
            double y = (i / 21 - 10) / 10.0, z1 = (i % 21 - 10) / 10.0, x = y * y + z1 * z1 <= 1 ? side_at(&t, c->y + y * c->r, z + z1 * c->r) * SCALE + 0.1 - (g->track[a] + g->hw) : 0;
            if (x > g->out)
                g->out = x;
        }
    }
    free(t.b);
    return 1;
}

static double end_of(const n1car *c, const geometry *g, double x, double y, int front)      /* z of the body's end at x, y */
{
    double best = 0;
    int i, k, j, found = 0;
    tbo t;
    const uint8_t *e;
    if (tbo_read(c, 1, &t))
        for (e = t.face, i = 0; i < t.nf; i++, e += 20 + 8 * (size_t)rd16(e))
            for (k = 2; k < (int)rd16(e); k++) {         /* the triangles of its fan */
                double p[3][3], d, a, b, z;
                for (j = 0; j < 3; j++)
                    to_n2(c, g, t.vert + 12 * (size_t)rd16(e + 20 + 8 * (size_t)(j ? k - 2 + j : 0)), p[j]);
                d = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[2][0] - p[0][0]) * (p[1][1] - p[0][1]);
                if (fabs(d) < 1e-6)
                    continue;
                a = ((x - p[0][0]) * (p[2][1] - p[0][1]) - (p[2][0] - p[0][0]) * (y - p[0][1])) / d;
                b = ((p[1][0] - p[0][0]) * (y - p[0][1]) - (x - p[0][0]) * (p[1][1] - p[0][1])) / d;
                z = p[0][2] + a * (p[1][2] - p[0][2]) + b * (p[2][2] - p[0][2]);
                if (a >= 0 && b >= 0 && a + b <= 1 && (!found || (front ? z > best : z < best)))
                    best = z, found = 1;
            }
    free(t.b);
    return found ? best : front ? g->hi[2] : g->lo[2];
}

/* ---- the paints: all pictures of TXPAGES\<car> but the wheel sprites, in the order of their names ---- */
static int by_name(const void *a, const void *b) { return _stricmp((const char *)a, (const char *)b); }

static int paints(const n1car *c, char name[][12])
{
    char pat[400];
    char all[64][12];
    struct _finddata_t fd;
    intptr_t h;
    int n = 0;
    snprintf(pat, sizeof pat, "%s\\TXPAGES\\%s\\*.tga", n1_dir(), c->pages);
    if ((h = _findfirst(pat, &fd)) == -1)
        return 0;
    do {
        size_t len = strcspn(fd.name, ".");
        if (!(fd.attrib & _A_SUBDIR) && len < 12 && _strnicmp(fd.name, "reifen", 6) && n < 64)
            snprintf(all[n++], 12, "%.*s", (int)len, fd.name);
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
    qsort(all, (size_t)n, sizeof *all, by_name);
    n = n < MAXPAINT ? n : MAXPAINT;
    memcpy(name, all, sizeof *all * (size_t)n);
    return n;
}

static int page_size(const char *sub, int *w, int *h)    /* of an N1 picture */
{
    size_t n;
    uint8_t *b = n1_read(sub, &n);
    int ok = b && n >= 18 && rd16(b + 12) && rd16(b + 14);
    if (ok)
        *w = (int)rd16(b + 12), *h = (int)rd16(b + 14);
    free(b);
    return ok;
}

static uint8_t *text(const char *s, size_t *size)       /* with the zero byte behind, as n2d_load gives it */
{
    size_t n = strlen(s);
    uint8_t *b = calloc(n + 1, 1);
    if (b)
        memcpy(b, s, n), *size = n;
    return b;
}

static uint8_t *car_text(const n1car *c, size_t *size)
{
    char paint[MAXPAINT][12], out[4096];
    carfile f;
    geometry g;
    section *s;
    int i, k, np, at;
    double x, y;
    if (!template_of(c, &f) || !measure(c, &f, &g) || (np = paints(c, paint)) == 0)
        return NULL;
    s = find(&f, "REIF", 7);
    put(s, 0, g.track[0]), put(s, 1, g.track[1]), put(s, 2, c->zf * SCALE), put(s, 3, c->zr * SCALE), put(s, 4, g.r), put(s, 6, g.wy);
    snprintf(s->tok[5], sizeof s->tok[5], "R_%s", c->code);
    if ((s = find(&f, "TEXT", 0)) != NULL)
        for (s->n = np, i = 0; i < np; i++)
            snprintf(s->tok[i], sizeof s->tok[i], "%s", paint[i]);
    s = find(&f, "NMKU", 1);
    for (i = 0; i < s->n; i++)
        put(s, i, atof(s->tok[i]) * c->torque);
    s = find(&f, "GETR", 3);                             /* the same limiter speeds with N1's wheel: owner's rule */
    for (i = 2; i < s->n; i++)
        put(s, i, atof(s->tok[i]) * c->ratio * g.r / g.rT);
    s = find(&f, "GRIP", 6);
    put(s, 0, c->grip), put(s, 2, atof(s->tok[2]) * c->torque), put(s, 5, c->mass);
    s = find(&f, "BREM", 2);
    put(s, 0, c->brake[0]), put(s, 1, c->brake[1]);
    s = find(&f, "KLAS", 1);
    snprintf(s->tok[0], sizeof s->tok[0], "%d", c->klass);
    s = find(&f, "LITS", 6);                             /* N1 keeps its lamps in the exe: here on the body's ends */
    x = 0.7 * g.hi[0], y = g.lo[1] + 0.45 * (g.hi[1] - g.lo[1]);
    put(s, 0, x), put(s, 1, y), put(s, 2, end_of(c, &g, x, y, 0) - 0.1);
    y = g.lo[1] + 0.35 * (g.hi[1] - g.lo[1]);
    put(s, 3, x), put(s, 4, y), put(s, 5, end_of(c, &g, x, y, 1) - 0.2);
    at = snprintf(out, sizeof out, "!%s,%s\r\n", c->code, c->title);
    for (i = 0; i < f.n && at < (int)sizeof out - 400; i++) {
        at += snprintf(out + at, sizeof out - (size_t)at, "#%s\r\n", f.s[i].key);
        for (k = 0; k < f.s[i].n; k++)
            at += snprintf(out + at, sizeof out - (size_t)at, "%s%s", k ? "," : "", f.s[i].tok[k]);
        at += snprintf(out + at, sizeof out - (size_t)at, "\r\n");
    }
    return text(out, size);
}

/* ---- N2 meshes (.OIF, docs/formats.md) ---- */
static uint8_t *oif(int nv, int np, int nt, size_t *size, uint8_t **o)
{
    size_t n = 44 + 16 * (size_t)nv + 88 * (size_t)np + (nt ? 8 + 32 * (size_t)nt : 0);
    uint8_t *b = calloc(n + 1, 1);
    if (!b)
        return NULL;
    *o = b, *size = n;
    memcpy(*o, "FORM", 4), *o += 4;
    (*o)[0] = (uint8_t)(n - 8), (*o)[1] = (uint8_t)((n - 8) >> 8), (*o)[2] = (uint8_t)((n - 8) >> 16), (*o)[3] = (uint8_t)((n - 8) >> 24), *o += 4;
    memcpy(*o, "3DOBHEAD", 8), *o += 8;
    b32(o, 8), b16(o, 3), b16(o, (unsigned)nv), b16(o, (unsigned)np), b16(o, (unsigned)nt);
    memcpy(*o, "VRTX", 4), *o += 4, b32(o, 16 * (uint32_t)nv);
    return b;
}

static void poly_head(uint8_t **o, int np) { memcpy(*o, "POLY", 4), *o += 4, b32(o, 96 * (uint32_t)np); }

static void poly(uint8_t **o, unsigned flags, int n, unsigned color, unsigned tex, const int *vert, const int *u, const int *v)
{
    uint8_t *p = *o;
    int k;
    b16(&p, flags), b16(&p, (unsigned)n), b16(&p, color), b16(&p, tex), b16(&p, 0), b16(&p, 255), p += 4;
    for (k = 0; k < n; k++)
        b16(&p, (unsigned)vert[k]), b16(&p, (unsigned)u[k] & 0xffff), b16(&p, (unsigned)v[k] & 0xffff);
    *o += 88;
}

static void names(uint8_t **o, const char *name)        /* one texture */
{
    memcpy(*o, "TXPG", 4), *o += 4, b32(o, 32);
    snprintf((char *)*o, 32, "%s", name), *o += 32;
}

static int pieces(int n) { return n <= MAXCORNER ? 1 : 1 + (n - MAXCORNER + MAXCORNER - 3) / (MAXCORNER - 2); }

static double at(const tbo *t, const uint8_t *e, int k, int axis)
{
    return rdf(t->vert + 12 * (size_t)rd16(e + 20 + 8 * (size_t)(k % (int)rd16(e))) + 4 * axis);
}

static void facing(const tbo *t, const uint8_t *e, double *n)       /* over all corners: the first three may lie on one line */
{
    int i, k;
    for (i = 0; i < 3; i++)
        for (n[i] = 0, k = 0; k < (int)rd16(e); k++)
            n[i] += (at(t, e, k, (i + 1) % 3) - at(t, e, k + 1, (i + 1) % 3)) * (at(t, e, k, (i + 2) % 3) + at(t, e, k + 1, (i + 2) % 3));
}

/* Two plain black faces of the Hellcat's bonnet have the very corners of painted ones. With a depth buffer they would fight, so
 * a plain face with a painted one in its place is left out */
static int covered(const tbo *t, const uint8_t *e)
{
    const uint8_t *o = t->face;
    double a[3], b[3];
    int i, j, k, n = (int)rd16(e);
    if (rd32(e + 4) & 0x20)
        return 0;
    for (i = 0; i < t->nf; i++, o += 20 + 8 * (size_t)rd16(o)) {
        int m = (int)rd16(o);
        if (!(rd32(o + 4) & 0x20))
            continue;
        for (j = 0; j < n; j++) {
            for (k = 0; k < m && fabs(at(t, e, j, 0) - at(t, o, k, 0)) + fabs(at(t, e, j, 1) - at(t, o, k, 1)) + fabs(at(t, e, j, 2) - at(t, o, k, 2)) > 0.5; k++)
                ;
            if (k == m)
                break;
        }
        if (j < n)
            continue;
        facing(t, e, a), facing(t, o, b);
        if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] > 0)
            return 1;
    }
    return 0;
}

static uint8_t *body(const n1car *c, int lod, size_t *size)
{
    char first[MAXPAINT][12], sub[120];
    carfile f;
    geometry g;
    tbo t;
    uint8_t *b = NULL, *o;
    const uint8_t *e;
    int i, k, np = 0, w = 512, h = 512;
    if (!template_of(c, &f) || !measure(c, &f, &g) || !paints(c, first) || !tbo_read(c, lod, &t))
        return NULL;
    snprintf(sub, sizeof sub, "TXPAGES\\%s\\%s.tga", c->pages, first[0]);
    page_size(sub, &w, &h);                              /* all paints of a car have the same size */
    for (e = t.face, i = 0; i < t.nf; i++, e += 20 + 8 * (size_t)rd16(e))
        np += covered(&t, e) ? 0 : pieces((int)rd16(e));
    if ((b = oif(t.nv, np, 1, size, &o)) != NULL) {
        for (i = 0; i < t.nv; i++) {
            double p[3];
            to_n2(c, &g, t.vert + 12 * (size_t)i, p);
            b32(&o, 0), bf(&o, p[0]), bf(&o, p[1]), bf(&o, p[2]);
        }
        poly_head(&o, np);
        for (e = t.face, i = 0; i < t.nf; i++, e += 20 + 8 * (size_t)rd16(e)) {
            int n = (int)rd16(e), lit = (rd32(e + 4) & 0x20) != 0, from, to, vert[MAXCORNER], u[MAXCORNER], v[MAXCORNER], m;
            for (from = covered(&t, e) ? n : 1; from < n - 1; from = to) {   /* N2 takes at most ten corners: fans */
                to = from + MAXCORNER - 2 < n - 1 ? from + MAXCORNER - 2 : n - 1;
                for (m = 0, k = 0; k <= to - from + 1; k++, m++) {
                    const uint8_t *q = e + 20 + 8 * (size_t)(k ? from + k - 1 : 0);
                    vert[m] = (int)rd16(q);
                    u[m] = (int)floor(rd16(q + 2) * 4096.0 / (16.0 * w) + 0.5) - 8;
                    v[m] = (int)floor(rd16(q + 4) * 4096.0 / (16.0 * h) + 0.5) - 8;
                }
                poly(&o, lit ? 0x120 : 0x100, m, lit ? 0 : rd16(e + 2), lit ? 0 : 0xffff, vert, u, v);
            }
        }
        names(&o, c->code);                              /* the paint takes its place */
    }
    free(t.b);
    return b;
}

static int wheel_box(const n1car *c, int *box, int *w, int *h)   /* the first sprite: x0, y0, x1, y1 */
{
    char sub[120];
    size_t n;
    uint8_t *b;
    n2d_image im;
    int x, y, run = 0, ok = 0;
    snprintf(sub, sizeof sub, "TXPAGES\\%s\\%s.tga", c->pages, c->wheel);
    if ((b = n1_read(sub, &n)) == NULL || !n2d_tga(b, n, &im)) {
        free(b);
        return 0;
    }
    *w = im.w, *h = im.h;
#define LIT(x, y) (im.rgba[4 * ((size_t)(y) * im.w + (x))] + im.rgba[4 * ((size_t)(y) * im.w + (x)) + 1] + im.rgba[4 * ((size_t)(y) * im.w + (x)) + 2] > 30)
    for (x = 0, box[0] = -1; x <= im.w && box[0] < 0; x++) {          /* columns: the first run wider than 8 */
        int any = 0;
        for (y = 0; x < im.w && y < im.h && !any; y++)
            any = LIT(x, y);
        if (any)
            run++;
        else if (run > 8)
            box[0] = x - run, box[2] = x - 1;
        else
            run = 0;
    }
    for (y = 0, run = 0, box[1] = -1; box[0] >= 0 && y <= im.h && box[1] < 0; y++) {
        int any = 0;
        for (x = box[0]; y < im.h && x <= box[2] && !any; x++)
            any = LIT(x, y);
        if (any)
            run++;
        else if (run > 8)
            box[1] = y - run, box[3] = y - 1;
        else
            run = 0;
    }
#undef LIT
    ok = box[0] >= 0 && box[1] >= 0;
    free(im.rgba), free(b);
    return ok;
}

static uint8_t *wheel(const n1car *c, size_t *size)
{
    static const double pi = 3.14159265358979;
    char tex[32];
    carfile f;
    geometry g;
    uint8_t *b, *o;
    int box[4], w, h, k, q, vert[SIDES], u[SIDES], v[SIDES];
    if (!template_of(c, &f) || !measure(c, &f, &g) || !wheel_box(c, box, &w, &h) || (b = oif(2 * SIDES, SIDES + 2, 1, size, &o)) == NULL)
        return NULL;
    for (q = 0; q < 2; q++)                              /* the outer ring (+x), then the inner */
        for (k = 0; k < SIDES; k++)
            b32(&o, 0), bf(&o, (q ? -1 : 1) * (g.hw + g.out)), bf(&o, g.r * cos(2 * pi * k / SIDES)), bf(&o, g.r * sin(2 * pi * k / SIDES));
    poly_head(&o, SIDES + 2);
    for (q = 0; q < 2; q++) {                            /* the sides with the picture, turned outwards */
        for (k = 0; k < SIDES; k++) {
            int j = q ? SIDES - 1 - k : k;
            double a = 2 * pi * j / SIDES;
            vert[k] = q * SIDES + j;
            u[k] = (int)floor(((box[0] + box[2] + 1) * 0.5 + sin(a) * (box[2] - box[0] + 1) * 0.5) * 4096.0 / w + 0.5) - 8;
            v[k] = (int)floor(((box[1] + box[3] + 1) * 0.5 - cos(a) * (box[3] - box[1] + 1) * 0.5) * 4096.0 / h + 0.5) - 8;
        }
        poly(&o, 0x20, SIDES, 0, 0, vert, u, v);
    }
    for (k = 0; k < SIDES; k++) {                        /* the tread, dark and round */
        int c4[4] = {k, SIDES + k, SIDES + (k + 1) % SIDES, (k + 1) % SIDES}, z[4] = {0};
        poly(&o, 0x100, 4, 0x2104, 0xffff, c4, z, z);
    }
    snprintf(tex, sizeof tex, "%sW", c->code);
    names(&o, tex);
    return b;
}

static uint8_t *colli(const n1car *c, size_t *size)     /* the box around the body */
{
    static const int face[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    carfile f;
    geometry g;
    uint8_t *b, *o;
    int i, z[4] = {0};
    if (!template_of(c, &f) || !measure(c, &f, &g) || (b = oif(8, 6, 0, size, &o)) == NULL)
        return NULL;
    for (i = 0; i < 8; i++)
        b32(&o, 0), bf(&o, i & 1 ? g.hi[0] : g.lo[0]), bf(&o, i & 2 ? g.hi[1] : g.lo[1]), bf(&o, i & 4 ? g.hi[2] : g.lo[2]);
    poly_head(&o, 6);
    for (i = 0; i < 6; i++)
        poly(&o, 0, 4, 0, 0xffff, face[i], z, z);
    return b;
}

/* The wheels painted on the sides of a car: dark, as the space behind a wheel is. N1 draws its turning wheels over them; ours stand
 * in front, steer and go up and down, and the painted ones showed beside them. b: a TGA as it is in the N1 folder */
static void no_wheels(const n1car *c, uint8_t *b, size_t size)
{
    const int w = size > 18 ? (int)rd16(b + 12) : 0, h = size > 18 ? (int)rd16(b + 14) : 0, by = size > 18 ? b[16] / 8 : 0;
    const uint8_t *e;
    tbo t;
    int i, j, k, a, x, y;
    if (by < 2 || by > 4 || b[2] != 2 || 18 + (size_t)b[0] + (size_t)w * h * by > size || !tbo_read(c, 1, &t))
        return;
    for (e = t.face, i = 0; i < t.nf; i++, e += 20 + 8 * (size_t)rd16(e))
        for (k = 2; (rd32(e + 4) & 0x20) && k < (int)rd16(e); k++) {
            double p[3][3], u[3], v[3], n[3], d;
            int lo[2] = {w, h}, hi[2] = {0, 0};
            for (j = 0; j < 3; j++) {
                const uint8_t *q = e + 20 + 8 * (size_t)(j ? k - 2 + j : 0);
                for (a = 0; a < 3; a++)
                    p[j][a] = rdf(t.vert + 12 * (size_t)rd16(q) + 4 * a);
                u[j] = rd16(q + 2) / 16.0, v[j] = rd16(q + 4) / 16.0;
                lo[0] = u[j] - 1 < lo[0] ? (int)(u[j] - 1) : lo[0], hi[0] = u[j] + 1 > hi[0] ? (int)(u[j] + 1) : hi[0];
                lo[1] = v[j] - 1 < lo[1] ? (int)(v[j] - 1) : lo[1], hi[1] = v[j] + 1 > hi[1] ? (int)(v[j] + 1) : hi[1];
            }
            for (j = 0; j < 3; j++)
                n[j] = (p[1][(j + 1) % 3] - p[0][(j + 1) % 3]) * (p[2][(j + 2) % 3] - p[0][(j + 2) % 3]) - (p[1][(j + 2) % 3] - p[0][(j + 2) % 3]) * (p[2][(j + 1) % 3] - p[0][(j + 1) % 3]);
            d = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
            if (fabs(d) < 1e-6 || fabs(n[0]) < 0.7 * sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]))      /* only the sides */
                continue;
            for (y = lo[1] < 0 ? 0 : lo[1]; y <= hi[1] && y < h; y++)
                for (x = lo[0] < 0 ? 0 : lo[0]; x <= hi[0] && x < w; x++) {
                    double s = ((x + 0.5 - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (y + 0.5 - v[0])) / d, r = ((u[1] - u[0]) * (y + 0.5 - v[0]) - (x + 0.5 - u[0]) * (v[1] - v[0])) / d;
                    double yy = p[0][1] + s * (p[1][1] - p[0][1]) + r * (p[2][1] - p[0][1]) - c->y, z = p[0][2] + s * (p[1][2] - p[0][2]) + r * (p[2][2] - p[0][2]);
                    double f = z - c->zf, g = z - c->zr, away = sqrt(yy * yy + (fabs(f) < fabs(g) ? f * f : g * g));
                    uint8_t *q = b + 18 + b[0] + by * ((size_t)(b[17] & 0x20 ? y : h - 1 - y) * w + x);
                    if (s < -0.05 || r < -0.05 || s + r > 1.05 || away > c->r * 1.25)
                        continue;
                    if (away > c->r + 1) {               /* the painted tyre is a little bigger: what is dark and brown or grey around it */
                        int v16 = (int)rd16(q), re = by == 2 ? (v16 >> 10 & 31) * 8 : q[2], gr = by == 2 ? (v16 >> 5 & 31) * 8 : q[1], bl = by == 2 ? (v16 & 31) * 8 : q[0];
                        if (re > 125 || bl > gr + 8 || gr > re + 8 || re - bl > 85 || re - gr > 45)
                            continue;
                    }
                    if (by == 2 && (q[0] | (q[1] & 0x7f)))       /* pure black is N2's see-through */
                        q[0] = 0x21, q[1] = (uint8_t)((q[1] & 0x80) | 4);
                    else if (by > 2 && (q[0] | q[1] | q[2]))
                        q[0] = 15, q[1] = 13, q[2] = 13;
                }
        }
    free(t.b);
}

uint8_t *n1_car_file(const char *path, size_t *size)
{
    static const char *const lod[4] = {"hidt", "norm", "ldt1", "ldt2"};
    char want[80], sub[160];
    const char *rest, *dot;
    uint8_t *b;
    const n1car *c = car_of(path, &rest);
    int i;
    *size = 0;
    if (!c)
        return NULL;
    snprintf(want, sizeof want, "%s.txt", c->dir);
    if (!_stricmp(rest, want))
        return car_text(c, size);
    if (!_stricmp(rest, "Objects\\colli.OIF"))
        return colli(c, size);
    for (i = 0; i < 4; i++) {
        size_t n = strlen(lod[i]);
        if (!_strnicmp(rest, "Objects\\", 8) && !_strnicmp(rest + 8, lod[i], n) && rest[8 + n] == '\\') {
            const char *name = rest + 9 + n;
            snprintf(want, sizeof want, "%s.OIF", c->code);
            if (!_stricmp(name, want))
                return body(c, i < 2 ? 1 : i, size);     /* hidt and norm: dt1, ldt1: dt2, ldt2: dt3 */
            snprintf(want, sizeof want, "R_%s.OIF", c->code);
            return i < 3 && !_stricmp(name, want) ? wheel(c, size) : NULL;
        }
    }
    if (!_strnicmp(rest, "Textures\\", 9) && !strchr(rest + 9, '\\')) {
        snprintf(want, sizeof want, "%sW.TGA", c->code);
        if (!_stricmp(rest + 9, want))
            snprintf(sub, sizeof sub, "TXPAGES\\%s\\%s.tga", c->pages, c->wheel);
        else if (!_strnicmp(rest + 9, "reifen", 6))
            return NULL;
        else
            snprintf(sub, sizeof sub, "TXPAGES\\%s\\%s", c->pages, rest + 9);
        b = n1_read(sub, size);
        if (b && _stricmp(rest + 9, want))
            no_wheels(c, b, *size);
        return b;
    }
    if ((dot = strrchr(rest, '.')) != NULL && !_stricmp(dot, ".wav") && !strchr(rest, '\\')) {
        snprintf(sub, sizeof sub, "Autos\\%s\\%s", c->tmpl, rest);   /* the template car's engine and horn */
        return n2d_load(sub, size);
    }
    return NULL;
}
