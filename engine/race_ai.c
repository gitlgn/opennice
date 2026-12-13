/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - race logic and driver AI (tools/race.py in C): road offset and
 * distance, slipstream, road extents, laps and timers, ranking, pit stops and
 * the computer driver (speed plan, brake distance, pit lane states, traffic,
 * overtaking, lane choice and steering, pedals).
 *
 * Floating point as race.py: engine floats read as double, arithmetic double,
 * F() rounds like a store to a float field.
 */
#include <math.h>
#include "race.h"

#define ROAD_BASE   0x4b2fb0u
#define ROAD_COUNT  0x4b2e70u
#define ROAD_SIZE   0x68u
#define G_DT        0x4d404cu
#define G_DT2       0x4d4650u
#define G_TIME      0x4d4048u
#define G_PLAYER    0x4ab8c0u
#define G_MODE      0x4ab894u
#define G_LAPS      0x4ab818u
#define G_FINISHED  0x4ab86cu
#define G_WRECKED   0x4ab8b8u
#define G_END       0x4ab814u
#define G_LAP_LEN   0x4af530u
#define DRIVERS     0x4c5b2cu
#define DRIVER_SIZE 372u
#define FL          0xa8u
#define G_CATCHUP   0x4ab878u
#define G_OPTIONS   0x4d3e3cu
#define G_PIT_FROM  0x4b2d5cu
#define G_PIT_TO    0x4b2d60u
#define G_PIT_RIGHT 0x4b2da4u
#define G_PIT_LEFT  0x4b2d9cu
#define G_MSG_TIME  0x4ab880u
#define G_MSG       0x4ab808u
#define G_GRIP      0x4af528u
#define G_PIT_IN    0x4b2d50u
#define G_PIT_STOP  0x4b2d58u
#define G_PIT_OUT   0x4b2d64u
#define G_PIT_EXIT  0x4b2d68u
#define G_PIT_SIDE  0x4b2da0u
#define G_PIT_LAST  0x4ab800u
#define G_VIEW      0x4af498u
#define SND_EVENT   0x442b50u   /* car sound / driver speech (car index) */
#define AI_ITEMS    0x42c0f0u   /* computer driver's item use (car) */

#define CAR(c)   (CARS + CAR_SIZE * (uint32_t)(c))
#define FA(o)    n2_f32(a + (o))
#define IA(o)    n2_i32(a + (o))
#define UA(o)    n2_u32(a + (o))
#define PA(o, v) n2_put_f32(a + (o), (v))
#define PIA(o, v) n2_put_u32(a + (o), (uint32_t)(v))

static int ncars(void) { return n2_i32(CAR_COUNT); }
static void put_i16(uint32_t at, int v) { n2_put_i16(at, (int16_t)(v & 0xffff)); }
static int car_index(uint32_t a) { return (int)((a - CARS) / CAR_SIZE); }

/* x87 'not equal' (fcomp + test ah,0x40): NaN compares equal */
static int isnz(double x) { return x != 0.0 && x == x; }

/* x87 fsqrt: negative -> indefinite NaN (sqrtsd does the same) */
static double xsqrt(double x) { return sqrt(x); }

static int irem(int a, int b)
{
    int r;
    if (b == 0)
        return 0;                       /* the original would fault (idiv) */
    r = (a < 0 ? -a : a) % (b < 0 ? -b : b);
    return a < 0 ? -r : r;
}

/* ------------------------------------------------------------ road */
static void road_param(double x, double y, double z, uint32_t a, uint32_t b,
                       double *d0, double *d1, double *t)
{
    double P[3], A[3], Q[3], B[3], Ax, Ay, Az, Dx, Dy, Dz;
    int k;
    for (k = 0; k < 3; k++) {
        P[k] = n2_f32(a + 4 * k);
        Q[k] = n2_f32(b + 4 * k);
    }
    A[0] = n2_f32(a + 0xc); A[1] = n2_f32(a + 0x18); A[2] = n2_f32(a + 0x24);
    B[0] = n2_f32(b + 0xc); B[1] = n2_f32(b + 0x18); B[2] = n2_f32(b + 0x24);
    *d0 = F(((x - P[0]) * A[0] + (y - P[1]) * A[1]) + (z - P[2]) * A[2]);
    Ax = F(*d0 * A[0] + P[0]); Ay = F(*d0 * A[1] + P[1]); Az = F(*d0 * A[2] + P[2]);
    *d1 = F(((x - Q[0]) * B[0] + (y - Q[1]) * B[1]) + (z - Q[2]) * B[2]);
    Dx = F((*d1 * B[0] + Q[0]) - Ax);
    Dy = F((*d1 * B[1] + Q[1]) - Ay);
    Dz = F((*d1 * B[2] + Q[2]) - Az);
    *t = F(n2_div(((z - Az) * Dz + (x - Ax) * Dx) + (y - Ay) * Dy, (Dx * Dx + Dy * Dy) + Dz * Dz));
}

/* 0x4167f0 */
N2_API double __cdecl n2_road_offset(double x, double y, double z, int idx)
{
    int n = n2_i32(ROAD_COUNT), j = idx + 1;
    uint32_t base = n2_u32(ROAD_BASE);
    double d0, d1, t;
    if (j >= n)
        j -= n;
    road_param(x, y, z, base + ROAD_SIZE * (uint32_t)idx, base + ROAD_SIZE * (uint32_t)j, &d0, &d1, &t);
    return F((1.0 - t) * d0 + t * d1);
}

/* 0x416420 (the next point is idx + 1 without wrap-around) */
static double road_distance(double x, double y, double z, int idx)
{
    uint32_t a = n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)idx;
    double d0, d1, t, s0;
    road_param(x, y, z, a, a + ROAD_SIZE, &d0, &d1, &t);
    s0 = n2_f32(a + 0x30);
    return (n2_f32(a + ROAD_SIZE + 0x30) - s0) * t + s0;
}

/* 0x43a060 */
N2_API void __cdecl n2_slipstream(void)
{
    int n = ncars(), c, o, k;
    for (c = 0; c < n; c++) {
        uint32_t a = CAR(c);
        double px = FA(0xac), py = FA(0xb0), pz = FA(0xb4), R[9];
        PA(0x250, 1.0);
        for (k = 0; k < 9; k++)
            R[k] = FA(0xf0 + 4 * k);
        for (o = 0; o < n; o++) {
            uint32_t b = CAR(o);
            double dx, dy, dz, side, fwd, kk;
            if (o == c)
                continue;
            dy = F(n2_f32(b + 0xb0) - py);
            dz = F(n2_f32(b + 0xb4) - pz);
            dx = F(n2_f32(b + 0xac) - px);
            side = R[0] * dx;
            fwd = F((R[8] * dz + R[5] * dy) + R[2] * dx);
            side = F((side + R[6] * dz) + R[3] * dy);
            if (fwd < 0.0)
                continue;
            fwd = F(n2_div(fwd, n2_f32(b + 0x238) / 5.0));
            if (fwd > 100.0)
                continue;
            if (side < 0.0)
                side = F(-side);
            side = F(n2_div(side * 20.0, fwd + 20.0));
            if (side > 2.0)
                continue;
            side = F(2.0 - side * 0.1);
            if (side > 1.0)
                side = 1.0;
            kk = F((1.0 - fwd / 100.0) * side);
            kk = F(kk + kk);
            if (kk > 1.0)
                kk = 1.0;
            kk = F(1.0 - kk);
            if (kk < FA(0x250))
                PA(0x250, kk);
        }
    }
}

