/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - a race from its options to the last frame: race set-up, session start and the
 * order of one frame. C version of the parts of tools/race.py that were not in C yet (see
 * there for the notes); tools/native_check.py compares both. Offline races only.
 */
#include <math.h>
#include "world.h"
#include "race.h"
#include "controls.h"
#include "items_ai.h"
#include "items_fire.h"
#include "items_fx.h"
#include "items_pick.h"
#include "items_proj.h"
#include "tail_fx.h"
#include "tail_misc.h"
#include "sound.h"

#define OPTS        0x4d3e14u     /* the menu's race options */
#define MODE        0x4ab894u
#define LAPS        0x4ab818u
#define END_CLOCK   0x4ab814u     /* < 0 countdown, > 0 seconds since the end */
#define TIME        0x4d4048u
#define DT2         0x4d4650u
#define PLAYER      0x4ab8c0u
#define FL          0xa8u
#define CAR(c)      (CARS + CAR_SIZE * (uint32_t)(c))

static n2_cam_loc g_loc;                                 /* what the sound block keeps during a race */

static void zero(const uint32_t *a, int n) { while (n--) n2_put_u32(a[n], 0); }
#define ZERO(list)  zero(list, (int)(sizeof list / sizeof *list))

void n2_world_reset(void)                                /* 0x43168a..0x43178a */
{
    static const uint32_t clear[] = {0x4a3a74, 0x49ca88, 0x4a3a7c, 0x48d510, 0x48d50c, 0x4c47f4, 0x4c47f0, 0x4c42a4,
                                     0x4c42a8, 0x4a3a80, 0x49930c, 0x4c3194, 0x49ca8c};
    static const uint32_t pool[][3] = {{0x4c3998, 0x48, 32}, {0x4c47f8, 0x48, 32}, {0x4c42b0, 0x54, 16}, {0x49c788, 0x18, 32},
                                       {0x4c3198, 0x40, 32}, {0x4c50f8, 0x50, 32}, {0x49ca90, 0x38, 8}, {0x49c710, 0x14, 6}};
    uint32_t i, k;
    ZERO(clear);
    n2_put_u32(0x499154, 0xffffffffu), n2_put_u32(0x485000, 0xffffffffu), n2_put_u32(0x4c3190, 0xffffffffu);
    for (i = 0; i < 256; i++)
        n2_put_i16(0x49cc50u + 0x30 * i, 0);
    for (k = 0; k < sizeof pool / sizeof *pool; k++)
        for (i = 0; i < pool[k][2]; i++)
            n2_put_i16(pool[k][0] + pool[k][1] * i, -1);
}

