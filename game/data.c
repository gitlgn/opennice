/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * Readers for the original game files, see data.h. Every size and index that comes from a
 * file is checked: game files are input like any other. */
#define _CRT_SECURE_NO_WARNINGS
#include "data.h"
#include <math.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_root[260] = ".";

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float bits(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static float lef(const uint8_t *p) { return bits(le32(p)); }
static float bef(const uint8_t *p) { return bits(be32(p)); }

/* ---- files ---- */
void n2d_set_root(const char *dir) { snprintf(g_root, sizeof g_root, "%s", dir); }
static char g_extra[260];
void n2d_set_extra(const char *dir) { snprintf(g_extra, sizeof g_extra, "%s", dir); }
const char *n2d_extra(void) { return g_extra; }

static uint8_t *read_all(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b = NULL;
    long n;
    if (!f)
        return NULL;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && !fseek(f, 0, SEEK_SET) && (b = malloc((size_t)n + 1)) != NULL) {
        if (fread(b, 1, (size_t)n, f) != (size_t)n) {
            free(b);
            b = NULL;
        } else {
            b[n] = 0;
            *size = (size_t)n;
        }
    }
    fclose(f);
    return b;
}

static uint8_t *unpack(const uint8_t *b, size_t n, size_t *size)       /* copy, !SSM expanded */
{
    size_t want, at = 0, s = 8;
    uint8_t *o;
    unsigned flags = 0, mask = 0;
    if (n < 8 || memcmp(b, "!SSM", 4)) {
        if ((o = malloc(n + 1)) != NULL) {
            memcpy(o, b, n);
            o[n] = 0;
            *size = n;
        }
        return o;
    }
    want = le32(b + 4);
    if (want > 64u << 20 || (o = malloc(want + 1)) == NULL)
        return NULL;
    while (at < want) {
        if (!mask) {
            if (s >= n)
                break;
            flags = b[s++];
            mask = 0x80;
        }
        if (flags & mask) {
            if (s >= n)
                break;
            o[at++] = b[s++];
        } else {
            size_t len, dist;
            if (s + 2 > n)
                break;
            len = (b[s] & 15u) + 3;
            dist = (b[s] & 0xF0u) << 4 | b[s + 1];
            s += 2;
            if (!dist || dist > at)
                break;
            for (; len && at < want; len--, at++)
                o[at] = o[at - dist];
        }
        mask >>= 1;
    }
    if (at < want) {                     /* damaged stream */
        free(o);
        return NULL;
    }
    o[want] = 0;
    *size = want;
    return o;
}

typedef struct syn { struct syn *next; char path[300]; uint8_t *b; size_t n; } syn;
static syn *g_syn;

static syn *syn_open(const char *path)   /* kept open; b == NULL if there is none */
{
    syn *s;
    for (s = g_syn; s; s = s->next)
        if (!_stricmp(s->path, path))
            return s;
    if ((s = calloc(1, sizeof *s)) == NULL)
        return NULL;
    snprintf(s->path, sizeof s->path, "%s", path);
    s->b = read_all(path, &s->n);
    if (s->b && (s->n < 16 || memcmp(s->b, "FNYS", 4))) {
        free(s->b);
        s->b = NULL;
    }
    s->next = g_syn;
    return g_syn = s;
}

uint8_t *n2d_load_file(const char *path, size_t *size)
{
    size_t n, dummy;
    uint8_t *raw = read_all(path, &n), *o;
    if (!raw)
        return NULL;
    o = unpack(raw, n, size ? size : &dummy);
    free(raw);
    return o;
}

/* ---- the fourth track of Austria: in the original's archive, but in none of its lists and not finished ---- */
enum { ROAD4 = 1300 };                                   /* its road points */
static const int tunnel4[3][2] = {{403, 532}, {645, 690}, {1198, 1238}};         /* not marked in the original */

static uint8_t *load_plain(const char *path, size_t *size);
static void turn_around(uint8_t *b, size_t n)            /* LVL: the same road the other way, as the other tracks' twins have it */
{
    uint32_t nv = le16(b), nf = le16(b + 2), nr = le16(b + 4), no = le16(b + 6), ns = le16(b + 8), i, k;
    uint8_t *road, *shade, *old;
    size_t need = 12 + 16 * (size_t)nv + 48 * (size_t)nf + 76 * (size_t)nr + 56 * (size_t)no + 2 * (size_t)ns;
    float dist = 0;
    if (nr < 8 || n < need || (old = malloc(78 * (size_t)nr)) == NULL)
        return;
    road = b + 12 + 16 * nv + 48 * nf, shade = le16(b + 10) && n >= need + 2 * nr ? b + need : NULL;
    memcpy(old, road, 76 * (size_t)nr);
    if (shade)
        memcpy(old + 76 * (size_t)nr, shade, 2 * (size_t)nr);
    for (i = 0; i < nr; i++) {
        uint32_t from = (nr - i) % nr;
        uint8_t *p = road + 76 * i;
        float f[14], was[3];
        memcpy(p, old + 76 * from, 76), memcpy(f, p, sizeof f);
        if (i) {
            memcpy(was, p - 76, 12);
            dist += sqrtf((f[0] - was[0]) * (f[0] - was[0]) + (f[1] - was[1]) * (f[1] - was[1]) + (f[2] - was[2]) * (f[2] - was[2]));
        }
        f[4] = dist;
        for (k = 0; k < 3; k++)                          /* right and forward turn round, up stays */
            f[5 + k] = -f[5 + k], f[11 + k] = -f[11 + k];
        memcpy(p, f, sizeof f);
        for (k = 1; k < 3 && from > 1 && from + 2 < nr; k++) {            /* a vertex now belongs to the segment on the other side of its point */
            const uint8_t *q = old + 76 * (k == 1 ? from - 1 : from + 1) + 56;
            int e;
            for (e = 0; e < 4; e++)
                if (e & 1 ? le16(q + 2 * e) > le16(p + 56 + 2 * e) : le16(q + 2 * e) < le16(p + 56 + 2 * e))
                    memcpy(p + 56 + 2 * e, q + 2 * e, 2);
        }
        if (shade)
            memcpy(shade + 2 * i, old + 76 * (size_t)nr + 2 * from, 2);
    }
    free(old);
}

