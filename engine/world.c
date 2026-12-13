/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the engine memory a race needs, built from the game files: track tables,
 * surfaces, textures, meshes, car types. C version of tools/world.py (see there for the
 * notes on each routine); tools/native_check.py compares the two byte for byte.
 * A mirrored track (0x4b2d98): everything at -x, so left and right change places.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "world.h"

/* ---- memory and files ---- */
static uint32_t g_top;

void n2_heap_reset(void) { g_top = N2_HEAP; }

static uint32_t alloc(uint32_t n)
{
    uint32_t a = g_top;
    if (!n2_heap_commit(a, (n + 0xfffu) & ~0xfffu))
        return 0;
    g_top = (a + n + 0x1000u + 0xfffu) & ~0xfffu;        /* keeps a guard gap */
    return a;
}

uint32_t n2_heap_alloc(uint32_t n) { return alloc(n); }
uint32_t n2_heap_top(void) { return g_top; }

static unsigned le16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }
static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)be16(p) << 16 | be16(p + 2); }
static float bef(const uint8_t *p) { uint32_t u = be32(p); float f; memcpy(&f, &u, 4); return f; }
static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static int same(const char *a, const char *b)            /* case-blind */
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return up(*a) == up(*b);
}

static void put_text(uint32_t a, const char *s, unsigned room)   /* zero padded */
{
    unsigned i;
    int end = 0;
    for (i = 0; i < room; i++) {
        end |= !s[end ? 0 : i];
        n2_put_u8(a + i, end ? 0 : (uint8_t)s[i]);
    }
}

void n2_text(uint32_t a, char *out, unsigned room)
{
    unsigned i;
    for (i = 0; i + 1 < room && (out[i] = (char)n2_u8(a + i)) != 0; i++)
        ;
    out[i] = 0;
}

/* ---- textures ---- */
#define TEX_NAMES   0x4e1e38u
#define TEX_COUNT   0x533c28u
#define TEX_TABLE   0x534330u
#define PALETTES    0x52bc20u

int n2_texture_handle(const char *name)                  /* 0x455ba0 */
{
    size_t n = strlen(name);
    char have[32];
    int i, count = n2_i32(TEX_COUNT);
    if (n > 8)
        name += n - 8;
    for (i = 0; i < count; i++) {
        n2_text(TEX_NAMES + 32u * (uint32_t)i, have, sizeof have);
        if (same(have, name))
            return i;
    }
    return -1;
}

static int texture_add(const char *name)                 /* 0x455c20 */
{
    int h = n2_texture_handle(name), n = n2_i32(TEX_COUNT), i;
    size_t l = strlen(name);
    char key[9];
    if (h >= 0)
        return h;
    if (n == 64)
        return -1;
    if (l > 8)
        name += l - 8;
    for (i = 0; i < 8 && name[i]; i++)
        key[i] = (char)up(name[i]);
    key[i] = 0;
    put_text(TEX_NAMES + 32u * (uint32_t)n, key, 32);
    n2_put_u32(TEX_COUNT, (uint32_t)n + 1);
    return n;
}

/* 8-bit texture for the step's texel lookup 0x411c30 */
static int texture_8bit(const char *path, int t)
{
    size_t n;
    uint8_t *b = n2_load_file(path, &n);
    uint32_t data, e = TEX_TABLE + 52u * (uint32_t)t;
    unsigned cml, w, h, x, y, i, off;
    if (!b)
        return 1;                                        /* the original goes without it, too */
    cml = n >= 18 ? le16(b + 5) : 0;
    if (n < 18 || b[2] != 1 || b[16] != 8 || b[7] != 24 || cml > 256)
        goto bad;
    off = 18u + b[0], w = le16(b + 12), h = le16(b + 14);
    if (n < (size_t)off + cml * 3 + (size_t)w * h || (data = alloc(w * h)) == 0)
        goto bad;
    for (i = 0; i < 256; i++) {
        const uint8_t *c = b + off + 3 * i;
        n2_put_i16(PALETTES + 512u * (uint32_t)t + 2 * i, (int16_t)(i < cml ? (c[2] >> 3) << 10 | (c[1] >> 3) << 5 | c[0] >> 3 : 0));
    }
    off += cml * 3;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            n2_put_u8(data + y * w + x, b[off + (h - 1 - y) * w + x]);
    n2_put_i16(e + 8, (int16_t)w), n2_put_i16(e + 10, (int16_t)h), n2_put_i16(e + 12, 0), n2_put_i16(e + 14, 2);
    n2_put_u32(e + 0x14, data);
    free(b);
    return 1;
bad:
    free(b);
    return 0;
}

/* ---- text files ---- */
static double parse_float(const char *s)                 /* 0x42ea30 */
{
    int neg = *s == '-';
    double v = 0, div = 0;
    for (s += neg; *s; s++)
        if (*s == '.')
            div = 1;
        else if (*s >= '0' && *s <= '9') {
            int d = *s - '0';
            if (div == 0)
                v = F(F(v * 10.0) + d);
            else {
                div = F(div * 10.0);
                v = F(d / div + v);
            }
        }
    return neg ? F(-v) : v;
}

/* 0x42eb20: next line of *t (ends at CR, '"' dropped, empty and ';' lines skipped) or NULL */
char *n2_text_line(char **t)
{
    char *s = *t, *start, *o;
    for (;;) {
        for (start = o = s; *s && *s != '\r'; s++)
            if (*s != '"')
                *o++ = *s;
        if (!*s)                                         /* a last line without CR never comes */
            return *t = s, NULL;
        s++;
        if (*s == '\n')
            s++;
        *o = 0;
        if (*start && *start != ';') {
            *t = s;
            return start;
        }
    }
}

static char *token(char **t)                             /* 0x42e9a0: comma separated; NULL at the end */
{
    char *s = *t, *c;
    if (!s)
        return NULL;
    c = strchr(s, ',');
    if (c)
        *c = 0, *t = c + 1;
    else if (!*s)
        return *t = NULL;
    else
        *t = NULL;
    return s;
}

/* ---- level ---- */
#define MIRRORED (n2_u32(0x4b2d98) != 0)
#define SWAPPED  (MIRRORED != (n2_u32(0x4b2dcc) != 0))   /* mirrored or reversed, not both */

static void negate(uint32_t a) { n2_put_u32(a, n2_u32(a) ^ 0x80000000u); }