int n2_race_setup(int drivers, char level[13])           /* 0x423080; modes 0, 1, 4 and 5 */
{
    int mode = n2_i16(OPTS + 0x1e), c, wet = n2_i16(OPTS + 0x1c) == 2 || n2_i16(OPTS + 0x1c) == 3;
    double t = n2_f32(OPTS + 0x24);
    if (drivers < 1 || drivers > 8 || (mode != 0 && mode != 1 && mode != 4 && mode != 5))
        return 0;
    n2_put_u32(0x4c66cc, (uint32_t)drivers);
    for (c = 0; c < drivers; c++)                        /* wet tyres for rain and snow */
        n2_put_i16(0x4c5b88u + 372u * (uint32_t)c, (int16_t)wet);
    n2_put_u32(0x4d3e4c, 0), n2_put_i16(0x4d3e54, 0);
    n2_put_u32(0x4b2d98, (uint32_t)n2_i16(OPTS + 0x18));
    n2_put_u32(0x4b2fb4, (uint32_t)n2_i16(OPTS + 0x1c));
    n2_put_u32(0x4990c0, (uint32_t)n2_i16(OPTS + 0x3e));
    n2_put_u32(0x4b2dcc, (uint32_t)n2_i16(OPTS + 0x1a));
    n2_put_u32(MODE, (uint32_t)mode);
    n2_put_u32(0x4ab868, !(t == 0.0 || t != t));
    if (n2_u32(0x4ab868))
        n2_put_f32(0x4ab874, t);
    c = mode ? 100 : n2_i16(OPTS + 0x3c);                /* strength of the opponents */
    n2_put_u32(0x46d254, (uint32_t)c);
    n2_put_f32(0x4af528, mode ? 1.0 : c * 0.01);
    n2_put_u32(0x4ab89c, mode == 1 ? 1 : mode == 4 ? 2 : 0);
    n2_put_f32(0x4ab8a8, n2_i16(OPTS + 0x44) * 0.01);
    n2_put_u32(0x4ab88c, 0xffffffffu);
    n2_put_u32(0x4c5b04, 0);
    n2_put_u32(LAPS, (uint32_t)n2_i16(OPTS + 0x20));
    n2_put_f32(0x4ab848, n2_i16(OPTS + 0x46) * 0.01);
    n2_put_u32(0x4ba188, 0);
    if (mode == 5) {
        for (c = 0; c < drivers && n2_i16(N2_DRIVERS + 0x92 + 372u * (uint32_t)c) != 1; c++)
            ;
        if (c == drivers)
            return 0;
        n2_put_u32(0x4ab88c, (uint32_t)c);
    }
    n2_text(OPTS + 12, level, 13);
    if (n2_i16(OPTS + 0x1a))
        level[0] = 'R';
    return 1;
}

static void item_slots(void)                             /* 0x444b80 */
{
    int c, j, k, n = n2_i32(CAR_COUNT);
    uint32_t d;
    for (c = 0; c < n; c++) {
        int first = -1, used = 0;
        d = N2_DRIVERS + 0x96 + 372u * (uint32_t)c;
        for (j = 21; j >= 0; j--)
            if (n2_i16(d + 8u * (uint32_t)j) >= 0)
                first = j, used++;
        n2_put_i16(CAR(c) + 0x3da, (int16_t)first), n2_put_i16(CAR(c) + 0x3dc, (int16_t)used);
    }
    d = N2_DRIVERS + 0x96 + 372u * (uint32_t)n2_i32(PLAYER);
    for (k = 0; k < 8; k++) {
        int v = -1;
        for (j = 0; j < 22 && v < 0; j++)
            if (n2_i16(d + 8u * (uint32_t)j) == 0 && n2_i16(d + 8u * (uint32_t)j + 6) == k)
                v = j;
        n2_put_i16(0x4ab850u + 2u * (uint32_t)k, (int16_t)v);
    }
}

void n2_item_slots(void) { item_slots(); }

static double side_offset(uint32_t a)
{
    return n2_road_offset(n2_f32(a + 0xac), n2_f32(a + 0xb0), n2_f32(a + 0xb4), n2_i32(a + 0xec));
}