/* 0x428ee0 */
N2_API void __cdecl n2_road_extents(void)
{
    uint32_t base = n2_u32(ROAD_BASE);
    int c, e, n = ncars();
    for (c = 0; c < n; c++) {
        uint32_t a = CAR(c), rp = base + ROAD_SIZE * (uint32_t)IA(0xec);
        double M0 = n2_f32(rp + 0xc), M2 = n2_f32(rp + 0x14), M3 = n2_f32(rp + 0x18),
               M5 = n2_f32(rp + 0x20), M6 = n2_f32(rp + 0x24), M8 = n2_f32(rp + 0x2c);
        double R0 = FA(0xf0), R2 = FA(0xf8), R3 = FA(0xfc), R5 = FA(0x104), R6 = FA(0x108), R8 = FA(0x110);
        double wide = 0.0, hi = 0.0, lo = 0.0, vx, vy, vz, lat;
        for (e = 0; e < 8; e++) {
            double cx = FA(0x378 + 12 * e), cz = FA(0x380 + 12 * e), p, q, r, v;
            p = F(cx * R3 + cz * R5);
            q = F(cz * R2 + cx * R0);
            r = F(cx * R6 + cz * R8);
            v = F(fabs((p * M3 + r * M6) + q * M0));
            if (e == 0 || v > wide)
                wide = v;
            v = F((r * M8 + p * M5) + q * M2);
            if (e == 0) {
                hi = lo = v;
            } else {
                if (v > hi)
                    hi = v;
                if (v < lo)
                    lo = v;
            }
        }
        vx = FA(0x114); vy = FA(0x118); vz = FA(0x11c);
        lat = F((vx * M0 + vy * M3) + vz * M6);
        PA(0x418, wide);
        PA(0x41c, F(hi + 10.0));
        PA(0x420, F(lo - 3.0));
        PA(0x424, F(lat * 0.5));
    }
}

/* ------------------------------------------------------------ laps */
static void new_lap(int c, uint32_t a, uint32_t D, int lap, int n, double dt2)
{
    double tb = n2_f32(0x4ab874), v;
    if (lap <= n2_i32(G_LAPS) && n2_u32(0x4ab84c) == 0) {
        if (lap == 1)
            v = tb + 2.0;
        else if (FA(0x44) < 0.0)
            v = tb + FA(0x44);
        else if (lap == 2)
            v = (F(tb + 2.0) - FA(0x20)) + tb;
        else
            v = (tb - FA(0x20)) + tb;
        PA(0x44, F(v));
    }
    if (lap > 1) {
        double lt = FA(0x20), best;
        if (n2_f32(D + 0x158) == 0.0 || lt < n2_f32(D + 0x158))
            n2_put_u32(D + 0x158, UA(0x20));
        best = n2_f32(D + 0x158);
        if (n2_f32(0x4d3e48) > 0.0 && best < n2_f32(0x4d3e48)) {
            n2_put_u32(0x4d3e48, n2_u32(D + 0x158));
            n2_put_u32(0x4d3e4c, n2_u32(D + 0x158));
        }
        put_i16(D + 0x160, n2_i16(D + 0x160) + (n - IA(0x14)) + 1);
        PIA(0x24, UA(0x20));
        PA(0x40, 5.0);
        PA(0x38, 5.0);
        PA(0x34, F(n2_div(F(n2_f64(a + 0xa0) - FA(0x3c)), lt)));
    }
    PA(0x3c, F(n2_f64(a + 0xa0)));
    n2_put_f32(D + 0x15c, F(n2_f32(D + 0x15c) + FA(0x20)));
    PIA(0x20, 0);
    if (IA(0xc) > n2_i32(G_LAPS) || n2_u32(0x4ab84c) != 0) {
        if (n2_u32(0x4ab89c) == 0) {
            uint32_t fl;
            if (c == n2_i32(G_VIEW) && !n2_together())   /* the kind of view decides about smoke (phys_wheel.c) */
                n2_put_u32(0x4990c0, 1);
            fl = UA(FL);
            if (!(fl & 0x1000)) {
                int k = n2_i32(G_FINISHED);
                PIA(FL, fl | 0x1000);
                put_i16(a + 0x50, k);
                n2_put_u32(G_FINISHED, (uint32_t)(k + 1));
            }
            if (n2_person(c) && n2_person_done(c))
                n2_put_f32(G_END, F(n2_f32(G_END) + dt2));
            if (n2_f32(G_END) == 0.0 && n2_i32(G_FINISHED) >= n)
                n2_put_f32(G_END, F(n2_f32(G_END) + dt2));
        }
    }
}