static uint8_t *own_sounds(int back, size_t *size)       /* SND: the original's is empty. Wind outside, the tunnels' echo, birds and a farm */
{
    enum { POINTS = 14, ZONES = 7 };
    static const short bird[4] = {1, 7, 8, 7};           /* Bauerhof, Voegel1, Voegel2 of Sounds.txt */
    size_t n;
    uint8_t *b = load_plain("Austria\\austria4.LVL", &n), *out = calloc(1, 8 + 20 * POINTS + 8 * ZONES);
    uint32_t road = b ? 12 + 16 * (uint32_t)le16(b) + 48 * (uint32_t)le16(b + 2) : 0;
    int i, k, np = 0, nz = 0, from = 0;
    if (!b || !out || le16(b + 4) != ROAD4 || road + 76u * ROAD4 > n) {
        free(b), free(out);
        return NULL;
    }
    for (i = 0; i < POINTS; i++) {
        int at = 40 + i * (ROAD4 - 60) / POINTS;
        float p[3];
        short s[4] = {220, 22, 999, bird[i & 3]};
        for (k = 0; k < 3 && !(at >= tunnel4[k][0] - 20 && at < tunnel4[k][1] + 20); k++)
            ;
        if (k < 3)
            continue;
        memcpy(p, b + road + 76 * at, 12), p[0] += i & 1 ? 90.0f : -90.0f, p[1] += 60;
        memcpy(out + 8 + 20 * np, p, 12), memcpy(out + 8 + 20 * np + 12, s, 8), np++;
    }
    for (k = 0; k < ZONES; k++) {                        /* open, tunnel, open ... */
        int in = k & 1, to = k / 2 < 3 ? tunnel4[k / 2][in] : ROAD4;
        short z[4] = {(short)(back ? (to == ROAD4 ? 0 : ROAD4 - to + 1) : from), (short)(back ? ROAD4 - 1 - (from ? from : 0) : to - 1), (short)(in ? -1 : 10), 0};
        memcpy(out + 8 + 20 * np + 8 * nz++, z, 8);
        from = to;
    }
    out[0] = (uint8_t)np, out[2] = (uint8_t)nz, *size = 8 + 20 * (size_t)np + 8 * (size_t)nz;
    free(b);
    return out;
}

static uint8_t *fourth(const char *name, size_t *size)   /* files of austria4 and of its twin Rustria4 */
{
    int back = (*name | 32) == 'r';
    char path[40];
    uint8_t *b;
    if (_strnicmp(name + 1, "ustria4.", 8))
        return NULL;
    if (!_stricmp(name + 9, "snd"))
        return own_sounds(back, size);
    if (!_stricmp(name + 9, "txt")) {
        int k, n = 0;
        if ((b = malloc(96)) == NULL)
            return NULL;
        n = snprintf((char *)b, 96, "#TUNN\r\n");
        for (k = 0; k < 3; k++)
            n += snprintf((char *)b + n, 96 - (size_t)n, "%d,%d\r\n", back ? ROAD4 - tunnel4[2 - k][1] + 1 : tunnel4[k][0], back ? ROAD4 - tunnel4[2 - k][0] + 1 : tunnel4[k][1]);
        *size = (size_t)n;
        return b;
    }
    snprintf(path, sizeof path, "Austria\\austria4.%.3s", name + 9);
    b = load_plain(path, size);
    if (b && back && !_stricmp(name + 9, "lvl") && *size > 12)
        turn_around(b, *size);
    return b;
}

uint8_t *n2d_load(const char *path, size_t *size)
{
    size_t dummy;
    if (!_strnicmp(path, "Austria\\", 8) && ((path[8] | 32) == 'a' || (path[8] | 32) == 'r') && strlen(path) == 20 && path[15] == '4')
        return fourth(path + 8, size ? size : &dummy);
    return load_plain(path, size);
}

