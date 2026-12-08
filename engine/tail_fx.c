/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - frame tail: dust particles 0x411460, sparks 0x411020 and the
 * player's target lock 0x447d00. C port of tools/race.py (dust_frame,
 * spark_frame) and tools/tail_lock.py (target_lock).
 */
#include <math.h>
#include "tail_fx.h"

#define G_PARTICLES_ON 0x4e2cf8u
#define DUST           0x49cc50u
#define DUST_SIZE      0x30u
#define G_DUST_COUNT   0x4a3a7cu
#define SPARKS         0x499310u
#define SPARK_SIZE     0x34u
#define G_SPARK_COUNT  0x4a3a78u
#define G_TWO_PI       0x4c5afcu      /* f32 modulus of the dust spin angle */

#define G_PLAYER       0x4ab8c0u
#define G_NET_HOST     0x4c5b00u
#define DRV_SLOTS      0x4c5bc2u
#define G_LOCK         0x4c3190u
#define G_CROSSHAIR    0x4c42acu
#define G_AIM          0x4c4298u

/* ------------------------------------------------------------ dust 0x411460 */

N2_API void __cdecl n2_dust_frame(void)
{
    double dt, vx, vy, vz, life;
    uint32_t left, p;
    int i;

    if (!n2_u32(G_PARTICLES_ON) || !n2_u32(G_DUST_COUNT))
        return;
    dt = n2_f32(G_DT);
    left = n2_u32(G_DUST_COUNT);
    for (i = 0; i < 256; i++) {
        p = DUST + DUST_SIZE * (uint32_t)i;
        if (n2_u16(p) == 0)
            continue;
        vx = n2_f32(p + 0x10);
        vy = n2_f32(p + 0x14);
        vz = n2_f32(p + 0x18);
        vx = F(vx - vx * dt);                  /* damping */
        vz = F(vz - vz * dt);
        vy = F(vy - vy * dt - dt * -3.0);      /* and a slow rise */
        n2_put_f32(p + 4, vx * dt + n2_f32(p + 4));
        n2_put_f32(p + 8, vy * dt + n2_f32(p + 8));
        n2_put_f32(p + 0x10, vx);
        n2_put_f32(p + 0xc, vz * dt + n2_f32(p + 0xc));
        n2_put_f32(p + 0x14, vy);
        n2_put_f32(p + 0x18, vz);
        n2_put_f32(p + 0x28, n2_fmod(n2_f32(p + 0x2c) * dt + n2_f32(p + 0x28), n2_f32(G_TWO_PI)));
        life = F(n2_f32(p + 0x20) - dt);
        n2_put_f32(p + 0x20, life);
        if (!(life >= 0.0)) {
            n2_put_i16(p, 0);
            n2_put_u32(G_DUST_COUNT, n2_u32(G_DUST_COUNT) - 1u);
        }
        if (--left == 0)
            return;
    }
}

/* ------------------------------------------------------------ sparks 0x411020 */

N2_API void __cdecl n2_spark_frame(void)
{
    double dt, vx, vy, vz, life;
    uint32_t n, left, s;
    int i;

    if (!n2_u32(G_PARTICLES_ON) || !n2_u32(G_SPARK_COUNT))
        return;
    dt = n2_f32(G_DT);
    n = left = n2_u32(G_SPARK_COUNT);
    for (i = 0; i < 256; i++) {
        s = SPARKS + SPARK_SIZE * (uint32_t)i;
        if (n2_u16(s) == 0)
            continue;
        vx = n2_f32(s + 0x1c);
        vy = n2_f32(s + 0x20);
        vz = n2_f32(s + 0x24);
        vy = F(vy - vy * dt * 0.01);           /* 1 % per second drag */
        vx = F(vx - vx * dt * 0.01);
        vz = F(vz - vz * dt * 0.01);
        n2_put_f32(s + 0x24, vz);
        vy = F(vy - dt);                       /* gravity */
        n2_put_f32(s + 0x1c, vx);
        n2_copy(s + 0x10, s + 4, 12);          /* previous position */
        n2_put_f32(s + 4, n2_f32(s + 4) - vx * dt * -10.0);
        n2_put_f32(s + 8, n2_f32(s + 8) - vy * dt * -10.0);
        life = F(n2_f32(s + 0x2c) - dt);
        n2_put_f32(s + 0x20, vy);
        n2_put_f32(s + 0x2c, life);
        n2_put_f32(s + 0xc, n2_f32(s + 0xc) - vz * dt * -10.0);
        if (!(life >= 0.0)) {
            n2_put_i16(s, 0);
            n--;
        }
        if (--left == 0)
            break;
    }
    n2_put_u32(G_SPARK_COUNT, n);
}