/* 0x426ee0 */
N2_API void __cdecl n2_lap_update(uint32_t a)
{
    int c = car_index(a), n = ncars(), mode, add, idx, delta, half;
    uint32_t D = DRIVERS + DRIVER_SIZE * (uint32_t)c, fl, w;
    double dt = n2_f32(G_DT), dt2 = n2_f32(G_DT2), v;
    int k;
    if (c == n2_i32(G_PLAYER) && !(UA(FL) & 0x41000) && n2_i32(G_MODE) == 0) {
        int pos = IA(0x14), o;
        if (pos >= n - n2_i32(G_WRECKED)) {
            double gap = 0.0;
            for (o = 0; o < n; o++)
                if (n2_i32(CAR(o) + 0x14) == pos - 1)
                    gap = F(n2_f32(CAR(o) + 0x28) - FA(0x28));
            if (gap > 200.0)
                PA(0x54, F(dt + FA(0x54)));
        }
        if (pos < 4 && n2_f32(G_TIME) > 20.0) {
            double kk = F((double)(pos - 1));
            kk = F(kk / 2.0 + 1.0);
            PA(0x58, F(dt / kk + FA(0x58)));
        }
    }
    if (FA(0x2c) > 0.0) {
        v = F(FA(0x2c) - dt2);
        PA(0x2c, v);
        if (!(v > 0.0))
            PIA(0x2c, (UA(FL) & 0x4000) ? 0x3dcccccdu : 0u);
    }
    for (k = 0; k < 2; k++) {
        uint32_t o = k ? 0x40u : 0x38u;
        if (FA(o) > 0.0) {
            v = F(FA(o) - dt);
            PA(o, v < 0.0 ? 0.0 : v);
        }
    }
    mode = n2_i32(G_MODE);
    if (mode == 4 && !(UA(FL) & 0x20000))
        PIA(0x4c, n2_u32(G_TIME));
    if (c == n2_i32(0x4ab88c)) {
        if (IA(0x14) == 1) {
            PIA(0x48, 0);
        } else if (!(UA(FL) & 0x1000)) {
            v = F(dt + FA(0x48));
            PA(0x48, v);
            if (!(v < 30.0)) {
                PA(0x48, 30.0);
                PIA(FL, UA(FL) | 0x1000);
                while (n2_people())                  /* over for everybody */
                    for (k = 0; k < 8; k++)
                        n2_person_done(k);
                k = 0;
                n2_put_u32(G_PLAYER, 0xffffffffu);
                if (c == n2_i32(G_VIEW) && !n2_together())
                    n2_put_u32(0x4990c0, 1);
                n2_put_f32(G_END, F(n2_f32(G_END) + dt2));
            }
        }
    }
    if (n2_u32(0x4ab868) != 0 && IA(0xc) > 0 && !(UA(FL) & 0x1000) && !(FA(0x3ec) > 0.0))
        PA(0x44, F(FA(0x44) - dt2));
    fl = UA(FL);
    if (mode == 5)
        add = !((fl & 0x40000) && n2_f32(G_END) < 0.0);
    else
        add = !(fl & 0x40000);
    if (add)
        PA(0x20, F(dt2 + FA(0x20)));
    w = UA(FL) & 0xf;
    if (w == 0xf) {
        if (FA(0x440) > 0.8)
            PIA(0x43c, UA(0xec));
        else
            PA(0x440, F(dt + FA(0x440)));
    } else if (w == 0) {
        PIA(0x440, 0);
    }
    idx = IA(0xec);
    delta = (int32_t)((uint32_t)IA(0x10) - (uint32_t)idx);
    PIA(0x10, idx);
    half = n2_i32(ROAD_COUNT) / 2;
    if (delta < 0) {
        if (delta < -half && IA(8) == IA(0xc))
            PIA(8, IA(8) - 1);
    } else if (delta > half) {
        int lap;
        PIA(0x43c, idx);
        lap = IA(8) + 1;
        PIA(8, lap);
        if (lap > IA(0xc)) {
            PIA(0xc, lap);
            new_lap(c, a, D, lap, n, dt2);
        }
    }
    PA(0x30, F(road_distance(FA(0xac), FA(0xb0), FA(0xb4), idx)));
    PA(0x28, F(F((double)IA(8)) * n2_f32(G_LAP_LEN) + FA(0x30)));
}

/* ------------------------------------------------------------ ranking */
/* 0x427520 */
N2_API void __cdecl n2_ranking(void)
{
    int count, taken[8] = {0}, key[8], car[8], ne = 0, c, i, j, p, pl, n;
    double own, gap, t;
    if (n2_u32(0x4ba188))
        count = n2_u32(0x4c01d8) ? 1 : 2;
    else
        count = ncars();
    if (count == 1) {
        n2_put_u32(CARS + 0x14, 1);
        return;
    }
    for (c = 0; c < count && c < 8; c++) {
        uint32_t a = CAR(c);
        if (UA(FL) & 0x1000) {
            p = IA(0x14) - 1;
            if (p >= 0 && p < 8)
                taken[p] = 1;
        } else {
            key[ne] = n2_ftol(FA(0x28) * 10.0);
            car[ne++] = c;
        }
    }
    if (!ne)
        return;
    for (i = 1; i < ne; i++) {               /* 0x413a70: insertion sort, largest first */
        int kk = key[i], kc = car[i];
        if (key[i - 1] >= kk)
            continue;
        j = i;
        while (j > 0 && key[j - 1] <= kk) {
            key[j] = key[j - 1];
            car[j] = car[j - 1];
            j--;
        }
        key[j] = kk;
        car[j] = kc;
    }
    p = 0;
    for (i = 0; i < ne; i++) {
        while (p < 8 && taken[p])
            p++;
        p++;
        n2_put_u32(CAR(car[i]) + 0x14, (uint32_t)p);
    }
    n2_put_u32(G_CATCHUP, 0);
    pl = n2_i32(G_PLAYER);
    n = ncars();
    if (pl < 0 || n <= 1 || !(n2_u32(G_OPTIONS) & 0x2000) || n2_i32(G_MODE) == 4 || n2_i32(G_MODE) == 5)
        return;
    if (n2_i32(CAR(pl) + 0x14) != n)
        return;
    own = n2_f32(CAR(pl) + 0x28);
    gap = 1e6;
    for (c = 0; c < n; c++)
        if (c != pl) {
            double d = F(n2_f32(CAR(c) + 0x28) - own);
            if (!(d >= gap))
                gap = d;
        }
    if (!(gap > 600.0))
        return;
    t = F(F(gap - 600.0) / 900.0);
    if (t > 1.0)
        t = 1.0;
    n2_put_f32(G_CATCHUP, F(F(200.0 - t * 160.0) / 3.6));
}

/* ------------------------------------------------------------ pit stop */
/* 0x424be0 on a car: x minus its lap distance +0x30, wrapped into half a lap */
static double track_delta(uint32_t a, double x)
{
    double lap = n2_f32(G_LAP_LEN), d = F(x - FA(0x30));
    if (-lap * 0.5 > d)
        d = F(d + lap);
    if (!(lap * 0.5 >= d))
        d = F(d - lap);
    return d;
}

/* 0x4290f0 */
N2_API void __cdecl n2_pit_stop(uint32_t a)
{
    static const uint32_t src[6] = {0x514, 0x530, 0x51c, 0x518, 0x534, 0x524};
    static const uint32_t dst[6] = {0x544, 0x560, 0x54c, 0x548, 0x564, 0x554};
    static const double kf[6] = {0.1, 0.1, 0.1, 0.1, 0.1, 0.08};
    double speed, r1, r2, side, t;
    uint32_t fl;
    int i;
    speed = F(fabs((FA(0xf8) * FA(0x114) + FA(0x104) * FA(0x118)) + FA(0x110) * FA(0x11c)));
    r1 = track_delta(a, n2_f32(G_PIT_FROM));
    r2 = track_delta(a, n2_f32(G_PIT_TO));
    side = FA(0x414);
    if (r1 > 0.0 || !(r2 >= 0.0) || side >= n2_f32(G_PIT_RIGHT) || !(side > n2_f32(G_PIT_LEFT))
            || speed >= 0.3) {
        PIA(0x3ec, 0);
        PIA(0x1c, 0);
        return;
    }
    if (UA(0x1c) == 0) {
        PIA(0x1c, 1);
        PIA(0x18, UA(0x18) + 1);
    }
    t = F(n2_f32(G_DT) + FA(0x3ec));
    PA(0x3ec, t);
    fl = UA(FL);
    if (t > 2.0 && (fl & 0x18000)) {
        PIA(FL, fl & 0xfffe7fffu);
        if (UA(0) == n2_u32(G_VIEW)) {
            n2_put_f32(G_MSG_TIME, 4.0);
            n2_put_u32(G_MSG, 0x46d950);
        }
    }
    for (i = 0; i < 6; i++) {
        double x = F(FA(src[i]) - 0.3);
        if (!(x > 0.0)) {
            if (src[i] == 0x524)
                return;
            continue;
        }
        x = F((x * n2_f32(G_DT)) * kf[i]);
        PA(src[i], F(FA(src[i]) - x));
        PA(dst[i], F(x + FA(dst[i])));
    }
}

