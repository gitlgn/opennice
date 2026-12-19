/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - projectile / mine items; C port of tools/items_proj.py and
 * tools/items_pool5.py (verified against the original in x86emu).
 */
#include <math.h>
#include "items_proj.h"
#include "items_fx.h"

#define G_NET_HOST    0x4c5b00u
#define G_NET_STAMP   0x4d4048u
#define G_VIEW        0x4af498u
#define G_OPTIONS_PTR 0x4d3e3cu
#define MESHES        0x4af548u
#define G_HIT_NX      0x4a7310u
#define G_HIT_NY      0x4a7318u
#define G_HIT_NZ      0x4a7314u
#define G_REPLAY_VOL  0x4c3188u

#define POOL          0x4c3998u
#define POOL_SIZE     0x48u
#define POOL_SLOTS    32
#define POOL_COUNT    0x4c47f4u

#define POOL5         0x4c3198u
#define POOL5_COUNT   0x4c3194u
#define POOL5_SIZE    0x40u
#define POOL5_MAX     32

#define FN_SND_PLAY   0x452540u
#define FN_SND_RANGE  0x4527b0u
#define FN_SND_POS    0x452b70u
#define FN_REPLAY_SND 0x43b610u
#define FN_REPLAY_OBJ 0x43b720u
#define FN_NET_OBJ    0x44bf30u
#define FN_NET_SEND   0x44c060u
#define FN_NET_FREE   0x44c0b0u

/* scratch for a hit point the mesh test writes (3 f32): the engine's own
 * routine uses its stack; in the game that is ours, in the test build a fixed
 * address inside the page range the test harness keeps outside the comparison */
#ifdef N2_TEST
#define HIT_ADDR(v) ((void)(v), 0x7efffe00u)
#else
#define HIT_ADDR(v) ((uint32_t)(uintptr_t)(v))
#endif