static void mirror_frame(uint32_t a)                     /* 0x42eb80: a road point's axes; forward is mirrored, right stays right */
{
    double m[9];
    int k;
    for (k = 0; k < 9; k++)
        m[k] = n2_f32(a + 4u * (uint32_t)k);
    negate(a + 8), negate(a + 12), negate(a + 24);
    n2_put_f32(a + 4, m[3] * m[8] - m[5] * m[6]);
    n2_put_f32(a + 16, m[0] * m[8] - m[2] * m[6]);
    n2_put_f32(a + 28, m[2] * m[3] - m[0] * m[5]);
}

static void level_conditions(void)                       /* 0x42ec83..0x42ed29 */
{
    static const struct { uint32_t night, precip, fog, dusk, density; } c[7] = {
        {0}, {1, 0, 0, 0, 0}, {0, 1, 1, 0, 0x391d4952u}, {0, 2, 1, 0, 0x39d1b717u}, {0, 0, 1, 0, 0x3a51b717u},
        {0, 0, 0, 1, 0}, {0, 0, 1, 1, 0x3951b717u}};
    uint32_t k = n2_u32(0x4b2fb4);
    if (k > 6)
        k = 0;
    n2_put_u32(0x4b2dbc, c[k].night), n2_put_u32(0x485724, c[k].precip);
    n2_put_u32(0x485688, c[k].fog), n2_put_u32(0x499158, c[k].dusk);
    if (c[k].density)
        n2_put_u32(0x4e1790, c[k].density);
}

static void line_point(uint32_t base, int i, double *x, double *z)
{
    uint32_t r = base + ROAD_SIZE * (uint32_t)i;
    double k = n2_f32(r + 0x34);
    *x = F(n2_f32(r + 0xc) * k + n2_f32(r)), *z = F(n2_f32(r + 0x24) * k + n2_f32(r + 8));
}

static void road_radius(void)                            /* 0x430f50 */
{
    int n = n2_i32(ROAD_COUNT), j;
    uint32_t base = n2_u32(ROAD_BASE);
    for (j = 0; j < n; j++) {
        int a = j - 2 < 0 ? j - 2 + n : j - 2, c = j + 2 >= n ? j + 2 - n : j + 2;
        double Ax, Az, Bx, Bz, Cx, Cz, U, V, U2, V2, ln, P, Q, A1x, A1z, C1x, C1z, DAx, DAz, DCx, DCz, den, r;
        line_point(base, a, &Ax, &Az), line_point(base, j, &Bx, &Bz), line_point(base, c, &Cx, &Cz);
        U = F(Bz - Az), V = F(-(Bx - Ax));
        ln = F(sqrt(U * U + V * V) / 10.0);
        P = F(n2_div(U, ln)), Q = F(n2_div(V, ln));
        U2 = F(Cz - Bz), V2 = F(-(Cx - Bx));
        ln = F(sqrt(U2 * U2 + V2 * V2) / 10.0);
        A1x = F(P + Ax), A1z = F(Q + Az);
        C1x = F(n2_div(U2, ln) + Cx), C1z = F(n2_div(V2, ln) + Cz);
        DAx = F(A1x - Ax), DAz = F(A1z - Az), DCx = F(Cx - C1x), DCz = F(Cz - C1z);
        den = F(DCz * DAx - DCx * DAz);
        if (den == 0.0 || den != den)
            r = -1.0;
        else {
            double EX = F(Cx - Ax), EZ = F(Cz - Az), t1, t2;
            t1 = F(n2_div(EX * DCz - EZ * DCx, den));
            if (!(t1 >= 0.0))
                t1 = F(-t1);
            t2 = F(n2_div(EZ * DAx - EX * DAz, den));
            if (!(t2 >= 0.0))
                t2 = F(-t2);
            r = F(F((t2 + t1) * 0.25) - 3.0);
            if (!(r >= 1.0))
                r = 1.0;
            if (r > 60000.0)
                r = 60000.0;
            r = F(sqrt(r));
        }
        n2_put_f32(base + ROAD_SIZE * (uint32_t)j + 0x44, r);
    }
    n2_put_f32(base + 0x44, -1.0);
    n2_put_f32(base + ROAD_SIZE * (uint32_t)(n - 1) + 0x44, -1.0);
}

/* 0x430cc0: per road point and lane the faces that reach it */
static int lane_lists(uint32_t ra, int nr, uint32_t fa, uint32_t va)
{
    int skip = n2_texture_handle("CAUSTIC"), i, ln, fi, k;
    uint32_t base = alloc(1000000), o = base;
    if (!base)
        return 0;
    for (i = 0; i < nr; i++) {
        uint32_t rec = ra + ROAD_SIZE * (uint32_t)i;
        int first = n2_u16(rec + 0x3c), last = n2_u16(rec + 0x3e);
        for (ln = 0; ln < 5; ln++) {
            uint32_t head = o;
            unsigned cnt = 0;
            n2_put_u32(rec + 0x50 + 4u * (uint32_t)ln, o);
            o += 2;
            for (fi = first; fi <= last; fi++) {
                uint32_t f = fa + 0x4cu * (uint32_t)fi;
                int nv = n2_i16(f + 4), lo_l = 100000, hi_l = -100000, lo_s = 100000, hi_s = -100000;
                if (n2_i16(f + 2) == skip)
                    continue;
                for (k = 0; k < nv; k++) {
                    uint32_t v = va + 20u * n2_u16(f + 0x1c + 12u * (uint32_t)k);
                    int s = n2_i16(v + 16), l = n2_i16(v + 18);
                    if (i > nr - (nr >> 2) && s < (nr >> 2))
                        s += nr;
                    hi_l = l > hi_l ? l : hi_l, lo_l = l < lo_l ? l : lo_l;
                    hi_s = s > hi_s ? s : hi_s, lo_s = s < lo_s ? s : lo_s;
                }
                if (lo_l <= ln && ln <= hi_l && lo_s <= i && i <= hi_s) {
                    if (o - base > 1000000 - 16)
                        return 0;
                    cnt++;
                    n2_put_i16(o, (int16_t)fi);
                    o += 2;
                }
            }
            n2_put_i16(head, (int16_t)cnt);
        }
        if (o - base > 500000)
            break;
    }
    n2_put_u32(0x4b2da8, base);
    n2_put_u32(0x4b2dd8, (o - base) & ~1u);
    return 1;
}