void n2_session_start(int autopilot)                     /* 0x41e710..0x41edc1 */
{
    static const uint32_t clear[] = {0x4ab870, 0x4ab810, 0x4ab86c, 0x4ab84c, 0x499308, 0x4c01dc, 0x4ab898, 0x4ab8b8, 0x4ab8b0,
                                     0x4ab878, 0x4a3a74, 0x49ca88, 0x4ab828, 0x4ab830, 0x4ab860, 0x484d70},
                          clocks[] = {G_DT, DT2, TIME, 0x4db4c8, 0x4ab80c, 0x4ab824, 0x484d80, 0x4ab880};
    uint32_t road = n2_u32(ROAD_BASE), k;
    int n = n2_i32(CAR_COUNT), slot, c, r, pl, rev = n2_u32(0x4b2dcc) != 0;
    double zl = rev ? 85.0 : -30.0, zr = rev ? 95.0 : -40.0, bx = n2_f32(road), by = n2_f32(road + 4), bz = n2_f32(road + 8);
    if (n2_i32(0x4d82ac) < 0)
        n2_put_u32(0x4d5180, 0);
    r = n2_rand() % 25;
    memset(&g_loc, 0, sizeof g_loc);
    ZERO(clear);
    n2_put_f32(0x4ab800, (((double)n2_i32(LAPS) - r * -0.01) - -0.5) * n2_f32(0x4af530));     /* no pit stop after this */
    n2_put_u32(END_CLOCK, 0xc09fae14u);                  /* -4.99 s */
    for (slot = 0; slot < n; slot++) {                   /* the grid, two rows */
        uint32_t a;
        int odd = slot & 1;
        double x, z, kk, ln;
        for (c = 0; c < n && n2_i16(N2_DRIVERS + 0x92 + 372u * (uint32_t)c) - 1 != slot; c++)
            ;
        if (c == n)
            continue;
        a = CAR(c);
        n2_grid_place(a, n2_i32(ROAD_COUNT) - 4);
        x = F((odd ? 25.0 : -25.0) + bx), z = F((odd ? zr : zl) + bz);
        n2_put_f32(a + 0xac, x), n2_put_f32(a + 0xb0, by), n2_put_f32(a + 0xb4, z);
        kk = n2_f32(a + 0x78);
        n2_put_f32(a + 0x408, x - n2_f32(a + 0xf8) * kk);
        n2_put_f32(a + 0x40c, by - n2_f32(a + 0x104) * kk);
        n2_put_u32(a + 0x2c, 0);
        n2_put_f32(a + 0x410, z - n2_f32(a + 0x110) * kk);
        ln = n2_f32(a + 0x74) - n2_f32(a + 0x70);
        if (rev && odd)
            zr = F((ln + zr) - -15.0);
        else if (rev)
            zl = F((ln + zl) - -15.0);
        else if (odd)
            zr = F(zr - (ln - -15.0));
        else
            zl = F(zl - (ln - -15.0));
    }
    item_slots();
    pl = n2_i16(0x4d3e40);
    n2_put_u32(PLAYER, (uint32_t)pl), n2_put_u32(0x4af498, (uint32_t)pl);
    n2_put_u32(0x4af52c, 0xffffffffu);
    for (k = 0; k < 16; k += 4)
        n2_put_u32(CAR(pl) + 0x4b4 + k, 0);
    n2_put_i16(0x4c3108, -1);
    n2_put_i16(0x4ab838u + 2u * (uint32_t)pl, 0);
    n2_put_u32(0x4c16f4, 0xffffffffu);
    ZERO(clocks);
    for (c = 0; c < n; c++)
        n2_put_f32(CAR(c) + 0x414, side_offset(CAR(c)));
    n2_put_u32(0x4ab808, n2_u32(0x46d258 + 4u * n2_u32(0x4d5180)));        /* start message, 4 s */
    n2_put_f32(0x4ab880, 4.0);
    n2_put_u32(0x4990d4, n2_u32(0x4e1ca0));
    n2_put_i16(0x4d3e42, 0);
    if (autopilot)
        n2_put_u32(PLAYER, 0xffffffffu);
}

/* ---- one frame ---- */
static void race_clock(void)                             /* 0x422bd9, 0x422d0e */
{
    double e = n2_f32(END_CLOCK);
    if (e < 0.0) {
        e = F(n2_f32(DT2) + e);
        n2_put_f32(END_CLOCK, e < 0.0 ? e : 0.0);
        e = n2_f32(END_CLOCK);
    }
    if (e > 0.0) {
        uint32_t o = 0x4ab838u + 2u * (uint32_t)n2_i16(0x4d3e40);
        n2_put_f32(END_CLOCK, n2_f32(DT2) + e);
        if (n2_f32(END_CLOCK) > 10.0 && !n2_i16(o))
            n2_put_i16(o, -1);
    }
}