/* ------------------------------------------------------------ driver AI */
/* 0x429490 */
static double brake_distance(uint32_t a, double v)
{
    double k = F(FA(0x51c) - 0.5), g = F(FA(0x264) * FA(0x1b0)), dec, t;
    if (!(k >= 0.0))
        k = 0.0;
    if (k > 0.5)
        k = 0.5;
    k = F((1.0 - k * 1.95) * g);
    dec = F(k - (FA(0x24c) * FA(0x238)) * -0.5);
    t = F(n2_div(FA(0x238) - v, dec) - -0.1);
    return F(((v + FA(0x238)) * t) * 0.5);
}

/* 0x42ba30 */
static void speed_plan(uint32_t a)
{
    double grip = n2_f32(G_GRIP), sq = F(xsqrt(FA(0x1b0) * grip)), s0, w;
    int n = n2_i32(ROAD_COUNT), i = IA(0xec) + 1, cnt, it, braking = 0;
    uint32_t base = n2_u32(ROAD_BASE), p;
    PIA(0x3fc, UA(0x238));
    if (!(i < n))
        i -= n;
    p = base + ROAD_SIZE * (uint32_t)i;
    s0 = n2_f32(p + 0x30);
    if (UA(0x430)) {
        double k;
        w = F(n2_f32(p + 0x34) - FA(0x414));
        if (!(w >= 0.0))
            w = F(-w);
        k = n2_f32(p + 0x44);
        if (!(k >= 1.0))
            k = 1000.0;
        k = F(n2_div(1.5, k) * w);
        w = F(n2_div(20.0, k - -10.0));
        if (w > 1.0)
            w = 1.0;
        if (!(w >= 0.5))
            w = 0.5;
    } else {
        w = 1.0;
    }
    cnt = n2_ftol(brake_distance(a, 0.0) / 3.0);
    if (cnt < 16)
        cnt = 16;
    PIA(0x3e8, 1);
    for (it = 0; it < cnt; it++) {
        double v = F((n2_f32(p + 0x44) * sq) * FA(0x404));
        double dist = F((n2_f32(p + 0x30) - s0) * 0.1), t;
        if (!(v >= 0.0))
            v = 1000.0;
        if (v > 1000.0)
            v = 1000.0;
        if (it == 0) {
            if (v > 900.0 && UA(0x4a8) == 0) {
                double g = F(1.0 - grip);
                int j;
                if (!(g >= 0.0))
                    g = 0.0;
                g = F(g * 10.0);
                if (g > 1.0)
                    g = 1.0;
                PIA(0x4a8, 1);
                for (j = 0; j < 2; j++) {
                    double x = F((double)(n2_rand() % (j ? 100 : 0xb4)));
                    x = F(F(F(x * 0.01) - (j ? 0.3 : 0.9)) * g);
                    PA(j ? 0x4b0 : 0x4ac, F(x - -1.0));
                }
            }
            if (!(v >= 100.0))
                PIA(0x4a8, 0);
        }
        v = F(v * FA(0x4b0));
        if (!(n2_f32(p + 0x48) >= v))
            v = n2_f32(p + 0x48);
        v = F(w * v);
        if (v - FA(0x238) >= 0.0) {
            if (v > FA(0x3fc) && !braking)
                PA(0x3fc, v);
        } else {
            double bd = brake_distance(a, v);
            bd = F(n2_div(bd, grip) * FA(0x4ac));
            if (bd >= dist) {
                if (!(v >= FA(0x3fc)))
                    PA(0x3fc, v);
                braking = 1;
            }
        }
        t = FA(0x534);
        if (t > 0.8) {
            PIA(0x3e8, 0);
        } else if (UA(0x444) == 0) {
            double q = F(F(t + t) - -1.4);
            if (!(v - q * FA(0x238) >= 0.0))
                PIA(0x3e8, 0);
        }
        i++;
        p += ROAD_SIZE;
        if (!(i < n)) {
            i -= n;
            p -= (uint32_t)n * ROAD_SIZE;
            s0 = F(n2_f32(G_LAP_LEN) - s0);
        }
    }
}

/* race distance of car `other` ahead of car `me`, wrapped into half a lap */
static double gap(uint32_t other, uint32_t me)
{
    double lap = n2_f32(G_LAP_LEN);
    double d = F(n2_fmod(n2_f32(other + 0x28), lap) - n2_fmod(n2_f32(me + 0x28), lap));
    if (!(lap * 0.5 >= d))
        d = F(d - lap);
    if (-lap * 0.5 > d)
        d = F(d + lap);
    return d;
}

static int worn(uint32_t a, double lim, int strict)
{
    static const uint32_t o[6] = {0x514, 0x530, 0x534, 0x518, 0x51c, 0x524};
    int i;
    for (i = 0; i < 6; i++)
        if (strict ? FA(o[i]) > lim : FA(o[i]) >= lim)
            return 1;
    return 0;
}

/* 0x429ae7..0x429ee2: pit stop states 1 .. 5 */
static void pit_drive(uint32_t a, int st, double dt)
{
    if (st == 1) {
        PIA(0x430, 1);
        PIA(0x3fc, 0x4131c71c);
        PA(0x428, n2_f32(G_PIT_SIDE) > 0.0 ? 20.0 : -20.0);
        if (!(track_delta(a, n2_f32(G_PIT_IN)) > 0.0)) {
            PIA(0x3f4, 2);
            PIA(0x428, n2_u32(G_PIT_SIDE));
            PIA(0x3fc, 0x4131c71c);
        }
    } else if (st == 2) {
        double L = track_delta(a, n2_f32(G_PIT_TO)), x, q;
        if (!(L >= 0.0))
            PIA(0x3f4, 4);
        x = F((L - FA(0x41c)) * 0.1);
        if (!(x > 0.0))
            q = 1.0;
        else
            q = F(n2_div(F(brake_distance(a, 0.0) * 1.2), x));
        if (q >= 1.0) {
            PIA(0x3fc, 0);
        } else {
            double L2 = track_delta(a, n2_f32(G_PIT_STOP));
            PIA(0x3fc, (L >= 200.0 && !(L2 > -100.0)) ? 0x42055555u : 0x4131c71cu);
        }
        if (FA(0x3ec) > 15.0)
            PIA(0x3f4, 4);
        if (!(track_delta(a, n2_f32(G_PIT_FROM)) >= 0.0) && !(FA(0x238) >= 1.0)) {
            double t = F(dt + FA(0x3f0));
            PA(0x3f0, t);
            if (t > 2.0 && !isnz(FA(0x3ec)))
                PIA(0x3f4, 4);
            if (!(UA(FL) & 0x18000) && !worn(a, 0.4, 0))
                PIA(0x3f4, 4);
        }
    } else if (st == 3) {
        PIA(0x3fc, 0);
    } else if (st == 4) {
        double x;
        PIA(0x3fc, 0x4131c71c);
        x = F(track_delta(a, n2_f32(G_PIT_OUT)) * 0.1);
        if (!(x >= 0.0)) {
            PA(0x428, n2_f32(G_PIT_SIDE) > 0.0 ? 20.0 : -20.0);
            PIA(0x3f4, 5);
        } else if (x > 20.0) {
            if (!(F(brake_distance(a, 0.0) * 1.2) >= x))
                PIA(0x3fc, 0x42055555);
        }
    } else if (st == 5) {
        double L, d;
        PIA(0x3fc, 0x4131c71c);
        L = track_delta(a, n2_f32(G_PIT_EXIT));
        d = F(fabs(FA(0x428) - FA(0x414)));
        if (!(L >= 0.0) && !(d >= 5.0)) {
            PIA(0x430, 2);
            PIA(0x3f4, -1);
        }
    }
}