static int load_level(const uint8_t *b, size_t size)     /* 0x42ec60 */
{
    unsigned nv, nf, nr, no, ns, rs, i, k;
    uint32_t va, fa, ra, oa, p;
    const uint8_t *s;
    double d[3], lap;
    int hint = 0;
    if (size < 12)
        return 0;
    nv = le16(b), nf = le16(b + 2), nr = le16(b + 4), no = le16(b + 6), ns = le16(b + 8), rs = le16(b + 10);
    if (nr < 8 || size != 12u + 16u * nv + 48u * nf + 76u * nr + 56u * no + 2u * ns + (rs ? 2u * nr : 0))
        return 0;
    n2_put_u32(0x4b2db8, nv), n2_put_u32(0x4b2de0, nf), n2_put_u32(ROAD_COUNT, nr), n2_put_u32(0x4b2f9c, no);
    if ((va = alloc(20 * nv)) == 0 || (fa = alloc(0x4c * nf)) == 0)
        return 0;
    n2_put_u32(0x4b2dd0, va);
    s = b + 12;
    for (i = 0; i < nv; i++, s += 16) {                  /* x, y, z, light / 256, road point, lane */
        p = va + 20 * i;
        n2_wr(p, s + 4, 12);
        n2_put_f32(p + 12, (int16_t)le16(s) / 256.0);
        if (MIRRORED)
            negate(p);
    }
    for (i = 0; i < nf; i++, s += 48) {
        p = fa + 0x4c * i;
        n2_put_i16(p, (int16_t)(le16(s) & 0xfffc)), n2_put_i16(p + 2, (int16_t)le16(s + 2));
        n2_put_i16(p + 4, (int16_t)le16(s + 20)), n2_put_i16(p + 6, (int16_t)le16(s + 4));
        n2_put_f32(p + 8, s[6] / 255.0), n2_put_f32(p + 12, s[7] / 255.0);
        n2_wr(p + 16, s + 8, 12);
        if (MIRRORED)
            negate(p + 16);
        for (k = 0; k < 4; k++) {
            unsigned n = le16(s + 20) == 4 ? 4 : 3, to = !MIRRORED ? k : n - 1 - k;     /* the corners the other way round */
            if (le16(s + 24 + 6 * k) >= nv && k < le16(s + 20))
                return 0;
            if (MIRRORED && k >= n)
                break;
            n2_put_u32(p + 0x1c + 12 * to, le16(s + 24 + 6 * k));
            n2_put_f32(p + 0x20 + 12 * to, ((int16_t)le16(s + 26 + 6 * k) + 8.0) / 4096.0);
            n2_put_f32(p + 0x24 + 12 * to, ((int16_t)le16(s + 28 + 6 * k) + 8.0) / 4096.0);
        }
    }
    n2_put_u32(0x4b2d90, fa);
    if ((ra = alloc(ROAD_SIZE * (nr + 1))) == 0)         /* one more point closes the loop */
        return 0;
    for (i = 0; i < nr; i++, s += 76) {
        int sp = (int16_t)le16(s + 66);
        p = ra + ROAD_SIZE * i;
        n2_wr(p, s, 12), n2_wr(p + 12, s + 20, 36), n2_wr(p + 0x30, s + 16, 4), n2_wr(p + 0x34, s + 12, 4);
        if (MIRRORED)
            negate(p), mirror_frame(p + 12);
        if (SWAPPED)
            negate(p + 0x34);
        n2_wr(p + 0x38, s + 56, 10);
        if (le16(s + 62) >= nf)
            return 0;
        n2_put_f32(p + 0x48, sp ? sp : 1000.0);
        n2_wr(p + 0x4c, s + 68, 2);
    }
    n2_copy(ra + ROAD_SIZE * nr, ra, ROAD_SIZE);
    p = ra + ROAD_SIZE * (nr - 1);
    for (k = 0; k < 3; k++)
        d[k] = F(n2_f32(p + 4 * k) - n2_f32(ra + 4 * k));
    lap = F(sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + n2_f32(p + 0x30));
    n2_put_f32(ra + ROAD_SIZE * nr + 0x30, lap);
    n2_put_f32(0x4af530, lap);
    n2_put_u32(ROAD_BASE, ra);
    if ((oa = alloc(56 * no)) == 0)
        return 0;
    for (i = 0; i < no; i++, s += 56) {                  /* the two u16 at the end swap */
        n2_wr(oa + 56 * i, s, 52);
        if (MIRRORED)                                    /* only the place: the original leaves the rotation as it is */
            negate(oa + 56 * i);
        n2_wr(oa + 56 * i + 52, s + 54, 2), n2_wr(oa + 56 * i + 54, s + 52, 2);
    }
    n2_put_u32(0x4b2e6c, oa);
    s += 2u * ns;
    for (i = 0; rs && i < nr; i++)
        n2_wr(ra + ROAD_SIZE * i + 0x64, s + 2 * i, 2);
    if (rs)
        n2_copy(ra + ROAD_SIZE * nr + 0x64, ra + 0x64, 2);
    road_radius();
    for (i = 0; i < nv; i++) {                           /* 0x430cc0: road point and lane of every vertex */
        float x, y, z;
        p = va + 20 * i;
        x = (float)n2_f32(p), y = (float)n2_f32(p + 4), z = (float)n2_f32(p + 8);
        hint = n2_road_segment(x, y, z, hint);
        n2_put_i16(p + 16, (int16_t)hint);
        n2_put_i16(p + 18, (int16_t)n2_road_lane(x, y, z, hint));
    }
    return lane_lists(ra, (int)nr, fa, va);
}

static void load_pits(char *text)                        /* 0x43033b */
{
    static const uint32_t edge[3] = {0x4b2d9c, 0x4b2da0, 0x4b2da4},
                          mark[6] = {0x4b2d50, 0x4b2d58, 0x4b2d5c, 0x4b2d60, 0x4b2d64, 0x4b2d68};
    char *l, *t;
    int i;
    n2_put_f32(edge[1], 0.0);
    while ((l = n2_text_line(&text)) != NULL && strcmp(l, "#TANK"))
        ;
    if (!l)
        return;
    for (l = n2_text_line(&text), i = 0; l && i < 3 && (t = token(&l)) != NULL; i++) {
        uint32_t to = edge[MIRRORED ? 2 - i : i];
        n2_put_f32(to, parse_float(t));
        if (MIRRORED)
            negate(to);
    }
    for (l = n2_text_line(&text), i = 0; l && i < 6 && (t = token(&l)) != NULL; i++)
        n2_put_f32(mark[i], parse_float(t));
}