static void power_timers(void)                           /* 0x41f9e7..0x41fac0 */
{
    int c, n = n2_i32(CAR_COUNT);
    for (c = 0; c < n; c++) {
        uint32_t a = CAR(c);
        double t = n2_f32(a + 0x98), x, y;
        if (t > 0.0) {
            double k = 0.5;
            t = F(t - n2_f32(G_DT));
            if (t < 0.0)
                t = 0.0;
            n2_put_f32(a + 0x98, t);
            if (t > 14.0)
                k = F(1.0 - (15.0 - t) * 0.5);
            if (t < 1.0)
                k = F(1.0 - t * 0.5);
            n2_put_f32(a + 0x90, k);
        } else
            n2_put_f32(a + 0x90, 1.0);
        x = n2_f32(a + 0x90), y = n2_f32(a + 0x94);
        if (x == x && y == y && x != y) {
            n2_put_f32(a + 0x94, x);
            n2_car_constants(c);
        }
    }
}

static void rivalry(void)                                /* 0x41fad8, mode 4: everybody against the last one */
{
    int c, n = n2_i32(CAR_COUNT), low = 0;
    double t = F(n2_f32(0x4ab8b0) + n2_f32(G_DT)), k = 2.0;
    n2_put_f32(0x4ab8b0, t);
    if (!(t >= 0.5))
        return;
    n2_put_f32(0x4ab8b0, t - 0.5);
    for (c = 0; c < n; c++) {
        double v = n2_f32(CAR(c) + 0x524);
        if (n2_person(c)) {
            v = v - 0.2;
            if (k > v)
                low = c, k = F(v);
        } else if (!(v >= k))
            low = c, k = v;
    }
    for (c = 0; c < n; c++)
        if (!(n2_u32(CAR(c) + FL) & 0x20000) && !n2_person(c)) {
            uint32_t o = CAR(c) + 0x4b4 + 2u * (uint32_t)low;
            n2_put_i16(o, (int16_t)(n2_i16(o) + 1));
        }
}

static void wreck_smoke(uint32_t a)                      /* 0x41fc89..0x41ff33 */
{
#define A(o) n2_f32(a + (o))
    double t = F(A(0x574) - n2_f32(G_DT));
    n2_put_u32(a + 0x228, 0), n2_put_f32(a + 0x22c, 0.5), n2_put_u32(a + 0x2b8, 0);
    n2_put_f32(a + 0x574, t);
    while (!(t >= 0.0)) {
        double u, v, w = A(0x18c), x, y, z, sa, sb, sc, vx, vy, vz;
        t = F(t - -0.1);
        n2_put_f32(a + 0x574, t);
        u = F(((double)(n2_rand() % 1000) * A(0x6c)) * 0.002 - A(0x6c));
        v = F(A(0x70) - ((double)(n2_rand() % 1000) * (A(0x74) - A(0x70))) * -0.001);
        x = F(((v * A(0xf8) + w * A(0xf4)) + u * A(0xf0)) + A(0xac));
        y = F(((w * A(0x100) + u * A(0xfc)) + v * A(0x104)) + A(0xb0));
        z = F(((v * A(0x110) + w * A(0x10c)) + u * A(0x108)) + A(0xb4));
        sa = F((n2_rand() & 0xff) / 128.0 - 1.0);
        sb = F((n2_rand() & 0x1f) / 15.0);
        sc = n2_rand() & 0xf;
        vx = F(A(0x114) * 10.0 - (x - A(0xac)) * -0.05);
        vy = F(F(sc - -7.0) - A(0x118) * -10.0);
        vz = F(A(0x11c) * 10.0 - (z - A(0xb4)) * -0.05);
        n2_spawn_particle(x, y, z, vx, vy, vz, F(sa - -4.5), F(sb - -3.0), 0);
    }
#undef A
}