/* 0x429ee2..0x42a06c */
static void pit_follow(uint32_t a, int me, int n)
{
    int best = -1, o;
    double bestd = 0.0, q;
    uint32_t b;
    for (o = 0; o < n; o++) {
        double r;
        if (o == me)
            continue;
        b = CAR(o);
        r = track_delta(a, n2_f32(b + 0x30));
        if (!(r >= 0.0))
            continue;
        if (F(fabs(FA(0x414) - n2_f32(b + 0x414))) >= F((FA(0x418) + n2_f32(b + 0x418)) - -5.0))
            continue;
        if (best < 0 || !(r >= bestd)) {
            best = o;
            bestd = r;
        }
    }
    if (best < 0)
        return;
    b = CAR(best);
    bestd = F(bestd - (FA(0x41c) - n2_f32(b + 0x420)));
    if (!(bestd >= 0.0))
        bestd = 0.0;
    q = F(brake_distance(a, n2_f32(b + 0x238)) * 12.0);
    if (q >= bestd || !(bestd >= 5.0)) {
        if (!(bestd >= 5.0))
            PIA(0x3fc, 0);
        else if (FA(0x3fc) > n2_f32(b + 0x238))
            PIA(0x3fc, n2_u32(b + 0x238));
    }
}

/* 0x42a0c8..0x42a4e1, game mode 4 */
static void hunt(uint32_t a, int me, int n)
{
    int pl = n2_together() ? 0 : n2_i32(G_PLAYER), found = 0, best = -1, bestw = 0, o;
    for (o = 0; o < n; o++) {
        uint32_t b = CAR(o);
        int w;
        if (o == me)
            continue;
        if (n2_u32(b + FL) & 0x20000)
            continue;
        if (n2_person(o)) {
            double d = gap(b, a);
            if (d > -800.0 && !(d >= 800.0))
                found = 1;
        }
        w = n2_i16(a + 0x4b4 + 2 * (uint32_t)o);
        if (w == pl)                         /* compares the value, as the original */
            w += 10;
        if (best < 0 || w > bestw) {
            best = o;
            bestw = w;
        }
    }
    PIA(0x4a4, best);
    if (best >= 0 && !found) {
        uint32_t b = CAR(best);
        double d = gap(b, a);
        if (!(d >= -300.0)) {
            double x = F(F(-d - 300.0) / 700.0), y;
            if (x > 1.0)
                x = 1.0;
            y = F(F(1.0 - x) * FA(0x3fc));
            if (!(y >= 16.666666666666668))
                PIA(0x3fc, 0x41855555);
            else
                PA(0x3fc, y);
        }
        if (!(d >= 200.0) && d > 0.0) {
            double q = F(n2_f32(b + 0x238) * 0.8);
            if (FA(0x3fc) > q) {
                if (!(q >= 16.666666666666668))
                    PIA(0x3fc, 0x41855555);
                else
                    PA(0x3fc, q);
            }
        }
    }
    if (best >= 0 ? n2_person(best) : best == pl) {
        uint32_t b = CAR(best);
        double d = gap(b, a);
        if (d > 2000.0 || !(d >= -2000.0)) {
            int idx = (int32_t)((uint32_t)n2_i32(b + 0xec) - (uint32_t)me - 0x18u);
            if (idx < 0)
                idx += n2_i32(ROAD_COUNT);
            PIA(0x43c, idx);
            n2_grid_place(a, idx);
        }
    }
}

/* 0x42ab33..0x42ae0f */
static void overtake(uint32_t a, uint32_t b, int L24, double L2c, int L14, int L18, double L34,
                     double L38, double L10, double Lc, double L40, int lane)
{
    uint32_t fl = UA(FL);
    double o238 = n2_f32(b + 0x238);
    int s112, try_pass = 1;
    PIA(0x444, -1);
    s112 = IA(0x448);
    if ((s112 >= 0 || !(FA(0x3fc) > o238)) && !(fl & 0x1000)) {
        try_pass = 0;
    } else if (!(fl & 0x1000) && n2_div(FA(0x238), FA(0x3fc)) >= 0.7) {
        try_pass = 0;
    } else {
        uint32_t rp = n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)IA(0xec);
        if (n2_i16(rp + 0x66) != 0 && o238 + o238 >= FA(0x3fc) && o238 >= 16.0)
            try_pass = 0;
        else if (!((L10 > L34 && !(Lc >= L38)) || L40 > 60.0))
            try_pass = 0;
    }
    if (try_pass) {
        double L44 = F(n2_f32(b + 0x414) + n2_f32(b + 0x424)), L30, L48 = 0.0;
        int k = 2;
        L30 = F(FA(0x414) > 0.0 ? L44 - 5.0 : L44 - -5.0);
        for (;;) {
            double x0 = L30 >= 0.0 ? L2c + L2c : L2c * -2.0;
            L48 = F(L44 - x0);
            L30 = F(-L30);
            if (L18 >= 0 && L48 > L38)
                L48 = L38;
            if (L14 >= 0 && !(L48 >= L34))
                L48 = L34;
            if (L48 > L10)
                L48 = L10;
            if (!(L48 >= Lc))
                L48 = Lc;
            if (!((L48 > 30.0 && L30 > 0.0) || (!(L48 >= -30.0) && !(L30 >= 0.0))))
                break;
            k--;
            if (k == 0)
                break;
        }
        if (k > 0) {
            PA(0x44c, L48);
            PIA(0x444, L24);
            if (!lane) {
                PA(0x428, L48);
                PIA(0x430, 1);
            }
        }
    }
    if (IA(0x444) < 0) {
        double q = F((FA(0x41c) - n2_f32(b + 0x420)) - -30.0), L30, v;
        L30 = F(n2_div(L40, q));
        if (L30 > 1.0)
            L30 = 1.0;
        L30 = F(F(L30 * 0.5) - -0.5);
        v = F(o238 * L30);
        if (FA(0x3fc) > v) {
            PA(0x3fc, v);
            if (!(v >= 10.0))
                PA(0x3fc, 10.0);
        }
    }
}