static void load_tunnels(char *text)                     /* 0x4302c9 */
{
    char *l, *t, *rest;
    int a, b, n = n2_i32(ROAD_COUNT);
    while ((l = n2_text_line(&text)) != NULL && strcmp(l, "#TUNN"))
        ;
    while (l && (l = n2_text_line(&text)) != NULL && *l != '#') {
        rest = l;
        if ((t = token(&rest)) == NULL)
            return;
        a = n2_ftol(parse_float(t));
        if ((t = token(&rest)) == NULL || (b = n2_ftol(parse_float(t))) < a)
            return;
        for (; a < b; a++)
            if (a >= 0 && a <= n)
                n2_put_i16(n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)a + 0x66, 1);
    }
}

static void load_surfaces(char *text)                    /* 0x430071 */
{
    static const double dflt[6] = {0.0, 6.0, 2.2, 0.0, 1.0, 0.0};
    char *l, *t;
    unsigned i, k;
    for (i = 0; i < 64; i++)
        for (k = 0; k < 6; k++)
            n2_put_f32(0x4d4050u + 24 * i + 4 * k, dflt[k]);
    while (text && (l = n2_text_line(&text)) != NULL) {
        int h;
        if ((t = token(&l)) == NULL || (h = n2_texture_handle(t)) < 0)
            continue;
        for (k = 0; k < 6 && (t = token(&l)) != NULL; k++)
            n2_put_f32(0x4d4050u + 24u * (uint32_t)h + 4 * k, parse_float(t));
    }
    for (i = 0; i < 64 && n2_u32(0x485724); i++)         /* rain, snow */
        n2_put_f32(0x4d4050u + 24 * i, 0.0), n2_put_f32(0x4d4054u + 24 * i, 12.0), n2_put_f32(0x4d4058u + 24 * i, 0.0);
}

/* ---- meshes ---- */
typedef struct { int v; float u, t; } corner;
typedef struct { int fl, n, tex, color; float a, b; corner c[4]; } poly;

/* 0x42cce0: corner 2 lies off the plane of the other three */
static int bent(const float (*V)[3], const corner *c0, const corner *c1, const corner *c2, const corner *c3)
{
    const float *p = V[c0->v];
    double e1[3], e2[3], e3[3], l1, l3, eps, nx, ny, nz, ln;
    int k;
    for (k = 0; k < 3; k++) {
        e1[k] = F((double)V[c1->v][k] - p[k]);
        e2[k] = F((double)V[c2->v][k] - p[k]);
        e3[k] = F((double)V[c3->v][k] - p[k]);
    }
    l1 = F(sqrt((e1[0] * e1[0] + e1[1] * e1[1]) + e1[2] * e1[2]));
    l3 = F(sqrt((e3[0] * e3[0] + e3[1] * e3[1]) + e3[2] * e3[2]));
    eps = F((l1 >= l3 ? l3 : l1) * 0.002);
    nx = F(e3[2] * e1[1] - e3[1] * e1[2]);
    ny = F(e3[0] * e1[2] - e3[2] * e1[0]);
    nz = F(e3[1] * e1[0] - e3[0] * e1[1]);
    ln = F(sqrt((nx * nx + ny * ny) + nz * nz));
    return fabs(F((n2_div(nx, ln) * e2[0] + n2_div(ny, ln) * e2[1]) + n2_div(nz, ln) * e2[2])) > eps;
}

static poly *quad(poly *o, const poly *base, const float (*V)[3], const corner *a, const corner *b, const corner *c, const corner *d)
{
    *o = *base;
    o->c[0] = *a, o->c[1] = *b, o->c[2] = *c;
    if (bent(V, a, b, c, d)) {
        o->n = 3;
        o[1] = *o;
        o[1].c[1] = *c, o[1].c[2] = *d;
        return o + 2;
    }
    o->n = 4;
    o->c[3] = *d;
    return o + 1;
}