static void person(uint32_t a, int c)                    /* whose hands the controls read: 0x4ab8c0, see n2mem.h */
{
#ifdef N2_NATIVE
    if (n2_people()) {
        uint32_t word = n2_u32(0x4d3e3c), seat = N2_SEAT(c);
        n2_put_u32(PLAYER, (uint32_t)c), n2_put_u32(0x4c3190, n2_u32(seat + 8));       /* the car aimed at */
        n2_put_u32(0x4d3e3c, n2_u32(seat + 4) & N2_SEAT_PEDAL ? word & ~0x10000u : word | 0x10000u);
        n2_player_controls(a);
        n2_put_u32(0x4d3e3c, word), n2_put_u32(PLAYER, 0xffffffffu);
        return;
    }
#endif
    (void)c;
    n2_player_controls(a);
}

static void aims(void)                                   /* the target lock of everybody who drives by hand */
{
#ifdef N2_NATIVE
    int c;
    for (c = 0; c < 8; c++)
        if (n2_people() >> c & 1) {
            n2_put_u32(PLAYER, (uint32_t)c);
            n2_target_lock();
            n2_put_u32(N2_SEAT(c) + 8, n2_u32(0x4c3190)), n2_put_u32(N2_SEAT(c) + 0x18, n2_u32(0x4c42ac));
            n2_copy(N2_SEAT(c) + 0xc, 0x4c4298, 12);
            n2_put_u32(PLAYER, 0xffffffffu);
        }
    if (n2_together())
        return;
#endif
    n2_target_lock();
}

/* What only one computer's picture and speakers need draws its random numbers apart when several race together: it
 * depends on the car that is watched. */
static uint32_t apart(uint32_t seed)
{
    uint32_t was = n2_u32(SEED);
    if (n2_together())
        n2_put_u32(SEED, seed ? seed : was);
    return was;
}

static void drivers(void)                                /* 0x41fbe5..0x41ff53 */
{
    int c, n = n2_i32(CAR_COUNT);
    for (c = 0; c < n; c++) {
        uint32_t a = CAR(c), fl = n2_u32(a + FL);
        if (fl & 0x40000 && n2_f32(END_CLOCK) >= 0.0
            && (n2_i32(MODE) != 5 || c == n2_i32(0x4ab88c) || n2_f32(TIME) > 15.0))
            n2_put_u32(a + FL, fl & 0xfffbffffu);
        if (n2_u32(a + FL) & 0x20000)
            wreck_smoke(a);
        else if (n2_person(c))
            person(a, c);
        else
            n2_driver_ai(a);
        n2_put_u32(a + FL, n2_u32(a + FL) & 0xffffbfffu);
    }
}

static uint32_t snd(uint32_t sound, uint32_t mode, float vol)
{
    uint32_t a[4];
    a[0] = sound, a[1] = 0, a[2] = mode;
    memcpy(&a[3], &vol, 4);
    return n2_fx(0x452540, 4, a);
}