static uint8_t *load_plain(const char *path, size_t *size)
{
    char dir[200], full[520];
    const char *name = strrchr(path, '\\'), *leaf;
    uint8_t *raw;
    size_t dummy;
    syn *s;
    if (!size)
        size = &dummy;
    if (name && (size_t)(name - path) < sizeof dir) {
        memcpy(dir, path, (size_t)(name - path));
        dir[name - path] = 0;
        name++;
        leaf = strrchr(dir, '\\');
        leaf = leaf ? leaf + 1 : dir;
        snprintf(full, sizeof full, "%s\\%s\\%s.SYN", g_root, dir, leaf);
        s = syn_open(full);
        if (s && s->b) {
            uint32_t i, cnt = le32(s->b + 4);
            for (i = 0; i < cnt && 16 + 32 * ((size_t)i + 1) <= s->n; i++) {
                const uint8_t *e = s->b + 16 + 32 * (size_t)i;
                char en[25];
                memcpy(en, e, 24);
                en[24] = 0;
                if (!_stricmp(en, name)) {
                    size_t off = le32(e + 24), len = le32(e + 28);
                    return off <= s->n && len <= s->n - off ? unpack(s->b + off, len, size) : NULL;
                }
            }
        }
    }
    snprintf(full, sizeof full, "%s\\%s", g_root, path);
    raw = n2d_load_file(full, size);
    if (!raw && g_extra[0] && !_strnicmp(path, "Autos\\", 6)) {
        snprintf(full, sizeof full, "%s\\%s", g_extra, path);
        raw = n2d_load_file(full, size);
    }
    return raw;
}

/* ---- images ---- */
int n2d_tga(const uint8_t *b, size_t n, n2d_image *out)
{
    int w, h, bpp, x, y, pal, palbytes;
    size_t off, need;
    memset(out, 0, sizeof *out);
    if (n < 18)
        return 0;
    w = le16(b + 12), h = le16(b + 14), bpp = b[16];
    pal = b[1] == 1 && b[2] == 1 && bpp == 8 && b[7] == 24;
    if (!pal && !(b[2] == 2 && (bpp == 16 || bpp == 24 || bpp == 32)))
        return 0;
    palbytes = pal ? le16(b + 5) * 3 : 0;
    off = 18u + b[0] + (size_t)palbytes;
    need = (size_t)w * h * (bpp / 8);
    if (!w || !h || w > 4096 || h > 4096 || off > n || need > n - off || (out->rgba = malloc((size_t)w * h * 4)) == NULL)
        return 0;
    out->w = w, out->h = h;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const uint8_t *s = b + off + ((size_t)(b[17] & 0x20 ? y : h - 1 - y) * w + x) * (bpp / 8);
            uint8_t *d = out->rgba + ((size_t)y * w + x) * 4;
            if (bpp == 16) {
                unsigned c = le16(s), r = c >> 10 & 31, g = c >> 5 & 31, l = c & 31;
                d[0] = (uint8_t)(r << 3 | r >> 2), d[1] = (uint8_t)(g << 3 | g >> 2), d[2] = (uint8_t)(l << 3 | l >> 2);
            } else {
                if (pal) {
                    if ((s[0] + 1) * 3 > palbytes) {
                        memset(d, 0, 4);
                        continue;
                    }
                    s = b + 18 + b[0] + s[0] * 3;
                }
                d[0] = s[2], d[1] = s[1], d[2] = s[0];
            }
            d[3] = bpp == 32 ? s[3] : d[0] | d[1] | d[2] ? 255 : 0;
            if (bpp != 32 && !d[3])
                out->keyed = 1;
        }
    return 1;
}

static n2d_name *names(const uint8_t *b, size_t n, int max, int *count)
{
    n2d_name *l = calloc((size_t)max + 1, sizeof *l);
    int i;
    *count = 0;
    for (i = 0; l && i < max && 32 * ((size_t)i + 1) <= n && b[32 * i]; i++) {
        memcpy(l[i].name, b + 32 * i, 32);
        *count = i + 1;
    }
    return l;
}

/* ---- meshes ---- */
static void cross3(const float *a, const float *b, const float *c, float *n)   /* (b-a) x (c-a) */
{
    float u[3], v[3];
    int i;
    for (i = 0; i < 3; i++)
        u[i] = b[i] - a[i], v[i] = c[i] - a[i];
    n[0] = u[1] * v[2] - u[2] * v[1];
    n[1] = u[2] * v[0] - u[0] * v[2];
    n[2] = u[0] * v[1] - u[1] * v[0];
}

static void norm3(float *n)
{
    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l > 0)
        n[0] /= l, n[1] /= l, n[2] /= l;
}