/* 0x42cfe0: an OIF file as mesh type t. paint replaces the texture called own. */
static int load_mesh(const char *path, char mark, int t, const char *own, const char *paint)
{
    size_t size;
    uint8_t *b = n2_load_file(path, &size);
    const uint8_t *s, *names;
    unsigned nv, np, nt, i, j;
    int flip = mark == '&' && SWAPPED, chrome_on = n2_i32(0x4b2dbc + 0) != 0, car_paint = n2_i32(0x499170) != 0, ok = 0, handle[64];
    uint32_t e = N2_MESHES + 28u * (uint32_t)t, va, pa, p;
    double r = 0, mx = 0;
    float (*V)[3] = NULL;
    poly *q = NULL, *end;
    if (!b)
        return 0;
    if (size < 36 || memcmp(b, "FORM", 4) || memcmp(b + 8, "3DOBHEAD", 8))
        goto out;
    nv = be16(b + 22), np = be16(b + 24), nt = be16(b + 26);
    if (size < 44u + 16u * nv + 88u * np + (nt ? 8u + 32u * nt : 0) || nt > 64)
        goto out;
    names = b + 44 + 16 * nv + 88 * np + 8;
    V = malloc(sizeof *V * (nv + 1)), q = malloc(sizeof *q * (np * 10 + 1));
    if (!V || !q)
        goto out;
    for (i = 0, s = b + 36; i < nv; i++, s += 16) {
        double d;
        for (j = 0; j < 3; j++)
            V[i][j] = bef(s + 4 + 4 * j);
        if (flip)
            V[i][0] = -V[i][0];
        if (V[i][0] > mx)
            mx = V[i][0];
        d = F(sqrt(((double)V[i][0] * V[i][0] + (double)V[i][1] * V[i][1]) + (double)V[i][2] * V[i][2]));
        if (d > r)
            r = d;
    }
    for (i = 0, s += 8, end = q; i < np; i++, s += 88) {
        poly base;
        corner c[10];
        int n = (int16_t)be16(s + 2), k, rem;
        base.fl = (int)be16(s);
        base.fl = mark == '%' && !chrome_on && base.fl & 0x100 ? base.fl | 0x80 : base.fl & ~0x80;
        base.fl &= 0xfdfe;
        n = n > 10 ? 10 : n;
        base.n = n;
        base.color = (int)be16(s + 4), base.tex = (int)be16(s + 6);
        base.a = (float)((int16_t)be16(s + 8) / 255.0), base.b = (float)((int16_t)be16(s + 10) / 255.0);
        if (base.fl & 0x800 && chrome_on)
            base.a = 1, base.b = 0;
        else if (mark == '%')
            base.a = 0;
        for (k = 0; k < n; k++) {
            corner *o = &c[flip ? n - 1 - k : k];
            o->v = (int)be16(s + 16 + 6 * k);
            o->u = (float)(((int16_t)be16(s + 18 + 6 * k) + 8.0) / 4096.0);
            o->t = (float)(((int16_t)be16(s + 20 + 6 * k) + 8.0) / 4096.0);
            if (o->v >= (int)nv)
                goto out;
        }
        memset(base.c, 0, sizeof base.c);
        if (n < 4) {
            *end = base;
            for (k = 0; k < n; k++)
                end->c[k] = c[k];
            end++;
            continue;
        }
        end = quad(end, &base, V, c, c + 1, c + 2, c + 3);
        for (k = 3, rem = n - 4; rem > 0;)
            if (rem < 2) {
                *end = base;
                end->n = 3, end->c[0] = c[0], end->c[1] = c[k], end->c[2] = c[k + 1];
                end++, k++, rem--;
            } else {
                end = quad(end, &base, V, c, c + k, c + k + 1, c + k + 2);
                k += 2, rem -= 2;
            }
    }
    for (i = 0; i < nt; i++) {                           /* texture index -> handle, CHROME -> -2 */
        char n[33];
        memcpy(n, names + 32 * i, 32), n[32] = 0;
        handle[i] = same(n, "CHROME") ? -2 : texture_add(paint && same(n, own) ? paint : n);
    }
    if ((va = alloc(36 * nv)) == 0 || (pa = alloc((uint32_t)(0x4c * (end - q)))) == 0)
        goto out;
    for (i = 0, p = va, s = b + 36; i < nv; i++, p += 36, s += 16) {
        n2_put_i16(p, (int16_t)be16(s));
        for (j = 0; j < 3; j++)
            n2_put_f32(p + 4 + 4 * j, V[i][j]);
        n2_put_f32(p + 0x20, 1.0);
    }
    for (p = pa, i = 0; q + i < end; i++, p += 0x4c) {
        poly *y = q + i;
        if (nt) {
            y->fl &= 0xffbb;
            if (y->fl & 0x30) {
                int x = (int16_t)y->tex, h = x < (int)nt ? handle[x < 0 ? x + (int)nt : x] : -1;
                if (h >= 0)
                    y->tex = h;
                else if (h == -2) {
                    y->color = 0x987, y->tex = 0xffff;
                    if (car_paint)
                        y->fl = 0x780, y->a = 0.3f, y->b = 0.2f;
                    else
                        y->fl = 0x380, y->a = 0, y->b = 1;
                } else
                    y->fl &= ~0x30;
            }
        }
        n2_put_i16(p, (int16_t)y->fl), n2_put_i16(p + 2, (int16_t)y->n);
        n2_put_i16(p + 4, (int16_t)y->tex), n2_put_i16(p + 6, (int16_t)y->color);
        n2_put_f32(p + 8, y->a), n2_put_f32(p + 12, y->b);
        for (j = 0; j < 4 && (int)j < y->n; j++) {
            n2_put_u32(p + 0x1c + 12 * j, (uint32_t)y->c[j].v);
            n2_put_f32(p + 0x20 + 12 * j, y->c[j].u), n2_put_f32(p + 0x24 + 12 * j, y->c[j].t);
        }
    }
    n2_put_u32(e, nv), n2_put_u32(e + 4, (uint32_t)(end - q));
    n2_put_f32(e + 8, r), n2_put_f32(e + 12, mx);
    n2_put_u32(e + 16, va), n2_put_u32(e + 20, pa);
    n2_put_i16(e + 24, mark == '%'), n2_put_i16(e + 26, mark == '&');
    n2_mesh_normals(va, (int)nv, pa, (int)(end - q));
    ok = 1;
out:
    free(V), free(q), free(b);
    return ok;
}

static void mark_paint(int t, int h)                     /* 0x40efd0 */
{
    uint32_t e = N2_MESHES + 28u * (uint32_t)t, p = n2_u32(e + 0x14);
    int n = n2_i32(e + 4);
    for (; n > 0; n--, p += 0x4c) {
        unsigned fl = n2_u16(p);
        if (fl & 0x100 && (n2_i16(p + 4) == h || (!(fl & 0x20) && h == -1)))
            n2_put_i16(p, (int16_t)(fl | 0x200));
    }
}

/* 0x42fa70..0x42ffc9: sky ball and the effect meshes, then the next type is free for the cars */
static int effect_objects(const char *track, int t)
{
    static const struct { uint32_t g; const char *name; } obj[9] = {
        {0x4b2e68, NULL}, {0x4b2fa0, "oelfleck"}, {0x4b2dc0, "nagfleck"}, {0x4b2dc8, "shot"}, {0x4af534, "rakete1"},
        {0x4af540, "Mine1"}, {0x4b2db0, "Granate1"}, {0x4b2e74, "Brutz"}, {0x4b2ddc, "Flame"}};
    char path[128];
    int i;
    snprintf(path, sizeof path, "%s\\Objects\\SkyBall.OIF", track);
    n2_put_u32(0x4b2f98, (uint32_t)t);
    if (!load_mesh(path, 0, t++, NULL, NULL))
        return 0;
    for (i = 0; i < 9; i++) {
        snprintf(path, sizeof path, "Div\\Objects\\%s.OIF", obj[i].name ? obj[i].name : n2_u32(0x4e1ca8) ? "carshdw2" : "car_shdw");
        n2_put_u32(obj[i].g, (uint32_t)t);
        if (!load_mesh(path, 0, t++, NULL, NULL))
            return 0;
    }
    n2_put_u32(0x4b2fa8, (uint32_t)t);
    for (i = 1; i <= 8; i++) {
        snprintf(path, sizeof path, "Div\\Objects\\Zahlen\\%d.OIF", i);
        if (!load_mesh(path, '%', t, NULL, NULL))
            return 0;
        mark_paint(t++, -1);
    }
    n2_put_u32(0x4b2dc4, (uint32_t)t);
    if (!load_mesh("Div\\Objects\\bcoll.OIF", 0, t++, NULL, NULL))
        return 0;
    n2_put_u32(N2_NEXT_TYPE, (uint32_t)t);
    return 1;
}

