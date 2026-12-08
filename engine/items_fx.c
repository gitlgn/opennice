/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - object pools of the frame tail (spin objects, markers, sound
 * points) and the segment-against-mesh test; C port of tools/items_fxpool.py.
 */
#include <math.h>
#include "items_fx.h"

#define G_NET_HOST    0x4c5b00u
#define G_NET_STAMP   0x4d4048u
#define NET_TEMPLATE  0x46e388u
#define NET_SEND      0x44c060u

#define G_SPIN_COUNT  0x4a3a80u
#define G_SPIN        0x49ca90u
#define SPIN_SIZE     0x38u
#define SPIN_MAX      8
#define G_MARK_COUNT  0x49ca8cu
#define G_MARK        0x49c710u
#define MARK_SIZE     0x14u
#define MARK_MAX      6
#define G_BOOM_COUNT  0x49930cu
#define G_BOOM        0x49c788u
#define BOOM_SIZE     0x18u
#define BOOM_MAX      32
#define G_SND_PITCH   0x4c3188u

#define SND_SLOT      0x452580u
#define SND_POS       0x452b70u
#define SND_RANGE     0x4527b0u
#define SND_PITCH     0x452800u
#define REPLAY_SND    0x43b610u

#define OBJ_VBUF      0x485710u
#define MESHES        0x4af548u
#define POLY_SIZE     0x4cu
#define G_SOLVE       0x4a7290u

