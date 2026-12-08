/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - fired-shell pools (item slots 6, 7 and 8); C port of
 * tools/items_pickups.py and tools/items_pool8.py.
 *
 * The impulse / dent routines 0x439a30 and 0x427b80 are private copies
 * (static in phys_contact.c) so this file only needs the exported helpers.
 */
#include <math.h>
#include "items_pick.h"
#include "items_fx.h"
#include "items_proj.h"          /* n2_car_impulse, n2_car_damage (phys_contact.c) */

#define G_NET_HOST    0x4c5b00u
#define G_VIEW        0x4af498u
#define G_PITCH       0x4c3188u
#define G_OPTIONS     0x4d3e3cu
#define G_STAMP       0x4d4048u
#define G_FF_ON       0x4d4ae0u
#define MESHES        0x4af548u
#define POLY_SIZE_X   0x4cu

#define PICKUPS_N     0x4c42a4u
#define PICKUP        0x4c42b0u
#define PICKUP_SIZE   0x54u
#define POOL8         0x4c50f8u
#define POOL8_SIZE    0x50u
#define POOL8_N       0x4c42a8u

#define SND_PLAY      0x452540u
#define SND_START     0x452580u
#define SND_POS       0x452b70u
#define SND_RANGE     0x4527b0u
#define SND_PITCH     0x452800u
#define REPLAY_SND    0x43b610u
#define NET_SPAWN     0x44c410u
#define NET_UPDATE    0x44c460u
#define NET_FREE      0x44c490u
#define NET_HITV      0x44c890u
#define NET_MSG       0x44c910u
#define NET_EVT       0x44bf30u

static const double F32_02 = (double)0.2f;
#define R(i) D(ROT + (i))