static uint32_t fbits(double x)
{
    float f = (float)x;
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* network packet of 16 words (the first two are never written by the original);
 * same convention as items_fx.c: hook = pointer to the game's sender, test =
 * the words are logged as pseudo calls */
static uint32_t net_send(const uint32_t w[16])
{
#ifdef N2_TEST
    uint32_t z = 0;
    n2_fx(0xfffff001u, 7, w + 2);
    n2_fx(0xfffff002u, 7, w + 9);
    return n2_fx(FN_NET_SEND, 1, &z);
#else
    uint32_t p = (uint32_t)(uintptr_t)w;
    return n2_fx(FN_NET_SEND, 1, &p);
#endif
}

static uint32_t car_addr(int c) { return CARS + CAR_SIZE * (uint32_t)c; }

/* ------------------------------------------------------------ slots 1 / 2 */
N2_API int __cdecl n2_proj_fire(int c, int *in_use, int *count)
{
    uint32_t a = car_addr(c), o;
    int i, slot, kind;
    uint32_t sid;
    double up[3], top, span, p[3], q[3], hit[3], nx, ny, nz, x, y, z, M[9], d;
    uint32_t args[7];
    if (n2_u32(POOL_COUNT) == POOL_SLOTS)
        return 0;
    for (i = 0; i < POOL_SLOTS; i++)
        if (n2_i16(POOL + POOL_SIZE * (uint32_t)i) < 0)
            break;
    if (i == POOL_SLOTS)
        return 0;
    o = POOL + POOL_SIZE * (uint32_t)i;
    up[0] = n2_f32(a + 0xf4); up[1] = n2_f32(a + 0x100); up[2] = n2_f32(a + 0x10c);
    top = F(2.5 - n2_f32(a + 0x168));
    span = F((n2_f32(a + 0x16c) + top) - (-2.5));
    p[0] = F(top * up[0] + n2_f32(a + 0xac));
    p[1] = F(top * up[1] + n2_f32(a + 0xb0));
    p[2] = F(top * up[2] + n2_f32(a + 0xb4));
    q[0] = p[0] - span * up[0];
    q[1] = p[1] - span * up[1];
    q[2] = p[2] - span * up[2];
    hit[0] = hit[1] = hit[2] = 0.0;
    if (n2_terrain_ray(p, q, hit, n2_i32(a + 0xec), 0) < 0)
        return 0;
    nx = n2_f32(G_HIT_NX); ny = n2_f32(G_HIT_NY); nz = n2_f32(G_HIT_NZ);
    x = F(hit[0] - nx * -0.3);
    y = F(hit[1] - ny * -0.3);
    z = F(hit[2] - nz * -0.3);
    n2_put_f32(o + 0x14, x);
    n2_put_f32(o + 0x18, y);
    n2_put_f32(o + 0x1c, z);
    n2_put_u32(POOL_COUNT, n2_u32(POOL_COUNT) + 1);
    slot = n2_i16(a + 0x3da);
    sid = slot == 1 ? 4u : 5u;
    kind = slot == 1 ? 0 : 1;
    if (c == n2_i32(G_VIEW)) {
        args[0] = sid; args[1] = 0; args[2] = 0; args[3] = fbits(1.0);
        n2_fx(FN_SND_PLAY, 4, args);
    } else {
        int32_t ch;
        args[0] = sid; args[1] = 0; args[2] = 2; args[3] = fbits(1.0);
        ch = (int32_t)n2_fx(FN_SND_PLAY, 4, args);
        if (ch >= 0) {
            args[0] = (uint32_t)ch; args[1] = fbits(40.0);
            n2_fx(FN_SND_RANGE, 2, args);
            args[0] = (uint32_t)ch; args[1] = fbits(x); args[2] = fbits(y); args[3] = fbits(z);
            args[4] = 0; args[5] = 0; args[6] = 0;
            n2_fx(FN_SND_POS, 7, args);
        }
    }
    n2_put_i16(o, (int16_t)kind);
    args[0] = sid; args[1] = fbits(1.0); args[2] = n2_u32(a); args[3] = 0;
    if (n2_u32(G_NET_HOST))
        n2_fx(FN_NET_OBJ, 4, args);
    args[0] = sid; args[1] = fbits(x); args[2] = fbits(y); args[3] = fbits(z);
    args[4] = fbits(40.0); args[5] = n2_u32(G_REPLAY_VOL);
    n2_fx(FN_REPLAY_SND, 6, args);
    n2_put_i16(o + 0x10, n2_i16(a + 0xec));
    {
        int k;
        for (k = 0; k < 9; k++)
            M[k] = n2_f32(a + 0xf0 + 4u * (uint32_t)k);
    }
    M[1] = nx; M[4] = ny; M[7] = nz;
    d = F(((nx * M[0]) + (nz * M[6])) + (ny * M[3]));
    M[0] = F(M[0] - d * nx);
    M[3] = F(M[3] - d * ny);
    M[6] = F(M[6] - d * nz);
    n2_orthonormalize(M);
    {
        int k;
        for (k = 0; k < 9; k++)
            n2_put_f32(o + 0x24 + 4u * (uint32_t)k, M[k]);
    }
    n2_put_i16(o + 4, (int16_t)c);
    n2_put_u32(o + 0x20, 0);
    n2_put_i16(o + 2, 0);
    n2_put_u32(o + 8, 0);
    args[0] = (uint32_t)(kind + 1); args[1] = (uint32_t)i;
    args[2] = fbits(x); args[3] = fbits(y); args[4] = fbits(z); args[5] = o + 0x24;
    n2_fx(FN_REPLAY_OBJ, 6, args);
    if (n2_u32(G_NET_HOST)) {
        uint32_t w[16];
        memset(w, 0, sizeof w);
        w[2] = (uint32_t)(uint16_t)n2_i16(o) | ((uint32_t)(uint16_t)c << 16);
        w[3] = n2_u32(o + 0x14);
        w[4] = n2_u32(o + 0x18);
        w[5] = n2_u32(o + 0x1c);
        n2_rd(o + 0x24, &w[6], 36);
        w[15] = n2_u32(G_NET_STAMP);
        n2_put_u32(o + 0xc, net_send(w));
    }
    *in_use = 0;
    *count = 1;
    return 1;
}

N2_API void __cdecl n2_proj_frame(void)
{
    uint32_t left = n2_u32(POOL_COUNT);
    int i;
    if (left == 0)
        return;
    for (i = 0; i < POOL_SLOTS; i++) {
        uint32_t o = POOL + POOL_SIZE * (uint32_t)i;
        int kind = n2_i16(o);
        if (kind < 0)
            continue;
        if (n2_u32(o + 8) == 0 || !(n2_f32(o + 0x20) >= 2.0)) {
            double age = F(n2_f32(G_DT) + n2_f32(o + 0x20));
            int done;
            n2_put_f32(o + 0x20, age);
            if (kind == 0)
                done = !(!(age >= 90.0) && n2_i16(o + 2) < 5);
            else
                done = age >= 30.0;
            if (done) {
                uint32_t a[6];
                a[0] = (uint32_t)(-1 - kind); a[1] = (uint32_t)i; a[2] = 0; a[3] = 0; a[4] = 0; a[5] = o + 0x24;
                n2_fx(FN_REPLAY_OBJ, 6, a);
                n2_put_u32(POOL_COUNT, n2_u32(POOL_COUNT) - 1);
                n2_put_i16(o, -1);
                if (n2_u32(G_NET_HOST) && n2_u32(o + 0xc)) {
                    a[0] = n2_u32(o + 0xc); a[1] = kind != 0;
                    n2_fx(FN_NET_FREE, 2, a);
                }
            }
        }
        left -= 1;
        if (left == 0)
            return;
    }
}

/* ------------------------------------------------------------ slot 5 mines */
N2_API int __cdecl n2_pool5_spawn(uint32_t car)
{
    uint32_t e, args[6];
    int idx, k;
    double h, h2, u[3], A[3], B[3], out[3], nx, ny, nz, r0, r3, r6, kk, M[9];
    if (n2_i32(POOL5_COUNT) == POOL5_MAX)
        return 0;
    for (idx = 0; idx < POOL5_MAX; idx++)
        if (n2_i16(POOL5 + POOL5_SIZE * (uint32_t)idx) < 0)
            break;
    if (idx == POOL5_MAX)
        return 0;
    e = POOL5 + POOL5_SIZE * (uint32_t)idx;
    h = F(2.5 - n2_f32(car + 0x168));
    h2 = F((n2_f32(car + 0x16c) + h) - -2.5);
    u[0] = n2_f32(car + 0xf4); u[1] = n2_f32(car + 0x100); u[2] = n2_f32(car + 0x10c);
    A[0] = F(h * u[0] + n2_f32(car + 0xac));
    A[1] = F(h * u[1] + n2_f32(car + 0xb0));
    A[2] = F(h * u[2] + n2_f32(car + 0xb4));
    B[0] = A[0] - h2 * u[0];
    B[1] = A[1] - h2 * u[1];
    B[2] = A[2] - h2 * u[2];
    out[0] = out[1] = out[2] = 0.0;
    if (n2_terrain_ray(A, B, out, (int)n2_u32(car + 0xec), 0) < 0)
        return 0;
    n2_put_u32(POOL5_COUNT, n2_u32(POOL5_COUNT) + 1);
    for (k = 0; k < 3; k++)
        n2_put_f32(e + 0xc + 4u * (uint32_t)k, out[k]);
    n2_put_i16(e, 1);
    n2_copy(e + 0x1c, car + 0xf0, 36);
    nx = n2_f32(G_HIT_NX); nz = n2_f32(G_HIT_NZ); ny = n2_f32(G_HIT_NY);
    n2_put_f32(e + 0x20, nx);
    n2_put_f32(e + 0x2c, ny);
    n2_put_f32(e + 0x38, nz);
    r0 = n2_f32(e + 0x1c); r3 = n2_f32(e + 0x28); r6 = n2_f32(e + 0x34);
    kk = F(((nz * r6) + (nx * r0)) + (ny * r3));
    n2_put_f32(e + 0x1c, F(r0 - kk * nx));
    n2_put_f32(e + 0x28, F(r3 - kk * ny));
    n2_put_f32(e + 0x34, F(r6 - kk * nz));
    for (k = 0; k < 9; k++)
        M[k] = n2_f32(e + 0x1c + 4u * (uint32_t)k);
    n2_orthonormalize(M);
    for (k = 0; k < 9; k++)
        n2_put_f32(e + 0x1c + 4u * (uint32_t)k, M[k]);
    n2_put_u32(e + 0x18, 0);
    n2_put_u32(e + 4, 0);
    n2_copy(e + 2, car, 2);
    args[0] = 3; args[1] = (uint32_t)idx;
    args[2] = n2_u32(e + 0xc); args[3] = n2_u32(e + 0x10); args[4] = n2_u32(e + 0x14); args[5] = e + 0x1c;
    n2_fx(FN_REPLAY_OBJ, 6, args);
    if (n2_u32(G_NET_HOST)) {
        uint32_t w[16];
        memset(w, 0, sizeof w);
        w[2] = 2u | ((uint32_t)(uint16_t)n2_i16(car) << 16);
        w[3] = n2_u32(e + 0xc);
        w[4] = n2_u32(e + 0x10);
        w[5] = n2_u32(e + 0x14);
        n2_rd(e + 0x1c, &w[6], 36);
        w[15] = n2_u32(G_NET_STAMP);
        n2_put_u32(e + 8, net_send(w));
    }
    return 1;
}

N2_API void __cdecl n2_pool5_frame(void)
{
    uint32_t left = n2_u32(POOL5_COUNT);
    int idx;
    if (left == 0)
        return;
    for (idx = 0; idx < POOL5_MAX; idx++) {
        uint32_t e = POOL5 + POOL5_SIZE * (uint32_t)idx;
        double x, y, z, nx, ny, nz, p2[3], p1[3];
        int owner, hit = -1, c, ncars;
        float hpv[3];
        uint32_t hpa = HIT_ADDR(hpv);
        if (n2_i16(e) < 0)
            continue;
        if (n2_u32(e + 4) == 0)
            n2_put_f32(e + 0x18, F(n2_f32(G_DT) + n2_f32(e + 0x18)));
        x = n2_f32(e + 0xc); y = n2_f32(e + 0x10); z = n2_f32(e + 0x14);
        nx = n2_f32(e + 0x20); ny = n2_f32(e + 0x2c); nz = n2_f32(e + 0x38);
        p2[0] = F(x - nx * -12.0); p2[1] = F(y - ny * -12.0); p2[2] = F(z - nz * -12.0);
        p1[0] = x; p1[1] = y; p1[2] = z;
        owner = n2_i16(e + 2);
        ncars = n2_i32(CAR_COUNT);
        for (c = 0; c < ncars; c++) {
            uint32_t a = car_addr(c);
            double s, cx, cy, cz, dx, dy, dz, d2, r, dist, cc[3];
            int typ;
            if (c == owner && !(n2_f32(e + 0x18) > 1.5))
                continue;
            if (n2_u32(a + 0xa8) & 0x80000u)
                continue;
            s = n2_f32(a + 0x18c);
            cx = F(s * n2_f32(a + 0xf4) + n2_f32(a + 0xac));
            cy = F(n2_f32(a + 0x100) * s + n2_f32(a + 0xb0));
            cz = F(n2_f32(a + 0x10c) * s + n2_f32(a + 0xb4));
            dx = F(cx - x); dy = F(cy - y); dz = F(cz - z);
            typ = n2_i16(a + 0x60);
            d2 = ((dx * dx) + (dy * dy)) + (dz * dz);
            r = F(n2_f32(MESHES + 28u * (uint32_t)typ + 8) - -4.0);
            dist = F(sqrt(d2));
            if (dist >= r)
                continue;
            cc[0] = cx; cc[1] = cy; cc[2] = cz;
            if (n2_mesh_ray_v(p1, p2, hpa, typ, cc, a + 0xf0, n2_f32(a + 0x90)) >= 0) {
                hit = c;
                break;
            }
        }
        if (hit >= 0) {
            uint32_t a = car_addr(hit), o, args[6];
            double hx = n2_f32(hpa), hy = n2_f32(hpa + 4), hz = n2_f32(hpa + 8);
            double wx = F(hx - n2_f32(a + 0xac)), wy = F(hy - n2_f32(a + 0xb0)), wz = F(hz - n2_f32(a + 0xb4));
            double fx = F(nx * 20.0), fy = F(ny * 20.0), fz = F(nz * 20.0);
            n2_put_f32(a + 0x524, F(n2_f32(a + 0x524) - -0.1));
            n2_car_impulse(a, wx, wy, wz, fx, fy, fz);
            n2_car_damage(a, wx, wy, wz, fx, fy, fz);
            n2_spawn_boom((float)hx, (float)hy, (float)hz, 50.0f, 1);
            if (n2_u32(G_NET_HOST) && n2_u32(e + 8)) {
                args[0] = n2_u32(e + 8); args[1] = 2;
                n2_fx(FN_NET_FREE, 2, args);
            }
            args[0] = 0xfffffffdu; args[1] = (uint32_t)idx; args[2] = 0; args[3] = 0; args[4] = 0; args[5] = e + 0x1c;
            n2_fx(FN_REPLAY_OBJ, 6, args);
            o = a + 0x4b4 + (uint32_t)(2 * owner);
            n2_put_i16(o, (int16_t)(n2_i16(o) + 25));
            n2_put_i16(e, -1);
            o = car_addr(owner) + 0x4b4 + (uint32_t)(2 * hit);
            n2_put_i16(o, (int16_t)(n2_i16(o) - 5));
            n2_put_u32(POOL5_COUNT, n2_u32(POOL5_COUNT) - 1);
        }
        left -= 1;
        if (left == 0)
            return;
    }
}