int n2_build_track(const char *track, const char *level)
{
    char path[160], *copy;
    size_t n;
    uint8_t *b;
    int i, count, ok;
    snprintf(path, sizeof path, "%s\\%s.TXI", track, level);
    if ((b = n2_load_file(path, &n)) == NULL)
        return 0;
    for (count = 0; (size_t)count * 32 + 32 <= n && count < 64 && b[32 * count]; count++) {
        char name[32];
        for (i = 0; i < 31 && b[32 * count + i]; i++)
            name[i] = (char)up(b[32 * count + i]);
        name[i] = 0;
        put_text(TEX_NAMES + 32u * (uint32_t)count, name, 32);
    }
    free(b);
    n2_put_u32(TEX_COUNT, (uint32_t)count);
    level_conditions();
    snprintf(path, sizeof path, "%s\\%s.LVL", track, level);
    if ((b = n2_load_file(path, &n)) == NULL)
        return 0;
    ok = load_level(b, n);
    free(b);
    if (!ok)
        return 0;
    snprintf(path, sizeof path, "%s\\%s.TXT", track, level);
    if ((b = n2_load_file(path, &n)) != NULL) {
        if ((copy = malloc(n + 1)) != NULL) {            /* reading cuts the text up */
            memcpy(copy, b, n + 1);
            load_pits(copy);
            free(copy);
        }
        load_tunnels((char *)b);
        free(b);
    }
    snprintf(path, sizeof path, "%s\\TXExtra.txt", track);
    b = n2_load_file(path, &n);
    load_surfaces((char *)b);
    free(b);
    for (i = 0; i < 2 * count; i++) {                    /* REIFEN comes from Div, the others from the track */
        char name[32];
        n2_text(TEX_NAMES + 32u * (uint32_t)(i % count), name, sizeof name);
        if (same(name, "REIFEN") != (i >= count))
            continue;
        snprintf(path, sizeof path, "%s\\Textures\\256col\\%s.TGA", i >= count ? "Div" : track, name);
        if (!texture_8bit(path, i % count))
            return 0;
    }
    snprintf(path, sizeof path, "%s\\%s.OBI", track, level);
    if ((b = n2_load_file(path, &n)) == NULL)
        return 0;
    for (count = 0; (size_t)count * 32 + 32 <= n && b[32 * count]; count++) {
        char name[33], mark;
        memcpy(name, b + 32 * count, 32), name[32] = 0;
        mark = name[0] == '%' || name[0] == '&' ? name[0] : 0;
        snprintf(path, sizeof path, "%s\\Objects\\%s.OIF", track, name + (mark != 0));
        load_mesh(path, mark, count, NULL, NULL);
    }
    free(b);
    return effect_objects(track, count);
}

/* ---- cars ---- */
static int put_floats(uint32_t base, const char *offs, char **l)         /* offs: hex offsets, kind letter behind */
{
    char *t, *e;
    while (*offs) {
        uint32_t a = base + (uint32_t)strtoul(offs, &e, 16);
        if ((t = token(l)) == NULL)
            return 0;
        if (*e == 's')
            put_text(a, t, (unsigned)strlen(t) + 1);
        else if (*e == 'i')
            n2_put_u32(a, (uint32_t)n2_ftol(parse_float(t)));
        else if (*e == 'h')
            n2_put_i16(a, (int16_t)n2_ftol(parse_float(t)));
        else
            n2_put_f32(a, parse_float(t));
        for (offs = e + (*e == 's' || *e == 'i' || *e == 'h'); *offs == ' '; offs++)
            ;
    }
    return 1;
}

static int car_type(uint32_t base, char *text)           /* 0x42e295..0x42e88f */
{
    static const struct { const char *name, *offs; } sect[] = {
        {"REIF", "8c 90 94 98 9c b0s a0 a4 a8 ac"}, {"GRIP", "124 128 130 12c 134 138"},
        {"LITS", "1b8 1bc 1c0 1c4 1c8 1cc"}, {"BREM", "1d0 1d4"}, {"SOUN", "1d8"},
        {"VCAM", "1dc 1e0 1ec 1f0 1e4 1e8"}, {"KLAS", "1f4i"}, {"REFU", "1fah 1f8h 1fch"}};
    char *l = n2_text_line(&text), *t, sec[8];
    unsigned k, n;
    if (!l || *l++ != '!')
        return 0;
    for (k = 0; k < 2; k++) {
        if ((t = token(&l)) == NULL)
            return 0;
        put_text(base + 12 * k, t, (unsigned)strlen(t) + 1);
    }
    n2_put_i16(base + 0x1f8, 100), n2_put_i16(base + 0x1fa, 10), n2_put_i16(base + 0x1fc, 10);
    while ((l = n2_text_line(&text)) != NULL) {
        if (*l != '#' || strlen(l) != 5)
            return 0;
        memcpy(sec, l + 1, 5);
        if ((l = n2_text_line(&text)) == NULL)
            return 1;
        if (!strcmp(sec, "TEXT")) {                      /* paint textures */
            n2_put_u32(base + 0x13c, 0);
            for (n = 0; n < 10 && (t = token(&l)) != NULL;) {
                put_text(base + 0x140 + 12 * n, t, (unsigned)strlen(t) + 1);
                n2_put_u32(base + 0x13c, ++n);
            }
            if (!n)
                return 0;
        } else if (!strcmp(sec, "NMKU")) {               /* torque curve */
            for (k = 0; k < 16; k++)
                n2_put_u32(base + 0xbc + 4 * k, 0);
            for (k = 0; k < 16 && (t = token(&l)) != NULL; k++)
                n2_put_f32(base + 0xbc + 4 * k, parse_float(t));
        } else if (!strcmp(sec, "GETR")) {               /* max rpm, gears, gears + 2 ratios */
            int g;
            if ((t = token(&l)) == NULL)
                return 0;
            n2_put_f32(base + 0x11c, parse_float(t));
            if ((t = token(&l)) == NULL)
                return 0;
            g = n2_ftol(parse_float(t));
            n2_put_u32(base + 0x120, (uint32_t)g);
            if (g > 6)
                return 0;
            for (k = 0; (int)k < g + 2; k++) {
                if ((t = token(&l)) == NULL)
                    return 0;
                n2_put_f32(base + 0xfc + 4 * k, parse_float(t));
            }
        } else {
            for (k = 0; k < sizeof sect / sizeof *sect && strcmp(sect[k].name, sec); k++)
                ;
            if (k == sizeof sect / sizeof *sect || !put_floats(base, sect[k].offs, &l))
                return 0;
        }
    }
    return 1;
}