n2d_mesh *n2d_mesh_load(const char *path)
{
    size_t n, v0, p0, t0;
    uint8_t *b = n2d_load(path, &n);
    n2d_mesh *m = NULL;
    int i, k;
    if (!b)
        return NULL;
    if (n < 36 || memcmp(b, "FORM", 4) || memcmp(b + 8, "3DOB", 4) || memcmp(b + 12, "HEAD", 4) ||
        memcmp(b + 28, "VRTX", 4) || (m = calloc(1, sizeof *m)) == NULL)
        goto done;
    m->nverts = be16(b + 22), m->npolys = be16(b + 24), m->ntex = be16(b + 26);
    v0 = 36, p0 = v0 + 16u * m->nverts + 8, t0 = p0 + 88u * m->npolys + 8;
    if (t0 - 8 > n || (m->ntex && t0 + 32u * m->ntex > n))
        goto bad;
    m->pos = calloc((size_t)m->nverts + 1, sizeof *m->pos);
    m->normal = calloc((size_t)m->nverts + 1, sizeof *m->normal);
    m->poly = calloc((size_t)m->npolys + 1, sizeof *m->poly);
    m->tex = calloc((size_t)m->ntex + 1, sizeof *m->tex);
    if (!m->pos || !m->normal || !m->poly || !m->tex)
        goto bad;
    for (i = 0; i < m->nverts; i++)
        for (k = 0; k < 3; k++)
            m->pos[i][k] = bef(b + v0 + 16 * i + 4 + 4 * k);
    for (i = 0; i < m->ntex; i++)
        memcpy(m->tex[i].name, b + t0 + 32 * i, 32);
    for (i = 0; i < m->npolys; i++) {
        const uint8_t *s = b + p0 + 88 * (size_t)i;
        n2d_poly *p = &m->poly[i];
        p->flags = be16(s), p->n = be16(s + 2), p->color = be16(s + 4);
        p->tex = m->ntex && be16(s + 6) < m->ntex ? be16(s + 6) : -1;
        p->b = (int16_t)be16(s + 8) / 255.0f, p->a = (int16_t)be16(s + 10) / 255.0f;   /* offset first, unlike .LVL */
        if (p->n > 12)
            p->n = 12;
        for (k = 0; k < p->n; k++) {
            p->c[k].vert = be16(s + 16 + 6 * k);
            p->c[k].u = ((int16_t)be16(s + 18 + 6 * k) + 8) / 4096.0f;
            p->c[k].v = ((int16_t)be16(s + 20 + 6 * k) + 8) / 4096.0f;
            if (p->c[k].vert >= m->nverts)
                p->n = 0;
        }
        if (p->n >= 3) {
            cross3(m->pos[p->c[0].vert], m->pos[p->c[1].vert], m->pos[p->c[2].vert], p->normal);
            for (k = 0; k < p->n; k++) {
                float *d = m->normal[p->c[k].vert];
                d[0] += p->normal[0], d[1] += p->normal[1], d[2] += p->normal[2];
            }
            norm3(p->normal);
        }
    }
    for (i = 0; i < m->nverts; i++)
        norm3(m->normal[i]);
    goto done;
bad:
    n2d_mesh_free(m);
    m = NULL;
done:
    free(b);
    return m;
}

void n2d_mesh_free(n2d_mesh *m)
{
    if (m)
        free(m->pos), free(m->normal), free(m->poly), free(m->tex), free(m);
}

/* ---- tracks ---- */
int n2d_unmirror(char *level)
{
    size_t n = strlen(level);
    if (n < 3 || strcmp(level + n - 2, "-m"))
        return 0;
    level[n - 2] = 0;
    return 1;
}

static void mirror(n2d_level *l)                         /* as engine/world.c does it */
{
    int i, k;
    for (i = 0; i < l->nverts; i++)
        l->vert[i].pos[0] = -l->vert[i].pos[0];
    for (i = 0; i < l->nfaces; i++) {
        n2d_poly *p = &l->face[i];
        p->normal[0] = -p->normal[0];
        for (k = 0; k < p->n / 2; k++) {                 /* the corners the other way round */
            n2d_corner c = p->c[k];
            p->c[k] = p->c[p->n - 1 - k], p->c[p->n - 1 - k] = c;
        }
    }
    for (i = 0; i < l->nroad; i++) {
        float *m = l->road[i].mat;
        double a[9];
        for (k = 0; k < 9; k++)
            a[k] = m[k];
        l->road[i].pos[0] = -l->road[i].pos[0];
        m[2] = -m[2], m[3] = -m[3], m[6] = -m[6];
        m[1] = (float)(a[3] * a[8] - a[5] * a[6]), m[4] = (float)(a[0] * a[8] - a[2] * a[6]), m[7] = (float)(a[2] * a[3] - a[0] * a[5]);
    }
    for (i = 0; i < l->nobjects; i++)                    /* not their rotation: what a car hits stands like that, too */
        l->object[i].pos[0] = -l->object[i].pos[0];
}