/* 0x42a4e9..0x42ae7b */
static void traffic(uint32_t a, int me, int n, uint32_t D)
{
    int L24 = -1, L14 = -1, L18 = -1, o, lane = 0, s112, w;
    double L38 = 100.0, L34 = -100.0, L10 = 65.0, Lc = -65.0, L40 = 0.0, L48, tgt;
    for (o = 0; o < n; o++) {
        uint32_t b = CAR(o);
        double d, L30, L2c, L44, b414, b424;
        int hit = 0;
        if (o == me)
            continue;
        d = gap(b, a);
        L30 = F(FA(0x41c) - n2_f32(b + 0x420));
        L48 = F(FA(0x420) - n2_f32(b + 0x41c));
        L2c = F((FA(0x418) + n2_f32(b + 0x418)) - -5.0);
        if (n2_person(o))
            L2c = F(L2c - -3.0);
        b414 = n2_f32(b + 0x414);
        b424 = n2_f32(b + 0x424);
        if (d > L48 && !(d >= L30)) {             /* alongside */
            if (!(b414 >= FA(0x414))) {
                L44 = F(((b424 + L2c) + b414) - FA(0x424));
                if (L44 > L34 || L14 < 0) {
                    L14 = o;
                    L34 = L44;
                }
            } else {
                L44 = F(((b414 - L2c) + b424) - FA(0x424));
                if (!(L44 >= L38) || L18 < 0) {
                    L18 = o;
                    L38 = L44;
                }
            }
            continue;
        }
        L44 = F(FA(0x238) - n2_f32(b + 0x238));
        if (!(d > 0.0) || d >= 700.0 || !(L44 > 0.0))
            continue;
        L44 = F(((L30 - L48) + L44 * 15.0) - -20.0);
        if (IA(0x444) == o)
            L44 = F(L44 * 1.1);
        if (!(L44 > d))
            continue;
        if (!(b414 >= FA(0x414))) {
            L44 = F(((b424 + L2c) + b414) - FA(0x424));
            if (L44 > Lc) {
                Lc = L44;
                hit = 1;
            }
        } else {
            L44 = F(((b414 - L2c) + b424) - FA(0x424));
            if (!(L44 >= L10)) {
                L10 = L44;
                hit = 1;
            }
        }
        if (hit && (L24 < 0 || !(d >= L40))) {
            L40 = d;
            L24 = o;
        }
    }

    if (IA(0x430) == 1)
        PIA(0x430, 2);
    L48 = F(F(F(FA(0x414) + FA(0x42c)) / 2.0) + FA(0x424));
    if (L14 >= 0 && L18 >= 0 && L34 > L38) {
        tgt = L48;
        lane = 1;
        L34 = L38 = F((L38 + L34) * 0.5);
    } else {
        if (L14 >= 0 && !(L48 >= L34)) {
            tgt = L48 = L34;
            if (L34 > 40.0)
                tgt = L48 = 40.0;
            lane = 1;
        } else {
            tgt = L48;
        }
        if (L18 >= 0 && L48 > L38) {
            tgt = L38 >= -40.0 ? L38 : -40.0;
            lane = 1;
        }
    }
    w = n2_i16(a + 0x4c8);
    if (n2_i16(D + 0xb6) == 1 && w >= 0) {
        lane = 1;
        tgt = n2_f32(CAR(w) + 0x414);
    }
    if (me == n2_i32(G_VIEW)) {
        n2_put_f32(0x4ab81c, L34);
        n2_put_f32(0x4ab8ac, L38);
    }
    if (lane) {
        PA(0x428, tgt);
        PIA(0x430, 1);
    }

    if (L24 < 0) {
        PIA(0x444, -1);
    } else {
        uint32_t b = CAR(L24);
        double o238 = n2_f32(b + 0x238), L2c = F((n2_f32(b + 0x418) + FA(0x418)) - -10.0);
        if (IA(0x444) == L24 && ((FA(0x3fc) > o238 && !(n2_div(FA(0x238), FA(0x3fc)) >= 0.92))
                                 || (UA(FL) & 0x1000))) {
            double L44 = F(n2_f32(b + 0x424) + n2_f32(b + 0x414));
            if (FA(0x44c) - n2_f32(b + 0x414) >= 0.0) {
                L48 = F(L44 - L2c * -2.0);
                if (L18 >= 0 && L48 > L38)
                    PIA(0x444, -1);
                if (L48 > 33.0)
                    PIA(0x444, -1);
            } else {
                L48 = F(L44 - (L2c + L2c));
                if (L14 >= 0 && !(L48 >= L34))
                    PIA(0x444, -1);
                if (!(L48 >= -33.0))
                    PIA(0x444, -1);
            }
            if (IA(0x444) >= 0) {
                PIA(0x430, 1);
                PA(0x428, L48);
            }
        } else {
            PIA(0x444, -1);
        }
        if (IA(0x444) < 0)
            overtake(a, b, L24, L2c, L14, L18, L34, L38, L10, Lc, L40, lane);
    }

    s112 = IA(0x448);
    if (s112 >= 0 && n2_i32(CAR(s112) + 0x448) == me)
        PIA(0x448, -1);
    s112 = IA(0x448);
    if (s112 >= 0 && !((s112 == L14 || s112 == L18) && n2_div(FA(0x238), FA(0x3fc)) >= 0.6))
        PIA(0x448, -1);
}