int n2_load_car_types(const char *const *folder, int n)  /* 0x42e1bd; folders in order of name */
{
    char path[160];
    int i, count = 0;
    for (i = 0; i < n && count < 64; i++) {
        uint8_t *b;
        int ok;
        snprintf(path, sizeof path, "Autos\\%s\\%s.txt", folder[i], folder[i]);
        if ((b = n2_load_file(path, NULL)) == NULL)
            continue;
        ok = car_type(N2_CAR_TYPES + 512u * (uint32_t)count, (char *)b);
        free(b);
        n2_put_u32(0x4d3e08, (uint32_t)++count);
        if (!ok)
            break;
    }
    return count;
}

/* ---- car set-up (tools/cars.py) ---- */
static const float tune[12] = {1.0f, 1.08f, 1.12f, 1.16f, 1.18f, 1.2f, 1.0f, 1.2f, 1.3f, 1.4f, 1.45f, 1.5f};
#define OPTION(b) (n2_u32(0x4d3e3c) & (b))

static double tuned(uint32_t a, int from) { int k = n2_i16(a); return tune[from + (k < 0 ? 0 : k > 5 ? 5 : k)]; }

void n2_startup_drivers(void)                            /* WinMain 0x449e04..0x44a022 */
{
    char name[64];
    uint32_t a, c, j;
    for (a = 0x4c5b10; a < 0x4d4048; a += 4)
        n2_put_u32(a, 0);
    for (c = 0; c < 8; c++) {
        uint32_t d = N2_DRIVERS + 372 * c;
        for (j = 0; j < 22; j++)
            n2_put_i16(d + 0x96 + 8 * j, -1), n2_put_i16(d + 0x9c + 8 * j, -1);
        n2_text(n2_u32(0x46e428 + 4 * c), name, 30);
        put_text(d + 0x38, name, (unsigned)strlen(name) + 1);
        n2_put_i16(d + 0x92, (int16_t)(c + 1));
    }
    n2_put_u8(N2_DRIVERS + 0x38, 0);
    n2_put_i16(0x4d3e50, 100);
    n2_put_u32(0x4d3e48, 0x42f00000);
}

static int car_mesh(const char *code, char mark, const char *name, int t, const char *sub, const char *paint)
{
    char path[160];
    snprintf(path, sizeof path, "Autos\\%s\\Objects\\%s%s%s.OIF", code, sub, *sub ? "\\" : "", name);
    return load_mesh(path, mark, t, name, paint);
}

int n2_add_car(int driver)                               /* 0x424c50 */
{
    uint32_t D = N2_DRIVERS + 372u * (uint32_t)driver, T, C, k;
    char name[13], code[13], paint[13], tyre[13];
    int ti, i, types = n2_i32(0x4d3e08), car = n2_i32(CAR_COUNT), pk, nt, ok, body, ld1, ld2, box;
    n2_text(D, name, sizeof name);
    for (ti = types - 1; ti > 0; ti--) {                 /* 0x4480d0: the first with this code, else 0 */
        n2_text(N2_CAR_TYPES + 512u * (uint32_t)ti, code, sizeof code);
        if (same(code, name))
            break;
    }
    T = N2_CAR_TYPES + 512u * (uint32_t)ti;
    pk = n2_i32(D + 0xc);
    if (pk >= n2_i32(T + 0x13c))
        pk = n2_i32(T + 0x13c) - 1;
    n2_put_u32(CAR_COUNT, (uint32_t)car + 1);
    C = CARS + CAR_SIZE * (uint32_t)car;
    for (k = 0; k < CAR_SIZE; k += 4)
        n2_put_u32(C + k, 0);
    n2_put_u32(C, (uint32_t)car);
    n2_put_i16(C + 0x5c, (int16_t)ti);
    n2_put_u32(C + 0x3f8, (uint32_t)driver);
    for (k = 0x734; k <= 0x754; k += 4)
        n2_put_u32(C + k, 0xffffffffu);
    n2_put_u32(D + 0x158, 0), n2_put_u32(D + 0x15c, 0), n2_put_i16(D + 0x160, 0);
    n2_put_f32(C + 0x4dc, 1.0);
    for (k = 0; k < 8; k++)
        n2_put_i16(C + 0x4b4 + 2 * k, (int16_t)((n2_rand() & 7) - 3));
    n2_put_u32(C + 0x4a4, 0xffffffffu);
    n2_put_i16(C + 0x4c4, -1);
    n2_put_f32(C + 0x4cc, (n2_rand() & 0x1f) * 0.1);

    n2_text(T, code, sizeof code);
    n2_text(T + 0x140 + 12u * (uint32_t)pk, paint, sizeof paint);
    n2_text(T + 0xb0, tyre, sizeof tyre);
    nt = body = n2_i32(N2_NEXT_TYPE);
    if (OPTION(0x20)) {
        n2_put_u32(0x499170, 1);
        ok = car_mesh(code, '%', code, nt, "hidt", paint);
        n2_put_u32(0x499170, 0);
    } else
        ok = car_mesh(code, '%', code, nt, "norm", paint);
    if (!ok)
        return -1;
    mark_paint(nt++, n2_texture_handle(paint));
    ld1 = ld2 = body;
    if (car_mesh(code, '%', code, nt, "ldt1", paint)) {
        ld1 = ld2 = nt;
        mark_paint(nt++, n2_texture_handle(paint));
        if (car_mesh(code, 0, code, nt, "ldt2", paint))
            ld2 = nt++;
    }
    box = ld2;
    if (car_mesh(code, 0, "colli", nt, "", NULL))
        box = nt++;
    n2_put_i16(C + 0x5e, (int16_t)body), n2_put_i16(C + 0x60, (int16_t)ld1), n2_put_i16(C + 0x62, (int16_t)ld2);
    n2_put_i16(C + 0x6a, (int16_t)box);
    n2_put_i16(C + 0x64, (int16_t)nt), n2_put_i16(C + 0x68, (int16_t)nt);
    if (!car_mesh(code, 0, tyre, nt++, "hidt", NULL))
        return -1;
    n2_put_i16(C + 0x66, (int16_t)nt);
    if (!car_mesh(code, 0, tyre, nt++, "norm", NULL))
        return -1;
    if (car_mesh(code, 0, tyre, nt, "ldt1", NULL))
        n2_put_i16(C + 0x68, (int16_t)nt++);
    n2_put_u32(N2_NEXT_TYPE, (uint32_t)nt);

    for (k = 0; k < 9; k++)                              /* orientation, flags, tuning 0x4251be..0x425390 */
        n2_put_f32(C + 0xf0 + 4 * k, k % 4 ? 0.0 : 1.0);
    n2_put_u32(C + 0xa8, 0x40000);
    n2_put_i16(C + 0x270, n2_i16(D + 0x56));
    n2_put_u32(C + 0x24c, n2_u32(T + 0x134));
    n2_put_f32(C + 0x188, (n2_f32(T + 0x128) * n2_f32(0x4ab848)) / tuned(D + 0x50, 6));
    n2_put_f32(C + 0x264, n2_f32(T + 0x1d0) * tuned(D + 0x4c, 0));
    n2_put_f32(C + 0x254, n2_f32(T + 0x12c) * tuned(D + 0x4c, 0));
    n2_put_f32(C + 0x258, n2_f32(T + 0x130) * tuned(D + 0x4c, 0));
    n2_put_f32(C + 0x268, tuned(D + 0x4e, 0) * n2_f32(T + 0x1d4));
    n2_put_i16(C + 0x222, n2_i16(T + 0x120));
    n2_put_u32(C + 0x23c, n2_u32(T + 0x11c));
    n2_put_f32(C + 0x224, 1000.0);
    n2_put_f32(C + 0x1a8, 1.0);
    for (k = 0; k < 12; k++)
        n2_put_f32(C + 0x514 + 4 * k, n2_i16(D + 0x62 + 2 * k) * 0.01);
    n2_put_f32(C + 0x90, 1.0), n2_put_f32(C + 0x94, 1.0);
    n2_car_constants(car);
    i = n2_i32(ROAD_COUNT) - 4;
    n2_grid_place(C, i);
    return car;
}