n2d_level *n2d_level_load(const char *track, const char *full)
{
    char path[128], level[24];
    size_t n = 0, nt = 0, no = 0, off = 12, need;
    uint8_t *b, *t, *o;
    n2d_level *l = calloc(1, sizeof *l);
    int i, k, mirrored;
    snprintf(level, sizeof level, "%s", full), mirrored = n2d_unmirror(level);
    snprintf(path, sizeof path, "%s\\%s.LVL", track, level), b = n2d_load(path, &n);
    snprintf(path, sizeof path, "%s\\%s.TXI", track, level), t = n2d_load(path, &nt);
    snprintf(path, sizeof path, "%s\\%s.OBI", track, level), o = n2d_load(path, &no);
    if (!l || !b || !t || !o || n < 12)
        goto bad;
    l->nverts = le16(b), l->nfaces = le16(b + 2), l->nroad = le16(b + 4), l->nobjects = le16(b + 6), l->nshadow = le16(b + 8);
    need = 12 + 16u * l->nverts + 48u * l->nfaces + 76u * l->nroad + 56u * l->nobjects + 2u * l->nshadow;
    if (need > n)
        goto bad;
    l->vert = calloc((size_t)l->nverts + 1, sizeof *l->vert);
    l->face = calloc((size_t)l->nfaces + 1, sizeof *l->face);
    l->road = calloc((size_t)l->nroad + 1, sizeof *l->road);
    l->object = calloc((size_t)l->nobjects + 1, sizeof *l->object);
    l->shadow = calloc((size_t)l->nshadow + 1, sizeof *l->shadow);
    l->tex = names(t, nt, 256, &l->ntex);
    l->obi = names(o, no, 256, &l->nobi);
    if (!l->vert || !l->face || !l->road || !l->object || !l->shadow || !l->tex || !l->obi)
        goto bad;
    for (i = 0; i < l->nverts; i++, off += 16) {
        l->vert[i].light = (int16_t)le16(b + off) / 256.0f;
        for (k = 0; k < 3; k++)
            l->vert[i].pos[k] = lef(b + off + 4 + 4 * k);
    }
    for (i = 0; i < l->nfaces; i++, off += 48) {
        const uint8_t *s = b + off;
        n2d_poly *p = &l->face[i];
        p->flags = le16(s), p->color = le16(s + 4), p->a = s[6] / 255.0f, p->b = s[7] / 255.0f;
        p->tex = (p->flags & 0x20) && le16(s + 2) < l->ntex ? le16(s + 2) : -1;
        p->n = le16(s + 20);
        if (p->n > 4)
            p->n = 0;
        for (k = 0; k < 3; k++)
            p->normal[k] = lef(s + 8 + 4 * k);
        for (k = 0; k < p->n; k++) {
            p->c[k].vert = le16(s + 24 + 6 * k);
            p->c[k].u = ((int16_t)le16(s + 26 + 6 * k) + 8) / 4096.0f;
            p->c[k].v = ((int16_t)le16(s + 28 + 6 * k) + 8) / 4096.0f;
            if (p->c[k].vert >= l->nverts)
                p->n = 0;
        }
    }
    for (i = 0; i < l->nroad; i++, off += 76) {
        for (k = 0; k < 3; k++)
            l->road[i].pos[k] = lef(b + off + 4 * k);
        l->road[i].line = lef(b + off + 12), l->road[i].dist = lef(b + off + 16);
        for (k = 0; k < 9; k++)
            l->road[i].mat[k] = lef(b + off + 20 + 4 * k);
    }
    for (i = 0; i < l->nobjects; i++, off += 56) {
        n2d_object *d = &l->object[i];
        for (k = 0; k < 3; k++)
            d->pos[k] = lef(b + off + 4 * k);
        d->scale = lef(b + off + 12);
        for (k = 0; k < 9; k++)
            d->rot[k] = lef(b + off + 16 + 4 * k);
        d->shadow = le16(b + off + 52), d->obi = le16(b + off + 54);
    }
    for (i = 0; i < l->nshadow; i++, off += 2)
        l->shadow[i] = (int16_t)le16(b + off) / 256.0f;
    l->mirrored = mirrored, l->swapped = mirrored != ((level[0] & ~32) == 'R');
    if (mirrored)
        mirror(l);
    for (i = 0; i < l->nroad && l->swapped; i++)
        l->road[i].line = -l->road[i].line;
    goto done;
bad:
    n2d_level_free(l);
    l = NULL;
done:
    free(b), free(t), free(o);
    return l;
}

void n2d_level_free(n2d_level *l)
{
    if (l)
        free(l->vert), free(l->face), free(l->road), free(l->object), free(l->shadow), free(l->tex), free(l->obi), free(l);
}

/* ---- cars ---- */
static int car_load(const char *code, n2d_car *c)
{
    char path[128], *t, *line, *next, *f, *e;
    int key = 0, i;
    memset(c, 0, sizeof *c);
    snprintf(c->dir, sizeof c->dir, "%s", code);
    snprintf(path, sizeof path, "Autos\\%s\\%s.txt", code, code);
    if ((t = (char *)n2d_load(path, NULL)) == NULL)
        return 0;
    for (line = t; line && *line; line = next) {
        next = strpbrk(line, "\r\n");
        if (next)
            *next++ = 0;
        line += *line == '"';                           /* some files quote everything */
        if (line[0] == '#') {
            key = !_strnicmp(line, "#REIF", 5) ? 1 : !_strnicmp(line, "#TEXT", 5) ? 2 : !_strnicmp(line, "#LITS", 5) ? 3 : !_strnicmp(line, "#KLAS", 5) ? 4 : 0;
            continue;
        }
        if (*line == '!' && (f = strchr(line, ',')) != NULL) {      /* !code,name of the car */
            f += 1 + strspn(f + 1, " \"");
            snprintf(c->title, sizeof c->title, "%.*s", (int)strcspn(f, "\",\t"), f);
        }
        if (!key || !*line || *line == '!')
            continue;
        for (i = 0, f = line; f; f = e, i++) {
            if ((e = strchr(f, ',')) != NULL)
                *e++ = 0;
            while (*f == ' ' || *f == '"' || *f == '\t')
                f++;
            f[strcspn(f, " \"\t")] = 0;
            if (key == 2 && i < 16 && *f)
                snprintf(c->paint[c->npaints++].name, 33, "%s", f);
            if (key == 4 && !i)
                c->klass = atoi(f);
            if (key == 3 && i < 6)
                c->lights[i] = (float)atof(f);
            if (key == 1) {
                if (i == 5)
                    snprintf(c->wheel_mesh, sizeof c->wheel_mesh, "%s", f);
                else if (i < 7) {
                    float *dst[7] = {&c->track_front, &c->track_rear, &c->z_front, &c->z_rear, &c->radius, NULL, &c->wheel_y};
                    *dst[i] = (float)atof(f);
                }
            }
        }
        key = 0;
    }
    free(t);
    return c->wheel_mesh[0] != 0;
}