/* 0x42ae86..0x42b4f4 */
static void lane_and_steer(uint32_t a, double dt)
{
    uint32_t fl, base = n2_u32(ROAD_BASE);
    double L48, L40, L3c, R0, R2, R3, R5, R6, R8, fwd, lat, d, k;
    if (IA(0x430) == 2) {
        PIA(0x430, -1);
        PA(0x434, 1.0);
        PIA(0x428, UA(0x42c));
    }
    if (IA(0x430) == 1) {
        double step = F(dt * 50.0);
        d = F(FA(0x428) - FA(0x42c));
        if (!(d >= 0.0))
            step = F(-step);
        if (fabs(step) > fabs(d))
            step = d;
        PA(0x42c, F(step + FA(0x42c)));
    }
    if (IA(0x430) == -1) {
        double t = F(FA(0x434) - dt);
        PA(0x434, t);
        if (!(t >= 0.0))
            PIA(0x430, 0);
    }

    fl = UA(FL);
    if ((fl & 0x1000) && IA(0x430) != 1) {
        uint32_t rp = base + ROAD_SIZE * (uint32_t)IA(0xec);
        L48 = F(n2_f32(rp + 0x14) * 15.0);
        L40 = F(n2_f32(rp + 0x20) * 15.0);
        L3c = F(n2_f32(rp + 0x2c) * 15.0);
    } else if (!(fl & 0xf)) {                    /* airborne: along the velocity */
        double vx = FA(0x114), vy = FA(0x118), vz = FA(0x11c);
        k = F(n2_div(xsqrt((vx * vx + vy * vy) + vz * vz), 15.0));
        L48 = F(n2_div(vx, k));
        L40 = F(n2_div(vy, k));
        L3c = F(n2_div(vz, k));
    } else if (IA(0x3f4) >= 2 || !(FA(0x238) > 7.0)) {
        uint32_t rp = base + ROAD_SIZE * (uint32_t)IA(0xec);
        double v;
        k = F(FA(0x140) - -30.0);
        L48 = F(n2_f32(rp + 0x14) * k);
        L40 = F(n2_f32(rp + 0x20) * k);
        v = n2_f32(rp + 0x2c) * k;
        k = F(FA(0x428) - FA(0x414));
        L3c = F(v);
        L48 = F(n2_f32(rp + 0xc) * k + L48);
        L40 = F(n2_f32(rp + 0x18) * k + L40);
        L3c = F(n2_f32(rp + 0x24) * k + L3c);
    } else {
        int j = IA(0xec) + 6, st;
        uint32_t rp;
        if (!(j < n2_i32(ROAD_COUNT)))
            j -= n2_i32(ROAD_COUNT);
        rp = base + ROAD_SIZE * (uint32_t)j;
        st = IA(0x430);
        if (st == 0) {
            k = n2_f32(rp + 0x34);
            PIA(0x42c, n2_u32(rp + 0x34));
        } else if (st == -1) {
            double t = FA(0x434);
            k = F(n2_f32(rp + 0x34) * (1.0 - t) + FA(0x428) * t);
            PA(0x42c, k);
        } else {                                 /* 1 (the Python port asserts on others) */
            k = FA(0x42c);
        }
        L48 = F((n2_f32(rp + 0xc) * k + n2_f32(rp)) - FA(0xac));
        L40 = F((n2_f32(rp + 0x18) * k + n2_f32(rp + 4)) - FA(0xb0));
        L3c = F((n2_f32(rp + 0x24) * k + n2_f32(rp + 8)) - FA(0xb4));
    }

    R0 = FA(0xf0); R2 = FA(0xf8); R3 = FA(0xfc); R5 = FA(0x104); R6 = FA(0x108); R8 = FA(0x110);
    fwd = F(((R2 * L48 + R8 * L3c) + R5 * L40) - FA(0x14c));
    lat = F((L48 * R0 + R6 * L3c) + R3 * L40);
    if (fwd >= 0.0 && fwd > fabs(lat)) {
        double h = F(FA(0x140) - FA(0x14c));
        if (!isnz(lat)) {
            PIA(0x400, 0);
        } else {
            int neg = !(lat > 0.0);
            double r, x;
            if (neg)
                lat = F(-lat);
            r = F((n2_div(fwd * fwd, lat) + lat) * 0.5);
            h = F(n2_div(h, r));
            if (h > 0.84)
                h = F(0.84);
            if (!(h >= 0.0))
                h = 0.0;
            x = n2_acos_sub(h);
            PA(0x400, F(neg ? -x : x));
            if (IA(0x3f4) > 1)
                PA(0x400, F(FA(0x400) + FA(0x400)));
        }
    } else {
        k = lat > 0.0 ? 1.0 : -1.0;
        if (FA(0x500) > 0.0)
            k = -k;
        PA(0x400, k);
    }

    d = F(FA(0x400) - FA(0x174));
    k = d >= 0.0 ? F(0.3) : F(-0.3);
    k = F(k - d * -4.0);
    k = F(k - FA(0x174) * 3.0);
    k = F(k * dt);
    if (!(d >= 0.0)) {
        if (!(k >= d))
            k = d;
    } else if (k > d) {
        k = d;
    }
    PA(0x174, F(k + FA(0x174)));
}

static int popcount4(uint32_t x)
{
    return (int)((x & 1) + ((x >> 1) & 1) + ((x >> 2) & 1) + ((x >> 3) & 1));
}

/* 0x42b4fa..0x42ba0e */
static void pedals(uint32_t a, double dt)
{
    uint32_t fl;
    double sff, k, w, v;
    if (IA(0x14) < 2 && n2_i32(G_MODE) != 5)
        PIA(0x3e8, 0);
    if (UA(FL) & 0x1000)
        PIA(0x3fc, 0);
    fl = UA(FL);
    sff = FA(0x3fc);
    if (!isnz(sff)) {
        if (fl & 0x1000)
            PA(0x22c, F(0.3 - F((double)n2_i16(a + 0x50)) * -0.1));
        else if (FA(0x238) > 0.1 || IA(0x3f4) == 2)
            PA(0x22c, 1.0);
        else
            PIA(0x22c, 0x3dcccccd);
        PIA(0x228, 0);
        PIA(0x244, 0);
        PIA(0x2b8, 0);
    } else {
        double spd = FA(0x238), pct, acc;
        int e, ok = 0, wheels, gear;
        pct = F(n2_div(spd * 100.0, sff));
        acc = F(n2_div(spd - FA(0x240), dt));
        e = (int32_t)((uint32_t)n2_ftol(pct) - 100u);
        PIA(0x22c, 0);
        if (e < -10) {
            PA(0x228, 1.0);
            if (e < -30)
                ok = IA(0x3e8);
        } else if (e > 2) {
            k = F((double)(e - 2));
            v = F(k * 0.5);
            PA(0x22c, v);
            if (v > 1.0)
                PA(0x22c, 1.0);
            if (e > 5) {
                PIA(0x228, 0);
            } else {
                v = F(FA(0x228) - (k * dt) * 5.0);
                PA(0x228, v);
                if (!(v >= 0.0))
                    PIA(0x228, 0);
            }
        } else {
            k = F(fabs(F((double)e)));
            if (e < 0) {
                v = F(FA(0x228) - ((k - acc) * dt) * -0.5);
                PA(0x228, v);
                if (v > 1.0)
                    PA(0x228, 1.0);
            } else {
                v = F(FA(0x228) - ((acc + k) * dt) * 0.5);
                PA(0x228, v);
                if (!(v >= 0.0))
                    PIA(0x228, 0);
            }
        }
        fl = UA(FL);
        wheels = popcount4(fl & 0xf);
        if (wheels == 3 && n2_div(FA(0x238), FA(0x3fc)) > 0.7)
            wheels = 2;
        if (!(((FA(0x1b0) * FA(0x184)) * n2_f32(G_GRIP)) * 3.0 > FA(0x1a8)) || (fl & 0x400) || wheels < 3) {
            ok = 0;
            PIA(0x228, 0);
        }
        if (IA(0x448) >= 0) {
            ok = 0;
            PIA(0x228, 0);
            if (!(FA(0x22c) >= 0.4))
                PIA(0x22c, 0x3ecccccd);
        }
        if (!(FA(0x2b8) >= 0.0)) {
            if (FA(0x280) > 0.8)
                ok = 0;
        } else if (FA(0x280) > (IA(0x444) != 0 ? 0.2 : 0.5)) {
            ok = 0;
        }
        gear = n2_i16(a + 0x220);
        if (gear < 2)
            ok = 0;
        if (!ok)
            PA(0x2b8, 0.5);
        else if (FA(0x2b8) >= 0.0 && UA(0x270) != 0)
            PA(0x2b8, F(FA(0x2b8) - n2_f32(G_DT2)));
        if (n2_i32(G_MODE) == 4 && gear > 2) {
            int o, led = 0;                          /* somebody in front drives by hand */
            for (o = 0; o < ncars(); o++)
                led |= n2_person(o) && n2_i32(CAR(o) + 0x14) <= 1;
            if (!led && FA(0x228) > 0.5)
                PA(0x228, 0.5);
        }
    }
    k = FA(0x268);
    w = F(FA(0x51c) - 0.5);
    if (!(w >= 0.0))
        w = 0.0;
    if (w > 0.5)
        w = 0.5;
    k = F((1.0 - w * 1.95) * k);
    k = F(n2_div(FA(0x264) * FA(0x1b0), k));
    if (UA(FL) & 0x2000)
        k = F(k * 0.4);
    v = F(k * FA(0x22c));
    PA(0x22c, v);
    if (v > 1.0)
        PA(0x22c, 1.0);
    if (FA(0x228) > 1.0)
        PA(0x228, 1.0);
}