static uint32_t fb(double x)
{
    float f = (float)x;
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* x87 fsqrt: a negative operand gives the indefinite NaN */
static double pk_sqrt(double x)
{
    return x >= 0.0 ? sqrt(x) : (x != x ? x : -NAN);
}

/* out buffer of the mesh ray: an engine address (test build: scratch page) */
#ifdef N2_TEST
static uint32_t scratch(void *p) { (void)p; return 0x7effe000u; }
#else
static uint32_t scratch(void *p) { return (uint32_t)(uintptr_t)p; }
#endif

/* a network call whose first argument is a pointer to a message of nw words.
 * Test build: the message is logged as pseudo calls first and 0 is passed. */
static uint32_t net_msg_call(uint32_t fn, const uint32_t *w, int nw, int nargs)
{
    uint32_t a[2];
#ifdef N2_TEST
    int k;
    for (k = 0; k * 7 < nw; k++) {
        int cnt = nw - 7 * k < 7 ? nw - 7 * k : 7;
        n2_fx(0xfffff010u + (uint32_t)k, cnt, w + 7 * k);
    }
    a[0] = 0;
#else
    a[0] = (uint32_t)(uintptr_t)w;
#endif
    a[1] = 0;
    return n2_fx(fn, nargs, a);
}

static void put16(uint32_t a, int v) { n2_put_i16(a, (int16_t)v); }


/* ================================================================== */
/* track objects of slots 6 / 7: pool of 16 x 0x54 bytes */

/* the 0x54-byte message of 0x44c410 / 0x44c460 (21 words); words the original
 * leaves unwritten are zero */
static void pickup_msg(uint32_t e, uint32_t handle, uint32_t w[21])
{
    int k;
    memset(w, 0, 21 * 4);
    w[1] = handle;
    w[2] = (uint32_t)(uint16_t)n2_i16(e) | ((uint32_t)(uint16_t)n2_i16(e + 2) << 16);
    w[3] = (uint32_t)(uint16_t)n2_i16(e + 6);
    for (k = 0; k < 6; k++)
        w[4 + k] = n2_u32(e + 0x10 + 4u * (uint32_t)k);
    for (k = 0; k < 9; k++)
        w[10 + k] = n2_u32(e + 0x30 + 4u * (uint32_t)k);
    w[19] = n2_u32(G_STAMP);
    w[20] = (uint32_t)(uint16_t)n2_i16(e + 4);
}

N2_API int __cdecl n2_pickup_spawn(float xf, float yf, float zf, float vxf, float vyf, float vzf,
                                   int kind, int car, int road, uint32_t mat, int target)
{
    double x = xf, y = yf, z = zf, vx = vxf, vy = vyf, vz = vzf;
    uint32_t e = 0;
    int i;
    if (n2_i32(PICKUPS_N) >= 16)
        return 0;
    for (i = 0; i < 16; i++) {
        e = PICKUP + PICKUP_SIZE * (uint32_t)i;
        if (n2_i16(e) < 0)
            break;
    }
    if (i == 16)
        return 0;
    n2_put_u32(PICKUPS_N, n2_u32(PICKUPS_N) + 1);
    put16(e, kind);
    put16(e + 2, car);
    put16(e + 6, target);
    n2_put_f32(e + 0x1c, F(vx - n2_f32(mat + 8) * -10.0));
    n2_put_f32(e + 0x20, F(vy - n2_f32(mat + 0x14) * -10.0));
    n2_put_f32(e + 0x10, x);
    n2_put_f32(e + 0x14, y);
    n2_put_f32(e + 0x18, z);
    n2_put_f32(e + 0x24, F(vz - n2_f32(mat + 0x20) * -10.0));
    n2_copy(e + 0x30, mat, 36);
    put16(e + 4, road);
    n2_put_u32(e + 0x28, 0);
    n2_put_u32(e + 0x2c, 0);
    n2_put_u32(e + 8, 0);
    if (n2_u32(G_NET_HOST)) {
        uint32_t w[21];
        pickup_msg(e, 0, w);
        w[1] = 0;
        n2_put_u32(e + 0xc, net_msg_call(NET_SPAWN, w, 21, 1));
    }
    return 1;
}

/* 0x446c50 */
N2_API void __cdecl n2_pickup_steer(uint32_t e, float dtf)
{
    double dt = dtf;
    double x0 = n2_f32(e + 0x10), y0 = n2_f32(e + 0x14), z0 = n2_f32(e + 0x18);
    double vx, vy, vz, c2, c5, c8, d, p2, p5, p8, nx, ny, nz;
    int t = n2_i16(e + 6);
    if (t >= 0) {
        uint32_t a = CARS + CAR_SIZE * (uint32_t)t;
        double h = F(n2_f32(a + 0x490) * 0.5);
        double dx = F((n2_f32(a + 0xf4) * h + n2_f32(a + 0xac)) - x0);
        double dy = F((n2_f32(a + 0x100) * h + n2_f32(a + 0xb0)) - y0);
        double dz = F((n2_f32(a + 0x10c) * h + n2_f32(a + 0xb4)) - z0);
        double n = F(pk_sqrt((dx * dx + dy * dy) + dz * dz)), u0, u1, u2, s0, s1, s2;
        dz = F(n2_div(dz, n)); dy = F(n2_div(dy, n)); dx = F(n2_div(dx, n));
        u0 = n2_f32(e + 0x34); u1 = n2_f32(e + 0x40); u2 = n2_f32(e + 0x4c);
        n2_put_f32(e + 0x38, dx);
        s0 = F(dz * u1 - dy * u2);
        n2_put_f32(e + 0x44, dy);
        n2_put_f32(e + 0x50, dz);
        n2_put_f32(e + 0x30, s0);
        s1 = F(dx * u2 - dz * u0);
        s2 = F(dy * u0 - dx * u1);
        n2_put_f32(e + 0x3c, s1);
        n2_put_f32(e + 0x48, s2);
        n2_put_f32(e + 0x34, F(s2 * dy - s1 * dz));
        n2_put_f32(e + 0x40, F(s0 * dz - s2 * dx));
        n2_put_f32(e + 0x4c, F(s1 * dx - s0 * dy));
    }
    vx = n2_f32(e + 0x1c); vy = n2_f32(e + 0x20); vz = n2_f32(e + 0x24);
    c2 = n2_f32(e + 0x38); c5 = n2_f32(e + 0x44); c8 = n2_f32(e + 0x50);
    d = F((vx * c2 + vy * c5) + vz * c8);
    p2 = F(d * c2); p5 = F(d * c5); p8 = F(d * c8);
    nx = F((F(vx - p2 * dt * 0.01) - (vx - p2) * dt) - dt * n2_f32(e + 0x38) * -50.0);
    n2_put_f32(e + 0x1c, nx);
    ny = F((F(vy - p5 * dt * 0.01) - (vy - p5) * dt) - dt * n2_f32(e + 0x44) * -50.0);
    n2_put_f32(e + 0x20, ny);
    nz = F((F(vz - p8 * dt * 0.01) - (vz - p8) * dt) - dt * n2_f32(e + 0x50) * -50.0);
    n2_put_f32(e + 0x24, nz);
    n2_put_f32(e + 0x10, F(x0 - dt * nx * -10.0));
    n2_put_f32(e + 0x14, F(y0 - dt * ny * -10.0));
    n2_put_f32(e + 0x18, F(z0 - dt * nz * -10.0));
    put16(e + 4, n2_road_segment((float)x0, (float)y0, (float)z0, n2_i16(e + 4)));
}

/* 0x446351..0x446ae9: the step old position -> tip against the track and the cars */
static void pickup_hit(uint32_t e, const double a0[3], const double tip[3])
{
    double hit[3] = {0.0, 0.0, 0.0}, best, dx, dy, dz, half, mid[3], nx = 0.0, nz = 0.0;
    int ray, hc = -1, owner, i, kind, ncars;
    float scr[3];
    uint32_t out = scratch(scr);

    ray = n2_terrain_ray(a0, tip, hit, n2_i16(e + 4), 0);
    if (ray >= 0) {
        dx = F(hit[0] - a0[0]); dy = F(hit[1] - a0[1]); dz = F(hit[2] - a0[2]);
        best = F(pk_sqrt((dx * dx + dy * dy) + dz * dz));
    } else {
        best = 100000.0;
    }
    dx = F(tip[0] - a0[0]); dy = F(tip[1] - a0[1]); dz = F(tip[2] - a0[2]);
    half = F(pk_sqrt((dx * dx + dy * dy) + dz * dz) * 0.5);
    mid[0] = F(a0[0] - dx * -0.5);
    mid[1] = F(a0[1] - dy * -0.5);
    mid[2] = F(a0[2] - dz * -0.5);
    owner = n2_i16(e + 2);
    ncars = n2_i32(CAR_COUNT);
    for (i = 0; i < ncars; i++) {
        uint32_t a;
        double h, c[3], rx, ry, rz, rad, dist, o[3];
        int typ;
        if (i == owner && !(n2_f32(e + 0x28) > 0.8))
            continue;
        a = CARS + CAR_SIZE * (uint32_t)i;
        h = n2_f32(a + 0x18c);
        c[0] = F(h * n2_f32(a + 0xf4) + n2_f32(a + 0xac));
        c[1] = F(n2_f32(a + 0x100) * h + n2_f32(a + 0xb0));
        c[2] = F(n2_f32(a + 0x10c) * h + n2_f32(a + 0xb4));
        rx = F(c[0] - mid[0]); ry = F(c[1] - mid[1]); rz = F(c[2] - mid[2]);
        typ = n2_i16(a + 0x60);
        rad = F(n2_f32(MESHES + 28u * (uint32_t)typ + 8) + half);
        dist = F(pk_sqrt((rx * rx + ry * ry) + rz * rz));
        if (!(dist < rad))
            continue;
        if (n2_mesh_ray_v(a0, tip, out, typ, c, a + 0xf0, n2_f32(a + 0x90)) < 0)
            continue;
        o[0] = n2_f32(out); o[1] = n2_f32(out + 4); o[2] = n2_f32(out + 8);
        dx = F(o[0] - a0[0]); dy = F(o[1] - a0[1]); dz = F(o[2] - a0[2]);
        dist = F(pk_sqrt((dx * dx + dy * dy) + dz * dz));
        if (!(dist < best))
            continue;
        best = dist;
        hit[0] = o[0]; hit[1] = o[1]; hit[2] = o[2];
        hc = i;
        ray = -1;
        nx = n2_f32(0x4a7310u);
        nz = n2_f32(0x4a7314u);
    }
    if (ray < 0 && hc < 0) {
        n2_put_f32(e + 0x28, F(n2_f32(G_DT) + n2_f32(e + 0x28)));
        return;
    }
    kind = n2_i16(e);
    if (hc >= 0) {
        uint32_t c = CARS + CAR_SIZE * (uint32_t)hc, t;
        uint32_t ar[7];
        double rx, ry, rz;
        if (kind == 0) {
            double k, fx_, fz_;
            rx = F(hit[0] - n2_f32(c + 0xac));
            ry = F(hit[1] - n2_f32(c + 0xb0));
            k = F(n2_div(15000.0, 500.0 - n2_f32(c + 0x170) * -0.5));
            n2_put_f32(c + 0x524, F(n2_f32(c + 0x524) - -0.1));
            rz = F(hit[2] - n2_f32(c + 0xb4));
            fx_ = F(-(nx * k));
            fz_ = F(-(nz * k));
            if (n2_u32(G_NET_HOST)) {
                uint32_t w[6];
                memset(w, 0, sizeof w);
                w[1] = 0xau | ((uint32_t)(uint16_t)owner << 16);
                w[2] = (uint32_t)(uint16_t)hc;
                w[3] = 4;
                w[4] = fb(0.1f);
                net_msg_call(NET_MSG, w, 6, 2);
            }
            n2_car_impulse(c, rx, ry, rz, fx_, 10.0, fz_);
            ar[0] = (uint32_t)hc; ar[1] = fb(rx); ar[2] = fb(ry); ar[3] = fb(rz);
            ar[4] = fb(fx_); ar[5] = fb(10.0); ar[6] = fb(fz_);
            n2_fx(NET_HITV, 7, ar);
            n2_car_damage(c, rx, ry, rz, fx_, 10.0, fz_);
            if (owner == n2_i32(G_VIEW)) {
                ar[0] = 8; ar[1] = 0; ar[2] = 0; ar[3] = fb(1.0);
                n2_fx(SND_PLAY, 4, ar);
            }
            if (hc == n2_i32(G_VIEW)) {
                ar[0] = 9; ar[1] = 0; ar[2] = 0; ar[3] = fb(1.0);
                n2_fx(SND_PLAY, 4, ar);
            }
            ar[0] = 8; ar[1] = fb(rx); ar[2] = fb(ry); ar[3] = fb(rz); ar[4] = fb(30.0); ar[5] = fb(1.0);
            n2_fx(REPLAY_SND, 6, ar);
        } else {
            int32_t ch;
            n2_put_f32(c + 0x510, 5.0);
            ar[0] = 0x15; ar[1] = 0; ar[2] = 2;
            ch = (int32_t)n2_fx(SND_START, 3, ar);
            if (ch >= 0) {
                uint32_t pitch = fb(F(n2_f32(G_PITCH) + n2_f32(G_PITCH)));
                ar[0] = (uint32_t)ch; ar[1] = fb(hit[0]); ar[2] = fb(hit[1]); ar[3] = fb(hit[2]);
                ar[4] = ar[5] = ar[6] = 0;
                n2_fx(SND_POS, 7, ar);
                ar[0] = (uint32_t)ch; ar[1] = fb(60.0);
                n2_fx(SND_RANGE, 2, ar);
                ar[0] = (uint32_t)ch; ar[1] = pitch;
                n2_fx(SND_PITCH, 2, ar);
            }
            ar[0] = 0x15; ar[1] = fb(1.0); ar[2] = (uint32_t)n2_i32(c); ar[3] = 0;
            n2_fx(NET_EVT, 4, ar);
            ar[0] = 0x15; ar[1] = fb(hit[0]); ar[2] = fb(hit[1]); ar[3] = fb(hit[2]);
            ar[4] = fb(60.0); ar[5] = fb(1.0);
            n2_fx(REPLAY_SND, 6, ar);
            if (n2_u32(G_NET_HOST)) {
                uint32_t w[6];
                memset(w, 0, sizeof w);
                w[1] = 9u | ((uint32_t)(uint16_t)owner << 16);
                w[2] = (uint32_t)(uint16_t)hc;
                w[4] = fb(5.0);
                net_msg_call(NET_MSG, w, 6, 2);
            }
        }
        t = c + 0x4b4u + 2u * (uint32_t)owner;
        put16(t, n2_i16(t) + 10);
        t = CARS + CAR_SIZE * (uint32_t)owner + 0x4b4u + 2u * (uint32_t)hc;
        put16(t, n2_i16(t) - 20);
    }
    n2_put_f32(e + 0x28, 1000.0);
    if (kind == 0)
        n2_spawn_boom((float)hit[0], (float)hit[1], (float)hit[2], 50.0f, 1);
    else
        n2_spawn_mark((float)hit[0], (float)hit[1], (float)hit[2], hc, 1);
    n2_put_f32(e + 0x28, F(n2_f32(G_DT) + n2_f32(e + 0x28)));
}

static void pickup_one(uint32_t e)
{
    double dt = n2_f32(G_DT), x0, y0, z0, x, y, z, c2, c5, c8, lim, a0[3], tip[3];
    x0 = n2_f32(e + 0x10); y0 = n2_f32(e + 0x14); z0 = n2_f32(e + 0x18);
    n2_pickup_steer(e, (float)dt);
    x = n2_f32(e + 0x10); y = n2_f32(e + 0x14); z = n2_f32(e + 0x18);
    c2 = n2_f32(e + 0x38); c5 = n2_f32(e + 0x44); c8 = n2_f32(e + 0x50);
    n2_spawn_particle(F(x - c2 * 6.5), F(y - c5 * 6.5), F(z - c8 * 6.5),
                      F(n2_f32(e + 0x1c) - c2 * 50.0), F(n2_f32(e + 0x20) - c5 * 50.0),
                      F(n2_f32(e + 0x24) - c8 * 50.0), 0.5, F(0.7), 0xffff);
    tip[0] = F(x - c2 * -8.0); tip[1] = F(y - c5 * -8.0); tip[2] = F(z - c8 * -8.0);
    a0[0] = x0; a0[1] = y0; a0[2] = z0;
    if (n2_u32(e + 8) == 0)
        pickup_hit(e, a0, tip);
    lim = n2_i16(e + 6) < 0 ? 7.0 : 20.0;
    if (n2_f32(e + 0x28) > lim) {
        uint32_t ar[2];
        ar[0] = n2_u32(e + 0xc);
        ar[1] = (uint32_t)(int32_t)n2_i16(e);
        n2_fx(NET_FREE, 2, ar);
        put16(e, -1);
        n2_put_u32(PICKUPS_N, n2_u32(PICKUPS_N) - 1);
    } else if (n2_u32(G_NET_HOST) && n2_u32(e + 8) == 0) {
        double t = F(n2_f32(G_DT) + n2_f32(e + 0x2c));
        n2_put_f32(e + 0x2c, t);
        if (t > 0.25) {
            uint32_t w[21];
            pickup_msg(e, n2_u32(e + 0xc), w);
            n2_put_u32(e + 0x2c, 0);
            net_msg_call(NET_UPDATE, w, 21, 1);
        }
    }
}

N2_API void __cdecl n2_pickup_frame(void)
{
    int32_t left = n2_i32(PICKUPS_N);
    int i;
    if (left == 0)
        return;
    for (i = 0; i < 16; i++) {
        uint32_t e = PICKUP + PICKUP_SIZE * (uint32_t)i;
        if (n2_i16(e) < 0)
            continue;
        pickup_one(e);
        left--;
        if (left == 0)
            return;
    }
}

/* ================================================================== */
/* slot 8 projectiles: pool of 32 x 0x50 bytes */

N2_API int __cdecl n2_pool8_spawn(uint32_t car)
{
    uint32_t e = 0;
    double Rm[9];
    int i, k;
    if (n2_i32(POOL8_N) >= 32)
        return 0;
    for (i = 0; i < 32; i++) {
        e = POOL8 + POOL8_SIZE * (uint32_t)i;
        if (n2_i16(e) < 0)
            break;
    }
    if (i == 32)
        return 0;
    n2_put_u32(POOL8_N, n2_u32(POOL8_N) + 1);
    put16(e, 0);
    for (k = 0; k < 9; k++)
        Rm[k] = n2_f32(car + 0xf0 + 4u * (uint32_t)k);
    put16(e + 2, n2_i16(car));
    for (k = 0; k < 3; k++)
        n2_put_f32(e + 0x1c + 4u * (uint32_t)k,
                   F((n2_f32(car + 0x114 + 4u * (uint32_t)k) - Rm[3 * k + 2] * -30.0) - Rm[3 * k + 1] * -3.0));
    for (k = 0; k < 3; k++)
        n2_put_f32(e + 0x10 + 4u * (uint32_t)k, F(n2_f32(car + 0xac + 4u * (uint32_t)k) - Rm[3 * k + 1] * -4.0));
    n2_copy(e + 0x2c, car + 0xf0, 36);
    n2_put_u32(e + 0x28, 0);
    put16(e + 4, n2_i16(car + 0xec));
    n2_put_u32(e + 8, 0);
    if (n2_u32(G_NET_HOST)) {
        uint32_t w[21];
        memset(w, 0, sizeof w);
        w[2] = 2u | ((uint32_t)(uint16_t)n2_i16(car) << 16);
        for (k = 0; k < 6; k++)
            w[4 + k] = n2_u32(e + 0x10 + 4u * (uint32_t)k);
        for (k = 0; k < 9; k++)
            w[10 + k] = n2_u32(car + 0xf0 + 4u * (uint32_t)k);
        w[19] = n2_u32(G_STAMP);
        w[20] = (uint32_t)(uint16_t)n2_i16(car + 0xec);
        n2_put_u32(e + 0xc, net_msg_call(NET_SPAWN, w, 21, 1));
    }
    return 1;
}

N2_API void __cdecl n2_pool8_move(uint32_t e, float dtf)
{
    double dt = dtf, rot[9], A[9], nw[9], x0, y0, z0, vx, vy, vz;
    int k;
    n2_rot_euler(F(dt * 2.0), dt, F(dt * 1.5), rot);
    for (k = 0; k < 9; k++)
        A[k] = n2_f32(e + 0x2c + 4u * (uint32_t)k);
    n2_mat_mul(A, rot, nw);
    x0 = n2_f32(e + 0x10); y0 = n2_f32(e + 0x14); z0 = n2_f32(e + 0x18);
    vx = F(n2_f32(e + 0x1c) - (dt * n2_f32(e + 0x1c)) * 0.02);
    vy = F(n2_f32(e + 0x20) - ((dt * 9.81) - (dt * n2_f32(e + 0x20)) * -0.02));
    for (k = 0; k < 9; k++)
        n2_put_f32(e + 0x2c + 4u * (uint32_t)k, nw[k]);
    n2_put_f32(e + 0x1c, vx);
    n2_put_f32(e + 0x20, vy);
    vz = F(n2_f32(e + 0x24) - (dt * n2_f32(e + 0x24)) * 0.02);
    n2_put_f32(e + 0x24, vz);
    n2_put_f32(e + 0x10, F(x0 - (dt * vx) * -10.0));
    n2_put_f32(e + 0x14, F(y0 - (dt * vy) * -10.0));
    n2_put_f32(e + 0x18, F(z0 - (dt * vz) * -10.0));
    put16(e + 4, n2_road_segment((float)x0, (float)y0, (float)z0, n2_i16(e + 4)));
}

/* distance p - q: d = f32 differences, result f32 */
static double dist3(const double p[3], const double q[3], double d[3])
{
    double t[3];
    int k;
    for (k = 0; k < 3; k++)
        t[k] = F(p[k] - q[k]);
    if (d)
        for (k = 0; k < 3; k++)
            d[k] = t[k];
    return F(pk_sqrt(((t[0] * t[0]) + (t[1] * t[1])) + (t[2] * t[2])));
}

N2_API void __cdecl n2_pool8_frame(void)
{
    int32_t left = n2_i32(POOL8_N);
    int i, k;
    if (left == 0)
        return;
    for (i = 0; i < 32; i++) {
        uint32_t e = POOL8 + POOL8_SIZE * (uint32_t)i;
        double dt, p0[3], p1[3], H[3], N[3] = {0.0, 0.0, 0.0}, best, half, ed[3], mid[3], seg_len;
        int res, hit = -1;
        float scr[3];
        uint32_t out = scratch(scr);
        if (n2_i16(e) < 0)
            continue;
        dt = n2_f32(G_DT);
        p0[0] = n2_f32(e + 0x10); p0[1] = n2_f32(e + 0x14); p0[2] = n2_f32(e + 0x18);
        n2_pool8_move(e, (float)dt);
        p1[0] = n2_f32(e + 0x10); p1[1] = n2_f32(e + 0x14); p1[2] = n2_f32(e + 0x18);
        H[0] = H[1] = H[2] = 0.0;
        res = n2_terrain_ray(p0, p1, H, n2_i16(e + 4), 0);
        if (res >= 0) {
            best = dist3(H, p0, 0);
            N[0] = n2_f32(0x4a7310u); N[1] = n2_f32(0x4a7318u); N[2] = n2_f32(0x4a7314u);
        } else {
            best = 100000.0;
        }
        seg_len = dist3(p1, p0, ed);
        half = F(seg_len * 0.5);
        for (k = 0; k < 3; k++)
            mid[k] = F(p0[k] - ed[k] * -0.5);
        if (n2_u32(e + 8) == 0) {
            int owner = n2_i16(e + 2), c, ncars = n2_i32(CAR_COUNT);
            for (c = 0; c < ncars; c++) {
                uint32_t a = CARS + CAR_SIZE * (uint32_t)c;
                double kk, C[3], r, dc, o[3], dd;
                int typ;
                if (c == owner && !(n2_f32(e + 0x28) > 0.3))
                    continue;
                kk = n2_f32(a + 0x18c);
                C[0] = F(kk * n2_f32(a + 0xf4) + n2_f32(a + 0xac));
                C[1] = F(n2_f32(a + 0x100) * kk + n2_f32(a + 0xb0));
                C[2] = F(n2_f32(a + 0x10c) * kk + n2_f32(a + 0xb4));
                typ = n2_i16(a + 0x60);
                r = F(n2_f32(0x4af550u + 28u * (uint32_t)typ) + half);
                dc = dist3(C, mid, 0);
                if (dc >= r)
                    continue;
                if (n2_mesh_ray_v(p0, p1, out, typ, C, a + 0xf0, n2_f32(a + 0x90)) < 0)
                    continue;
                o[0] = n2_f32(out); o[1] = n2_f32(out + 4); o[2] = n2_f32(out + 8);
                dd = dist3(o, p0, 0);
                if (dd >= best)
                    continue;
                hit = c;
                best = dd;
                H[0] = o[0]; H[1] = o[1]; H[2] = o[2];
                res = -1;
                N[0] = n2_f32(0x4a7310u); N[1] = n2_f32(0x4a7318u); N[2] = n2_f32(0x4a7314u);
            }
            n2_put_f32(e + 0x28, F(n2_f32(G_DT) + n2_f32(e + 0x28)));
        }
        if (hit >= 0) {
            uint32_t a = CARS + CAR_SIZE * (uint32_t)hit, g, ar[7];
            double rel[3], K, Fv[3];
            int owner;
            for (k = 0; k < 3; k++)
                rel[k] = F(H[k] - n2_f32(a + 0xac + 4u * (uint32_t)k));
            K = F(n2_div(15000.0, 500.0 - n2_f32(a + 0x170) * -0.5));
            n2_put_f32(a + 0x524, F(n2_f32(a + 0x524) - -0.025));
            for (k = 0; k < 3; k++)
                Fv[k] = F(-(N[k] * K));
            owner = n2_i16(e + 2);
            if (n2_u32(G_NET_HOST)) {
                uint32_t w[6];
                memset(w, 0, sizeof w);
                w[1] = 0xau | ((uint32_t)(uint16_t)owner << 16);
                w[2] = (uint32_t)(uint16_t)hit;
                w[3] = 4;
                w[4] = fb(0.05f);
                net_msg_call(NET_MSG, w, 6, 2);
            }
            n2_car_impulse(a, rel[0], rel[1], rel[2], Fv[0], Fv[1], Fv[2]);
            ar[0] = (uint32_t)hit; ar[1] = fb(rel[0]); ar[2] = fb(rel[1]); ar[3] = fb(rel[2]);
            ar[4] = fb(Fv[0]); ar[5] = fb(Fv[1]); ar[6] = fb(Fv[2]);
            n2_fx(NET_HITV, 7, ar);
            n2_car_damage(a, rel[0], rel[1], rel[2], Fv[0], Fv[1], Fv[2]);
            if (owner == n2_i32(G_VIEW)) {
                ar[0] = 8; ar[1] = 0; ar[2] = 0; ar[3] = fb(1.0);
                n2_fx(SND_PLAY, 4, ar);
            }
            if (hit == n2_i32(G_VIEW)) {
                ar[0] = 9; ar[1] = 0; ar[2] = 0; ar[3] = fb(1.0);
                n2_fx(SND_PLAY, 4, ar);
            }
            n2_put_f32(e + 0x28, 1000.0);
            n2_spawn_boom((float)H[0], (float)H[1], (float)H[2], 50.0f, 1);
            ar[0] = 8; ar[1] = fb(rel[0]); ar[2] = fb(rel[1]); ar[3] = fb(rel[2]); ar[4] = fb(30.0); ar[5] = fb(1.0);
            n2_fx(REPLAY_SND, 6, ar);
            g = a + 0x4b4u + 2u * (uint32_t)owner;
            put16(g, n2_i16(g) + 3);
            g = CARS + CAR_SIZE * (uint32_t)owner + 0x4b4u + 2u * (uint32_t)hit;
            put16(g, n2_i16(g) - 4);
        } else if (res >= 0) {
            if ((n2_rand() & 0x78) == 8) {
                n2_put_f32(e + 0x28, 1000.0);
                n2_spawn_boom((float)H[0], (float)H[1], (float)H[2], 50.0f, 1);
            } else {
                double v[3], dot, t;
                uint32_t ar[7];
                int32_t ch;
                for (k = 0; k < 3; k++)
                    v[k] = n2_f32(e + 0x1c + 4u * (uint32_t)k);
                dot = ((N[0] * v[0]) + (N[1] * v[1])) + (N[2] * v[2]);
                t = F(-dot + -dot);
                for (k = 0; k < 3; k++) {
                    v[k] = F(((N[k] * t) + v[k]) * 0.9);
                    n2_put_f32(e + 0x1c + 4u * (uint32_t)k, v[k]);
                }
                for (k = 0; k < 3; k++)
                    n2_put_f32(e + 0x10 + 4u * (uint32_t)k, F(H[k] - ((v[k] * n2_f32(G_DT)) * -10.0)));
                ar[0] = 0x10; ar[1] = 0; ar[2] = 2;
                ch = (int32_t)n2_fx(SND_START, 3, ar);
                if (ch >= 0) {
                    uint32_t pitch = fb(n2_f32(G_PITCH));
                    ar[0] = (uint32_t)ch; ar[1] = fb(H[0]); ar[2] = fb(H[1]); ar[3] = fb(H[2]);
                    ar[4] = ar[5] = ar[6] = 0;
                    n2_fx(SND_POS, 7, ar);
                    ar[0] = (uint32_t)ch; ar[1] = fb(20.0);
                    n2_fx(SND_RANGE, 2, ar);
                    ar[0] = (uint32_t)ch; ar[1] = pitch;
                    n2_fx(SND_PITCH, 2, ar);
                    ar[0] = 0x10; ar[1] = fb(H[0]); ar[2] = fb(H[1]); ar[3] = fb(H[2]);
                    ar[4] = fb(20.0); ar[5] = pitch;
                    n2_fx(REPLAY_SND, 6, ar);
                }
                if (n2_u32(G_NET_HOST) && n2_u32(e + 8) == 0) {
                    uint32_t w[21];
                    memset(w, 0, sizeof w);
                    w[1] = n2_u32(e + 0xc);
                    w[2] = 2u | ((uint32_t)(uint16_t)n2_i16(e + 2) << 16);
                    for (k = 0; k < 6; k++)
                        w[4 + k] = n2_u32(e + 0x10 + 4u * (uint32_t)k);
                    for (k = 0; k < 9; k++)
                        w[10 + k] = n2_u32(e + 0x2c + 4u * (uint32_t)k);
                    w[19] = n2_u32(G_STAMP);
                    w[20] = (uint32_t)(uint16_t)n2_i16(e + 4);
                    net_msg_call(NET_UPDATE, w, 21, 1);
                }
            }
        }
        if (n2_f32(e + 0x28) > 10.0) {
            uint32_t ar[2];
            ar[0] = n2_u32(e + 0xc);
            ar[1] = 2;
            n2_fx(NET_FREE, 2, ar);
            put16(e, -1);
            n2_put_u32(POOL8_N, n2_u32(POOL8_N) - 1);
        }
        left--;
        if (left == 0)
            return;
    }
}