const char *n2d_old_car(const char *code)                /* found by comparing the meshes: docs/formats.md */
{
    static const char *const pair[][2] = {
        {"bagu", "2cv"}, {"tcoup", "300SL"}, {"t73l", "500sl"}, {"mamba", "Cobra"}, {"mistfx", "F50"}, {"tails", "Lambo"}, {"sgtt", "Pors"}, {"sptf", "Viper"},
        {"sphc", "Viper_GT"}, {"bave", "bmw"}, {"eagle", "corv"}, {"shado", "db5"}, {"mistxt", "f40"}, {"stalio", "fiat"}, {"panth", "jag"}, {"revo", "lotus"},
        {"ninja", "mcla"}, {"phant", "must"}, {"rennpa", "trabbi"}};
    int i;
    for (i = 0; g_extra[0] && i < (int)(sizeof pair / sizeof *pair); i++)
        if (!_stricmp(code, pair[i][0]))
            return pair[i][1];
    return NULL;
}

/* Code VAN has no folder: then the car whose first paint is <code>1 is meant */
int n2d_car_load(const char *code, n2d_car *c)
{
    char pat[512], want[40];
    struct _finddata_t f;
    intptr_t h;
    int ok = car_load(code, c);
    if (ok)
        return 1;
    snprintf(want, sizeof want, "%s1", code);
    snprintf(pat, sizeof pat, "%s\\Autos\\*", g_root);
    if ((h = _findfirst(pat, &f)) == -1)
        return 0;
    do
        ok = (f.attrib & _A_SUBDIR) && f.name[0] != '.' && strlen(f.name) < sizeof c->dir && car_load(f.name, c)
             && c->npaints && !_stricmp(c->paint[0].name, want);
    while (!ok && _findnext(h, &f) == 0);
    _findclose(h);
    return ok;
}

/* ---- replays ---- */
static void two_axes(const uint8_t *s, float *rot)       /* i16 / 16384; the third axis is their cross product */
{
    int k;
    for (k = 0; k < 6; k++)
        rot[k] = (int16_t)le16(s + 2 * k) / 16384.0f;
    rot[6] = rot[1] * rot[5] - rot[2] * rot[4];
    rot[7] = rot[2] * rot[3] - rot[0] * rot[5];
    rot[8] = rot[0] * rot[4] - rot[1] * rot[3];
}

static void floats(const uint8_t *s, float *f, int n)
{
    while (n-- > 0)
        *f++ = lef(s), s += 4;
}

/* the event parts after the frames (docs/formats.md) */
static void replay_events(n2d_replay *r, const uint8_t *b, size_t n, size_t o)
{
    while (o + 8 <= n) {
        size_t size = le32(b + o + 4), left = n - o - 8;
        const uint8_t *s = b + o + 8;
        int i, k, m;
        if (size < 4)
            return;
        size = size - 4 < left ? size - 4 : left;
        if (!memcmp(b + o, "RUPS", 4) && !r->skid && (r->skid = calloc(size / 80 + 1, sizeof *r->skid)) != NULL)
            for (i = 0, m = r->nskids = (int)(size / 80); i < m; i++, s += 80)
                for (r->skid[i].time = lef(s), k = 0; k < 4; k++)
                    floats(s + 16 + 16 * k, r->skid[i].p[k], 3), r->skid[i].dark[k] = lef(s + 28 + 16 * k);
        if (!memcmp(b + o, "KLOW", 4) && !r->cloud && (r->cloud = calloc(size / 40 + 1, sizeof *r->cloud)) != NULL)
            for (i = 0, m = r->nclouds = (int)(size / 40); i < m; i++, s += 40) {
                n2d_cloud *c = &r->cloud[i];
                floats(s, &c->time, 8);                  /* time, life, pos, vel */
                c->angle = (int16_t)le16(s + 32) / 4096.0f, c->spin = (int16_t)le16(s + 34) / 4096.0f;
                c->size = (int16_t)le16(s + 36) / 256.0f, c->color = le16(s + 38);
            }
        if (!memcmp(b + o, "STUC", 4) && !r->cut && (r->cut = calloc(size / 64 + 1, sizeof *r->cut)) != NULL)
            for (i = 0, m = r->ncuts = (int)(size / 64); i < m; i++, s += 64) {
                n2d_cut *c = &r->cut[i];
                two_axes(s + 8, c->r0), two_axes(s + 20, c->r1);
                floats(s + 32, &c->t0, 8);
            }
        if (!memcmp(b + o, "!DNS", 4) && !r->noise && (r->noise = calloc(size / 12 + 1, sizeof *r->noise)) != NULL)
            for (i = 0; i + 12 <= (int)size; i += le16(s + i + 4) ? 12 : 24) {
                n2d_noise *c = &r->noise[r->nnoises];
                int once = !le16(s + i + 4);
                if (once && i + 24 > (int)size)
                    break;
                c->time = lef(s + i), c->sound = (int16_t)le16(s + i + 6), c->channel = -1, c->range = 60, c->volume = 1;
                if (once)
                    c->range = (int16_t)le16(s + i + 8), c->volume = (int16_t)le16(s + i + 10) / 4096.0f, floats(s + i + 12, c->pos, 3);
                else
                    c->channel = (int16_t)le16(s + i + 8), c->car = (int16_t)le16(s + i + 10);
                r->nnoises++;
            }
        o += 8 + size;
    }
}