/* 0x42ae80: the computer driver's item use 0x42c0f0, called every frame like the
 * original (its entry checks are its own; race.ai_items models them) */
static void ai_items(uint32_t a)
{
    n2_fx(AI_ITEMS, 1, &a);
}

/* 0x429570 */
N2_API void __cdecl n2_driver_ai(uint32_t a)
{
    int me = IA(0), n = ncars(), st;
    uint32_t D = DRIVERS + DRIVER_SIZE * (uint32_t)me;
    double dt = n2_f32(G_DT), lap = n2_f32(G_LAP_LEN);

    /* stuck watch */
    if (FA(0x4a0) > 0.0) {
        PA(0x4a0, F(FA(0x4a0) - dt));
    } else if (isnz(FA(0x510))) {
        ;
    } else if (!(FA(0x3fc) > 5.0)) {
        PIA(0x498, 0);
    } else {
        double L = F(FA(0x30) - FA(0x49c));
        if (L * dt > 2.8 || -lap * 0.5 > L) {
            PIA(0x498, 0);
            PIA(0x49c, UA(0x30));
        } else {
            double x = F(FA(0x238) >= 2.0 ? FA(0x498) - dt * -0.5 : dt + FA(0x498));
            PA(0x498, x);
            if (x > 3.0)
                PA(0x2bc, 2.0);
        }
    }

    /* before the start: rev the engine between random limits */
    if (UA(FL) & 0x40000) {
        if (isnz(FA(0x3e0))) {
            PIA(0x228, 0);
            if (!(FA(0x224) >= FA(0x3e0)))
                PIA(0x3e0, 0);
        } else {
            if (!isnz(FA(0x3e4))) {
                int r = n2_rand();
                PA(0x3e4, F(F((double)irem(r, n2_ftol(FA(0x23c) - FA(0x224)))) + FA(0x224)));
            }
            PA(0x228, 1.0);
            if (FA(0x224) > FA(0x3e4)) {
                int r = n2_rand();
                double x = F((double)irem(r, n2_ftol(FA(0x3e4) - 1800.0)));
                PA(0x3e0, F(x - -1800.0));
                PIA(0x3e4, 0);
            }
        }
        PA(0x22c, 0.5);
        return;
    }

    /* pit stop wanted? */
    if (!(UA(FL) & 0x1000)) {
        if (!isnz(FA(0x4d8)) && n2_i16(D + 0xde) == 0 && IA(0x3f4) < 1) {
            double side = n2_f32(G_PIT_SIDE), L;
            if (!isnz(side) || n2_i32(G_MODE) == 4)
                L = 100000.0;
            else
                L = track_delta(a, n2_f32(G_PIT_IN));
            if (FA(0x28) > n2_f32(G_PIT_LAST))
                L = 100000.0;
            if ((UA(FL) & 0x18000) && (L > 4000.0 || !(L >= 0.0))) {
                if (IA(0x3f4) >= 0)
                    PIA(0x3f4, -1);
                PA(0x4d8, 5.0);
            }
        }
        if (FA(0x4d8) > 0.0) {
            double t = F(FA(0x4d8) - dt);
            PA(0x4d8, t);
            if (!(t > 0.0)) {
                int old = n2_i16(a + 0x3da), keep;
                uint32_t arg = (uint32_t)me;
                PIA(0x4d8, 0);
                keep = n2_i16(D + 0x96 + 8 * (uint32_t)old) == 1 ? old : 9;
                put_i16(a + 0x3da, 9);
                n2_fx(SND_EVENT, 1, &arg);
                put_i16(a + 0x3da, keep);
            }
        }
    }
    if (IA(0x3f4) == -1) {
        if (isnz(n2_f32(G_PIT_SIDE)) && !isnz(FA(0x4d8)) && n2_i16(D + 0xde) != 1 && n2_i32(G_MODE) != 4) {
            if (((UA(FL) & 0x18000) || worn(a, 0.6, 1)) && !(FA(0x28) >= n2_f32(G_PIT_LAST)))
                PIA(0x3f4, 0);
        }
    }
    if (IA(0x3f4) == 0) {
        if (FA(0x28) > n2_f32(G_PIT_LAST)) {
            PIA(0x3f4, -1);
        } else {
            double L = track_delta(a, n2_f32(G_PIT_IN)), bd = brake_distance(a, F(11.1)), q;
            q = F(n2_div(F(L * 0.1), F(bd - -15.0)));
            if (!(q >= 1.0) && q > 0.7) {
                PIA(0x3f4, 1);
                PIA(0x3f0, 0);
            }
        }
    }

    st = IA(0x3f4);
    if (st > 0) {
        pit_drive(a, st, dt);
        pit_follow(a, me, n);
    } else {
        if (UA(FL) & 0x1000) {
            PIA(0x3fc, 0);
        } else {
            double cu;
            speed_plan(a);
            cu = n2_f32(G_CATCHUP);
            if (cu > 0.0 && FA(0x3fc) > cu)
                PIA(0x3fc, n2_u32(G_CATCHUP));
            if (n2_i32(G_MODE) == 4)
                hunt(a, me, n);
        }
        traffic(a, me, n, D);
    }
    ai_items(a);
    lane_and_steer(a, dt);
    pedals(a, dt);
}