void n2_car_constants(int car)                           /* 0x4253c0 */
{
    uint32_t C = CARS + CAR_SIZE * (uint32_t)car, D = N2_DRIVERS + 372u * (uint32_t)car;
    uint32_t T = N2_CAR_TYPES + 512u * (uint32_t)n2_i16(C + 0x5c), e = N2_MESHES + 28u * (uint32_t)n2_i16(C + 0x5e);
    uint32_t va = n2_u32(e + 0x10), j;
    double S1 = n2_f32(C + 0x90), lo[3] = {0}, hi[3] = {0}, k, q, mx = 0;
    int nv = n2_i32(e), i, a;
#define PUT(o, v) n2_put_f32(C + (o), v)
    for (i = 0; i < nv; i++)
        for (a = 0; a < 3; a++) {
            double p = F(n2_f32(va + 36u * (uint32_t)i + 4 + 4u * (uint32_t)a) * S1);
            if (!i || p < lo[a])
                lo[a] = p;
            if (!i || p > hi[a])
                hi[a] = p;
        }
    for (j = 0; j < 8; j++) {                            /* box corners: (x1 z1) (x1 z0) (x0 z0) (x0 z1), low then high */
        PUT(0x378 + 12 * j, j % 4 < 2 ? hi[0] : lo[0]);
        PUT(0x37c + 12 * j, j < 4 ? lo[1] : hi[1]);
        PUT(0x380 + 12 * j, j % 4 == 0 || j % 4 == 3 ? hi[2] : lo[2]);
    }
    PUT(0x6c, hi[0]), PUT(0x70, lo[2]), PUT(0x74, hi[2]);
    PUT(0x450, lo[0]), PUT(0x454, 0.0), PUT(0x458, hi[2]), PUT(0x45c, hi[0]), PUT(0x460, 0.0), PUT(0x464, hi[2]);
    PUT(0x468, lo[0]), PUT(0x46c, 0.0), PUT(0x470, lo[2]), PUT(0x474, hi[0]), PUT(0x478, 0.0), PUT(0x47c, lo[2]);
    PUT(0x480, lo[0]), PUT(0x484, hi[1]), PUT(0x488, -4.0), PUT(0x48c, hi[0]), PUT(0x490, hi[1]), PUT(0x494, -4.0);
    PUT(0x2b4, n2_f32(e + 8) * S1);
    PUT(0x26c, n2_f32(T + 0x1d8) * S1);
    PUT(0x13c, 0.0), PUT(0x138, n2_f32(T + 0x8c) * S1), PUT(0x140, n2_f32(T + 0x94) * S1);
    PUT(0x148, 0.0), PUT(0x144, n2_f32(T + 0x90) * S1), PUT(0x14c, n2_f32(T + 0x98) * S1);
    PUT(0x168, n2_f32(T + 0xa0) * S1), PUT(0x16c, n2_f32(T + 0xa4) * S1);
    PUT(0x180, n2_f32(T + 0xa8) * F(F(n2_i16(D + 0x58) * 0.4) + 1.0));
    PUT(0x150, n2_f32(T + 0xac) * F(F(n2_i16(D + 0x58) * 0.25) + 1.0));
    if (n2_i32(0x4c5b04) == 0)
        PUT(0x78, n2_f32(T + 0x1dc) * S1), PUT(0x7c, n2_f32(T + 0x1e0) * S1);
    else
        PUT(0x78, -82.0), PUT(0x7c, 34.0);
    PUT(0x88, n2_f32(T + 0x1ec) * S1), PUT(0x8c, n2_f32(T + 0x1f0) * S1);
    PUT(0x80, n2_f32(T + 0x1e4) * S1), PUT(0x84, n2_f32(T + 0x1e8) * S1);
    PUT(0x18c, n2_f32(T + 0x9c) * S1), PUT(0x170, n2_f32(T + 0x138) * S1);
    k = F(F(n2_i16(D + 0x5a) * 0.125) + 1.0);
    for (j = 0; j < 8; j++)
        PUT(0x200 + 4 * j, n2_f32(T + 0xfc + 4 * j) / k);
    k = F(tuned(D + 0x4a, 0) * S1);
    q = F(n2_i16(T + (OPTION(0x80000) ? 0x1fa : 0x1f8)) * 0.01);
    for (j = 0; j < 16; j++) {
        double v = F((q * k) * n2_f32(T + 0xbc + 4 * j));
        PUT(0x1c0 + 4 * j, v);
        if (v > mx)
            mx = v;
    }
    PUT(0x25c, mx * 1.5);
    PUT(0x260, 2.0 * (20160.0 / (mx + 50.0)));
    k = F(tuned(D + 0x4c, 0) * n2_f32(0x4ab848));
    if (OPTION(0x80000))
        k = F(F(n2_i16(T + 0x1fc) * 0.01) * k);
    k = F(n2_f32(T + 0x124) * k);
    PUT(0x184, (n2_u32(0x485724) != 0) != (n2_i16(D + 0x5c) != 0) ? k * 0.7 : k);   /* tyres for the other weather */
    PUT(0x404, sqrt(n2_f32(C + 0x184)));
#undef PUT
}