static uint32_t fbits(double x)
{
    float f = (float)x;
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* first slot of a pool whose state i16 is >= 0 is taken; -1 when none is free */
static int free_slot(uint32_t base, uint32_t size, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (n2_i16(base + size * (uint32_t)i) < 0)
            return i;
    return -1;
}

/* network packet of the original: 16 words, the first two are never written.
 * Hook: the pointer goes to the game's sender. Test build: the pointer cannot
 * be passed as 32 bits, so the words are logged as two pseudo calls first. */
static void net_send(const uint32_t w[16])
{
#ifdef N2_TEST
    uint32_t z = 0;
    n2_fx(0xfffff001u, 7, w + 2);
    n2_fx(0xfffff002u, 7, w + 9);
    n2_fx(NET_SEND, 1, &z);
#else
    uint32_t p = (uint32_t)(uintptr_t)w;
    n2_fx(NET_SEND, 1, &p);
#endif
}

/* (rand % 200 - 100) as a float times k, stored as float */
static double rnd_unit(double k)
{
    int r = n2_rand() % 200 - 100;
    double v = F((double)r);
    return F(v * k);
}

/* ------------------------------------------------------------ pool A */
N2_API int __cdecl n2_spawn_fx(uint32_t car_ptr)
{
    int i;
    uint32_t o;
    double a, b, c, s, step[9];
    if (n2_i32(G_SPIN_COUNT) >= SPIN_MAX)
        return 0;
    i = free_slot(G_SPIN, SPIN_SIZE, SPIN_MAX);
    if (i < 0)
        return 0;
    o = G_SPIN + SPIN_SIZE * (uint32_t)i;
    n2_put_i16(o, 0);
    n2_put_u32(G_SPIN_COUNT, n2_u32(G_SPIN_COUNT) + 1);
    n2_put_i16(o + 2, n2_i16(car_ptr));
    a = rnd_unit(0.01);
    b = rnd_unit(0.01);
    c = rnd_unit(0.01);
    s = rnd_unit(0.03);
    n2_put_f32(o + 0x2c, a);
    n2_put_f32(o + 0x30, b);
    n2_put_f32(o + 0x34, c);
    n2_put_f32(o + 4, 0.0);
    n2_rot_euler(F(s * a), F(s * b), F(s * c), step);
    {
        int k;
        for (k = 0; k < 9; k++)
            n2_put_f32(o + 8 + 4u * k, step[k]);
    }
    if (n2_u32(G_NET_HOST)) {
        uint32_t w[16];
        memset(w, 0, sizeof w);
        w[2] = 5u | ((uint32_t)(uint16_t)n2_i16(o + 2) << 16);
        w[3] = fbits(a);
        w[4] = fbits(b);
        w[5] = fbits(c);
        n2_rd(o + 8, &w[6], 36);
        w[15] = n2_u32(G_NET_STAMP);
        net_send(w);
    }
    return 1;
}

N2_API void __cdecl n2_fx_frame(void)
{
    uint32_t left = n2_u32(G_SPIN_COUNT);
    double dt;
    int i;
    if (left == 0)
        return;
    dt = n2_f32(0x4d404cu);
    for (i = 0; i < SPIN_MAX; i++) {
        uint32_t o = G_SPIN + SPIN_SIZE * (uint32_t)i;
        double step[9], cur[9], t;
        int k;
        if (n2_i16(o) < 0)
            continue;
        n2_rot_euler(F(n2_f32(o + 0x2c) * dt), F(dt * n2_f32(o + 0x30)), F(n2_f32(o + 0x34) * dt), step);
        for (k = 0; k < 9; k++)
            cur[k] = n2_f32(o + 8 + 4u * k);
        n2_mat_mul(cur, step, step);
        for (k = 0; k < 9; k++)
            n2_put_f32(o + 8 + 4u * k, step[k]);
        t = F(dt + n2_f32(o + 4));
        n2_put_f32(o + 4, t);
        if (!(t < 2.0)) {
            n2_put_i16(o, -1);
            n2_put_u32(G_SPIN_COUNT, n2_u32(G_SPIN_COUNT) - 1);
        }
        left -= 1;
        if (left == 0)
            return;
    }
}

/* ------------------------------------------------------------ pool B */
N2_API void __cdecl n2_spawn_mark(float xf, float yf, float zf, int car, int net)
{
    double x = xf, y = yf, z = zf;
    uint32_t o;
    int i;
    if (n2_i32(G_MARK_COUNT) >= MARK_MAX)
        return;
    i = free_slot(G_MARK, MARK_SIZE, MARK_MAX);
    if (i < 0)
        return;
    o = G_MARK + MARK_SIZE * (uint32_t)i;
    n2_put_u32(G_MARK_COUNT, n2_u32(G_MARK_COUNT) + 1);
    y = F(y - -1.0);
    n2_put_i16(o, 0);
    if (car < 0) {
        n2_put_f32(o + 4, x);
        n2_put_f32(o + 0xc, z);
        n2_put_f32(o + 8, F(y - -1.0));
    } else {
        uint32_t a = CARS + CAR_SIZE * (uint32_t)car;
        n2_put_f32(o + 4, F(x - n2_f32(a + 0xac)));
        n2_put_f32(o + 8, F(y - n2_f32(a + 0xb0)));
        n2_put_f32(o + 0xc, F(z - n2_f32(a + 0xb4)));
    }
    n2_put_i16(o + 2, (int16_t)car);
    n2_put_f32(o + 0x10, 0.0);
    if (n2_u32(G_NET_HOST) && net) {
        uint32_t w[16];
        memset(w, 0, sizeof w);
        w[2] = 4u | ((uint32_t)(uint16_t)car << 16);
        w[3] = fbits(x);
        w[4] = fbits(y);
        w[5] = fbits(z);
        n2_rd(NET_TEMPLATE, &w[6], 36);
        w[15] = n2_u32(G_NET_STAMP);
        net_send(w);
    }
}

N2_API void __cdecl n2_mark_frame(void)
{
    uint32_t n = n2_u32(G_MARK_COUNT), left = n;
    double dt;
    int i;
    if (left == 0)
        return;
    dt = n2_f32(0x4d404cu);
    for (i = 0; i < MARK_MAX; i++) {
        uint32_t o = G_MARK + MARK_SIZE * (uint32_t)i;
        double t;
        if (n2_i16(o) < 0)
            continue;
        t = F(n2_f32(o + 0x10) - dt * -6.0);
        n2_put_f32(o + 0x10, t);
        if (!(t < 10.0)) {
            n2_put_i16(o, -1);
            n -= 1;
        }
        left -= 1;
        if (left == 0)
            break;
    }
    n2_put_u32(G_MARK_COUNT, n);
}

/* ------------------------------------------------------------ pool C */
N2_API void __cdecl n2_spawn_boom(float xf, float yf, float zf, float sizef, int net)
{
    double x = xf, y = yf, z = zf, size = sizef;
    uint32_t o, a[7];
    int i;
    int32_t ch;
    if (n2_i32(G_BOOM_COUNT) >= BOOM_MAX)
        return;
    i = free_slot(G_BOOM, BOOM_SIZE, BOOM_MAX);
    if (i < 0)
        return;
    o = G_BOOM + BOOM_SIZE * (uint32_t)i;
    n2_put_u32(G_BOOM_COUNT, n2_u32(G_BOOM_COUNT) + 1);
    n2_put_i16(o, 0);
    n2_put_f32(o + 0xc, x);
    n2_put_f32(o + 0x10, y);
    n2_put_f32(o + 0x14, z);
    n2_put_f32(o + 4, 0.0);
    n2_put_f32(o + 8, size);
    a[0] = 0xe; a[1] = 0; a[2] = 2;
    ch = (int32_t)n2_fx(SND_SLOT, 3, a);
    if (ch >= 0) {
        uint32_t pitch = fbits(F(n2_f32(G_SND_PITCH) * 2.0));
        a[0] = (uint32_t)ch; a[1] = fbits(x); a[2] = fbits(y); a[3] = fbits(z); a[4] = 0; a[5] = 0; a[6] = 0;
        n2_fx(SND_POS, 7, a);
        a[0] = (uint32_t)ch; a[1] = fbits(60.0);
        n2_fx(SND_RANGE, 2, a);
        a[0] = (uint32_t)ch; a[1] = pitch;
        n2_fx(SND_PITCH, 2, a);
        a[0] = 0xe; a[1] = fbits(x); a[2] = fbits(y); a[3] = fbits(z); a[4] = fbits(60.0); a[5] = pitch;
        n2_fx(REPLAY_SND, 6, a);
    }
    if (n2_u32(G_NET_HOST) && net) {
        uint32_t w[16];
        memset(w, 0, sizeof w);
        w[2] = 3u;
        w[3] = fbits(x);
        w[4] = fbits(y);
        w[5] = fbits(z);
        n2_rd(NET_TEMPLATE, &w[6], 36);
        w[6] = fbits(size);
        w[15] = n2_u32(G_NET_STAMP);
        net_send(w);
    }
}

N2_API void __cdecl n2_boom_frame(void)
{
    uint32_t n = n2_u32(G_BOOM_COUNT), left = n;
    double dt;
    int i;
    if (left == 0)
        return;
    dt = n2_f32(0x4d404cu);
    for (i = 0; i < BOOM_MAX; i++) {
        uint32_t o = G_BOOM + BOOM_SIZE * (uint32_t)i;
        double t;
        if (n2_i16(o) < 0)
            continue;
        t = F(n2_f32(o + 4) - dt * -12.0);
        n2_put_f32(o + 4, t);
        if (!(t < 16.0)) {
            n2_put_i16(o, -1);
            n -= 1;
        }
        left -= 1;
        if (left == 0)
            break;
    }
    n2_put_u32(G_BOOM_COUNT, n);
}

/* ------------------------------------------------------------ mesh_ray */
/* 0x4149f0: Cramer's rule on the 3x4 double matrix at 0x4a7290 */
static int solve3_fx(void)
{
    double g[12], m00, m01, m02, r0, m10, m11, m12, r1, m20, m21, m22, r2;
    double l40, l48, l38, l30, l20, l10, det, l28, l18, l8;
    int k;
    for (k = 0; k < 12; k++)
        g[k] = n2_f64(G_SOLVE + 8u * k);
    m00 = g[0]; m01 = g[1]; m02 = g[2]; r0 = g[3];
    m10 = g[4]; m11 = g[5]; m12 = g[6]; r1 = g[7];
    m20 = g[8]; m21 = g[9]; m22 = g[10]; r2 = g[11];
    l40 = m00 * m11; l48 = m20 * m01; l38 = m10 * m21;
    l30 = m00 * m12; l20 = m10 * m22; l10 = m20 * m02;
    det = (((((m12 * l48) + (m22 * l40)) + (m02 * l38)) - (m21 * l30)) - (m01 * l20)) - (m11 * l10);
    if (det == 0.0)
        return -1;
    l28 = m00 * r1; l18 = m10 * r2; l8 = m20 * r0;
    n2_put_f64(0x4a72f8, (((((((r0 * m11) * m22) + ((r1 * m21) * m02)) + ((r2 * m01) * m12))
                           - ((r0 * m12) * m21)) - ((r1 * m22) * m01)) - ((r2 * m02) * m11)) / det);
    n2_put_f64(0x4a7300, ((((((m12 * l8) + (m22 * l28)) + (m02 * l18)) - (r2 * l30)) - (r0 * l20))
                          - (r1 * l10)) / det);
    n2_put_f64(0x4a72f0, ((((((r1 * l48) + (r2 * l40)) + (r0 * l38)) - (m21 * l28)) - (m01 * l18))
                          - (m11 * l8)) / det);
    return 0;
}

static void poly_vert(uint32_t vbuf, uint32_t q, int i, double v[3])
{
    uint32_t o = vbuf + 48u * n2_u16(q + 0x1cu + 12u * (uint32_t)i);
    v[0] = n2_f32(o + 4);
    v[1] = n2_f32(o + 8);
    v[2] = n2_f32(o + 0xc);
}

int n2_mesh_ray_v(const double a[3], const double b[3], uint32_t out, int typ,
                  const double pos[3], uint32_t mat, double scale)
{
    double d[3], M[9];
    uint32_t rec = MESHES + 28u * (uint32_t)typ, vbuf = n2_u32(OBJ_VBUF);
    uint32_t verts = n2_u32(rec + 0x10), polys = n2_u32(rec + 0x14);
    int nv_all = n2_i32(rec), npolys = n2_i32(rec + 4), k, pi;
    d[0] = b[0] - a[0]; d[1] = b[1] - a[1]; d[2] = b[2] - a[2];
    for (k = 0; k < 9; k++)
        M[k] = n2_f32(mat + 4u * (uint32_t)k);
    k = 0;
    do {                                                   /* do-while in the original */
        uint32_t v = verts + 36u * (uint32_t)k, o = vbuf + 48u * (uint32_t)k;
        double sx = F(n2_f32(v + 4) * scale), sy = F(n2_f32(v + 8) * scale), sz = F(n2_f32(v + 0xc) * scale);
        double y = F((((sy * M[4]) + (sz * M[5])) + (sx * M[3])) + pos[1]);
        double x, z;
        n2_put_f32(o + 8, y);
        x = F((((sz * M[2]) + (sy * M[1])) + (M[0] * sx)) + pos[0]);
        z = F((((sz * M[8]) + (sx * M[6])) + (sy * M[7])) + pos[2]);
        n2_put_f32(o + 4, x);
        n2_put_f32(o + 0xc, z);
        k++;
    } while (k < nv_all);
    pi = 0;
    do {
        uint32_t q = polys + POLY_SIZE * (uint32_t)pi;
        double n10 = n2_f32(q + 0x10), n14 = n2_f32(q + 0x14), n18 = n2_f32(q + 0x18);
        double nx = ((n18 * M[2]) + (n14 * M[1])) + (M[0] * n10);
        double ny = ((n14 * M[4]) + (n18 * M[5])) + (n10 * M[3]);
        double nz, db, da, pv[3], v0[3], ra[3], p[3];
        int nv, i, ok, tri, ntri, ne;
        n2_put_f32(0x4a7310u, F(nx));
        n2_put_f32(0x4a7318u, F(ny));
        nz = ((n18 * M[8]) + (n10 * M[6])) + (n14 * M[7]);
        n2_put_f32(0x4a7314u, F(nz));
        pi++;
        if (((d[1] * ny) + (d[0] * nx)) + (d[2] * nz) >= 0.0)
            continue;
        nv = n2_i16(q + 2);
        poly_vert(vbuf, q, nv - 1, p);
        db = (((b[0] - p[0]) * nx) + ((b[2] - p[2]) * nz)) + ((b[1] - p[1]) * ny);
        da = (((a[1] - p[1]) * ny) + ((a[2] - p[2]) * nz)) + ((a[0] - p[0]) * nx);
        if (da < 0.0)
            continue;
        if (db >= 0.0)
            continue;
        for (k = 0; k < 3; k++)
            pv[k] = p[k] - a[k];
        ok = 1;
        ne = nv > 0 ? nv : 1;
        for (i = 0; i < ne; i++) {
            double c[3], cv[3], cross;
            poly_vert(vbuf, q, i, c);
            for (k = 0; k < 3; k++)
                cv[k] = c[k] - a[k];
            cross = ((((cv[2] * pv[1]) - (cv[1] * pv[2])) * d[0]) + (((cv[0] * pv[2]) - (cv[2] * pv[0])) * d[1]))
                  + (((cv[1] * pv[0]) - (cv[0] * pv[1])) * d[2]);
            if (cross > 0.0) {
                ok = 0;
                break;
            }
            for (k = 0; k < 3; k++)
                pv[k] = cv[k];
        }
        if (!ok)
            continue;
        poly_vert(vbuf, q, 0, v0);
        for (k = 0; k < 3; k++)
            ra[k] = a[k] - v0[k];
        ntri = nv > 2 ? nv - 2 : 1;
        for (tri = 0; tri < ntri; tri++) {
            double v1[3], v2[3], u, v, t;
            int j;
            poly_vert(vbuf, q, tri + 1, v1);
            poly_vert(vbuf, q, tri + 2, v2);
            for (j = 0; j < 3; j++) {
                uint32_t r = G_SOLVE + 0x20u * (uint32_t)j;
                n2_put_f64(r, v1[j] - v0[j]);
                n2_put_f64(r + 8, v2[j] - v0[j]);
                n2_put_f64(r + 16, -d[j]);
                n2_put_f64(r + 24, ra[j]);
            }
            if (solve3_fx() != 0)
                continue;
            u = n2_f64(0x4a72f8u);
            v = n2_f64(0x4a7300u);
            t = n2_f64(0x4a72f0u);
            if (u < 0.0 || v < 0.0 || v + u > 1.0 || t < 0.0 || !(t <= 1.0))
                continue;
            for (j = 0; j < 3; j++)
                n2_put_f32(out + 4u * (uint32_t)j, F(t * d[j] + a[j]));
            return 0;
        }
    } while (pi < npolys);
    return -1;
}

N2_API int __cdecl n2_mesh_ray(double ax, double ay, double az, double bx, double by, double bz,
                               uint32_t out, int typ, double px, double py, double pz,
                               uint32_t mat, double scale)
{
    double a[3], b[3], p[3];
    a[0] = ax; a[1] = ay; a[2] = az;
    b[0] = bx; b[1] = by; b[2] = bz;
    p[0] = px; p[1] = py; p[2] = pz;
    return n2_mesh_ray_v(a, b, out, typ, p, mat, scale);
}