/* the sparks of a race recording's frame (s: behind the cars): after the item pools, 40 bytes each */
static int replay_sparks(n2d_replay *r, const uint8_t *s, const uint8_t *end)
{
    static const int bytes[5] = {28, 28, 20, 20, 20};
    n2d_spark *p;
    size_t skip = 8;
    int i, n;
    if (end - s < 8 || !s[5])
        return 1;
    for (i = 0, n = s[5]; i < 5; i++)
        skip += (size_t)bytes[i] * s[i];
    if ((size_t)(end - s) < skip + 40u * (size_t)n)
        return 1;
    if ((p = realloc(r->spark, sizeof *p * (size_t)(r->nsparks + n))) == NULL)
        return 0;
    r->spark = p;
    for (s += skip, p += r->nsparks, i = 0; i < n; i++, p++, s += 40) {
        float f[9];                                      /* total life, life left, size, position, position before */
        floats(s + 4, f, 9);
        p->alpha = f[0] > 0 ? f[1] / f[0] * 1.4f : 0;    /* 0x4111c0 */
        p->alpha = p->alpha > 1 ? 1 : p->alpha < 0.2f ? p->alpha * 5 : p->alpha;
        p->size = f[2];
        memcpy(p->pos, f + 3, 12), memcpy(p->prev, f + 6, 12);
    }
    r->nsparks += n;
    return 1;
}

/* ---- own replay files: this header, then the blocks in the order of the table below ---- */
typedef struct {
    char mark[4]; uint32_t version, pose_size, shot_size;
    char track[20], level[20];
    int32_t sky, ncars, nframes, rate, nskids, nclouds, nsparks, nnoises, nshots;
    struct { char car[16], name[20]; int32_t paint; } driver[16];
} own_head;
enum { OWN_VERSION = 1, OWN_BLOCKS = 9 };
typedef struct { void **at; size_t size; } own_block;

static void own_blocks(n2d_replay *r, own_block *b)
{
    size_t f = (size_t)r->nframes;
    const own_block all[OWN_BLOCKS] = {
        {(void **)&r->tick, f * sizeof *r->tick}, {(void **)&r->pose, f * (size_t)r->ncars * sizeof *r->pose},
        {(void **)&r->skid, (size_t)r->nskids * sizeof *r->skid}, {(void **)&r->cloud, (size_t)r->nclouds * sizeof *r->cloud},
        {(void **)&r->spark, (size_t)r->nsparks * sizeof *r->spark}, {(void **)&r->spark_at, (f + 1) * sizeof *r->spark_at},
        {(void **)&r->noise, (size_t)r->nnoises * sizeof *r->noise},
        {(void **)&r->shot, (size_t)r->nshots * sizeof *r->shot}, {(void **)&r->shot_at, r->shot_at || r->nshots < 0 ? (f + 1) * sizeof *r->shot_at : 0}};
    memcpy(b, all, sizeof all);
}

int n2d_replay_save(const char *file, const n2d_replay *from)
{
    n2d_replay r = *from;
    own_head h = {{'N', '2', 'R', 'P'}, OWN_VERSION, sizeof(n2d_pose), sizeof(n2d_shot)};
    own_block b[OWN_BLOCKS];
    FILE *f;
    int i, ok;
    if (!r.shot_at || (f = fopen(file, "wb")) == NULL)
        return 0;
    strncpy(h.track, r.track, 16), strncpy(h.level, r.level, 16);
    h.sky = r.sky, h.ncars = r.ncars, h.nframes = r.nframes, h.rate = r.rate, h.nskids = r.nskids, h.nclouds = r.nclouds;
    h.nsparks = r.nsparks, h.nnoises = r.nnoises, h.nshots = r.nshots;
    for (i = 0; i < r.ncars; i++)
        strncpy(h.driver[i].car, r.driver[i].car, 14), strncpy(h.driver[i].name, r.driver[i].name, 19), h.driver[i].paint = r.driver[i].paint;
    ok = fwrite(&h, sizeof h, 1, f) == 1;
    own_blocks(&r, b);
    for (i = 0; i < OWN_BLOCKS; i++)
        ok &= !b[i].size || fwrite(*b[i].at, 1, b[i].size, f) == b[i].size;
    ok &= !fclose(f);
    if (!ok)
        remove(file);
    return ok;
}

static int own_sound(const own_head *h)
{
    return !memcmp(h->mark, "N2RP", 4) && h->version == OWN_VERSION && h->pose_size == sizeof(n2d_pose) && h->shot_size == sizeof(n2d_shot)
           && h->ncars > 0 && h->ncars <= 16 && h->nframes > 0 && h->rate > 0 && h->rate <= 1000 && h->sky >= 0 && h->sky <= 8
           && (h->nframes | h->nskids | h->nclouds | h->nsparks | h->nnoises | h->nshots) >= 0
           && !h->track[16] && !h->level[16];
}

int n2d_replay_head(const char *file, char level[17], int *seconds, char name[20])
{
    own_head h;
    FILE *f = fopen(file, "rb");
    int ok = f && fread(&h, sizeof h, 1, f) == 1 && own_sound(&h);
    if (f)
        fclose(f);
    if (ok)
        memcpy(level, h.level, 17), *seconds = h.nframes / h.rate, memcpy(name, h.driver[0].name, 20), name[19] = 0;
    return ok;
}