/* ------------------------------------------------------------ target lock 0x447d00 */

/* crosshair kind per item slot 0..21: 1 plain, 2 / 3 lock-on, 0 none */
static const uint8_t crosshair[22] = {
    1, 0, 0, 1, 0, 0, 3, 3, 1, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 0, 2
};

/* fcomp against 0.0 tested on C3: equal, or unordered */
static int zero_or_nan(double v)
{
    return v == 0.0 || v != v;
}

/* offline: the item's own effect must not already run on car c */
static int target_free(int slot, uint32_t c)
{
    switch (slot) {
    case 7:  return zero_or_nan(n2_f32(c + 0x510));
    case 13: return zero_or_nan(n2_f32(c + 0x98));
    case 16: return zero_or_nan(n2_f32(c + 0x500));
    case 17: return zero_or_nan(n2_f32(c + 0x50c));
    case 18: return zero_or_nan(n2_f32(c + 0x508));
    case 19: return zero_or_nan(n2_f32(c + 0x504)) && n2_i16(c + 0x270) != 0;
    default: return 1;
    }
}

N2_API void __cdecl n2_target_lock(void)
{
    int p, slot, kind, i;
    uint32_t pc, c;
    double ax, ay, az, best, x, y, z, px, py, pz, d, u, v, w, dist, half;

    n2_put_u32(G_LOCK, 0xffffffffu);
    n2_put_u32(G_CROSSHAIR, 0);
    p = n2_i32(G_PLAYER);
    if (p < 0)
        return;
    pc = CARS + CAR_SIZE * (uint32_t)p;
    slot = n2_i16(pc + 0x3da);
    if (slot < 0 || n2_i16(DRV_SLOTS + DRIVER * (uint32_t)p + 8u * (uint32_t)slot) < 0 || slot > 21)
        return;
    kind = crosshair[slot];
    if (!kind)
        return;
    n2_put_u32(G_CROSSHAIR, (uint32_t)kind);
    if (!(kind & 2) || n2_i32(CAR_COUNT) < 2)
        return;
    ax = n2_f32(pc + 0xf8);                   /* the player's forward axis */
    ay = n2_f32(pc + 0x104);
    az = n2_f32(pc + 0x110);
    best = 100000.0;
    for (i = 0; i < n2_i32(CAR_COUNT); i++) {
        if (i == p)
            continue;
        c = CARS + CAR_SIZE * (uint32_t)i;
        if (!n2_u32(G_NET_HOST) && !target_free(slot, c))
            continue;
        x = n2_f32(c + 0xac);
        y = n2_f32(c + 0xb0);
        z = n2_f32(c + 0xb4);
        px = n2_f32(pc + 0xac);
        py = n2_f32(pc + 0xb0);
        pz = n2_f32(pc + 0xb4);
        d = F((x - px) * ax + (y - py) * ay + (z - pz) * az);    /* distance ahead */
        if (!(d > 0.0) || !(d < 1000.0))
            continue;
        u = F(d * ax + px - x);                                  /* side offset */
        v = F(d * ay + py - y);
        w = F(d * az + pz - z);
        dist = F(sqrt(u * u + v * v + w * w));
        /* the original's tests pass when below or unordered */
        if (dist >= best || dist / d >= 0.2)
            continue;
        n2_put_u32(G_LOCK, (uint32_t)i);
        half = F(n2_f32(pc + 0x490) * 0.5);
        best = dist;
        n2_put_f32(G_AIM, n2_f32(c + 0xf4) * half + x);
        n2_put_f32(G_AIM + 4, n2_f32(c + 0x100) * half + y);
        n2_put_f32(G_AIM + 8, n2_f32(c + 0x10c) * half + z);
    }
}