static void car_damage(void)                             /* 0x421a03..0x421cc5: what damage at 100 % does, announcements */
{
    int c, k, n = n2_i32(CAR_COUNT), cam = n2_i32(0x4af498);
    uint32_t word = n2_u32(OPTS + 0x28);
    for (c = 0; c < n; c++) {
        uint32_t a = CAR(c), fl = n2_u32(a + FL), was = fl;
        double worst = 0;
        for (k = 0; k < 12; k++) {
            uint32_t d = a + 0x514 + 4u * (uint32_t)k;
            double v = n2_f32(d);
            if (fl & 0x80000 || n2_u32(0x4d465c) || !(word & 0x20000) || n2_u32(0x4ba188) || n2_i32(MODE) == 1) {
                n2_put_u32(d, 0);
                continue;
            }
            if ((k == 0 || k == 4 || k == 8) && v > worst)
                worst = v;
            if (!(v >= 1.0))
                continue;
            if (k == 1 && (fl & 0x18000) != 0x18000) {   /* a tyre bursts */
                uint32_t r[6];
                float far_off = 40, vol = 1;
                n2_put_u32(a + FL, fl |= 0x18000);
                snd(6, 1, c == cam ? 1.0f : 0.5f);
                if (c == cam)
                    n2_put_f32(0x4ab880, 4.0), n2_put_u32(0x4ab808, 0x46d7a0);
                r[0] = 6, r[1] = n2_u32(a + 0xac), r[2] = n2_u32(a + 0xb0), r[3] = n2_u32(a + 0xb4);
                memcpy(&r[4], &far_off, 4), memcpy(&r[5], &vol, 4);
                n2_fx(0x43b610, 6, r);
            } else if (k == 0 || k == 4 || k == 8) {     /* out of the race */
                n2_put_u32(a + FL, fl |= 0x20000);
                if (c == cam && !n2_together())
                    n2_put_u32(0x4990c0, 1);
            }
            n2_put_f32(d, 1.0);
        }
        if (worst > 1.0)
            worst = 1.0;
        if (!(word & 0x400000))
            continue;
        if ((was ^ fl) & 0x20000 && c == cam && n2_i32(MODE) != 4) {
            snd(0x18, 3, 1);
            n2_put_f32(a + 0x4e0, 1.0);
        } else if (n2_f32(TIME) > 1.0 && c == cam && n2_i32(MODE) == 0 && worst >= 0.8) {
            double level = worst >= 0.95 ? 0.95 : 0.8;
            if (n2_f32(a + 0x4e0) < level && (int32_t)snd(level > 0.9 ? 0x17 : 0x19, 3, 1) >= 0)
                n2_put_f32(a + 0x4e0, worst);
        } else if (!(n2_f32(TIME) > 1.0 && c == cam && n2_i32(MODE) == 0))
            n2_put_f32(a + 0x4e0, worst);
    }
}

static void after_physics(void)                          /* 0x41ffc2..0x4219d1 */
{
    int c, n = n2_i32(CAR_COUNT);
    unsigned wrecked = 0;
    for (c = 0; c < n; c++)
        wrecked += (n2_u32(CAR(c) + FL) & 0x20000) != 0;
    n2_put_u32(0x4ab8b8, wrecked);
    for (c = 0; c < n; c++) {
        uint32_t a = CAR(c);
        n2_put_u32(a + 0xec, (uint32_t)n2_road_segment((float)n2_f32(a + 0xac), (float)n2_f32(a + 0xb0), (float)n2_f32(a + 0xb4), n2_i32(a + 0xec)));
        n2_put_f32(a + 0x414, side_offset(a));
        n2_lap_update(a);
    }
    n2_ranking();
    if (n2_u32(0x46f5dc))
        n2_car_sounds(&g_loc);
    n2_dust_frame();
    n2_spark_frame();
    n2_item_frame();
    n2_proj_frame();
    n2_fxobj_frame();
    n2_pickup_frame();
    n2_boom_frame();
    n2_pool5_frame();
    n2_pool8_frame();
    n2_fx_frame();
    n2_mark_frame();
    if (n2_u32(0x485724))
    {
        uint32_t seed = apart(0);
        n2_precip_frame();
        apart(seed);
    }
    aims();
    if (n2_i32(MODE) != 4)
        for (c = 0; c < n; c++)
            n2_pit_stop(CAR(c));
    car_damage();
    if (n2_u32(0x46f5dc))
    {
        uint32_t seed = apart(0);
        n2_ambient_frame(n2_u32(CAR(n2_i32(0x4af498)) + 0xec));
        apart(seed);
    }
}

void n2_race_frame(double dt)
{
    int c, n = n2_i32(CAR_COUNT);
    n2_put_f32(G_DT, dt), n2_put_f32(DT2, dt);
    n2_put_f32(TIME, n2_f32(TIME) + F(dt));
    race_clock();
    power_timers();
    n2_slipstream();
    n2_road_extents();
    if (n2_i32(MODE) == 4)
        rivalry();
    drivers();
    for (c = 0; c < n && n2_f32(G_DT) > 0.0; c++)
        n2_physics_step(CAR(c), (float)dt);
    after_physics();
}