static n2d_replay *own_load(const uint8_t *b, size_t n)  /* may come from somebody else: every index is checked */
{
    own_head h;
    own_block k[OWN_BLOCKS];
    size_t at = sizeof h;
    n2d_replay *r;
    int i;
    if (n < sizeof h || (memcpy(&h, b, sizeof h), !own_sound(&h)) || (r = calloc(1, sizeof *r)) == NULL)
        return NULL;
    memcpy(r->track, h.track, 16), memcpy(r->level, h.level, 16);
    r->sky = h.sky, r->ncars = h.ncars, r->nframes = h.nframes, r->rate = h.rate, r->nskids = h.nskids, r->nclouds = h.nclouds;
    r->nsparks = h.nsparks, r->nnoises = h.nnoises;
    for (i = 0; i < r->ncars; i++) {
        h.driver[i].car[14] = h.driver[i].name[19] = 0;
        memcpy(r->driver[i].car, h.driver[i].car, 15), memcpy(r->driver[i].name, h.driver[i].name, 20);
        r->driver[i].paint = h.driver[i].paint < 0 ? 0 : h.driver[i].paint;
    }
    r->nshots = h.nshots;
    own_blocks(r, k);
    k[OWN_BLOCKS - 1].size = ((size_t)r->nframes + 1) * sizeof *r->shot_at;
    for (i = 0; i < OWN_BLOCKS; at += k[i++].size) {
        if (k[i].size > n - at || (*k[i].at = malloc(k[i].size + 1)) == NULL)
            goto bad;
        memcpy(*k[i].at, b + at, k[i].size);
    }
    if (r->spark_at[0] || r->shot_at[0] || r->spark_at[r->nframes] != r->nsparks || r->shot_at[r->nframes] != r->nshots)
        goto bad;
    for (i = 0; i < r->nframes; i++)
        if (r->spark_at[i + 1] < r->spark_at[i] || r->shot_at[i + 1] < r->shot_at[i] || r->tick[i] != (uint32_t)i)
            goto bad;
    for (i = 0; i < r->nshots; i++)
        if (r->shot[i].kind < 0 || r->shot[i].kind >= SHOTS || !(r->shot[i].size > -100 && r->shot[i].size < 1000))
            goto bad;
    return r;
bad:
    n2d_replay_free(r);
    return NULL;
}

static n2d_replay *original_load(const uint8_t *b, size_t n)
{
    n2d_replay *r = calloc(1, sizeof *r);
    size_t o, end;
    uint32_t total;
    int i, k, q;
    if (!r || n < 0x58)
        goto bad;
    total = le32(b);
    memcpy(r->track, b + 0x18, 16), memcpy(r->level, b + 0x28, 16);
    if (le16(b + 0x38) && strlen(r->level) < 15)
        strcat(r->level, "-m");
    r->ncars = le16(b + 0x3e);
    o = 0x58 + 48u * r->ncars;
    if (r->ncars < 1 || r->ncars > 16 || o > n || total < 1 || total > n / 64)
        goto bad;
    for (i = 0; i < r->ncars; i++) {
        memcpy(r->driver[i].car, b + 0x58 + 48 * i + 18, 14);
        memcpy(r->driver[i].name, b + 0x58 + 48 * i, 18);
        r->driver[i].paint = le16(b + 0x58 + 48 * i + 32);
    }
    while (o + 8 <= n && memcmp(b + o, "NIAM", 4))
        o += 4 + (size_t)le32(b + o + 4);
    if (o + 8 > n)
        goto bad;
    end = o + 4 + (size_t)le32(b + o + 4);
    if (end > n)
        end = n;
    replay_events(r, b, n, end);
    o += 8;
    r->tick = calloc(total, sizeof *r->tick);
    r->pose = calloc((size_t)total * r->ncars, sizeof *r->pose);
    r->spark_at = calloc((size_t)total + 1, sizeof *r->spark_at);
    if (!r->tick || !r->pose || !r->spark_at)
        goto bad;
    while (r->nframes < (int)total && o + 8 + 56u * r->ncars <= end) {
        uint32_t size = le16(b + o + 6);
        r->tick[r->nframes] = le32(b + o);
        for (i = 0; i < r->ncars; i++) {
            const uint8_t *s = b + o + 8 + 56 * i;
            n2d_pose *p = &r->pose[(size_t)r->nframes * r->ncars + i];
            two_axes(s, p->rot);
            p->steer = (int16_t)le16(s + 12) / 1024.0f, p->brake = (int16_t)le16(s + 20) / 16384.0f;
            p->rpm = (int16_t)le16(s + 14), p->throttle = (int16_t)le16(s + 16) / 1024.0f, p->slip = (int16_t)le16(s + 18) / 32.0f;
            for (q = 0; q < 4; q++)
                for (k = 0; k < 2; k++)
                    p->wheel[q][k] = (int16_t)le16(s + 28 + 4 * q + 2 * k) / 1024.0f;
            for (k = 0; k < 3; k++)
                p->pos[k] = lef(s + 44 + 4 * k);
        }
        if (!replay_sparks(r, b + o + 8 + 56 * r->ncars, size && o + size <= end ? b + o + size : b + end))
            goto bad;
        r->spark_at[++r->nframes] = r->nsparks;
        if (!size)
            break;
        o += size;
    }
    if (r->nframes)
        return r;
bad:
    n2d_replay_free(r);
    return NULL;
}

n2d_replay *n2d_replay_load(const uint8_t *b, size_t n)
{
    if (n > 4 && !memcmp(b, "N2RP", 4))
        return own_load(b, n);
    return original_load(b, n);
}

void n2d_replay_free(n2d_replay *r)
{
    if (r)
        free(r->tick), free(r->pose), free(r->noise), free(r->skid), free(r->cloud), free(r->cut), free(r->spark), free(r->spark_at), free(r->shot), free(r->shot_at), free(r);
}
